#include "history_logic.h"
#include <cmath>
#include <algorithm>
namespace TankHistory {
namespace H = Config::History;
constexpr size_t Detector::capacity;
uint32_t crc32(const void* data, size_t size, uint32_t crc) {
    const auto* bytes = static_cast<const uint8_t*>(data);
    while (size--) {
        crc ^= *bytes++;
        for (unsigned i = 0; i < 8; ++i) crc = (crc >> 1) ^ (0xEDB88320U & (0U - (crc & 1U)));
    }
    return crc; // Slutlig XOR görs av anroparen, så block kan strömmas.
}
bool validLevel(float value) { return std::isfinite(value); }
Calibration currentCalibration() {
    return {Config::slamSensorRangeM, Config::slamTankEmptyM, Config::slamTankFullM,
            Config::channels[0].multiplier, Config::channels[0].offset};
}
bool validCalibration(const Calibration& c) {
    return std::isfinite(c.sensorRangeM) && std::isfinite(c.tankEmptyM) && std::isfinite(c.tankFullM) &&
        std::isfinite(c.moduleMultiplier) && std::isfinite(c.moduleOffset) && c.sensorRangeM > 0 &&
        c.tankEmptyM >= 0 && c.tankFullM > c.tankEmptyM && c.tankFullM <= c.sensorRangeM && c.moduleMultiplier > 0;
}
bool sameCalibration(const Calibration& a, const Calibration& b) {
    return a.sensorRangeM == b.sensorRangeM && a.tankEmptyM == b.tankEmptyM && a.tankFullM == b.tankFullM &&
        a.moduleMultiplier == b.moduleMultiplier && a.moduleOffset == b.moduleOffset;
}
float recalibrateLevel(float percent, const Calibration& a, const Calibration& b) {
    // Invert the old conversion back to the module float, then apply the new one.
    // A full/empty-level change alone preserves the original physical level.
    const double metres = a.tankEmptyM + double(percent) / 100 * (a.tankFullM - a.tankEmptyM);
    const double current = 4 + metres / a.sensorRangeM * 16;
    const double module = (current - a.moduleOffset) / a.moduleMultiplier;
    const double newMetres = (module * b.moduleMultiplier + b.moduleOffset - 4) / 16 * b.sensorRangeM;
    return float((newMetres - b.tankEmptyM) / (b.tankFullM - b.tankEmptyM) * 100);
}
void Detector::reset() { count = head = 0; candidate = false; lowSamples = 0; previous = 0; }
bool Detector::observe(uint64_t now, float level, Emptying& event) {
    if (!validLevel(level)) { reset(); return false; }
    if (previous && (now <= previous || now - previous > H::observationGapSeconds)) reset();
    previous = now;
    if (now < cooldownUntil) return false;
    float peak = level;
    for (size_t i = 0; i < count; ++i) {
        const auto& p = window[i];
        if (now >= p.time && now - p.time <= H::emptyWindowSeconds) peak = std::max(peak, p.level);
    }
    window[head] = {now, level};
    head = (head + 1) % capacity;
    count = std::min(count + 1, capacity);
    if (!candidate && peak - level >= H::emptyDrop) {
        candidate = true; before = peak; started = stableSince = now;
        stableLevel = level; lowSamples = 0;
    }
    if (!candidate) return false;
    if (before - level < H::emptyDrop || now - started > H::emptyWindowSeconds) {
        candidate = false; lowSamples = 0; return false;
    }
    ++lowSamples;
    if (std::fabs(level - stableLevel) > H::emptyStableBand) { stableLevel = level; stableSince = now; }
    if (lowSamples >= H::emptyMinSamples && now - started >= H::emptyHoldSeconds &&
        now - stableSince >= H::emptyStableSeconds) {
        event = {0, before, level};
        reset(); cooldownUntil = now + H::emptyCooldownSeconds;
        return true;
    }
    return false;
}
Forecast forecast(const Point* points, size_t count, uint32_t now, uint32_t cycle) {
    Forecast out;
    if (!cycle || !now) return out;
    const uint32_t earliest = now > H::forecastDays * 86400U ? now - H::forecastDays * 86400U : 0;
    // Ett isolerat fel mellan två rimliga grannpunkter utesluts. Ihållande hopp
    // och oklara trendbrott ger ingen prognos i stället för att döljas.
    auto eligible = [&](size_t i) {
        const auto& p = points[i];
        if (p.cycle != cycle || p.utc < earliest || p.utc > now || !validLevel(p.level)) return false;
        if (i > 0 && i + 1 < count) {
            const auto& a = points[i-1]; const auto& b = points[i+1];
            if (a.cycle == cycle && b.cycle == cycle && a.utc < p.utc && p.utc < b.utc &&
                validLevel(a.level) && validLevel(b.level) && b.utc <= now) {
                const float rise = b.level - a.level;
                if (rise >= -H::forecastNoiseBand && rise <= H::forecastMaxRisePerDay * (b.utc-a.utc)/86400.0f + H::forecastNoiseBand) {
                    const float expected = a.level + rise * float(p.utc-a.utc)/float(b.utc-a.utc);
                    if (std::fabs(p.level - expected) > H::forecastMaxResidual) return false;
                }
            }
        }
        return true;
    };
    // Två pass: linjär regression med riktiga tidsavstånd, därefter residualtest.
    double sx = 0, sy = 0, sxx = 0, sxy = 0;
    uint32_t first = 0, last = 0;
    float previousLevel = 0;
    for (size_t i = 0; i < count; ++i) {
        const auto& p = points[i];
        if (!eligible(i)) continue;
        if (last) {
            if (p.utc <= last) continue;
            const float delta = p.level - previousLevel;
            const float allowedRise = H::forecastMaxRisePerDay * (p.utc - last) / 86400.0f + H::forecastNoiseBand;
            // En tydlig negativ förändring eller ett orimligt hopp gör prognosen osäker.
            // Returnera hellre "Samlar statistik" än att passa en felaktig trend.
            if (delta < -H::forecastNoiseBand || delta > allowedRise) return out;
        }
        if (!first) first = p.utc;
        last = p.utc; previousLevel = p.level;
        const double x = double(p.utc - first) / 86400.0;
        sx += x; sy += p.level; sxx += x*x; sxy += x*p.level; ++out.points;
    }
    if (out.points < H::forecastMinPoints || last - first < H::forecastMinSpanSeconds) return out;
    const double denominator = out.points * sxx - sx*sx;
    if (denominator <= 0) return out;
    const double rate = (out.points*sxy - sx*sy) / denominator;
    const double intercept = (sy - rate*sx) / out.points;
    if (!std::isfinite(rate) || rate < H::forecastMinRate || rate > H::forecastMaxRisePerDay) return out;
    for (size_t i = 0; i < count; ++i) {
        const auto& p = points[i];
        if (!eligible(i)) continue;
        if (std::fabs(p.level - (intercept + rate * (double(p.utc) - first) / 86400.0)) > H::forecastMaxResidual) return out;
    }
    out.ready = true; out.rate = rate;
    return out;
}
}
