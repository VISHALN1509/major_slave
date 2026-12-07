#pragma once
#include "firmware/core/scheduler.h"

#ifndef OBC_BOARDS
#define OBC_BOARDS 1
#endif
#ifndef OBC_CHANNELS
#define OBC_CHANNELS 1
#endif
#ifndef OBC_USB
#define OBC_USB 0
#endif
#ifndef OBC_SPI_HZ
#define OBC_SPI_HZ 1000000
#endif
#ifndef OBC_PREPARE_US
#define OBC_PREPARE_US 100
#endif

namespace config {
static_assert(OBC_BOARDS == 1 || OBC_BOARDS == 2 || OBC_BOARDS == 4, "choose 1, 2 or 4 boards");
static_assert(OBC_CHANNELS >= 1 && OBC_CHANNELS <= 4, "compact channel field");
const obc::Slave boards[] = {
    {0, 0, 22, OBC_CHANNELS, true},
#if OBC_BOARDS >= 2
    {1, 1, 23, OBC_CHANNELS, true},
#endif
#if OBC_BOARDS == 4
    {2, 2, 24, OBC_CHANNELS, true}, {3, 3, 25, OBC_CHANNELS, true},
#endif
};
const uint8_t ethernetCS = 10, sdCS = 4;
const uint16_t hostPort = 9000;
const uint8_t hostIP[] = {192,168,50,1}, localIP[] = {192,168,50,2};
}
