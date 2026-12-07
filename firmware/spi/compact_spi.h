#pragma once
#include "common/protocol.h"
#include "firmware/core/scheduler.h"

namespace obc {
// A transaction can pause SCK while keeping CS low. Select one device at a time.
class Wire {
public:
    virtual void select(uint8_t cs) = 0;
    virtual uint8_t exchange(uint8_t value) = 0;
    virtual void prepare() = 0;
    virtual void release(uint8_t cs) = 0;
protected:
    ~Wire() = default;
};

class CompactSpi : public Transport {
    Wire& wire;

    int response(const Slave& slave, uint8_t channel, unsigned op, uint32_t& length) {
        wire.prepare();
        uint8_t header[3];
        for (auto& byte : header) byte = wire.exchange(OBC_DUMMY);
        return obc_response(op, slave.address, channel, header, &length);
    }

public:
    explicit CompactSpi(Wire& wire_) : wire(wire_) {}

    Result status(const Slave& slave, uint8_t channel, uint32_t& count) override {
        int request = obc_header(OBC_STATUS, slave.address, channel, 0);
        if (request < 0) return Result::invalid;
        wire.select(slave.cs);
        wire.exchange(static_cast<uint8_t>(request));
        int ack = response(slave, channel, OBC_STATUS, count);
        wire.release(slave.cs);
        return ack == 1 ? Result::ok : (ack == 0 ? Result::unavailable : Result::invalid);
    }

    Result read(const Slave& slave, uint8_t channel, uint8_t* dst, uint32_t size) override {
        uint8_t request[3];
        if (!dst || !obc_read_request(slave.address, channel, size, request)) return Result::invalid;
        wire.select(slave.cs);
        for (uint8_t byte : request) wire.exchange(byte);
        uint32_t returned = 0;
        int ack = response(slave, channel, OBC_READ, returned);
        if (ack == 1 && returned == size) {
            for (uint32_t i = 0; i < size; ++i) dst[i] = wire.exchange(OBC_DUMMY);
            wire.release(slave.cs);
            return Result::ok;
        }
        wire.release(slave.cs);
        return ack == 0 ? Result::unavailable : Result::ambiguous;
    }
};
}
