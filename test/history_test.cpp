#include "history_logic.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <limits>
#include <vector>
using namespace TankHistory;
int main() {
    assert((crc32("123456789", 9) ^ 0xFFFFFFFFU) == 0xCBF43926U);
    assert(validLevel(-1) && validLevel(120) && !validLevel(std::numeric_limits<float>::quiet_NaN()));
    assert(!validLevel(std::numeric_limits<float>::infinity()));
    const auto calibration = currentCalibration();
    auto revised = calibration; revised.tankFullM = 2.4f;
    assert(std::fabs(recalibrateLevel(120, calibration, revised) - 100) < .001f);
    revised.tankEmptyM = .4f;
    assert(std::fabs(recalibrateLevel(100, calibration, revised) - 80) < .001f);
    Detector detector; Emptying event = {}; unsigned confirmed = 0;
    // 10 min jämn tömning, därefter stabil nivå. Endast en registrering.
    for (uint64_t t = 10; t <= 600; t += 10) assert(!detector.observe(t, 80, event));
    for (uint64_t t = 610; t <= 1200; t += 10) confirmed += detector.observe(t, 80 - 75 * float(t-600)/600, event);
    for (uint64_t t = 1210; t <= 3600; t += 10) confirmed += detector.observe(t, 5, event);
    assert(confirmed == 1 && event.before == 80 && event.after <= 6);
    // Kort nedåtpuls är ingen tömning.
    Detector spike;
    assert(!spike.observe(10, 80, event));
    assert(!spike.observe(20, 5, event));
    for (uint64_t t = 30; t <= 500; t += 10) assert(!spike.observe(t, 80, event));
    // Avbrott/reset får aldrig bekräfta med sparad hög nivå.
    Detector gap;
    gap.observe(10, 80, event);
    gap.observe(20, 5, event);
    for (uint64_t t = 200; t <= 1000; t += 10) assert(!gap.observe(t, 5, event));
    Detector reboot;
    for (uint64_t t = 10; t <= 1000; t += 10) assert(!reboot.observe(t, 5, event));
    // En långsam minskning spridd över flera timmar ska inte räknas.
    Detector slow;
    for (uint64_t t = 10; t < 10800; t += 10) assert(!slow.observe(t, 80 - float(t)/300, event));
    // Linjär 2 procentenheter/dygn, oregelbundna intervall, blandade cykler.
    std::vector<Point> points;
    const uint32_t start = 1800000000;
    points.push_back({start-3600, 90, 1});
    uint32_t t = start;
    for (unsigned i = 0; i < 100; ++i) {
        points.push_back({t, 10 + (t-start)*2.0f/86400, 2});
        t += i % 2 ? 5400 : 1800;
    }
    auto f = forecast(points.data(), points.size(), t, 2);
    assert(f.ready && std::fabs(f.rate - 2) < .001 && f.points == 100);
    points[40].level = 95; // Isolerad givartopp ignoreras.
    f = forecast(points.data(), points.size(), t, 2);
    assert(f.ready && std::fabs(f.rate - 2) < .001 && f.points == 99);
    assert(!forecast(points.data(), 5, t, 2).ready);
    assert(!forecast(points.data(), points.size(), t + 15*86400, 2).ready);
    for (auto& p : points) p.level = 10;
    assert(!forecast(points.data(), points.size(), t, 2).ready);
    for (auto& p : points) p.level = 110 + (p.utc-start)*2.0f/86400;
    assert(forecast(points.data(), points.size(), t, 2).ready);
    Detector overFull;
    assert(!overFull.observe(30, 120, event));
    unsigned overFullEmptyings = 0;
    for (uint64_t now = 60; now <= 900; now += 30) overFullEmptyings += overFull.observe(now, 90, event);
    assert(overFullEmptyings == 1 && event.before == 120 && event.after == 90);
    for (size_t i = 50; i < points.size(); ++i) points[i].level = 0;
    assert(!forecast(points.data(), points.size(), t, 2).ready);
    puts("history logic: OK");
}
