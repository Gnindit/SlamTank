#include "../src/history_manager.cpp"
#include <cassert>
TestFS LittleFS;
size_t writeLimit = SIZE_MAX;
std::map<std::string, std::vector<uint8_t>> nvsValues;
ModbusState measurements;
time_t fakeUtc = 1800000000;
uint64_t fakeMono = 1;
uint64_t uptimeMs() { return fakeMono * 1000; }
const ModbusState& modbusState() { return measurements; }
extern "C" time_t __wrap_time(time_t* out) { if (out) *out = fakeUtc; return fakeUtc; }
int main() {
    assert(!Config::channel1Enabled);
    historyBegin(true); syncUtc.store(fakeUtc);
    addPoint(fakeUtc, 80); addEvent(fakeUtc, {0, 80, 5});
    assert(persist(fakeUtc));
    const auto filesBefore = LittleFS.files, nvsBefore = nvsValues;
    const auto metadataBefore = saved.meta;
    // Simulate leftover live state; it must not survive a disabled channel.
    filterCount = H::medianSamples; filter[0] = 80; trend.ready = true;
    detector.observe(10, 80, saved.meta.events[1]); detector.observe(20, 0, saved.meta.events[1]);
    saved.meta = metadataBefore;
    for (unsigned i = 0; i < 100; ++i) {
        fakeUtc += 86400; fakeMono += 86400; // Beyond retention: disabled mode must not prune.
        measurements.channels[0].valid = measurements.latest[0].valid = measurements.blockOk[0] = true;
        measurements.channels[0].value = i % 2 ? 120 : 0;
        measurements.channelLastGood[0] = uptimeMs(); ++measurements.floatSequence;
        historyLoop();
    }
    assert(saved.count == 1 && saved.meta.eventCount == 1);
    assert(!liveValid && !filterCount && !detector.pending() && !trend.ready);
    assert(LittleFS.files == filesBefore && nvsValues == nvsBefore);
    StaticJsonDocument<4096> status; historyStatus(status.to<JsonObject>());
    assert(!status["channelEnabled"].as<bool>() && !status["forecastReady"].as<bool>());
    assert(!status["fullReached"].as<bool>() && !status["emptyingPending"].as<bool>());
    WebServer graph; historyResponse(graph);
    DynamicJsonDocument history(4096);
    assert(!deserializeJson(history, graph.response) && history["points"].size() == 1);
    assert(!history["channelEnabled"].as<bool>());
    WebServer exportAll; exportAll.allRequest = true; historyResponse(exportAll);
    assert(!deserializeJson(history, exportAll.response) && history["points"].size() == 1);
    // Reboot/re-enable starts with fresh live/filter state; persistence is unchanged.
    saved = {}; historyBegin(true);
    assert(saved.count == 1 && saved.meta.eventCount == 1);
    assert(LittleFS.files == filesBefore && nvsValues == nvsBefore);
    puts("Disabled tank preserves history and skips filtering, detection, forecasts and writes: OK");
}
