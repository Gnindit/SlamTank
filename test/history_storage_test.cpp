// Kör produktionsmodulen med RAM-baserad flash och kontrollerad klocka.
// Felinjicering modellerar avklippta skrivningar och korrupta sektordata.
#include "../src/history_manager.cpp"
#include <cassert>
TestFS LittleFS;
size_t writeLimit = SIZE_MAX;
std::map<std::string, std::vector<uint8_t>> nvsValues;
uint64_t fakeMono = 0;
time_t fakeUtc = 0;
ModbusState measurements;
uint64_t uptimeMs() { return fakeMono * 1000; }
const ModbusState& modbusState() { return measurements; }
extern "C" time_t __wrap_time(time_t* out) { if (out) *out = fakeUtc; return fakeUtc; }
const uint32_t base = 1800000000 / 3600 * 3600;
void restart() {
    saved = {}; detector = Detector{}; trend = {}; syncUtc.store(0);
    fsOk = nvsOk = storageOk = recovered = formatError = dirty = liveValid = false;
    calibrationChanged = legacyArchiveAvailable = false;
    firstObservation = true; activeSlot = -1;
    durableSequence = durableStored = lastSlot = lastClock = 0;
    lastClockMono = lastProcessedFloat = nextStore = nextForecast = lastObservation = 0;
    filterCount = filterHead = 0;
    historyBegin(true);
}
void observe(uint32_t elapsed, float level) {
    fakeMono = elapsed; fakeUtc = base + elapsed;
    measurements.channels[0] = {}; measurements.channels[0].valid = true;
    measurements.channels[0].value = level;
    measurements.latest[0].valid = true; measurements.blockOk[0] = true;
    measurements.channelLastGood[0] = uptimeMs();
    ++measurements.floatSequence;
    historyLoop();
}
int main() {
    restart();
    observe(10, 80); assert(saved.count == 0 && LittleFS.files.empty()); // Ingen NTP.
    syncUtc.store(base);
    for (unsigned t = 10; t <= 60; t += 10) observe(t, 80);
    assert(saved.count == 1 && storageOk && !dirty);
    assert(saved.points[0].utc % 3600 <= H::sampleGraceSeconds);
    const auto firstTime = saved.points[0].utc;
    const auto filterPosition = filterHead;
    for (unsigned t = 61; t < 85; ++t) {
        fakeMono = t; fakeUtc = base + t; historyLoop();
    }
    assert(filterHead == filterPosition && saved.count == 1); // Samma svar räknas inte igen.
    for (unsigned t = 3600; t <= 3660; t += 10) observe(t, 81);
    assert(saved.count == 2);
    assert(saved.points[1].utc >= base + 3600);
    // Halvskriven ny snapshot: föregående kompletta snapshot ska överleva.
    const int previousSlot = activeSlot;
    addPoint(base + 7200, 82);
    writeLimit = 100;
    assert(!persist(base + 7200));
    assert(activeSlot == previousSlot);
    writeLimit = SIZE_MAX;
    restart();
    assert(saved.count == 2 && saved.points[0].utc == firstTime);
    // Skadat sekvensnummer ska också detekteras av checksumma.
    Header header;
    LittleFS.files[paths[activeSlot]][offsetof(Header, sequence)] ^= 1;
    assert(!checkFile(paths[activeSlot], header));
    // NVS återställer metadata men får inte hitta på tidsserie.
    restart(); assert(saved.count == 0 && formatError && recovered);
    LittleFS.files.clear(); restart();
    assert(saved.meta.pending && !formatError);
    syncUtc.store(base);
    for (unsigned t = 7200; t <= 7400; t += 10) observe(t, 5);
    assert(saved.meta.eventCount == 0 && saved.meta.possibleEmptying);
    // Spara pågående tömning, starta om: ingen bekräftad tömning får skapas.
    saved.meta.checkpointUtc = base + 7400; saved.meta.checkpointLevel = 80;
    saved.meta.pending = 1; assert(persist(base + 7400));
    restart(); syncUtc.store(base);
    for (unsigned t = 7500; t <= 8000; t += 10) observe(t, 5);
    assert(saved.meta.eventCount == 0 && saved.meta.possibleEmptying && !saved.meta.pending);
    // Äldre historik bevaras vid ny cykel; behåll endast senaste 20 händelser.
    for (unsigned i = 0; i < 25; ++i) addEvent(base + 8100 + i, {0, 80, 5});
    assert(saved.meta.eventCount == H::retainedEvents);
    assert(saved.meta.events[0].utc == base + 8105);
    assert(persist(base + 8200));
    const auto count = saved.count;
    restart(); assert(saved.meta.eventCount == H::retainedEvents && saved.count == count);
    // NTP krävs på nytt, även med sparad historik.
    observe(8300, 5); assert(saved.count == count);
    syncUtc.store(base);
    observe(100, 5); assert(saved.count == count); // Klockan äldre än checkpoint.
    // API:s strömmade JSON måste vara giltig och innehålla alla händelser.
    WebServer server; historyResponse(server);
    DynamicJsonDocument json(32768);
    assert(!deserializeJson(json, server.response));
    assert(json["emptyings"].size() == H::retainedEvents);
    prune(base + (H::retentionDays + 1) * 86400);
    assert(saved.count == 0 && saved.meta.eventCount == H::retainedEvents);
    // Verklig 30-sekundstakt med täta loopanrop mellan Modbus-svaren.
    LittleFS.files.clear(); nvsValues.clear(); restart(); syncUtc.store(base);
    for (unsigned t = 30; t <= 300; t += 30) observe(t, 80);
    for (unsigned t = 330; t <= 900; t += 30) {
        observe(t, 80 - 75.0f * (t-300)/600);
        const auto headAfterSample = filterHead;
        for (unsigned dt = 1; dt < 30; ++dt) {
            fakeMono = t + dt; fakeUtc = base + t + dt; historyLoop();
            assert(filterHead == headAfterSample);
        }
    }
    assert(saved.meta.eventCount == 0); // Tömningen ska först stabiliseras.
    for (unsigned t = 930; t <= 1200; t += 30) observe(t, 5);
    assert(saved.meta.eventCount == 1);
    assert(saved.meta.events[0].utc <= base + 1110); // Median + stabilitet, ingen extra 12-sampelsväntan.
    for (unsigned t = 1230; t <= 3630; t += 30) observe(t, 5);
    assert(saved.meta.eventCount == 1 && saved.count == 1);
    assert(saved.points[0].utc >= base + 3600 && saved.points[0].utc <= base + 3660);
    // Ett oförändrat numeriskt värde i ett NYTT svar är ändå en ny observation.
    const auto previousHead = filterHead;
    observe(3660, 5);
    assert(filterHead == (previousHead + 1) % H::medianSamples);
    // OTA flush bypasses throttling and refuses to proceed after a failed write.
    addPoint(base + 7200, 6);
    fakeUtc = base + 7200; nextStore = UINT64_MAX;
    writeLimit = 100;
    assert(!historyFlushForUpdate() && dirty);
    writeLimit = SIZE_MAX;
    assert(historyFlushForUpdate() && !dirty && historyStorageHealthy());
    const auto flushedCount = saved.count;
    restart(); assert(saved.count == flushedCount && saved.points[flushedCount-1].level == 6);
    addPoint(base + 10800, 7); // Without NTP, dirty data must not be discarded.
    assert(!historyFlushForUpdate() && dirty);
    // A changed full height rebases points/events/checkpoint through physical metres.
    LittleFS.files.clear(); nvsValues.clear(); restart(); syncUtc.store(base);
    saved.meta.calibration.tankFullM = 2.4f;
    addPoint(base + 3600, 100);
    addEvent(base + 3660, {0, 120, 80});
    assert(persist(base + 3660));
    restart();
    assert(calibrationChanged && dirty && !formatError);
    assert(std::fabs(saved.points[0].level - 120) < .001f);
    assert(std::fabs(saved.meta.events[0].before - 144) < .001f);
    assert(std::fabs(saved.meta.events[0].after - 96) < .001f);
    assert(std::fabs(saved.meta.checkpointLevel - 96) < .001f);
    syncUtc.store(base);
    for (unsigned t = 3720; t <= 4200; t += 30) observe(t, 96);
    assert(saved.meta.eventCount == 1 && !saved.meta.possibleEmptying);
    assert(historyFlushForUpdate()); restart();
    assert(!calibrationChanged && std::fabs(saved.points[0].level - 120) < .001f);
    syncUtc.store(base); observe(4300, 120);
    StaticJsonDocument<4096> status; historyStatus(status.to<JsonObject>());
    assert(status["fullReached"].as<bool>() && status["daysUntilFull"].as<int>() == 0);
    assert(status["filesystem"]["totalBytes"] == LittleFS.totalBytes());
    assert(status["filesystem"]["usedBytes"].as<size_t>() > 0);
    assert(status["filesystem"]["freeBytes"] == LittleFS.totalBytes() - LittleFS.usedBytes());
    fsOk = false;
    historyStatus(status.to<JsonObject>());
    assert(status["filesystem"]["totalBytes"].isNull());
    assert(status["filesystem"]["usedBytes"].isNull());
    assert(status["filesystem"]["freeBytes"].isNull());
    fsOk = true;
    // Legacy v1 is exported unchanged, never merged into the calibrated series.
    LegacySnapshot legacy = {};
    legacy.meta.cycle = 3; legacy.meta.eventCount = 1;
    legacy.meta.events[0] = {base, 90, 5};
    legacy.count = 1; legacy.points[0] = {base, 40, 3};
    legacy.header = {magic, 1, sizeof(legacy), 9, 0};
    legacy.header.crc = payloadCrc(&legacy, sizeof(legacy));
    const auto* legacyBytes = reinterpret_cast<const uint8_t*>(&legacy);
    LittleFS.files[legacyPaths[0]] = std::vector<uint8_t>(legacyBytes, legacyBytes+sizeof(legacy));
    LegacySmallSnapshot oldMeta = {};
    oldMeta.meta = legacy.meta;
    oldMeta.header = {magic, 1, sizeof(oldMeta), 9, 0};
    oldMeta.header.crc = payloadCrc(&oldMeta, sizeof(oldMeta));
    prefs.putBytes("meta-a", &oldMeta, sizeof(oldMeta));
    const auto originalArchive = LittleFS.files[legacyPaths[0]];
    const auto originalNvs = nvsValues["meta-a"];
    restart(); assert(legacyArchiveAvailable && saved.count == 1);
    WebServer archive; archive.legacyRequest = true; historyResponse(archive);
    DynamicJsonDocument archived(4096);
    assert(archive.status == 200 && !deserializeJson(archived, archive.response));
    assert(!archived["calibrationKnown"].as<bool>() && archived["points"][0][1] == 40);
    assert(archived["emptyings"][0]["before"] == 90);
    syncUtc.store(base); addPoint(base + 7200, 110); assert(persist(base+7200));
    assert(LittleFS.files[legacyPaths[0]] == originalArchive && nvsValues["meta-a"] == originalNvs);
    restart(); assert(saved.points[saved.count-1].level == 110);
    LittleFS.files.clear(); restart();
    WebServer nvsArchive; nvsArchive.legacyRequest = true; historyResponse(nvsArchive);
    assert(nvsArchive.status == 200 && !deserializeJson(archived, nvsArchive.response));
    assert(archived["points"].size() == 0 && archived["emptyings"][0]["before"] == 90);
    LittleFS.files.clear(); nvsValues.clear(); restart(); syncUtc.store(base);
    for (unsigned t = 3450; t <= 3660; t += 30) observe(t, 120);
    assert(saved.count == 1 && saved.points[0].level == 120 && historyStorageHealthy());
    WebServer overFullHistory; historyResponse(overFullHistory);
    assert(!deserializeJson(archived, overFullHistory.response) && archived["points"][0][1] == 120);
    measurements.channels[0].rangeError = true; historyLoop();
    historyStatus(status.to<JsonObject>()); assert(!status["fullReached"].as<bool>());
    puts("history storage, restart, time, unique observations, OTA flush and API: OK");
}
