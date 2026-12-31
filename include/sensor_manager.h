#pragma once
#include "config.h"
#include <stddef.h>
struct ChannelReading {
    float module = 0, milliamps = 0, value = 0, clamped = 0, percent = 0;
    float levelM = 0;
    bool valid = false, rangeError = false;
};
float decodeFloat(uint16_t first, uint16_t second, Config::WordOrder order);
ChannelReading scaleReading(float module, const Config::Channel& config);
