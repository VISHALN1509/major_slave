#include <Arduino.h>
#include <SPI.h>
#include "frame.h"

// Configure a 3.3 V generator MCU and the selected FPGA OBC input.
#ifndef SOURCE_CS
#define SOURCE_CS 10
#endif
#ifndef SOURCE_SLAVE
#define SOURCE_SLAVE 0
#endif
#ifndef SOURCE_CHANNEL
#define SOURCE_CHANNEL 0
#endif
#ifndef SOURCE_SPI_HZ
#define SOURCE_SPI_HZ 1000000UL
#endif
#ifndef SOURCE_RATE_A
#define SOURCE_RATE_A 4096UL
#endif
#ifndef SOURCE_RATE_B
#define SOURCE_RATE_B SOURCE_RATE_A
#endif
#ifndef SOURCE_BURST
#define SOURCE_BURST 128
#endif
#ifndef SOURCE_GAP_US
#define SOURCE_GAP_US 0UL
#endif
#ifndef SOURCE_TOTAL
#define SOURCE_TOTAL 4096ULL
#endif

static_assert(SOURCE_RATE_A > 0 && SOURCE_RATE_B > 0, "Set positive byte rates");
static_assert(SOURCE_RATE_A <= SOURCE_SPI_HZ / 8 && SOURCE_RATE_B <= SOURCE_SPI_HZ / 8,
              "Source rate exceeds raw SPI bandwidth");
static_assert(SOURCE_BURST > 0 && SOURCE_BURST <= 65536UL, "Invalid burst length");
static_assert(SOURCE_SLAVE >= 0 && SOURCE_SLAVE <= 65535 && SOURCE_CHANNEL >= 0 && SOURCE_CHANNEL < 4,
              "Invalid source address");
static_assert(1000000ULL * SOURCE_BURST / SOURCE_RATE_A + SOURCE_GAP_US + 1 < INT32_MAX &&
              1000000ULL * SOURCE_BURST / SOURCE_RATE_B + SOURCE_GAP_US + 1 < INT32_MAX,
              "Burst interval must fit wrapping micros timer");

uint64_t generated = 0;
uint32_t nextBurst = 0;
bool alternate = false;

void setup() {
    digitalWrite(SOURCE_CS, HIGH);
    pinMode(SOURCE_CS, OUTPUT);
    SPI.begin();
    nextBurst = micros();
}

void loop() {
    if (SOURCE_TOTAL && generated >= SOURCE_TOTAL) return;
    uint32_t now = micros();
    if (static_cast<int32_t>(now - nextBurst) < 0) return;
    uint32_t count = SOURCE_BURST;
    if (SOURCE_TOTAL && SOURCE_TOTAL - generated < count) {
        count = static_cast<uint32_t>(SOURCE_TOTAL - generated);
    }
    SPI.beginTransaction(SPISettings(SOURCE_SPI_HZ, MSBFIRST, SPI_MODE0));
    digitalWrite(SOURCE_CS, LOW);
    for (uint32_t i = 0; i < count; ++i) {
        SPI.transfer(obc_pattern_byte(SOURCE_SLAVE, SOURCE_CHANNEL, generated++));
    }
    digitalWrite(SOURCE_CS, HIGH);
    SPI.endTransaction();

    uint32_t rate = alternate ? SOURCE_RATE_B : SOURCE_RATE_A;
    alternate = !alternate;
    uint32_t interval = static_cast<uint32_t>((1000000ULL * count + rate - 1) / rate);
    uint32_t elapsed = micros() - now;
    nextBurst = now + (elapsed > interval ? elapsed : interval) + SOURCE_GAP_US;
}
