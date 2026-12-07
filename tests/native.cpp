#include "../simulation/workload.h"
#include <cstdlib>
#include <iostream>
#include <vector>

using namespace obc;
using simulation::VirtualFpga;

#define CHECK(expr) do { if (!(expr)) throw std::runtime_error( \
    std::string(__FILE__) + ":" + std::to_string(__LINE__) + " failed: " #expr); } while (false)

namespace {
struct Received {
    uint16_t slave;
    uint8_t ch;
    uint32_t n;
    uint64_t offset;
};
class Recorder : public Sink {
public:
    bool offer(const Frame& f) override {
        if (reject) return false;
        for (uint32_t i = 0; i < f.size; ++i)
            CHECK(f.data[i] == obc_pattern_byte(f.slave, f.channel, f.offset + i));
        received.push_back({f.slave, f.channel, f.size, f.offset});
        return true;
    }
    bool reject = false;
    std::vector<Received> received;
};
const Slave one[] = {{300, 2, 25, 4, true}};

void boundaries() {
    VirtualFpga<1> bus(one);
    Recorder sink;
    Scheduler<1> scheduler(one, bus, sink, bus);
    CHECK(scheduler.valid());
    CHECK(scheduler.step() && sink.received.empty());
    CHECK(scheduler.stats().statusRequests == 4);
    CHECK(bus.wireBytes() == 16);
    for (const uint32_t n : {128, 528, 1024, 4096, 65535, 65536}) {
        bus.inject(0, 3, n);
        const auto before = bus.wireBytes();
        CHECK(scheduler.step());
        CHECK(sink.received.back().slave == 300 && sink.received.back().ch == 3);
        CHECK(sink.received.back().n == n && bus.wireBytes() - before == n + 22);
        CHECK(bus.ring(0,3).occupancy == 0);
    }
    CHECK(scheduler.stats().readRequests == 6);
    CHECK(scheduler.stats().limitSamples == 2);
    CHECK(scheduler.stats().warningSamples == 2);
}

void residuals() {
    VirtualFpga<1> bus(one);
    Recorder sink;
    Scheduler<1> s(one, bus, sink, bus);
    bus.inject(0, 0, 126);
    for (int i = 0; i < 3; ++i) CHECK(s.step());
    CHECK(sink.received.empty());
    bus.inject(0, 0, 1);
    for (int i = 0; i < 3; ++i) CHECK(s.step());
    CHECK(s.channel(0,0)->unchanged == 2 && sink.received.empty());
    bus.nextStatus = Result::invalid;
    CHECK(s.step() && !s.channel(0,0)->previousValid);
    for (int i = 0; i < 3; ++i) CHECK(s.step() && sink.received.empty());
    CHECK(s.step() && sink.received.size() == 1 && sink.received[0].n == 127);
    CHECK(!s.channel(0,0)->previousValid);
    bus.inject(0,0,127);
    for (int i = 0; i < 3; ++i) CHECK(s.step() && sink.received.size() == 1);
    CHECK(s.step() && s.stats().residualFlushes == 2 && s.channel(0,0)->unchanged == 0);
}

struct ProbeBus : Transport, Clock {
    std::vector<int> order;
    uint32_t report = 128;
    Result status(const Slave& s, uint8_t c, uint32_t& n) override {
        order.push_back(s.id * 4 + c);
        n = report;
        return Result::ok;
    }
    Result read(const Slave& s, uint8_t c, uint8_t* dst, uint32_t n) override {
        order.push_back(1000 + s.id * 4 + c);
        for (uint32_t i = 0; i < n; ++i) dst[i] = obc_pattern_byte(s.id,c,i);
        return Result::ok;
    }
    uint64_t micros64() override { return order.size(); }
};
void snapshot() {
    const Slave registry[] = {{2,0,22,2,true},{5,1,23,2,false},{1,2,24,1,true}};
    const uint16_t reverse[] = {11,10,9,8,7,6,5,4,3,2,1,0};
    ProbeBus bus;
    Recorder sink;
    Scheduler<3> s(registry, bus, sink, bus, &reverse);
    CHECK(s.valid() && s.step());
    const std::vector<int> expected = {8,9,4,1004,1009,1008};
    CHECK(bus.order == expected);
    bus.report = 65537;
    CHECK(s.step() && s.stats().communicationErrors == 3 && s.stats().readRequests == 3);
    const Slave duplicates[] = {{3,1,23,1,true},{3,1,23,1,true}};
    Scheduler<2> bad(duplicates, bus, sink, bus);
    CHECK(!bad.valid() && !bad.step());
    const uint16_t repeated[] = {0,0,1,2};
    Scheduler<1> badOrder(one,bus,sink,bus,&repeated);
    CHECK(!badOrder.valid());
}

void pressure() {
    VirtualFpga<1> bus(one);
    Recorder sink;
    Scheduler<1> s(one, bus, sink, bus);
    bus.inject(0,0,4096);
    bus.inject(0,1,528);
    sink.reject = true;
    CHECK(!s.step());
    CHECK(s.stats().committedBytes == 4096 && s.stats().readRequests == 1);
    CHECK(s.stats().statusRequests == 4 && s.stats().cycles == 0);
    bus.inject(0,1,10);
    CHECK(!s.step() && s.stats().readRequests == 1);
    sink.reject = false;
    CHECK(s.step() && s.stats().statusRequests == 4);
    CHECK(sink.received.size() == 2 && sink.received[1].n == 528);
    CHECK(bus.ring(0,1).occupancy == 10 && s.stats().backpressure == 2);
}

void faults() {
    VirtualFpga<1> bus(one);
    Recorder sink;
    Scheduler<1> s(one, bus, sink, bus);
    bus.inject(0,0,528);
    bus.present[0] = false;
    CHECK(s.step() && s.stats().communicationErrors == 4);
    bus.present[0] = true;
    for (const auto fault : {Result::invalid, Result::interrupted, Result::underflow}) {
        bus.nextRead = fault;
        CHECK(s.step() && s.stats().lastError == fault);
        CHECK(bus.ring(0,0).occupancy == 528 && sink.received.empty());
    }
    CHECK(s.step() && sink.received.size() == 1);
    bus.inject(0,0,500);
    bus.nextRead = Result::ambiguous;
    CHECK(s.step() && s.channel(0,0)->quarantined);
    bus.inject(0,0,128);
    bus.inject(0,1,128);
    CHECK(s.step() && bus.ring(0,0).occupancy == 128 && sink.received.size() == 2);
    CHECK(sink.received.back().ch == 1);
    bus.inject(0,2,65536);
    bus.inject(0,2,10);
    CHECK(bus.ring(0,2).lost == 10 && bus.ring(0,2).occupancy == 65536);
    CHECK(s.step() && sink.received.back().n == 65536);
}

void concurrentArrivals() {
    VirtualFpga<1> slow(one, 125000, 100);
    slow.ring(0,0).rate = 10000;
    uint32_t sampled = 0;
    for (int i = 0; i < 8; ++i) CHECK(slow.status(one[0],0,sampled) == Result::ok);
    CHECK(slow.micros64() == 1056 && slow.wireBytes() == 32 && sampled == 10);
    VirtualFpga<1> bus(one);
    Recorder sink;
    Scheduler<1> s(one,bus,sink,bus);
    bus.inject(0,0,4096);
    bus.ring(0,0).rate = bus.ring(0,1).rate = 225000;
    CHECK(s.step());
    CHECK(sink.received.size() == 1 && sink.received[0].n == 4096);
    CHECK(bus.ring(0,1).occupancy >= 409 && bus.ring(0,0).occupancy >= 409);
    CHECK(s.step() && sink.received[2].ch == 1);

    VirtualFpga<1> burst(one);
    Recorder captured;
    Scheduler<1> loaded(one,burst,captured,burst);
    burst.inject(0,0,30000);
    burst.inject(0,1,30000);
    burst.inject(0,2,20000);
    burst.ring(0,2).rate = 700000;
    CHECK(loaded.step());
    CHECK(loaded.stats().limitSamples == 0 && burst.ring(0,2).peak >= channelCapacity/2);
    CHECK(burst.ring(0,2).lost == 0);
}
template<size_t N>
void traffic(const std::string& name, uint32_t cycles) {
    const auto r = simulation::exercise<N>(simulation::scenario(name), cycles);
    simulation::report(stdout, name, N, r);
    CHECK(r.stats.cycles == cycles && r.stats.statusRequests == N * 4 * uint64_t(cycles));
    CHECK(r.stats.readRequests > 0 && r.stats.communicationErrors == 0);
    CHECK(r.overhead == r.stats.statusRequests * 4 + r.stats.readRequests * 6);
    if (name == "overload") {
        CHECK(r.peak == channelCapacity && r.lost > 0 && r.stats.limitSamples > 0);
    } else {
        CHECK(r.lost == 0 && r.sequenceErrors == 0 && r.peak < channelCapacity/2);
    }
}
}

int main() {
    try {
        boundaries(); residuals(); snapshot(); pressure(); faults(); concurrentArrivals();
        traffic<1>("mixed",500);
        traffic<2>("single",500);
        traffic<4>("uniform",500);
        traffic<4>("skew",500);
        traffic<4>("random",100000);
        traffic<1>("overload",500);
        const auto show = simulation::exercise<1>(simulation::Scenario::showcase,6,nullptr,nullptr,true,1);
        CHECK(show.stats.residualFlushes == 1 && show.stats.readRequests == 3);
        CHECK(show.stats.deliveredBytes == 783 && show.stats.statusRequests == 11);
        std::cout << "Native arbitration, fault, conservation and stress tests passed\n";
        return EXIT_SUCCESS;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
