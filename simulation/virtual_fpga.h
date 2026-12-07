#ifndef OBC_VIRTUAL_FPGA_H
#define OBC_VIRTUAL_FPGA_H

#include "../firmware/core/scheduler.h"
#include "../common/frame.h"
#include <algorithm>
#include <array>
#include <cstring>
#include <stdexcept>
#include <vector>

namespace simulation {
using obc::channelsPerBoard;
using obc::channelCapacity;

// Drop incoming bytes on overflow. Retain the entire reserved prefix until
// the final data clock, including when ingress wraps the write cursor.
struct Ring {
    Ring() : memory(channelCapacity) {}
    std::vector<uint8_t> memory;
    uint32_t head = 0, occupancy = 0, rate = 0;
    uint64_t fraction = 0, generated = 0, lost = 0;
    uint32_t peak = 0, cycleStart = 0, cyclePeak = 0;

    void generate(uint16_t slave, uint8_t ch, uint64_t n) {
        const uint32_t keep = static_cast<uint32_t>(std::min<uint64_t>(n, channelCapacity - occupancy));
        uint32_t tail = (head + occupancy) % channelCapacity;
        for (uint32_t i = 0; i < keep; ++i) {
            memory[tail] = obc_pattern_byte(slave, ch, generated + i);
            tail = (tail + 1) % channelCapacity;
        }
        generated += n;
        lost += n - keep;
        occupancy += keep;
        peak = std::max(peak, occupancy);
        cyclePeak = std::max(cyclePeak, occupancy);
    }

    void consume(uint8_t* out, uint32_t n) {
        const uint32_t first = std::min(n, channelCapacity - head);
        std::memcpy(out, memory.data() + head, first);
        std::memcpy(out + first, memory.data(), n - first);
        head = (head + n) % channelCapacity;
        occupancy -= n;
    }
};

template<size_t N>
class VirtualFpga : public obc::Transport, public obc::Clock {
public:
    explicit VirtualFpga(const obc::Slave (&boards)[N], uint32_t byteRate = 2250000,
                         uint32_t prepareUs = 0)
        : byteRate_(byteRate), prepareUs_(prepareUs) {
        if (!byteRate_) throw std::invalid_argument("zero SPI rate");
        for (size_t i = 0; i < N; ++i) {
            if (boards[i].channels > channelsPerBoard) throw std::invalid_argument("channel count");
            boards_[i] = boards[i];
            present[i] = true;
        }
    }

    uint64_t micros64() override {
        return (ticks_ / byteRate_) * 1000000 + ((ticks_ % byteRate_) * 1000000) / byteRate_;
    }
    uint64_t wireBytes() const { return ticks_ - idleTicks_; }
    Ring& ring(size_t board, uint8_t ch) {
        if (board >= N || ch >= channelsPerBoard) throw std::out_of_range("virtual port");
        return rings_[board * channelsPerBoard + ch];
    }
    void inject(size_t board, uint8_t ch, uint32_t n) {
        ring(board, ch).generate(boards_[board].id, ch, n);
    }
    void beginCycle() {
        for (Ring& r : rings_) r.cycleStart = r.cyclePeak = r.occupancy;
    }
    uint32_t peakGrowth() const {
        uint32_t max = 0;
        for (const Ring& r : rings_) max = std::max(max, r.cyclePeak - r.cycleStart);
        return max;
    }

    obc::Result status(const obc::Slave& s, uint8_t ch, uint32_t& n) override {
        const size_t i = index(s, ch);
        turnaround();
        advance(4);
        overhead += 4;
        if (i == N || !present[i]) return obc::Result::unavailable;
        if (nextStatus != obc::Result::ok) return take(nextStatus);
        n = ring(i, ch).occupancy;
        return obc::Result::ok;
    }
    obc::Result read(const obc::Slave& s, uint8_t ch, uint8_t* out, uint32_t n) override {
        const size_t i = index(s, ch);
        turnaround();
        advance(6);
        overhead += 6;
        if (i == N || !present[i]) return obc::Result::unavailable;
        Ring& r = ring(i, ch);
        if (!n || n > r.occupancy) return obc::Result::invalid;
        if (nextRead != obc::Result::ok) {
            const obc::Result fault = take(nextRead);
            // For ambiguous completion exercise the case where replay loses data.
            if (fault == obc::Result::ambiguous) {
                advance(n);
                r.consume(out, n);
            }
            return fault;
        }
        advance(n);
        r.consume(out, n);
        return obc::Result::ok;
    }

    uint64_t overhead = 0;
    std::array<bool, N> present;
    obc::Result nextStatus = obc::Result::ok, nextRead = obc::Result::ok;
private:
    size_t index(const obc::Slave& s, uint8_t ch) const {
        for (size_t i = 0; i < N; ++i) {
            if (boards_[i].address == s.address && ch < boards_[i].channels) return i;
        }
        return N;
    }
    static obc::Result take(obc::Result& fault) {
        const obc::Result old = fault;
        fault = obc::Result::ok;
        return old;
    }
    void turnaround() {
        // Accumulate fractional byte periods without adding idle time to byte counters.
        const uint64_t ticks = uint64_t(prepareUs_) * byteRate_ + waitRemainder_;
        const uint64_t whole = ticks / 1000000;
        waitRemainder_ = ticks % 1000000;
        idleTicks_ += whole;
        advance(whole);
    }
    void advance(uint64_t clocksInBytes) {
        ticks_ += clocksInBytes;
        for (size_t i = 0; i < N; ++i) {
            for (uint8_t ch = 0; ch < boards_[i].channels; ++ch) {
                Ring& r = ring(i, ch);
                if (!r.rate) continue;
                const uint64_t accrued = r.fraction + uint64_t(r.rate) * clocksInBytes;
                r.fraction = accrued % byteRate_;
                const uint64_t n = accrued / byteRate_;
                if (n) r.generate(boards_[i].id, ch, n);
            }
        }
    }
    std::array<obc::Slave, N> boards_;
    std::array<Ring, N * channelsPerBoard> rings_;
    uint64_t ticks_ = 0;
    uint32_t byteRate_;
    uint32_t prepareUs_;
    uint64_t idleTicks_ = 0, waitRemainder_ = 0;
};
} // namespace simulation
#endif
