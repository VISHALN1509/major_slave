/* Compact SPI interface proposal P1. Shared by C and C++ endpoints. */
#ifndef OBC_PROTOCOL_H
#define OBC_PROTOCOL_H
#include <stdint.h>

enum {
    OBC_STATUS = 0, OBC_READ = 1, OBC_WRITE = 2, OBC_RESERVED = 3,
    OBC_ACK = 1, OBC_FULL = 2, OBC_CAPACITY = 65536, OBC_DUMMY = 0
};

/* A negative return denotes an invalid field. */
static inline int obc_header(unsigned op, unsigned address, unsigned channel, unsigned flags) {
    if (op > 3 || address > 3 || channel > 3 || flags > 3) return -1;
    return (int)((op << 6) | (address << 4) | (channel << 2) | flags);
}

static inline int obc_read_request(unsigned address, unsigned channel, uint32_t count, uint8_t out[3]) {
    int h = obc_header(OBC_READ, address, channel, count == OBC_CAPACITY ? OBC_FULL : 0);
    if (h < 0 || count == 0 || count > OBC_CAPACITY) return 0;
    out[0] = (uint8_t)h;
    out[1] = (uint8_t)count;
    out[2] = (uint8_t)(count >> 8);
    return 1;
}

/* Return 1 for ACK, 0 for canonical NACK, -1 for invalid/mismatched response. */
static inline int obc_response(unsigned op, unsigned address, unsigned channel,
                               const uint8_t bytes[3], uint32_t *count) {
    int base = obc_header(op, address, channel, 0);
    unsigned flags = bytes[0] & 3u;
    uint32_t length = (uint32_t)bytes[1] | ((uint32_t)bytes[2] << 8);
    if (base < 0 || (op != OBC_STATUS && op != OBC_READ) || (bytes[0] & 0xfcu) != (unsigned)base)
        return -1;
    if (!(flags & OBC_ACK)) return (flags == 0 && length == 0) ? 0 : -1;
    if (((flags & OBC_FULL) && length != 0) ||
        (op == OBC_READ && !(flags & OBC_FULL) && !length)) return -1;
    *count = flags & OBC_FULL ? (uint32_t)OBC_CAPACITY : length;
    return 1;
}

static inline int obc_encode_response(unsigned op, unsigned address, unsigned channel,
                                      int ack, uint32_t count, uint8_t out[3]) {
    unsigned flags = ack ? OBC_ACK : 0;
    if (count > OBC_CAPACITY || (!ack && count) || (op != OBC_READ && op != OBC_STATUS)
        || (op == OBC_READ && ack && !count)) return 0;
    if (count == OBC_CAPACITY) flags |= OBC_FULL;
    int header = obc_header(op, address, channel, flags);
    if (header < 0) return 0;
    out[0] = (uint8_t)header;
    out[1] = (uint8_t)count;
    out[2] = (uint8_t)(count >> 8);
    return 1;
}

/* Decode only complete, canonical requests addressed to this chip. */
static inline int obc_decode_request(const uint8_t *bytes, unsigned size, unsigned address,
                                     unsigned channels, unsigned *op, unsigned *channel,
                                     uint32_t *count) {
    if (!size || !channels || channels > 4) return 0;
    unsigned command = bytes[0] >> 6;
    unsigned ch = (bytes[0] >> 2) & 3u;
    unsigned flags = bytes[0] & 3u;
    if (address != ((bytes[0] >> 4) & 3u) || ch >= channels) return 0;
    uint32_t n = 0;
    if (command == OBC_STATUS) {
        if (size != 1 || flags) return 0;
    } else if (command == OBC_READ) {
        if (size != 3 || (flags & OBC_ACK)) return 0;
        n = (uint32_t)bytes[1] | ((uint32_t)bytes[2] << 8);
        if (flags == OBC_FULL && n == 0) n = OBC_CAPACITY;
        else if (flags || !n) return 0;
    } else return 0;
    *op = command;
    *channel = ch;
    *count = n;
    return 1;
}
#endif
