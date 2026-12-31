#pragma once
#include "sensor_manager.h"
struct ModbusState {
    bool enabled = false;
    bool blockValid[3] = {}; // float, raw, integer
    bool blockOk[3] = {};
    uint64_t lastGood[3] = {};
    uint16_t floatWords[8] = {}, raw[4] = {};
    int16_t integers[4] = {};
    ChannelReading channels[4] = {};
    ChannelReading latest[4] = {}; // Senaste svar, även ogiltiga NaN/Inf.
    uint64_t channelLastGood[4] = {};
    uint64_t floatSequence = 0; // Ökas för varje mottaget floatblock, även vid ogiltiga kanalvärden.
    uint32_t successes = 0, errors = 0;
    uint16_t lastError = 0, lastResult = 0;
};
void modbusBegin();
void modbusLoop();
const ModbusState& modbusState();
uint64_t uptimeMs();
