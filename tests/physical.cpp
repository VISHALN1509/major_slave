#include "firmware/spi/compact_spi.h"
#include "firmware/network/outbox.h"
#include <cassert>
#include <vector>

struct Script : obc::Wire {
    std::vector<uint8_t> miso, mosi;
    bool active = false;
    size_t waitAfter = 0;
    unsigned releases = 0;
    void select(uint8_t cs) override { assert(cs == 22 && !active); active = true; mosi.clear(); }
    uint8_t exchange(uint8_t value) override {
        assert(active && mosi.size() < miso.size());
        mosi.push_back(value);
        return miso[mosi.size()-1];
    }
    void prepare() override { assert(active); waitAfter = mosi.size(); }
    void release(uint8_t cs) override { assert(cs == 22 && active); active = false; ++releases; }
};

int main() {
    Script wire;
    obc::CompactSpi transport(wire);
    const obc::Slave slave{45,2,22,4,true};
    wire.miso = {0xff,0x2d,0x10,0x02};
    uint32_t count = 0;
    assert(transport.status(slave,3,count)==obc::Result::ok && count==528);
    assert((wire.mosi==std::vector<uint8_t>{0x2c,0,0,0}) && wire.waitAfter==1);
    wire.miso = {0,0,0,0x6d,0x10,0x02};
    for (unsigned i=0;i<count;++i) wire.miso.push_back(static_cast<uint8_t>(i));
    std::vector<uint8_t> data(count);
    assert(transport.read(slave,3,data.data(),count)==obc::Result::ok);
    assert(wire.mosi[0]==0x6c && wire.mosi[1]==0x10 && wire.mosi[2]==2 && wire.waitAfter==3);
    for (unsigned i=0;i<count;++i) assert(data[i]==static_cast<uint8_t>(i) && wire.mosi[i+6]==0);
    wire.miso = {0,0,0,0x6d,0x11,0x02};
    assert(transport.read(slave,3,data.data(),count)==obc::Result::ambiguous);
    wire.miso[3]=0x6c; wire.miso[4]=wire.miso[5]=0;
    assert(transport.read(slave,3,data.data(),count)==obc::Result::unavailable);
    assert(wire.releases==4 && !wire.active);
    wire.miso.assign(4,0xff);
    assert(transport.status(slave,3,count)==obc::Result::invalid && !wire.active);
    wire.miso = {0,0,0,0x6f,0,0};
    wire.miso.resize(OBC_CAPACITY+6,0xa5);
    std::vector<uint8_t> full(OBC_CAPACITY);
    assert(transport.read(slave,3,full.data(),OBC_CAPACITY)==obc::Result::ok);
    assert(wire.mosi.size()==OBC_CAPACITY+6 && wire.mosi[0]==0x6e &&
           wire.mosi[1]==0 && wire.mosi[2]==0 && full.back()==0xa5 && !wire.active);
    static obc::Outbox queue;
    obc::Frame frame{45,3,12,20,count,data.data()};
    assert(queue.offer(frame) && !queue.offer(frame) && queue.remaining()==556);
    assert(queue.advance(23) && queue.remaining()==533);
    queue.newStream();
    assert(queue.remaining()==556 && queue.next()[0]=='O');
    assert(!queue.advance(557) && queue.advance(556) && queue.remaining()==0);
}
