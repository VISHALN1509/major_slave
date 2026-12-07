#ifndef OBC_SCHEDULER_H
#define OBC_SCHEDULER_H

#include <stddef.h>
#include <stdint.h>

namespace obc {

constexpr uint32_t channelCapacity = 65536;
constexpr uint32_t serviceThreshold = 128;
constexpr uint8_t unchangedLimit = 3;
constexpr uint8_t channelsPerBoard = 4;

struct Slave {
    uint16_t id;
    uint8_t address;
    uint8_t cs;
    uint8_t channels;
    bool enabled;
};

enum class Result { ok, unavailable, invalid, interrupted, underflow, ambiguous };

struct Transport {
    virtual Result status(const Slave&, uint8_t channel, uint32_t& size) = 0;
    // Every failure except ambiguous guarantees that the slave retained the data.
    virtual Result read(const Slave&, uint8_t channel, uint8_t* destination, uint32_t size) = 0;
    virtual ~Transport() = default;
};

struct Clock {
    virtual uint64_t micros64() = 0;
    virtual ~Clock() = default;
};

struct Frame {
    uint16_t slave;
    uint8_t channel;
    uint32_t cycle;
    uint64_t offset;
    uint32_t size;
    const uint8_t* data;
};

struct Sink {
    // A false return retains ownership in Scheduler. The same frame is offered
    // again; a streaming sink must remember its partial-write position.
    virtual bool offer(const Frame&) = 0;
    virtual ~Sink() = default;
};

struct Diagnostics {
    uint64_t cycles = 0, lastCycleUs = 0, longestCycleUs = 0;
    uint64_t statusRequests = 0, readRequests = 0, committedBytes = 0;
    uint64_t deliveredBytes = 0, communicationErrors = 0, residualFlushes = 0;
    uint64_t backpressure = 0, warningSamples = 0, limitSamples = 0;
    uint32_t peakSample = 0;
    uint16_t peakSlave = 0;
    uint8_t peakChannel = 0;
    Result lastError = Result::ok;
};

struct ChannelState {
    uint32_t sampled = 0, selected = 0;
    uint8_t unchanged = 0;
    bool sampleValid = false, previousValid = false, quarantined = false;
    uint64_t offset = 0;
};

// One fixed receive buffer per scheduler, independent of registry size. All
// status values for this cycle are collected before any READ is dispatched.
template<size_t N>
class Scheduler {
    static_assert(N > 0 && N <= 256, "registry index or address too large");
    static constexpr size_t slots = N * channelsPerBoard;
public:
    // order optionally supplies a permutation of flattened registry/channel slots.
    // Disabled and unconfigured slots are skipped. Poll order is always registry order.
    Scheduler(const Slave (&registry)[N], Transport& bus, Sink& sink, Clock& clock,
              const uint16_t (*order)[slots] = nullptr)
        : bus_(bus), sink_(sink), clock_(clock) {
        bool used[slots] = {};
        for (size_t i = 0; i < N; ++i) {
            registry_[i] = registry[i];
            const Slave& s = registry[i];
            if (s.channels == 0 || s.channels > channelsPerBoard) valid_ = false;
            for (size_t j = 0; j < i; ++j) {
                const Slave& p = registry[j];
                if (p.id == s.id || p.cs == s.cs || p.address == s.address) valid_ = false;
            }
        }
        for (size_t i = 0; i < slots; ++i) {
            const uint16_t slot = order ? (*order)[i] : static_cast<uint16_t>(i);
            order_[i] = slot;
            if (slot >= slots || used[slot]) valid_ = false;
            else used[slot] = true;
        }
    }

    bool valid() const { return valid_; }
    Scheduler(const Scheduler&) = delete;
    Scheduler& operator=(const Scheduler&) = delete;
    const Diagnostics& stats() const { return stats_; }
    const ChannelState* channel(size_t board, uint8_t ch) const {
        if (board >= N || ch >= registry_[board].channels || ch >= channelsPerBoard) return nullptr;
        return &state_[board * channelsPerBoard + ch];
    }

    bool step() {
        if (!valid_) return false;
        if (!active_) {
            start_ = clock_.micros64();
            poll();
            next_ = 0;
            active_ = true;
        }
        while (next_ < slots) {
            const size_t slot = order_[next_];
            ChannelState& ch = state_[slot];
            if (ch.selected && !service(slot, ch)) return false;
            ++next_;
        }
        stats_.lastCycleUs = clock_.micros64() - start_;
        if (stats_.lastCycleUs > stats_.longestCycleUs) stats_.longestCycleUs = stats_.lastCycleUs;
        ++stats_.cycles;
        active_ = false;
        return true;
    }

private:
    void error(Result r) {
        ++stats_.communicationErrors;
        stats_.lastError = r;
    }

    void poll() {
        for (size_t i = 0; i < N; ++i) {
            const Slave& s = registry_[i];
            if (!s.enabled) continue;
            for (uint8_t c = 0; c < s.channels; ++c) {
                ChannelState& ch = state_[i * channelsPerBoard + c];
                uint32_t n = 0;
                ++stats_.statusRequests;
                Result r = bus_.status(s, c, n);
                ch.selected = 0;
                ch.sampleValid = r == Result::ok && n <= channelCapacity;
                if (!ch.sampleValid) {
                    error(r == Result::ok ? Result::invalid : r);
                    ch.previousValid = false;
                    ch.unchanged = 0;
                    continue;
                }
                if (n > stats_.peakSample) {
                    stats_.peakSample = n;
                    stats_.peakSlave = s.id;
                    stats_.peakChannel = c;
                }
                if (n * 10 >= channelCapacity * 3) ++stats_.warningSamples;
                if (n * 2 >= channelCapacity) ++stats_.limitSamples;
                const bool residual = n && n < serviceThreshold;
                if (residual && ch.previousValid && ch.sampled == n) {
                    if (ch.unchanged < unchangedLimit) ++ch.unchanged;
                } else ch.unchanged = 0;
                ch.sampled = n;
                ch.previousValid = residual;
                if (!ch.quarantined && (n >= serviceThreshold || ch.unchanged == unchangedLimit))
                    ch.selected = n;
            }
        }
    }

    bool service(size_t slot, ChannelState& ch) {
        const Slave& s = registry_[slot / channelsPerBoard];
        const uint8_t c = static_cast<uint8_t>(slot % channelsPerBoard);
        if (!pending_) {
            ++stats_.readRequests;
            const Result r = bus_.read(s, c, buffer_, ch.selected);
            ch.previousValid = false;
            ch.unchanged = 0;
            if (r != Result::ok) {
                error(r);
                ch.quarantined = r == Result::ambiguous;
                ch.selected = 0;
                return true;
            }
            stats_.committedBytes += ch.selected;
            if (ch.selected < serviceThreshold) ++stats_.residualFlushes;
            pending_ = true;
        }
        Frame frame = {s.id, c, static_cast<uint32_t>(stats_.cycles), ch.offset, ch.selected, buffer_};
        if (!sink_.offer(frame)) {
            ++stats_.backpressure;
            return false;
        }
        ch.offset += ch.selected;
        stats_.deliveredBytes += ch.selected;
        ch.selected = 0;
        pending_ = false;
        return true;
    }

    Slave registry_[N];
    ChannelState state_[slots];
    uint16_t order_[slots];
    Transport& bus_;
    Sink& sink_;
    Clock& clock_;
    uint8_t buffer_[channelCapacity];
    Diagnostics stats_;
    uint64_t start_ = 0;
    size_t next_ = 0;
    bool valid_ = true, active_ = false, pending_ = false;
};

} // namespace obc
#endif
