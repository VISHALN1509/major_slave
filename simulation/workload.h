#ifndef OBC_WORKLOAD_H
#define OBC_WORKLOAD_H

#include "virtual_fpga.h"
#include <cstdio>
#include <string>

namespace simulation {
enum class Scenario { mixed, uniform, skew, single, random, overload, showcase };

inline Scenario scenario(const std::string& name) {
    if (name == "mixed") return Scenario::mixed;
    if (name == "uniform") return Scenario::uniform;
    if (name == "skew") return Scenario::skew;
    if (name == "single") return Scenario::single;
    if (name == "random") return Scenario::random;
    if (name == "overload") return Scenario::overload;
    if (name == "showcase") return Scenario::showcase;
    throw std::invalid_argument("unknown scenario");
}
inline uint32_t arrivalRate(Scenario type, size_t slot, uint32_t& seed) {
    static const uint32_t mixed[] = {65000, 32000, 5000, 0};
    switch (type) {
    case Scenario::mixed: return mixed[slot % 4];
    case Scenario::uniform: return 128000;
    case Scenario::skew:
        if (slot < 3) return 700000;
        if (slot < 5) return 20000;
        if (slot < 10) return 12000;
        return 0;
    case Scenario::single: return slot == 0 ? 700000 : 0;
    case Scenario::random:
        seed ^= seed << 13;
        seed ^= seed >> 17;
        seed ^= seed << 5;
        return seed % 180001;
    case Scenario::overload: return slot == 0 ? 3000000 : 0;
    case Scenario::showcase: return 0;
    }
    return 0;
}

class Capture : public obc::Sink {
public:
    explicit Capture(FILE* binary = nullptr) : binary_(binary) {}
    bool offer(const obc::Frame& f) override {
        bool mismatch = false;
        for (uint32_t i = 0; i < f.size; ++i) {
            if (f.data[i] != obc_pattern_byte(f.slave, f.channel, f.offset + i)) mismatch = true;
        }
        if (mismatch) ++sequenceErrors;
        write(OBC_FRAME_DATA, f.slave, f.channel, f.cycle, f.offset, f.data, f.size);
        return true;
    }
    void telemetry(uint16_t slave, uint8_t ch, uint32_t cycle, uint64_t offset,
                   const Ring& r, uint32_t cycleUs) {
        uint8_t payload[OBC_TELEMETRY_SIZE];
        obc_telemetry_payload(payload, r.generated, r.occupancy, cycleUs, r.lost);
        write(OBC_FRAME_TELEMETRY, slave, ch, cycle, offset, payload, sizeof(payload));
    }
    uint64_t sequenceErrors = 0;
private:
    void write(uint8_t type, uint16_t slave, uint8_t ch, uint32_t cycle,
               uint64_t offset, const uint8_t* data, uint32_t n) {
        if (!binary_) return;
        uint8_t hdr[OBC_FRAME_HEADER_SIZE], trailer[OBC_FRAME_TRAILER_SIZE];
        obc_frame_header(hdr, type, slave, ch, n, cycle, offset);
        obc_frame_trailer(trailer, hdr, data, n);
        if (std::fwrite(hdr, 1, sizeof(hdr), binary_) != sizeof(hdr) ||
            std::fwrite(data, 1, n, binary_) != n ||
            std::fwrite(trailer, 1, sizeof(trailer), binary_) != sizeof(trailer))
            throw std::runtime_error("error writing framed stream");
    }
    FILE* binary_;
};

struct Run {
    obc::Diagnostics stats;
    uint64_t elapsedUs = 0, generated = 0, queued = 0, lost = 0, overhead = 0;
    uint64_t sequenceErrors = 0;
    uint32_t peak = 0, growthInLongest = 0;
    uint16_t peakSlave = 0;
    uint8_t peakChannel = 0;
};

template<size_t N>
Run exercise(Scenario type, uint32_t cycles, FILE* binary = nullptr, FILE* trace = nullptr,
             bool drain = false, uint8_t channels = channelsPerBoard) {
    if (channels == 0 || channels > channelsPerBoard) throw std::invalid_argument("channel count");
    obc::Slave registry[N];
    for (size_t i = 0; i < N; ++i)
        registry[i] = {uint16_t(i), uint8_t(i), uint8_t(22 + i), channels, true};
    VirtualFpga<N> fpga(registry);
    Capture sink(binary);
    obc::Scheduler<N> scheduler(registry, fpga, sink, fpga);
    uint32_t seed = 0x2ead89u;
    Run result;
    const uint64_t end = uint64_t(cycles) + (drain ? 5u : 0u);
    uint64_t longest = 0;
    for (uint64_t cycle = 0; cycle < end; ++cycle) {
        if (!cycle || cycle == cycles || (type == Scenario::random && cycle < cycles && cycle % 17 == 0)) {
            for (size_t i = 0; i < N; ++i) {
                for (uint8_t c = 0; c < channels; ++c)
                    fpga.ring(i,c).rate = cycle == cycles ? 0 : arrivalRate(type, i * channels + c, seed);
            }
        }
        if (type == Scenario::showcase && cycle < cycles && cycle < 3) {
            const uint32_t bursts[] = {128, 528, 127};
            fpga.inject(0, 0, bursts[cycle]);
        }
        fpga.beginCycle();
        if (!scheduler.step()) throw std::logic_error("unexpected scheduler stall");
        const auto& d = scheduler.stats();
        if (d.lastCycleUs > longest) {
            longest = d.lastCycleUs;
            result.growthInLongest = fpga.peakGrowth();
        }
        if (trace) std::fprintf(trace, "%llu,%llu,%llu,%u\n", static_cast<unsigned long long>(cycle),
                               static_cast<unsigned long long>(fpga.micros64()),
                               static_cast<unsigned long long>(d.lastCycleUs), fpga.peakGrowth());
        if (binary && (cycle % 25 == 0 || cycle + 1 == end || type == Scenario::showcase)) {
            for (size_t i = 0; i < N; ++i) {
                for (uint8_t c = 0; c < channels; ++c)
                    sink.telemetry(registry[i].id, c, uint32_t(cycle), scheduler.channel(i,c)->offset,
                                   fpga.ring(i,c), uint32_t(d.lastCycleUs));
            }
        }
    }
    result.stats = scheduler.stats();
    result.elapsedUs = fpga.micros64();
    result.overhead = fpga.overhead;
    result.sequenceErrors = sink.sequenceErrors;
    for (size_t i = 0; i < N; ++i) {
        for (uint8_t c = 0; c < channels; ++c) {
            const Ring& r = fpga.ring(i, c);
            result.generated += r.generated;
            result.queued += r.occupancy;
            result.lost += r.lost;
            if (r.peak > result.peak) {
                result.peak = r.peak;
                result.peakSlave = registry[i].id;
                result.peakChannel = c;
            }
        }
    }
    if (result.generated != result.stats.deliveredBytes + result.queued + result.lost)
        throw std::logic_error("virtual byte conservation failed");
    return result;
}

inline void report(FILE* out, const std::string& name, size_t boards, const Run& r) {
    using ull = unsigned long long;
    std::fprintf(out, "{\"scenario\":\"%s\",\"boards\":%u,\"cycles\":%llu,"
                 "\"simulated_us\":%llu,\"mean_cycle_us\":%.3f,\"last_cycle_us\":%llu,\"longest_cycle_us\":%llu,"
                 "\"max_channel_growth_in_longest_cycle\":%u,\"peak_bytes\":%u,\"peak_slave\":%u,"
                 "\"peak_channel\":%u,\"generated\":%llu,\"delivered\":%llu,\"queued\":%llu,"
                 "\"spi_overhead_bytes\":%llu,\"payload_Bps\":%.1f,\"lost\":%llu,"
                 "\"sequence_errors\":%llu,\"residual_flushes\":%llu,\"communication_errors\":%llu}\n",
                 name.c_str(), unsigned(boards), ull(r.stats.cycles), ull(r.elapsedUs),
                 r.stats.cycles ? double(r.elapsedUs) / double(r.stats.cycles) : 0.0,
                 ull(r.stats.lastCycleUs), ull(r.stats.longestCycleUs), unsigned(r.growthInLongest),
                 unsigned(r.peak), unsigned(r.peakSlave), unsigned(r.peakChannel), ull(r.generated),
                 ull(r.stats.deliveredBytes), ull(r.queued), ull(r.overhead),
                 r.elapsedUs ? double(r.stats.deliveredBytes) * 1e6 / double(r.elapsedUs) : 0.0,
                 ull(r.lost), ull(r.sequenceErrors), ull(r.stats.residualFlushes),
                 ull(r.stats.communicationErrors));
}
} // namespace simulation
#endif
