#ifndef OBC_APPLICATION_FRAME_H
#define OBC_APPLICATION_FRAME_H

#include <stdint.h>

enum {
    OBC_FRAME_DATA = 1,
    OBC_FRAME_TELEMETRY = 2,
    OBC_FRAME_HEADER_SIZE = 24,
    OBC_TELEMETRY_SIZE = 24,
    OBC_FRAME_TRAILER_SIZE = 4
};

static inline void obc_put_u32(uint8_t *out, uint32_t value) {
    out[0] = (uint8_t)(value >> 24);
    out[1] = (uint8_t)(value >> 16);
    out[2] = (uint8_t)(value >> 8);
    out[3] = (uint8_t)value;
}

static inline void obc_put_u64(uint8_t *out, uint64_t value) {
    obc_put_u32(out, (uint32_t)(value >> 32));
    obc_put_u32(out + 4, (uint32_t)value);
}

static inline void obc_frame_header(uint8_t out[24], uint8_t kind, uint16_t slave,
                                    uint8_t channel, uint32_t length, uint32_t cycle,
                                    uint64_t offset) {
    out[0] = 'O';
    out[1] = 'B';
    out[2] = 'C';
    out[3] = '1';
    out[4] = kind;
    out[5] = channel;
    out[6] = (uint8_t)(slave >> 8);
    out[7] = (uint8_t)slave;
    obc_put_u32(out + 8, length);
    obc_put_u32(out + 12, cycle);
    obc_put_u64(out + 16, offset);
}

static inline void obc_telemetry_payload(uint8_t out[24], uint64_t generated,
                                         uint32_t occupancy, uint32_t cycle_us,
                                         uint64_t lost) {
    obc_put_u64(out, generated);
    obc_put_u32(out + 8, occupancy);
    obc_put_u32(out + 12, cycle_us);
    obc_put_u64(out + 16, lost);
}

static inline uint32_t obc_crc_update(uint32_t crc, const uint8_t *data, uint32_t size) {
    static const uint32_t table[16] = {
        0x00000000, 0x1db71064, 0x3b6e20c8, 0x26d930ac,
        0x76dc4190, 0x6b6b51f4, 0x4db26158, 0x5005713c,
        0xedb88320, 0xf00f9344, 0xd6d6a3e8, 0xcb61b38c,
        0x9b64c2b0, 0x86d3d2d4, 0xa00ae278, 0xbdbdf21c
    };
    for (uint32_t i = 0; i < size; ++i) {
        crc ^= data[i];
        crc = (crc >> 4) ^ table[crc & 15];
        crc = (crc >> 4) ^ table[crc & 15];
    }
    return crc;
}

static inline void obc_frame_trailer(uint8_t out[4], const uint8_t header[24],
                                     const uint8_t *payload, uint32_t length) {
    uint32_t crc = obc_crc_update(UINT32_MAX, header, OBC_FRAME_HEADER_SIZE);
    obc_put_u32(out, ~obc_crc_update(crc, payload, length));
}

/* Each 16-byte source record embeds synchronization, address and a 64-bit record index. */
static inline uint8_t obc_pattern_byte(uint16_t slave, uint8_t channel, uint64_t offset) {
    uint8_t lane = (uint8_t)(offset & 15u);
    uint64_t record = offset >> 4;
    if (lane < 8) {
        const uint8_t prefix[8] = {0xa5, 0x5a, (uint8_t)(slave >> 8), (uint8_t)slave,
                                   channel, 0xc3, 0x3c, 0xe7};
        return prefix[lane];
    }
    return (uint8_t)(record >> (8u * (15u - lane)));
}

#endif
