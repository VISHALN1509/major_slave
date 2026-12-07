#include <Arduino.h>
#include <SPI.h>
#include "config.h"
#if !OBC_USB
#include <Ethernet.h>
#else
#include "USB/PluggableUSBSerial.h"
#endif
#include "firmware/spi/compact_spi.h"
#include "firmware/network/outbox.h"

class BoardClock : public obc::Clock {
    uint32_t previous = 0;
    uint64_t high = 0;
public:
    uint64_t micros64() override {
        uint32_t now = micros();
        if (now < previous) high += UINT64_C(1) << 32;
        previous = now;
        return high + now;
    }
};

class FpgaBus : public obc::Wire {
public:
    void select(uint8_t cs) override {
        SPI1.beginTransaction(SPISettings(OBC_SPI_HZ, MSBFIRST, SPI_MODE0));
        digitalWrite(cs, LOW);
    }
    uint8_t exchange(uint8_t value) override { return SPI1.transfer(value); }
    void prepare() override { delayMicroseconds(OBC_PREPARE_US); }
    void release(uint8_t cs) override {
        digitalWrite(cs, HIGH);
        SPI1.endTransaction();
    }
};

BoardClock boardClock;
FpgaBus wire;
obc::CompactSpi fpga(wire);
obc::Outbox outbox;
obc::Scheduler<OBC_BOARDS> scheduler(config::boards, fpga, outbox, boardClock);
bool configured = false;
#if !OBC_USB
EthernetClient uplink;
uint32_t retryAt;
#endif

void setup() {
    configured = scheduler.valid();
    for (const auto& board : config::boards) {
        if (board.address > 3 || board.cs >= PINS_COUNT ||
            board.cs == PIN_SPI_MISO1 || board.cs == PIN_SPI_MOSI1 || board.cs == PIN_SPI_SCK1 ||
            board.cs == config::ethernetCS || board.cs == config::sdCS ||
            board.cs == PIN_SPI_MISO || board.cs == PIN_SPI_MOSI || board.cs == PIN_SPI_SCK)
            configured = false;
    }
    if (!configured) {
        pinMode(LEDR, OUTPUT);
        digitalWrite(LEDR, LOW);
        return;
    }
    for (const auto& board : config::boards) {
        digitalWrite(board.cs, HIGH);
        pinMode(board.cs, OUTPUT);
    }
    SPI1.begin();
#if OBC_USB
    Serial.begin(115200);
#else
    pinMode(config::sdCS, OUTPUT);
    digitalWrite(config::sdCS, HIGH);
    Ethernet.init(config::ethernetCS);
    byte mac[] = {0x02,0x4f,0x42,0x43,0x00,0x01};
    Ethernet.begin(mac, IPAddress(config::localIP));
    uplink.setConnectionTimeout(100);
    retryAt = millis();
#endif
}

void pumpOutput() {
#if OBC_USB
    if (!Serial) {
        outbox.newStream();
        return;
    }
    if (outbox.remaining()) {
        uint32_t sent = 0;
        uint32_t chunk = outbox.remaining() > 64 ? 64 : outbox.remaining();
        _SerialUSB.send_nb(outbox.next(), chunk, &sent);
        outbox.advance(sent);
    }
#else
    if (!uplink.connected()) {
        outbox.newStream();
        uint32_t now = millis();
        if (!outbox.remaining() || static_cast<int32_t>(now - retryAt) < 0) return;
        uplink.stop();
        retryAt = now + 1000;
        if (!uplink.connect(IPAddress(config::hostIP), config::hostPort)) return;
    }
    if (!outbox.remaining()) return;
    int credit = uplink.availableForWrite();
    if (credit <= 0) return;
    uint32_t n = outbox.remaining();
    if (n > static_cast<uint32_t>(credit)) n = static_cast<uint32_t>(credit);
    if (n > 1024) n = 1024;
    size_t accepted = uplink.write(outbox.next(), n);
    outbox.advance(static_cast<uint32_t>(accepted));
#endif
}

void offerTelemetry() {
    // Limit telemetry to one channel per interval even during continuous reads.
    static uint32_t lastReport = 0;
    static size_t nextSlot = 0;
    if (!scheduler.stats().cycles || outbox.remaining() || millis() - lastReport < 250) return;
    const size_t b = nextSlot / OBC_CHANNELS;
    const uint8_t ch = nextSlot % OBC_CHANNELS;
    nextSlot = (nextSlot + 1) % (OBC_CHANNELS * OBC_BOARDS);
    if (!config::boards[b].enabled || ch >= config::boards[b].channels) return;
    const auto* state = scheduler.channel(b,ch);
    const auto& stats = scheduler.stats();
    uint8_t payload[OBC_TELEMETRY_SIZE];
    uint32_t duration = stats.lastCycleUs >= UINT32_MAX ? UINT32_MAX : static_cast<uint32_t>(stats.lastCycleUs);
    obc_telemetry_payload(payload, UINT64_MAX, state->sampleValid ? state->sampled : UINT32_MAX,
                          duration, UINT64_MAX);
    outbox.telemetry({config::boards[b].id, ch, static_cast<uint32_t>(stats.cycles),
                      state->offset, sizeof(payload), payload});
    lastReport = millis();
}

void loop() {
    if (!configured) return;
    boardClock.micros64();
    pumpOutput();
    offerTelemetry();
    scheduler.step();
}
