#include "history_manager.h"
#include "history_logic.h"
#include "modbus_manager.h"
#include <Arduino.h>
#include <LittleFS.h>
#include <Preferences.h>
#include <esp_sntp.h>
#include <atomic>
#include <algorithm>
#include <cmath>
#include <ctime>
#include <cstring>

namespace {
namespace H = Config::History;
using namespace TankHistory;
constexpr uint32_t magic = 0x534C4831, version = 2;
struct Header { uint32_t magic, version, bytes, sequence, crc; };
struct LegacyMetadata {
    uint32_t cycle, cycleStart, lastStored, lastWriteUtc, checkpointUtc;
    float checkpointLevel;
    uint32_t possibleEmptying, pending, eventCount;
    Emptying events[H::eventCapacity];
};
struct Metadata {
    uint32_t cycle, cycleStart, lastStored, lastWriteUtc, checkpointUtc;
    float checkpointLevel;
    uint32_t possibleEmptying, pending, eventCount;
    Emptying events[H::eventCapacity];
    Calibration calibration;
};
struct LegacySnapshot { Header header; LegacyMetadata meta; uint32_t count; Point points[H::pointCapacity]; };
struct LegacySmallSnapshot { Header header; LegacyMetadata meta; };
struct Snapshot { Header header; Metadata meta; uint32_t count; Point points[H::pointCapacity]; };
struct SmallSnapshot { Header header; Metadata meta; };
Snapshot saved = {};
Preferences prefs;
Detector detector;
Forecast trend;
std::atomic<uint32_t> syncUtc{0};
bool fsOk = false, nvsOk = false, storageOk = false, recovered = false, formatError = false;
bool dirty = false, firstObservation = true, liveValid = false;
bool calibrationChanged = false, legacyArchiveAvailable = false;
int activeSlot = -1;
uint32_t durableSequence = 0, durableStored = 0, lastSlot = 0, lastClock = 0;
uint64_t lastClockMono = 0, lastProcessedFloat = 0, nextStore = 0, nextForecast = 0, lastObservation = 0;
float filtered = 0;
float filter[H::medianSamples] = {};
size_t filterCount = 0, filterHead = 0;
const char* paths[] = {"/history-v2-a.bin", "/history-v2-b.bin"};
const char* legacyPaths[] = {"/history-a.bin", "/history-b.bin"};

uint32_t utcNow() {
    if (!syncUtc.load()) return 0; // RTC-tid efter mjuk reset räcker INTE.
    const time_t t = time(nullptr);
    return t > 1704067200 ? static_cast<uint32_t>(t) : 0;
}
void synced(timeval* tv) { syncUtc.store(static_cast<uint32_t>(tv->tv_sec)); }
uint32_t payloadCrc(const void* object, size_t bytes) {
    const uint32_t seed = crc32(object, offsetof(Header, crc));
    return crc32(static_cast<const uint8_t*>(object) + sizeof(Header), bytes - sizeof(Header), seed) ^ 0xFFFFFFFFU;
}
bool validMeta(const Metadata& meta) {
    return meta.cycle && meta.eventCount <= H::eventCapacity &&
        validCalibration(meta.calibration) && (!meta.checkpointUtc || validLevel(meta.checkpointLevel));
}
bool checkFile(const char* path, Header& header, uint32_t expectedVersion = version, size_t expectedBytes = sizeof(Snapshot)) {
    File file = LittleFS.open(path, "r");
    if (!file) return false;
    if (file.size() != expectedBytes || file.read(reinterpret_cast<uint8_t*>(&header), sizeof(header)) != sizeof(header) ||
        header.magic != magic || header.version != expectedVersion || header.bytes != expectedBytes) return false;
    uint8_t buffer[256];
    uint32_t crc = crc32(&header, offsetof(Header, crc));
    size_t remaining = expectedBytes - sizeof(Header);
    while (remaining) {
        const size_t amount = std::min(remaining, sizeof(buffer));
        if (file.read(buffer, amount) != amount) return false;
        crc = crc32(buffer, amount, crc); remaining -= amount;
    }
    return (crc ^ 0xFFFFFFFFU) == header.crc;
}
bool loadFile(int slot) {
    File file = LittleFS.open(paths[slot], "r");
    if (!file || file.read(reinterpret_cast<uint8_t*>(&saved), sizeof(saved)) != sizeof(saved)) return false;
    if (!validMeta(saved.meta) || saved.count > H::pointCapacity) return false;
    for (size_t i = 0; i < saved.count; ++i)
        if (!validLevel(saved.points[i].level) || (i && saved.points[i].utc <= saved.points[i-1].utc)) return false;
    activeSlot = slot; return true;
}
bool readSmall(const char* key, SmallSnapshot& small) {
    if (!nvsOk || prefs.getBytesLength(key) != sizeof(small)) return false;
    return prefs.getBytes(key, &small, sizeof(small)) == sizeof(small) && small.header.magic == magic &&
        small.header.version == version && small.header.bytes == sizeof(small) &&
        small.header.crc == payloadCrc(&small, sizeof(small)) && validMeta(small.meta);
}
bool rebaseSnapshot(const Calibration& target) {
    const auto previous = saved.meta.calibration;
    if (!validCalibration(previous) || !validCalibration(target)) return false;
    if (sameCalibration(previous, target)) return true;
    auto convert = [&](float p) { return recalibrateLevel(p, previous, target); };
    // Validate the entire conversion before changing any value in memory.
    for (size_t i = 0; i < saved.count; ++i) if (!validLevel(convert(saved.points[i].level))) return false;
    for (size_t i = 0; i < saved.meta.eventCount; ++i)
        if (!validLevel(convert(saved.meta.events[i].before)) || !validLevel(convert(saved.meta.events[i].after))) return false;
    if (saved.meta.checkpointUtc && !validLevel(convert(saved.meta.checkpointLevel))) return false;
    for (size_t i = 0; i < saved.count; ++i) saved.points[i].level = convert(saved.points[i].level);
    for (size_t i = 0; i < saved.meta.eventCount; ++i) {
        saved.meta.events[i].before = convert(saved.meta.events[i].before);
        saved.meta.events[i].after = convert(saved.meta.events[i].after);
    }
    if (saved.meta.checkpointUtc) saved.meta.checkpointLevel = convert(saved.meta.checkpointLevel);
    saved.meta.calibration = target;
    calibrationChanged = dirty = true;
    return true;
}
void prune(uint32_t now) {
    const uint32_t cutoff = now > H::retentionDays * 86400U ? now - H::retentionDays * 86400U : 0;
    size_t remove = 0;
    while (remove < saved.count && saved.points[remove].utc < cutoff) ++remove;
    if (remove) {
        saved.count -= remove;
        std::memmove(saved.points, saved.points + remove, saved.count * sizeof(Point));
        dirty = true;
    }
    if (saved.meta.eventCount > H::retainedEvents) {
        const size_t excess = saved.meta.eventCount - H::retainedEvents;
        std::memmove(saved.meta.events, saved.meta.events + excess, H::retainedEvents * sizeof(Emptying));
        saved.meta.eventCount = H::retainedEvents; dirty = true;
    }
}
bool persist(uint32_t now) {
    if (formatError || !fsOk || !nvsOk) { storageOk = false; return false; }
    saved.meta.lastWriteUtc = now;
    saved.header = {magic, version, sizeof(saved), durableSequence + 1, 0};
    saved.header.crc = payloadCrc(&saved, sizeof(saved));
    // Skriv ALDRIG över aktiv kopia. CRC + sekvensnummer avgör giltig kopia vid boot.
    const int target = activeSlot == 0 ? 1 : 0;
    File file = LittleFS.open(paths[target], "w");
    if (!file) { storageOk = false; return false; }
    const bool wrote = file.write(reinterpret_cast<const uint8_t*>(&saved), sizeof(saved)) == sizeof(saved);
    file.flush(); file.close();
    Header checked = {};
    if (!wrote || !checkFile(paths[target], checked)) { storageOk = false; return false; }
    activeSlot = target; durableSequence = saved.header.sequence; durableStored = now;
    // NVS-spegeln innehåller små värden + de senaste tömningarna, aldrig tidsserien.
    SmallSnapshot small = {};
    small.meta = saved.meta;
    small.header = {magic, version, sizeof(small), durableSequence, 0};
    small.header.crc = payloadCrc(&small, sizeof(small));
    const char* key = durableSequence % 2 ? "meta2-a" : "meta2-b";
    storageOk = prefs.putBytes(key, &small, sizeof(small)) == sizeof(small);
    dirty = !storageOk;
    Serial.printf("Historik: %u punkter, %u tomningar, sparning %s\n", saved.count, saved.meta.eventCount, storageOk ? "OK" : "NVS-fel");
    return storageOk;
}
void breakCycle(uint32_t now, bool possible) {
    ++saved.meta.cycle;
    saved.meta.cycleStart = now;
    if (possible) saved.meta.possibleEmptying = 1;
    saved.meta.pending = 0;
    trend = {}; detector.reset(); dirty = true;
}
void checkpoint(uint32_t now, float level) {
    saved.meta.checkpointUtc = now; saved.meta.checkpointLevel = level;
}
void addPoint(uint32_t now, float level) {
    if (saved.count && saved.points[saved.count-1].utc >= now) return;
    if (saved.count == H::pointCapacity) {
        std::memmove(saved.points, saved.points + 1, (saved.count - 1) * sizeof(Point)); --saved.count;
    }
    // Under pågående tömning bevaras historiken men punkten deltar inte i prognosen.
    saved.points[saved.count++] = {now, level, detector.pending() ? 0U : saved.meta.cycle};
    saved.meta.lastStored = now; checkpoint(now, level); dirty = true;
}
void addEvent(uint32_t now, Emptying event) {
    event.utc = now; // Bekräftelsetid, inte en gissad starttid.
    if (saved.meta.eventCount == H::retainedEvents) {
        std::memmove(saved.meta.events, saved.meta.events + 1, (saved.meta.eventCount-1) * sizeof(Emptying));
        --saved.meta.eventCount;
    }
    saved.meta.events[saved.meta.eventCount++] = event;
    ++saved.meta.cycle; saved.meta.cycleStart = now;
    saved.meta.pending = saved.meta.possibleEmptying = 0;
    checkpoint(now, event.after); trend = {}; dirty = true;
    Serial.printf("Bekraftad tomning: %.1f -> %.1f %%\n", event.before, event.after);
}
}

void historyBegin(bool filesystemReady) {
    fsOk = filesystemReady;
    nvsOk = prefs.begin("tank-history", false);
    legacyArchiveAvailable = (fsOk && (LittleFS.exists(legacyPaths[0]) || LittleFS.exists(legacyPaths[1]))) ||
        (nvsOk && (prefs.getBytesLength("meta-a") || prefs.getBytesLength("meta-b")));
    Header a = {}, b = {};
    const bool aOk = fsOk && checkFile(paths[0], a), bOk = fsOk && checkFile(paths[1], b);
    bool loaded = false;
    if (aOk || bOk) {
        const int newest = bOk && (!aOk || b.sequence > a.sequence) ? 1 : 0;
        loaded = loadFile(newest);
        if (!loaded && aOk && bOk) loaded = loadFile(1-newest);
        recovered = !aOk || !bOk;
    }
    SmallSnapshot ma = {}, mb = {};
    const bool maOk = readSmall("meta2-a", ma), mbOk = readSmall("meta2-b", mb);
    const SmallSnapshot* newest = mbOk && (!maOk || mb.header.sequence > ma.header.sequence) ? &mb : maOk ? &ma : nullptr;
    if (!loaded) {
        saved = {};
        saved.meta.cycle = 1;
        saved.meta.calibration = currentCalibration();
        // Okänt/skadat format lämnas orört så att det kan räddas/migreras.
        formatError = fsOk && (LittleFS.exists(paths[0]) || LittleFS.exists(paths[1]));
        if (newest) {
            saved.meta = newest->meta;
            saved.header.sequence = newest->header.sequence;
            saved.meta.pending = 1; // Tidsserien saknas: börja ny prognoscykel efter synk.
            recovered = true;
        }
    } else if (newest && newest->header.sequence > saved.header.sequence) {
        // Äldre FS-backup får aldrig återinföra statistik före en nyare NVS-tömning.
        if (!rebaseSnapshot(newest->meta.calibration)) formatError = true;
        else { saved.meta = newest->meta; saved.header.sequence = newest->header.sequence; }
        recovered = true;
    }
    // Rebase the checkpoint too: changing full height must not look like emptying.
    if (!rebaseSnapshot(currentCalibration())) formatError = true;
    durableSequence = saved.header.sequence;
    durableStored = saved.meta.lastWriteUtc;
    if (saved.meta.lastStored) lastSlot = saved.meta.lastStored / H::sampleSeconds;
    storageOk = fsOk && nvsOk && !formatError;
    sntp_set_time_sync_notification_cb(synced);
    configTzTime(H::timezone, H::ntp1, H::ntp2);
    sntp_set_sync_interval(H::ntpSyncSeconds * 1000U);
    Serial.printf("Historik laddad: %u punkter, %u tomningar. Vantar pa NTP.\n", saved.count, saved.meta.eventCount);
}

void historyLoop() {
    if (!Config::channel1Enabled) {
        // No sampling, pruning or writes while disabled. Keep all persisted data.
        liveValid = false;
        detector = Detector{}; trend = {};
        filterCount = filterHead = 0; filtered = 0;
        std::fill(filter, filter + H::medianSamples, 0);
        firstObservation = true; lastObservation = lastProcessedFloat = 0;
        return;
    }
    const uint64_t mono = uptimeMs() / 1000;
    const uint32_t now = utcNow();
    const auto& mb = modbusState();
    const auto& reading = mb.channels[0];
    liveValid = reading.valid && mb.latest[0].valid && mb.blockOk[0] &&
        uptimeMs() - mb.channelLastGood[0] <= Config::staleMs && !reading.rangeError && validLevel(reading.value);
    if (!now) return;
    // En stor NTP-korrigering får inte skapa en tömning eller fabricerade timmar.
    if (lastClock && mono > lastClockMono && std::llabs(int64_t(now) - lastClock - int64_t(mono - lastClockMono)) > H::clockJumpToleranceSeconds) {
        breakCycle(now, false); filterCount = 0; firstObservation = true;
    }
    lastClock = now; lastClockMono = mono;
    if (now < saved.meta.checkpointUtc || (saved.count && now < saved.points[saved.count-1].utc)) {
        liveValid = false; return; // Vänta tills tiden är förenlig med sparade data.
    }
    if (!liveValid) {
        lastProcessedFloat = mb.floatSequence;
        detector.reset(); filterCount = 0; firstObservation = true;
        // pending ligger kvar beständigt tills giltiga observationer avgör osäkerheten.
    } else if (mb.floatSequence != lastProcessedFloat) {
        // Konsumera varje Modbus-svar exakt en gång. Loop/HTTP-takt är oberoende.
        lastProcessedFloat = mb.floatSequence;
        if (lastObservation && mono - lastObservation > H::observationGapSeconds) {
            filterCount = 0; detector.reset(); firstObservation = true;
        }
        lastObservation = mono;
        filter[filterHead] = reading.value; filterHead = (filterHead + 1) % H::medianSamples;
        filterCount = std::min(filterCount + 1, size_t(H::medianSamples));
        if (filterCount == H::medianSamples) {
            float sorted[H::medianSamples]; std::copy(filter, filter + H::medianSamples, sorted);
            std::sort(sorted, sorted + H::medianSamples); filtered = sorted[H::medianSamples / 2];
            if (firstObservation) {
                // Ingen detektorevidens förs över en reset eller ett längre kommunikationsavbrott.
                const float baseline = saved.meta.checkpointUtc ? saved.meta.checkpointLevel : filtered;
                if (saved.meta.pending || baseline - filtered >= H::emptyDrop) breakCycle(now, true);
                if (!saved.meta.cycleStart) saved.meta.cycleStart = now;
                if (saved.meta.eventCount) {
                    const auto& last = saved.meta.events[saved.meta.eventCount - 1];
                    if (now < uint64_t(last.utc) + H::emptyCooldownSeconds)
                        detector.holdUntil(mono + uint64_t(last.utc) + H::emptyCooldownSeconds - now);
                }
                firstObservation = false;
            }
            Emptying event = {};
            const bool wasPending = detector.pending();
            if (detector.observe(mono, filtered, event)) { addEvent(now, event); nextStore = 0; }
            else if (wasPending != detector.pending()) {
                saved.meta.pending = detector.pending();
                checkpoint(now, filtered); dirty = true;
            }
            const uint32_t slot = now / H::sampleSeconds;
            if (slot > lastSlot && now % H::sampleSeconds <= H::sampleGraceSeconds) {
                addPoint(now, filtered); lastSlot = slot;
            }
        }
    }
    if (liveValid && mono >= nextForecast) {
        prune(now);
        trend = forecast(saved.points, saved.count, now, saved.meta.cycle);
        nextForecast = mono + H::forecastRefreshSeconds;
    }
    if (dirty && mono >= nextStore) {
        persist(now); nextStore = mono + H::storageRetrySeconds;
    }
}

bool historyFlushForUpdate() {
    if (!dirty) return true;
    const uint32_t now = utcNow();
    return now && persist(now); // Bypass retry interval; never invent a timestamp.
}

bool historyStorageHealthy() { return storageOk; }

void historyStatus(JsonObject out) {
    const uint32_t now = utcNow();
    const auto& r = modbusState().channels[0];
    const bool timeConsistent = now && now >= saved.meta.checkpointUtc && (!saved.count || now >= saved.points[saved.count-1].utc);
    const bool ready = Config::channel1Enabled && timeConsistent && trend.ready && liveValid && !detector.pending() && !saved.meta.pending;
    const bool fullReached = Config::channel1Enabled && liveValid && r.value >= 100;
    out["channelEnabled"] = Config::channel1Enabled;
    out["timeSynced"] = syncUtc.load() != 0;
    out["timeConsistent"] = timeConsistent;
    out["nowUtc"] = now;
    out["lastSyncUtc"] = syncUtc.load();
    out["timezone"] = "Europe/Stockholm";
    out["storageOk"] = storageOk;
    auto filesystem = out.createNestedObject("filesystem");
    if (fsOk) {
        const size_t total = LittleFS.totalBytes();
        const size_t used = LittleFS.usedBytes();
        filesystem["totalBytes"] = total;
        filesystem["usedBytes"] = used;
        filesystem["freeBytes"] = total > used ? total - used : 0;
    } else {
        filesystem["totalBytes"] = nullptr;
        filesystem["usedBytes"] = nullptr;
        filesystem["freeBytes"] = nullptr;
    }
    out["recovered"] = recovered;
    out["formatError"] = formatError;
    out["unsaved"] = dirty;
    out["pointCount"] = saved.count;
    out["lastSampleUtc"] = saved.meta.lastStored;
    out["lastWriteUtc"] = durableStored;
    out["eventCount"] = saved.meta.eventCount;
    out["possibleEmptying"] = Config::channel1Enabled && saved.meta.possibleEmptying != 0;
    out["emptyingPending"] = Config::channel1Enabled && (detector.pending() || saved.meta.pending);
    out["cycleStartUtc"] = saved.meta.cycleStart;
    out["forecastReady"] = ready;
    out["forecastPoints"] = Config::channel1Enabled ? trend.points : 0;
    out["fullReached"] = fullReached;
    out["forecastPreliminary"] = true;
    out["tankFullM"] = Config::slamTankFullM;
    out["tankEmptyM"] = Config::slamTankEmptyM;
    out["sensorRangeM"] = Config::slamSensorRangeM;
    out["calibrationChanged"] = calibrationChanged;
    out["legacyArchiveAvailable"] = legacyArchiveAvailable;
    out["storageVersion"] = version;
    if (ready) {
        const double days = std::max(0.0, (100.0 - r.value) / trend.rate);
        out["ratePerDay"] = trend.rate;
        out["daysUntilFull"] = days;
        out["fullUtc"] = uint64_t(now) + uint64_t(days * 86400.0);
    } else { out["ratePerDay"] = nullptr; out["daysUntilFull"] = nullptr; out["fullUtc"] = nullptr; }
    if (fullReached) {
        out["daysUntilFull"] = 0;
        if (now) out["fullUtc"] = now;
    }
    if (saved.meta.eventCount) {
        const auto& e = saved.meta.events[saved.meta.eventCount - 1];
        auto last = out.createNestedObject("lastEmptying");
        last["utc"] = e.utc; last["before"] = e.before; last["after"] = e.after;
    } else out["lastEmptying"] = nullptr;
}

void historyResponse(WebServer& server) {
    const bool legacy = server.hasArg("legacy");
    File legacyFile;
    LegacyMetadata legacyMeta = {};
    uint32_t legacyCount = 0, legacySequence = 0;
    if (legacy) {
        Header a = {}, b = {};
        const bool aOk = fsOk && checkFile(legacyPaths[0], a, 1, sizeof(LegacySnapshot));
        const bool bOk = fsOk && checkFile(legacyPaths[1], b, 1, sizeof(LegacySnapshot));
        if (aOk || bOk) {
            const int slot = bOk && (!aOk || b.sequence > a.sequence) ? 1 : 0;
            legacyFile = LittleFS.open(legacyPaths[slot], "r");
            Header header = {};
            if (!legacyFile || legacyFile.read(reinterpret_cast<uint8_t*>(&header), sizeof(header)) != sizeof(header) ||
                legacyFile.read(reinterpret_cast<uint8_t*>(&legacyMeta), sizeof(legacyMeta)) != sizeof(legacyMeta) ||
                legacyFile.read(reinterpret_cast<uint8_t*>(&legacyCount), sizeof(legacyCount)) != sizeof(legacyCount) ||
                legacyCount > H::pointCapacity || legacyMeta.eventCount > H::eventCapacity) {
                server.send(503, "application/json", "{\"error\":\"Legacy archive invalid; files preserved\"}"); return;
            }
            legacySequence = header.sequence;
        }
        // Recover archived emptyings even if only the old NVS mirror survives.
        for (const char* key : {"meta-a", "meta-b"}) {
            LegacySmallSnapshot small = {};
            if (nvsOk && prefs.getBytesLength(key) == sizeof(small) &&
                prefs.getBytes(key, &small, sizeof(small)) == sizeof(small) && small.header.magic == magic &&
                small.header.version == 1 && small.header.bytes == sizeof(small) &&
                small.header.crc == payloadCrc(&small, sizeof(small)) && small.meta.cycle &&
                small.meta.eventCount <= H::eventCapacity && small.header.sequence > legacySequence) {
                legacyMeta = small.meta; legacySequence = small.header.sequence;
            }
        }
        if (!legacyMeta.cycle) {
            server.send(404, "application/json", "{\"error\":\"No readable legacy archive; files preserved\"}"); return;
        }
    }
    const uint32_t now = utcNow();
    const uint32_t days = server.hasArg("all") ? H::retentionDays : H::graphDays;
    const uint32_t reference = !legacy && !Config::channel1Enabled ? saved.meta.lastStored :
        now ? now : legacy ? legacyMeta.lastStored : saved.meta.lastStored;
    const bool pausedExport = !legacy && !Config::channel1Enabled && server.hasArg("all");
    const uint32_t cutoff = !pausedExport && reference > days * 86400U ? reference - days * 86400U : 0;
    server.sendHeader("Cache-Control", "no-store");
    server.setContentLength(CONTENT_LENGTH_UNKNOWN);
    server.send(200, "application/json; charset=utf-8", "");
    char chunk[1024];
    size_t used = snprintf(chunk, sizeof(chunk), "{\"storageVersion\":%u,\"calibrationKnown\":%s,\"channelEnabled\":%s,\"days\":%u,\"nowUtc\":%u,\"sampleSeconds\":%u,\"refreshSeconds\":%u,", legacy ? 1U : version, legacy ? "false" : "true", Config::channel1Enabled ? "true" : "false", days, now, H::sampleSeconds, H::graphRefreshSeconds);
    if (!legacy) used += snprintf(chunk + used, sizeof(chunk) - used, "\"sensorRangeM\":%.6f,\"tankEmptyM\":%.6f,\"tankFullM\":%.6f,", Config::slamSensorRangeM, Config::slamTankEmptyM, Config::slamTankFullM);
    used += snprintf(chunk + used, sizeof(chunk) - used, "\"points\":[");
    bool comma = false;
    auto flush = [&]() { if (used) { server.sendContent(chunk, used); used = 0; } };
    for (size_t i = 0; i < (legacy ? legacyCount : saved.count); ++i) {
        Point p = {};
        if (legacy) {
            if (legacyFile.read(reinterpret_cast<uint8_t*>(&p), sizeof(p)) != sizeof(p)) break;
        } else p = saved.points[i];
        if (!legacy && p.utc < cutoff) continue;
        if (used > sizeof(chunk) - 100) flush();
        used += snprintf(chunk + used, sizeof(chunk) - used, "%s[%u,%.3f,%u]", comma ? "," : "", p.utc, p.level, p.cycle);
        comma = true;
    }
    flush(); server.sendContent("],\"emptyings\":["); comma = false;
    for (size_t i = 0; i < (legacy ? legacyMeta.eventCount : saved.meta.eventCount); ++i) {
        const auto& e = legacy ? legacyMeta.events[i] : saved.meta.events[i];
        if (used > sizeof(chunk) - 100) flush();
        used += snprintf(chunk + used, sizeof(chunk) - used, "%s{\"utc\":%u,\"before\":%.3f,\"after\":%.3f}", comma ? "," : "", e.utc, e.before, e.after);
        comma = true;
    }
    flush(); server.sendContent("]}"); server.sendContent("");
}
