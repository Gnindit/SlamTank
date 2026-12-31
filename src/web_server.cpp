#include "web_server.h"
#include "history_manager.h"
#include "modbus_manager.h"
#include "ota_manager.h"
#include "web_assets.h"
#include "build_info.h"
#include "wifi_manager.h"
#include "github_update.h"
#include <ArduinoJson.h>
#include <LittleFS.h>
#include <WebServer.h>
#include <WiFi.h>
#include <cmath>
namespace {
WebServer server(80);
// Återanvänd allokering mellan anrop, utanför loopens stack.
StaticJsonDocument<8192> json;
char response[8192];
bool fsReady = false;
void number(JsonObject obj, const char* key, float value, bool valid = true) {
    if (valid && std::isfinite(value)) obj[key] = value;
    else obj[key] = nullptr;
}
void status() {
    json.clear();
    const auto& s = modbusState();
    const uint64_t now = uptimeMs();
    json["uptimeMs"] = now;
    json["firmwareVersion"] = BuildInfo::version;
    json["staleAfterMs"] = Config::staleMs;
    json["webPollMs"] = Config::webPollMs;
    json["webRequestTimeoutMs"] = Config::webRequestTimeoutMs;
    json["webOfflineMs"] = Config::webOfflineMs;
    json["filesystemReady"] = fsReady;
    auto wifi = json.createNestedObject("wifi");
    wifi["connected"] = WiFi.status() == WL_CONNECTED;
    wifi["ip"] = WiFi.localIP().toString();
    wifi["hostname"] = Config::hostname;
    auto mb = json.createNestedObject("modbus");
    mb["enabled"] = s.enabled;
    const bool fresh = s.blockValid[0] && now - s.lastGood[0] <= Config::staleMs;
    mb["connected"] = s.enabled && fresh && s.blockOk[0];
    mb["stale"] = !fresh;
    mb["successes"] = s.successes;
    mb["errors"] = s.errors;
    mb["lastError"] = s.lastError; // Behåll senaste historiska felkod efter återhämtning.
    mb["lastResult"] = s.lastResult;
    mb["slaveId"] = Config::slaveId;
    mb["function"] = 4;
    mb["baud"] = Config::baud;
    mb["wordOrder"] = Config::wordOrder == Config::WordOrder::HighFirst ? "high-first" : "low-first";
    if (s.blockValid[0]) mb["ageMs"] = now - s.lastGood[0];
    else mb["ageMs"] = nullptr;
    auto blocks = mb.createNestedArray("blocks");
    const char* names[] = {"Float", "Raw", "Integer"};
    const uint16_t addresses[] = {Config::floatAddress, Config::rawAddress, Config::integerAddress};
    for (size_t i = 0; i < 3; ++i) {
        auto b = blocks.createNestedObject();
        b["name"] = names[i]; b["address"] = addresses[i];
        b["valid"] = s.blockValid[i]; b["lastOk"] = s.blockOk[i];
        b["stale"] = !s.blockValid[i] || now - s.lastGood[i] > Config::staleMs;
        if (s.blockValid[i]) b["ageMs"] = now - s.lastGood[i]; else b["ageMs"] = nullptr;
    }
    auto channels = json.createNestedArray("channels");
    for (size_t i = 0; i < 4; ++i) {
        const auto& r = s.channels[i];
        const auto& latest = s.latest[i];
        const auto& c = Config::channels[i];
        auto ch = channels.createNestedObject();
        ch["name"] = c.name; ch["unit"] = c.unit;
        ch["enabled"] = c.enabled;
        const bool valid = c.enabled && r.valid;
        ch["valid"] = valid;
        ch["latestValid"] = c.enabled && latest.valid;
        ch["stale"] = c.enabled && (!r.valid || !s.blockOk[0] || !latest.valid || now - s.channelLastGood[i] > Config::staleMs);
        ch["rangeError"] = valid && r.rangeError;
        if (valid) ch["ageMs"] = now - s.channelLastGood[i]; else ch["ageMs"] = nullptr;
        number(ch, "value", r.value, valid);
        number(ch, "clamped", r.clamped, valid);
        number(ch, "percent", r.percent, valid);
        number(ch, "milliamps", r.milliamps, valid);
        number(ch, "module", latest.module, s.blockValid[0]);
        number(ch, "latestMilliamps", latest.milliamps, c.enabled && s.blockValid[0]);
        number(ch, "latestValue", latest.value, c.enabled && latest.valid);
        if (i == 0) {
            number(ch, "levelM", r.levelM, valid);
            number(ch, "latestLevelM", latest.levelM, c.enabled && latest.valid);
            ch["overFull"] = valid && r.value > 100;
            ch["sensorRangeM"] = Config::slamSensorRangeM;
            ch["tankFullM"] = Config::slamTankFullM;
            ch["tankEmptyM"] = Config::slamTankEmptyM;
        }
        ch["min"] = c.displayMin; ch["max"] = c.displayMax;
        if (s.blockValid[1]) ch["raw"] = s.raw[i]; else ch["raw"] = nullptr;
        if (s.blockValid[2]) ch["integer"] = s.integers[i]; else ch["integer"] = nullptr;
        auto words = ch.createNestedArray("floatWords");
        if (s.blockValid[0]) { words.add(s.floatWords[i*2]); words.add(s.floatWords[i*2+1]); }
        ch["rawAddress"] = Config::rawAddress + i;
        ch["integerAddress"] = Config::integerAddress + i;
        ch["floatAddress"] = Config::floatAddress + i*2;
    }
    historyStatus(json.createNestedObject("history"));
    otaStatus(json.createNestedObject("ota"));
    if (json.overflowed() || measureJson(json) >= sizeof(response)) {
        server.send(500, "application/json", "{\"error\":\"JSON capacity\"}"); return;
    }
    serializeJson(json, response, sizeof(response));
    server.sendHeader("Cache-Control", "no-store");
    server.send(200, "application/json; charset=utf-8", response);
}
void file(const uint8_t* bytes, size_t size, const char* type) {
    server.sendHeader("Cache-Control", "no-cache");
    server.sendHeader("Content-Encoding", "gzip");
    server.send_P(200, type, reinterpret_cast<const char*>(bytes), size);
}
}
void webBegin() {
    fsReady = LittleFS.begin(false); // Formatera aldrig bort filer vid mount-fel.
    if (!fsReady) Serial.println("LittleFS saknas/fel: historiklagring ej tillganglig; ingen formatering.");
    historyBegin(fsReady);
    server.on("/api/status", HTTP_GET, status);
    server.on("/api/history", HTTP_GET, [] { historyResponse(server); });
    server.on("/", HTTP_GET, [] { file(WebAssets::index_html, sizeof(WebAssets::index_html), "text/html; charset=utf-8"); });
    server.on("/diagnostics", HTTP_GET, [] { file(WebAssets::diagnostics_html, sizeof(WebAssets::diagnostics_html), "text/html; charset=utf-8"); });
    server.on("/style.css", HTTP_GET, [] { file(WebAssets::style_css, sizeof(WebAssets::style_css), "text/css; charset=utf-8"); });
    server.on("/app.js", HTTP_GET, [] { file(WebAssets::app_js, sizeof(WebAssets::app_js), "application/javascript; charset=utf-8"); });
    server.on("/github.js", HTTP_GET, [] { file(WebAssets::github_js, sizeof(WebAssets::github_js), "application/javascript; charset=utf-8"); });
    otaBegin(server);
    githubBegin(server);
    wifiWebBegin(server);
    server.onNotFound([] { server.send(404, "text/plain", "Not found"); });
    server.begin();
}
void webLoop() { server.handleClient(); }
