#include "github_update.h"
#include "github_policy.h"
#include "github_ca.h"
#include "build_info.h"
#include "ota_manager.h"
#include <Arduino.h>
#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <WiFi.h>
#include <Update.h>
#include <esp_system.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/queue.h>
#include <mbedtls/sha256.h>
#include <atomic>
#include <algorithm>
#include <ctime>

namespace {
struct Release {
    char tag[48] = {}, url[384] = {}, digest[65] = {};
    uint32_t size = 0;
};
struct Result {
    Release release;
    bool ok = false;
    char message[192] = {};
};
WebServer* http = nullptr;
QueueHandle_t results = nullptr;
Release latest, job;
bool active = false, installing = false, available = false, restarting = false;
char token[33] = {};
String message = "Tryck på Sök efter uppdatering.";
std::atomic<uint32_t> received{0};

// Limit metadata input, including skipped release notes, and total parsing time.
class LimitedStream : public Stream {
    Stream& source;
    size_t remaining = 65536;
    uint32_t since = millis();
public:
    explicit LimitedStream(Stream& stream) : source(stream) { setTimeout(8000); }
    int available() override { return remaining && millis() - since < 20000 ? source.available() : 0; }
    int read() override {
        if (!remaining || millis() - since >= 20000) return -1;
        const int c = source.read(); if (c >= 0) --remaining; return c;
    }
    int peek() override { return remaining && millis() - since < 20000 ? source.peek() : -1; }
    void flush() override {}
    size_t write(uint8_t) override { return 0; }
};
void configure(HTTPClient& request, WiFiClientSecure& tls) {
    tls.setCACert(githubRootCA);
    tls.setHandshakeTimeout(10);
    request.setConnectTimeout(7000);
    request.setTimeout(8000);
    request.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);
    request.setUserAgent("SlamTank-ESP32S3");
    request.useHTTP10(true); // Stream parser does not consume HTTP chunk framing.
}
void fail(Result& out, const char* reason) { snprintf(out.message, sizeof(out.message), "%s", reason); }
bool check(Result& out) {
    WiFiClientSecure tls;
    HTTPClient request;
    configure(request, tls);
    if (!request.begin(tls, "https://api.github.com/repos/Gnindit/SlamTank/releases/latest")) return false;
    request.addHeader("Accept", "application/vnd.github+json");
    request.addHeader("X-GitHub-Api-Version", "2022-11-28");
    const int code = request.GET();
    if (code != 200) {
        fail(out, code == 404 ? "Ingen publicerad release hittades. Repot måste vara offentligt." :
            code == 403 || code == 429 ? "GitHubs anropsgräns nådd. Försök senare." : "Kunde inte nå GitHub via HTTPS. Kontrollera internet och tid.");
        request.end(); return false;
    }
    StaticJsonDocument<512> filter;
    filter["tag_name"] = filter["draft"] = filter["prerelease"] = true;
    auto asset = filter["assets"].createNestedObject();
    for (const char* key : {"name", "size", "digest", "browser_download_url", "state"}) asset[key] = true;
    DynamicJsonDocument doc(16384);
    LimitedStream stream(request.getStream());
    const auto error = deserializeJson(doc, stream, DeserializationOption::Filter(filter), DeserializationOption::NestingLimit(8));
    request.end();
    if (error || doc.overflowed()) { fail(out, "Ogiltigt eller för stort releasesvar från GitHub."); return false; }
    const char* tag = doc["tag_name"] | "";
    uint32_t parts[3];
    if (doc["draft"] != false || doc["prerelease"] != false || !GithubPolicy::version(tag, parts) || strlen(tag) >= sizeof(out.release.tag)) {
        fail(out, "Releasen måste vara publicerad och ha en stabil tagg, t.ex. v1.0.0."); return false;
    }
    unsigned matches = 0;
    for (JsonObject item : doc["assets"].as<JsonArray>()) {
        if (strcmp(item["name"] | "", GithubPolicy::assetName)) continue;
        ++matches;
        const char* digest = item["digest"] | "";
        const char* url = item["browser_download_url"] | "";
        const uint32_t size = item["size"] | 0U;
        if (strcmp(item["state"] | "", "uploaded") || !GithubPolicy::prefix(digest, "sha256:") ||
            !GithubPolicy::sha256(digest + 7) || !GithubPolicy::prefix(url, GithubPolicy::assetPrefix) ||
            strlen(url) >= sizeof(out.release.url) || size < 24 || size > GithubPolicy::slotSize) {
            fail(out, "Firmwarefilens storlek, adress eller GitHub-checksumma är ogiltig."); return false;
        }
        // Bind the asset URL to the release tag and the exact device-specific filename.
        const String expected = String(GithubPolicy::assetPrefix) + tag + "/" + GithubPolicy::assetName;
        if (expected != url) { fail(out, "Firmwarefilen hör inte till den angivna releasen."); return false; }
        snprintf(out.release.tag, sizeof(out.release.tag), "%s", tag);
        snprintf(out.release.url, sizeof(out.release.url), "%s", url);
        snprintf(out.release.digest, sizeof(out.release.digest), "%s", digest + 7);
        out.release.size = size;
    }
    if (matches != 1) { fail(out, "Releasen måste innehålla exakt en slamtank-esp32s3.bin."); return false; }
    return true;
}
bool download(Result& out) {
    WiFiClientSecure tls;
    HTTPClient request;
    configure(request, tls);
    const char* headers[] = {"Location"};
    String url = job.url;
    int code = 0;
    for (unsigned hop = 0; hop < 5; ++hop) {
        if (!GithubPolicy::downloadHost(url.c_str()) || !request.begin(tls, url)) break;
        request.collectHeaders(headers, 1);
        code = request.GET();
        if (code == 200) break;
        if (code != 301 && code != 302 && code != 303 && code != 307 && code != 308) break;
        url = request.header("Location");
        request.end();
        code = 0;
    }
    if (code != 200 || request.getSize() != int(job.size)) {
        fail(out, "Nedladdningen misslyckades eller filstorleken ändrades. Sök efter releasen igen."); request.end(); return false;
    }
    auto& stream = request.getStream();
    uint8_t buffer[1024];
    mbedtls_sha256_context sha;
    mbedtls_sha256_init(&sha);
    bool ok = mbedtls_sha256_starts_ret(&sha, 0) == 0;
    uint32_t total = 0, lastData = millis(), since = millis();
    while (ok && total < job.size && millis() - since < 120000 && millis() - lastData < 8000) {
        const int ready = stream.available();
        if (ready <= 0) { if (!request.connected()) break; vTaskDelay(pdMS_TO_TICKS(2)); continue; }
        const size_t count = std::min<size_t>(sizeof(buffer), std::min<size_t>(ready, job.size - total));
        // Get a complete image header before allowing any flash writes.
        const size_t wanted = total == 0 ? std::min<size_t>(24, count) : count;
        if (total == 0 && ready < 24) { vTaskDelay(pdMS_TO_TICKS(2)); continue; }
        const int got = stream.read(buffer, wanted);
        if (got <= 0) break;
        if (total == 0 && (!GithubPolicy::image(buffer, got) || !Update.begin(job.size, U_FLASH))) { ok = false; break; }
        ok = mbedtls_sha256_update_ret(&sha, buffer, got) == 0 && Update.write(buffer, got) == size_t(got);
        total += got; received.store(total); lastData = millis();
        vTaskDelay(pdMS_TO_TICKS(1));
    }
    uint8_t digest[32]; char hex[65] = {};
    ok = ok && total == job.size && mbedtls_sha256_finish_ret(&sha, digest) == 0;
    mbedtls_sha256_free(&sha);
    request.end();
    if (ok) {
        for (unsigned i = 0; i < 32; ++i) snprintf(hex + i * 2, 3, "%02x", digest[i]);
        ok = strcmp(hex, job.digest) == 0;
    }
    if (!ok) fail(out, "Nedladdning eller firmwarekontroll misslyckades. Befintlig firmware behålls.");
    return ok; // Commit happens in the main loop, only after size + SHA-256 match.
}
void worker(void*) {
    Result out;
    fail(out, "Kunde inte starta GitHub-anropet.");
    out.ok = installing ? download(out) : check(out);
    xQueueSend(results, &out, portMAX_DELAY);
    vTaskDelete(nullptr);
}
bool start(bool install) {
    if (!results || active || restarting || WiFi.status() != WL_CONNECTED || time(nullptr) < 1700000000 || !otaReserveRemote()) return false;
    if (install && !otaPrepareRemote()) { otaFinishRemote(false); return false; }
    installing = install; active = true; received.store(0); job = latest;
    if (xTaskCreate(worker, "github-ota", 16384, nullptr, 1, nullptr) != pdPASS) {
        active = false; otaFinishRemote(false); return false;
    }
    message = install ? "Laddar ner och kontrollerar firmware. Bryt inte strömmen." : "Söker efter senaste release…";
    return true;
}
void state() {
    StaticJsonDocument<1536> doc;
    doc["current"] = BuildInfo::version;
    doc["latest"] = latest.tag;
    doc["repository"] = GithubPolicy::repository;
    doc["available"] = available;
    doc["busy"] = active;
    doc["restarting"] = restarting;
    doc["message"] = message;
    doc["received"] = received.load();
    doc["size"] = latest.size;
    doc["token"] = token;
    doc["internetReady"] = WiFi.status() == WL_CONNECTED && time(nullptr) >= 1700000000;
    char body[1536]; serializeJson(doc, body, sizeof(body));
    http->sendHeader("Cache-Control", "no-store");
    http->send(200, "application/json; charset=utf-8", body);
}
void action(bool install) {
    if (http->arg("token") != token) { http->send(403, "text/plain", "Ogiltig sidtoken. Ladda om sidan."); return; }
    if (install && (!available || http->arg("release") != latest.tag)) {
        http->send(409, "text/plain", "Sok efter aktuell release forst."); return;
    }
    if (!start(install)) {
        http->send(409, "text/plain; charset=utf-8", "Inte redo. Kontrollera routeranslutning, internettid och att ingen annan uppdatering pågår."); return;
    }
    http->send(202, "text/plain; charset=utf-8", "Startat.");
}
}
void githubBegin(WebServer& server) {
    http = &server;
    results = xQueueCreate(1, sizeof(Result));
    for (unsigned i = 0; i < 4; ++i) snprintf(token + i * 8, 9, "%08lx", static_cast<unsigned long>(esp_random()));
    http->on("/api/github/status", HTTP_GET, state);
    http->on("/api/github/check", HTTP_POST, [] { action(false); });
    http->on("/api/github/install", HTTP_POST, [] { action(true); });
}
void githubLoop() {
    Result out;
    if (!active || xQueueReceive(results, &out, 0) != pdTRUE) return;
    active = false;
    if (installing) {
        const bool installed = out.ok && Update.end(false);
        otaFinishRemote(installed);
        restarting = installed;
        message = installed ? "Uppdateringen lyckades. Enheten startar om; ladda om sidan om cirka 15 sekunder." :
            out.ok ? "Firmwarekontrollen misslyckades. Befintlig firmware behålls." : out.message;
    } else {
        otaFinishRemote(false);
        latest = out.ok ? out.release : Release{};
        available = out.ok && GithubPolicy::newer(latest.tag, BuildInfo::version);
        message = !out.ok ? out.message : available ? "En ny release finns att installera." : "Ingen nyare release finns.";
    }
}
bool githubBusy() { return active || restarting; }
