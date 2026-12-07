#pragma once
#include <string.h>
#include "firmware/core/scheduler.h"
#include "common/frame.h"

namespace obc {
// One serialized frame in flight. A new TCP stream always starts at a header.
class Outbox : public Sink {
    uint8_t bytes_[OBC_FRAME_HEADER_SIZE + channelCapacity + OBC_FRAME_TRAILER_SIZE];
    uint32_t size_ = 0, sent_ = 0;

    bool store(uint8_t kind, const Frame& frame) {
        if (size_ || frame.size > channelCapacity || !frame.data) return false;
        obc_frame_header(bytes_, kind, frame.slave, frame.channel, frame.size, frame.cycle, frame.offset);
        uint8_t* payload = bytes_ + OBC_FRAME_HEADER_SIZE;
        memcpy(payload, frame.data, frame.size);
        obc_frame_trailer(payload + frame.size, bytes_, payload, frame.size);
        size_ = OBC_FRAME_HEADER_SIZE + frame.size + OBC_FRAME_TRAILER_SIZE;
        return true;
    }

public:
    bool offer(const Frame& frame) override { return store(OBC_FRAME_DATA, frame); }
    bool telemetry(const Frame& frame) { return store(OBC_FRAME_TELEMETRY, frame); }
    uint32_t remaining() const { return size_ - sent_; }
    uint8_t* next() { return bytes_ + sent_; }
    void newStream() { sent_ = 0; }
    bool advance(uint32_t count) {
        if (count > remaining()) return false;
        sent_ += count;
        if (sent_ == size_) size_ = sent_ = 0;
        return true;
    }
};
}
