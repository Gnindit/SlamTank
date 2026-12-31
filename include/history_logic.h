#pragma once
#include "config.h"
#include <stddef.h>
#include <stdint.h>
namespace TankHistory {
struct Point { uint32_t utc; float level; uint32_t cycle; };
struct Emptying { uint32_t utc; float before; float after; };
struct Forecast { bool ready = false; float rate = 0; uint32_t points = 0; };
struct Calibration { float sensorRangeM, tankEmptyM, tankFullM, moduleMultiplier, moduleOffset; };
Calibration currentCalibration();
bool validCalibration(const Calibration& calibration);
bool sameCalibration(const Calibration& first, const Calibration& second);
float recalibrateLevel(float percent, const Calibration& oldCalibration, const Calibration& newCalibration);
uint32_t crc32(const void* data, size_t size, uint32_t crc = 0xFFFFFFFF);
bool validLevel(float value);
Forecast forecast(const Point* points, size_t count, uint32_t now, uint32_t cycle);
// Tidsaxeln för detektorn är monoton (sekunder), inte NTP-klockan.
class Detector {
    static constexpr size_t capacity = Config::History::emptyWindowSeconds / Config::History::observeSeconds + 2;
    struct Observation { uint64_t time; float level; };
    Observation window[capacity] = {};
    size_t count = 0, head = 0;
    uint64_t started = 0, stableSince = 0, cooldownUntil = 0, previous = 0;
    float before = 0, stableLevel = 0;
    uint32_t lowSamples = 0;
    bool candidate = false;
public:
    void reset();
    void holdUntil(uint64_t seconds) { cooldownUntil = seconds; }
    bool pending() const { return candidate; }
    bool observe(uint64_t seconds, float level, Emptying& event);
};
}
