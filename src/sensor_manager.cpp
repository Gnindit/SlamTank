#include "sensor_manager.h"
#include <cmath>
#include <cstring>
#include <algorithm>

float decodeFloat(uint16_t first, uint16_t second, Config::WordOrder order) {
    // Modbus-biblioteket avkodar bytes inom varje register. Här väljs word order.
    const uint32_t bits = order == Config::WordOrder::HighFirst
        ? (uint32_t(first) << 16) | second : (uint32_t(second) << 16) | first;
    float result;
    static_assert(sizeof(result) == sizeof(bits), "IEEE754 float must be 32 bits");
    std::memcpy(&result, &bits, sizeof(result)); // Ingen aliasing/pekarkonvertering.
    return result;
}
ChannelReading scaleReading(float module, const Config::Channel& c) {
    ChannelReading r;
    r.module = module;
    if (!c.enabled) return r;
    r.milliamps = module * c.multiplier + c.offset;
    if (!std::isfinite(module) || !std::isfinite(r.milliamps) ||
        !(c.inputMax > c.inputMin) || !(c.displayMax > c.displayMin)) return r;
    // Acceptera en liten avvikelse under 4 mA som tom tank, men behåll uppmätt mA.
    const bool nearZero = c.tankLevel && r.milliamps < c.inputMin &&
        r.milliamps >= c.inputMin - Config::slamLowCurrentToleranceMa;
    const float current = nearZero ? c.inputMin : r.milliamps;
    // Bevara beräknat värde utanför toleransen. Endast grafik begränsas där.
    const float fraction = (current - c.inputMin) / (c.inputMax - c.inputMin);
    r.value = c.displayMin + fraction * (c.displayMax - c.displayMin);
    if (c.tankLevel) {
        r.levelM = fraction * Config::slamSensorRangeM;
        r.value = (r.levelM - Config::slamTankEmptyM) /
            (Config::slamTankFullM - Config::slamTankEmptyM) * 100.0f;
    }
    if (!std::isfinite(r.value)) return r;
    r.clamped = std::max(c.displayMin, std::min(c.displayMax, r.value));
    r.percent = (r.clamped - c.displayMin) / (c.displayMax - c.displayMin) * 100;
    r.rangeError = c.flagRangeError && (current < c.inputMin || current > c.inputMax);
    r.valid = true;
    return r;
}
