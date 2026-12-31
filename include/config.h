#pragma once
#include <stdint.h>
#if !defined(SLAMTANK_NO_WIFI_DEFAULTS) && __has_include("wifi_secrets.h")
#include "wifi_secrets.h"
#else
namespace Config {
constexpr char wifiSsid[] = "";
constexpr char wifiPassword[] = "";
}
#endif

namespace Config {
constexpr char hostname[] = "slam-tank";
constexpr uint32_t wifiRetryMs = 15000;
constexpr uint32_t wifiApWindowMs = 5 * 60 * 1000; // Setup AP: first five minutes after boot.
// Applies to both /update and PlatformIO ArduinoOTA. Rebuild/upload to change.
constexpr bool otaPasswordRequired = false; // false = OTA without login/password.
constexpr bool channel1Enabled = true;   // Slam tank
constexpr bool channel2Enabled = false;  // Reserv 1
constexpr bool channel3Enabled = false;  // Reserv 2
constexpr bool channel4Enabled = false;  // Reserv 3
// Pinnar enligt användarens kortdefinition.
constexpr int rs485Rx = 18;
constexpr int rs485Tx = 17;
// -1 endast för automatisk riktning. Annars ansluten DE + /RE-pin.
constexpr int rs485DeRe = 21;
constexpr int ch1Control = 47; // RS485-kanalval enligt fungerande systerprojekt.
constexpr bool ch1EnableHigh = true;
constexpr int canTx = 15, canRx = 16; // Reserverade, CAN används inte.
constexpr bool rs485TxEnableHigh = true;
constexpr uint32_t baud = 9600;
constexpr uint8_t slaveId = 1;
constexpr uint16_t floatAddress = 0x00C8, rawAddress = 0x0000, integerAddress = 0x0064;
constexpr uint32_t pollMs = 30000, timeoutMs = 1000, retryMs = 150;
constexpr uint32_t staleMs = 2 * pollMs + 5000;
constexpr uint32_t webPollMs = 5000, webRequestTimeoutMs = 2500;
constexpr uint32_t webOfflineMs = 2 * webPollMs + 3000;
constexpr uint8_t retries = 2; // Två extra försök per registerblock.
enum class WordOrder { HighFirst, LowFirst };
constexpr WordOrder wordOrder = WordOrder::HighFirst;
constexpr float slamSensorRangeM = 5.0f; // Givarens mätområde, 4–20 mA.
constexpr float slamTankFullM = 2.0f;     // Nivå som motsvarar 100 %.
constexpr float slamTankEmptyM = 0.0f;    // Nivå som motsvarar 0 %.
constexpr float slamLowCurrentToleranceMa = 0.10f; // 3,90–4,00 mA räknas som 4 mA.
static_assert(slamLowCurrentToleranceMa >= 0 && slamLowCurrentToleranceMa < 4,
              "Invalid tank low-current tolerance");
static_assert(slamSensorRangeM > 0 && slamTankEmptyM >= 0 &&
              slamTankFullM > slamTankEmptyM && slamTankFullM <= slamSensorRangeM,
              "Invalid tank calibration");
struct Channel {
    const char* name;
    const char* unit;
    // Linjär register -> mA: mA = register * multiplier + offset.
    // Redan skalat 0..100: multiplier=0.16, offset=4.
    // Redan skalat 0..10: multiplier=1.6, offset=4.
    float multiplier, offset;
    float inputMin, inputMax; // mA
    float displayMin, displayMax;
    bool flagRangeError;
    bool tankLevel;
    bool enabled;
};
// MA01 current mode: FC04 float @0x00C8 is the signal in mA, not raw ADC.
// Verify current-mode jumper/range, factory calibration and word order on hardware.
constexpr Channel channels[4] = {
    {"Slam tank", "%", 1, 0, 4, 20, 0, 100, true, true, channel1Enabled},
    {"Reserv 1", "bar", 1, 0, 4, 20, 0, 10, true, false, channel2Enabled},
    {"Reserv 2", "bar", 1, 0, 4, 20, 0, 10, true, false, channel3Enabled},
    {"Reserv 3", "bar", 1, 0, 4, 20, 0, 10, true, false, channel4Enabled},
};
static_assert(channels[0].inputMin == 4 && channels[0].inputMax == 20 && channels[0].multiplier > 0,
              "Tank calibration assumes a 4-20 mA sensor and a positive module multiplier");
} // namespace Config

namespace Config { namespace History {
constexpr char timezone[] = "CET-1CEST,M3.5.0/2,M10.5.0/3"; // Europe/Stockholm
constexpr char ntp1[] = "se.pool.ntp.org", ntp2[] = "pool.ntp.org";
constexpr uint32_t ntpSyncSeconds = 3600;
constexpr uint32_t sampleSeconds = 3600; // UTC-justerade heltimmar (även svensk hel timme).
constexpr uint32_t sampleGraceSeconds = 60; // Ingen efterhandsfyllning av missade timmar.
constexpr uint32_t retentionDays = 179, graphDays = 30, forecastDays = 14;
constexpr uint32_t pointCapacity = 4320; // Fast lagringsformat; 179 dygn med marginal för gränspunkter.
constexpr uint32_t eventCapacity = 32, retainedEvents = 20;
// Inga separata detektorticks: en observation per nytt Modbus-floatsvar.
constexpr uint32_t observeSeconds = (Config::pollMs + 999) / 1000; // Ringbuffertdimensionering.
constexpr uint32_t medianSamples = 5;
constexpr uint32_t emptyWindowSeconds = 30 * 60;
constexpr float emptyDrop = 20.0f; // Procentenheter, inte relativ procent.
constexpr uint32_t emptyHoldSeconds = 120;
constexpr uint32_t emptyMinSamples = emptyHoldSeconds / observeSeconds + 1;
constexpr uint32_t emptyStableSeconds = 120;
constexpr float emptyStableBand = 1.0f;
constexpr uint32_t emptyCooldownSeconds = 30 * 60;
constexpr uint32_t observationGapSeconds = (Config::staleMs + 999) / 1000;
constexpr uint32_t forecastMinPoints = 24, forecastMinSpanSeconds = 24 * 3600;
constexpr float forecastMinRate = 0.05f; // Procentenheter/dygn.
constexpr float forecastMaxRisePerDay = 50.0f, forecastNoiseBand = 2.0f;
constexpr float forecastMaxResidual = 3.0f; // Avvisa brusig/icke-linjär prognos.
constexpr uint32_t forecastRefreshSeconds = 60, graphRefreshSeconds = 60, storageRetrySeconds = 60;
constexpr uint32_t clockJumpToleranceSeconds = 5;
static_assert(sampleSeconds > 0 && retentionDays * 86400ULL / sampleSeconds + 1 <= pointCapacity,
              "Increase pointCapacity (requires storage migration) or reduce retention");
static_assert(sampleGraceSeconds < sampleSeconds && retainedEvents <= eventCapacity && retainedEvents > 0, "Invalid history limits");
static_assert(medianSamples >= 3 && medianSamples % 2 == 1 && observeSeconds > 0, "Invalid filter");
} }

static_assert(Config::History::observationGapSeconds >= Config::History::observeSeconds &&
              Config::History::emptyMinSamples >= 2 && Config::History::emptyDrop > 0 &&
              Config::History::emptyDrop <= 100 && Config::History::ntpSyncSeconds >= 15 &&
              Config::History::graphRefreshSeconds > 0 && Config::History::graphDays > 0 &&
              Config::History::forecastDays > 0, "Invalid history thresholds");

static_assert(Config::pollMs > 0 && Config::staleMs > Config::pollMs &&
              Config::webPollMs > 0 && Config::webOfflineMs > Config::webPollMs + Config::webRequestTimeoutMs, "Invalid polling intervals");
