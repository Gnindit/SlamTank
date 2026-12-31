#include "sensor_manager.h"
#include <cassert>
#include <cmath>
#include <limits>
#include <algorithm>
int main() {
    assert(decodeFloat(0x4180, 0, Config::WordOrder::HighFirst) == 16.0f);
    assert(decodeFloat(0, 0x4180, Config::WordOrder::LowFirst) == 16.0f);
    assert(decodeFloat(0xC080, 0, Config::WordOrder::HighFirst) == -4.0f);
    for (unsigned i = 1; i < 4; ++i) {
        auto c = Config::channels[i];
        c.enabled = true; // Verify the conversion when a reserve is enabled later.
        assert(scaleReading(4, c).value == 0);
        assert(scaleReading(20, c).value == c.displayMax);
        assert(scaleReading(12, c).value == c.displayMax / 2);
        auto low = scaleReading(3, c), high = scaleReading(21, c);
        assert(low.valid && low.rangeError && low.value < 0 && low.clamped == 0);
        assert(high.rangeError && high.value > c.displayMax && high.percent == 100);
        assert(!scaleReading(std::numeric_limits<float>::quiet_NaN(), c).valid);
        assert(!scaleReading(std::numeric_limits<float>::infinity(), c).valid);
        assert(scaleReading(3.9629f, c).rangeError); // Tank tolerance excludes reserves.
    }
    const float metres[] = {0, 1, 1.6f, 2, 2.2f, 2.4f, 5};
    const float percentages[] = {0, 50, 80, 100, 110, 120, 250};
    for (size_t i = 0; i < sizeof(metres)/sizeof(*metres); ++i) {
        const float milliamps = 4 + metres[i] / Config::slamSensorRangeM * 16;
        const auto reading = scaleReading(milliamps, Config::channels[0]);
        assert(reading.valid && !reading.rangeError);
        assert(std::fabs(reading.milliamps - milliamps) < .0001f); // No double scaling.
        assert(std::fabs(reading.levelM - metres[i]) < .0001f);
        assert(std::fabs(reading.value - percentages[i]) < .0001f);
        assert(std::fabs(reading.percent - std::min(100.0f, percentages[i])) < .0001f);
    }
    const float lowLimit = Config::channels[0].inputMin - Config::slamLowCurrentToleranceMa;
    for (float current : {lowLimit, 3.9629f, 3.963f, 4.0f}) {
        const auto reading = scaleReading(current, Config::channels[0]);
        assert(reading.valid && !reading.rangeError);
        assert(reading.module == current && reading.milliamps == current);
        assert(reading.levelM == 0 && reading.value == 0 && reading.percent == 0);
    }
    const auto belowTolerance = scaleReading(std::nextafter(lowLimit, 0.0f), Config::channels[0]);
    assert(belowTolerance.valid && belowTolerance.rangeError && belowTolerance.value < 0);
    const auto aboveZero = scaleReading(4.01f, Config::channels[0]);
    assert(aboveZero.valid && !aboveZero.rangeError && aboveZero.levelM > 0 && aboveZero.value > 0);
    assert(scaleReading(0, Config::channels[0]).rangeError);
    assert(scaleReading(3, Config::channels[0]).rangeError);
    assert(scaleReading(21, Config::channels[0]).rangeError);
    assert(!scaleReading(std::numeric_limits<float>::quiet_NaN(), Config::channels[0]).valid);
    auto engineering = Config::channels[0];
    engineering.tankLevel = false;
    engineering.multiplier = .16f; engineering.offset = 4;
    assert(std::fabs(scaleReading(50, engineering).value - 50) < .0001f);
    engineering.inputMax = engineering.inputMin;
    assert(!scaleReading(12, engineering).valid);
    assert(std::isnan(decodeFloat(0x7FC0, 0, Config::WordOrder::HighFirst)));
    auto disabled = Config::channels[0]; disabled.enabled = false;
    disabled.multiplier = std::numeric_limits<float>::quiet_NaN();
    for (float input : {0.0f, 21.0f, std::numeric_limits<float>::quiet_NaN()}) {
        const auto reading = scaleReading(input, disabled);
        assert(!reading.valid && !reading.rangeError && reading.milliamps == 0 && reading.value == 0);
    }
}
