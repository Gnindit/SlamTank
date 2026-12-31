#include "../src/web_server.cpp"
#include <cassert>
#include <limits>
TestFS LittleFS;
size_t writeLimit = SIZE_MAX;
ModbusState measurements;
uint64_t uptimeMs() { return 1000; }
const ModbusState& modbusState() { return measurements; }
void historyBegin(bool) {}
void historyLoop() {}
void historyStatus(JsonObject) {}
void historyResponse(WebServer&) {}
void otaBegin(WebServer&) {}
void wifiWebBegin(WebServer&) {}
void githubBegin(WebServer&) {}
void otaStatus(JsonObject) {}
int main() {
    (void)ESP; // Shared Arduino stub; the HTTP status handler never restarts hardware.
    measurements.enabled = true;
    for (unsigned i = 0; i < 3; ++i) {
        measurements.blockOk[i] = measurements.blockValid[i] = true;
        measurements.lastGood[i] = 1000;
    }
    for (unsigned i = 0; i < 4; ++i) {
        measurements.channels[i].valid = measurements.latest[i].valid = true;
        measurements.channels[i].rangeError = !Config::channels[i].enabled;
        measurements.channels[i].value = 120;
        measurements.latest[i].module = std::numeric_limits<float>::quiet_NaN();
        measurements.raw[i] = 1234; measurements.integers[i] = 12;
        measurements.channelLastGood[i] = 1000;
    }
    status();
    DynamicJsonDocument result(16384);
    assert(server.code == 200 && !deserializeJson(result, server.body.c_str()));
    assert(result["firmwareVersion"] == BuildInfo::version);
    assert(result["modbus"]["connected"].as<bool>());
    for (unsigned i = 0; i < 4; ++i) {
        const auto c = result["channels"][i];
        assert(c["enabled"].as<bool>() == Config::channels[i].enabled);
        if (!Config::channels[i].enabled) {
            assert(!c["rangeError"].as<bool>() && !c["stale"].as<bool>() && !c["valid"].as<bool>());
            assert(c["value"].isNull() && c["latestMilliamps"].isNull() && c["ageMs"].isNull());
        }
        assert(c["raw"] == 1234 && c["integer"] == 12 && c["floatWords"].size() == 2);
    }
    measurements.blockOk[0] = false; measurements.errors = 1;
    status(); assert(!deserializeJson(result, server.body.c_str()));
    assert(!result["modbus"]["connected"].as<bool>() && result["modbus"]["errors"] == 1);
    assert(result["channels"][0]["stale"].as<bool>() == Config::channel1Enabled);
    puts("Channel API distinguishes disabled channels, raw diagnostics and Modbus faults: OK");
}
