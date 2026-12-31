#include "ota_manager.h"
#include "history_manager.h"
#include "config.h"
#include "build_info.h"
#include "wifi_manager.h"
#include "ota_secrets_generated.h"
#include <ArduinoOTA.h>
#include <Update.h>
#include <WiFi.h>
#include <esp_ota_ops.h>
#include <esp_timer.h>
#include <esp_system.h>
#include <esp_flash.h>

#if !CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE
#error OTA requires the rollback-enabled SDK verified by scripts/ota_build.py
#endif

// Strong C symbol overrides the weak default in esp32-hal-misc.c. No SDK patch.
extern "C" bool verifyRollbackLater() { return true; }

namespace {
constexpr uint32_t healthDeadlineMs = 120000, healthStableMs = 10000;
WebServer* http = nullptr;
esp_timer_handle_t healthTimer = nullptr;
bool pending = false, enabled = false, started = false, busy = false;
bool webSeen = false, webAuthorized = false, webEnded = false;
bool rebootScheduled = false;
bool remoteReserved = false;
uint32_t wifiSince = 0, rebootAt = 0;
size_t webBytes = 0;
String webError;
char csrf[33] = {};

bool flashLayoutOk() {
    uint32_t bytes = 0;
    if (esp_flash_get_size(nullptr, &bytes) != ESP_OK || bytes != 0x1000000) return false;
    const auto* a = esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_OTA_0, nullptr);
    const auto* b = esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_OTA_1, nullptr);
    const auto* nvs = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_NVS, "nvs");
    const auto* fs = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_SPIFFS, "spiffs");
    const auto* ota = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_OTA, nullptr);
    return a && b && nvs && fs && ota && a->address == 0x10000 && a->size == 0x300000 &&
        b->address == 0x310000 && b->size == 0x300000 && nvs->address == 0x9000 && nvs->size == 0x5000 &&
        ota->address == 0xe000 && ota->size == 0x2000 && fs->address == 0x610000 && fs->size == 0x9f0000;
}
void resetWeb() {
    webSeen = webAuthorized = webEnded = false;
    webBytes = 0; webError = "";
}
void failWeb(const char* reason) {
    webError = reason;
    if (busy) Update.abort();
    busy = false;
}
bool prepare() {
    if (!enabled || pending || busy || rebootScheduled || remoteReserved || !flashLayoutOk()) return false;
    if (!historyFlushForUpdate()) return false;
    busy = true;
    return true;
}
void scheduleReboot() {
    busy = false;
    rebootScheduled = true;
    rebootAt = millis() + 1000;
}
bool authenticate() {
    return enabled && (!Config::otaPasswordRequired || http->authenticate(OtaSecrets::web_user, OtaSecrets::web_password));
}
void challenge() { http->requestAuthentication(DIGEST_AUTH, "SlamTank OTA"); }
void updatePage() {
    if (!enabled) { http->send(503, "text/plain", "OTA ar avstangt. Konfigurera ota_secrets.json och installera via USB."); return; }
    if (!authenticate()) { challenge(); return; }
    http->sendHeader("Cache-Control", "no-store");
    String page = R"HTML(<!doctype html><html lang="sv"><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Slam tank · Firmware</title><link rel="stylesheet" href="/style.css"><body>
<header><a class="brand" href="/">◉ SLAM TANK</a><nav><a href="/diagnostics">Diagnostik</a></nav></header>
<main><article class="card system"><h1>Uppdatera firmware</h1><p>Version som körs: <strong>CURRENT_FIRMWARE_VERSION</strong></p><p>Välj firmware.bin för SlamTank ESP32-S3. Program och webbgränssnitt uppdateras tillsammans. Historiken bevaras.</p>
<p>Mätningen pausas under uppladdningen. Enheten startar om efter lyckad uppdatering. Bryt inte strömmen.</p>
<form id="upload"><input id="image" type="file" accept=".bin" required><button>Uppdatera</button></form><p id="result" role="status"></p></article></main>
<script>document.getElementById('upload').onsubmit=async e=>{e.preventDefault();const b=e.target.querySelector('button');b.disabled=true;const r=document.getElementById('result');r.textContent='Laddar upp…';try{const f=new FormData();f.append('firmware',document.getElementById('image').files[0]);const x=await fetch('/update',{method:'POST',credentials:'same-origin',headers:{'X-OTA-Token':'TOKEN'},body:f});r.textContent=await x.text();}catch(err){r.textContent='Anslutningen bröts. Kontrollera enhetens status innan du försöker igen.';}finally{b.disabled=false;}};</script></body></html>)HTML";
    page.replace("TOKEN", csrf);
    page.replace("CURRENT_FIRMWARE_VERSION", BuildInfo::version);
    http->send(200, "text/html; charset=utf-8", page);
}
void uploadChunk() {
    if (remoteReserved) return;
    // WebServer also invokes this callback for raw POST bodies. In that case
    // upload() has no HTTPUpload object; reject before dereferencing it.
    if (!http->header("Content-Type").startsWith("multipart/form-data;")) return;
    auto& upload = http->upload();
    if (upload.status == UPLOAD_FILE_START) {
        // Do not reset on a second file: never accept several images in one POST.
        if (webSeen) { failWeb("Endast en firmwarefil tillats."); return; }
        resetWeb(); webSeen = true;
        webAuthorized = authenticate();
        if (!webAuthorized) return;
        if (http->header("X-OTA-Token") != csrf) { failWeb("Ogiltig uppladdningstoken. Ladda om sidan."); return; }
        if (upload.name != "firmware" || !upload.filename.endsWith(".bin")) { failWeb("Valj firmware.bin."); return; }
        // Authentication + CSRF + history flush precede Update.begin and all writes.
        if (!prepare()) { failWeb("OTA ej redo eller historiken kunde inte sparas."); return; }
        if (!Update.begin(UPDATE_SIZE_UNKNOWN, U_FLASH)) failWeb("Kunde inte starta firmwareuppdatering.");
    } else if (upload.status == UPLOAD_FILE_WRITE && webAuthorized && busy && webError.isEmpty()) {
        if (Update.write(upload.buf, upload.currentSize) != upload.currentSize) failWeb("Skrivfel eller for stor/ogiltig firmware.");
        else webBytes += upload.currentSize;
    } else if (upload.status == UPLOAD_FILE_END && webAuthorized && busy && webError.isEmpty()) {
        webEnded = webBytes > 0 && webBytes == upload.totalSize;
        if (!webEnded) failWeb("Tom eller ofullstandig firmware.");
        // Commit only in the final POST handler, after the whole multipart body.
    } else if (upload.status == UPLOAD_FILE_ABORTED) {
        failWeb("Uppladdningen avbrots.");
    }
}
void finishUpload() {
    http->sendHeader("Cache-Control", "no-store");
    if (remoteReserved) { http->send(409, "text/plain", "GitHub-uppdatering pagar."); return; }
    if (!authenticate() || (Config::otaPasswordRequired && !webAuthorized)) {
        if (busy) Update.abort();
        busy = false; resetWeb(); challenge(); return;
    }
    if (webError.isEmpty() && busy && webEnded) {
        if (Update.end(true)) {
            http->send(200, "text/plain; charset=utf-8", "Uppdateringen lyckades. Enheten startar om; vanta cirka 15 sekunder.");
            resetWeb(); scheduleReboot(); return;
        }
        failWeb("Firmwarekontrollen misslyckades. Tidigare firmware behalls.");
    }
    if (webError.isEmpty()) failWeb("Ingen komplett firmware mottagen.");
    http->send(400, "text/plain; charset=utf-8", webError);
    resetWeb();
}
void healthExpired(void*) {
    // Still PENDING_VERIFY: reboot lets the bootloader select the previous app.
    esp_restart();
}
}

void otaBootBegin() {
    const auto* running = esp_ota_get_running_partition();
    esp_ota_img_states_t state;
    pending = running && esp_ota_get_state_partition(running, &state) == ESP_OK && state == ESP_OTA_IMG_PENDING_VERIFY;
    if (!pending) return;
    enableLoopWDT(); // Detect loop-task hangs during the probation period.
    esp_timer_create_args_t args = {};
    args.callback = healthExpired; args.name = "ota-health";
    if (esp_timer_create(&args, &healthTimer) != ESP_OK ||
        esp_timer_start_once(healthTimer, uint64_t(healthDeadlineMs) * 1000) != ESP_OK) esp_restart();
}

void otaBegin(WebServer& server) {
    http = &server;
    enabled = !Config::otaPasswordRequired ||
        (OtaSecrets::arduino_password[0] && OtaSecrets::web_user[0] && OtaSecrets::web_password[0]);
    for (unsigned i = 0; i < 4; ++i) snprintf(csrf + i * 8, 9, "%08lx", static_cast<unsigned long>(esp_random()));
    const char* headers[] = {"X-OTA-Token", "Content-Type"};
    http->collectHeaders(headers, 2);
    http->on("/update", HTTP_GET, updatePage);
    http->on("/update", HTTP_POST, finishUpload, uploadChunk);
    if (!enabled) Serial.println("OTA avstangt: lokal ota_secrets.json saknas.");
    ArduinoOTA.setHostname(Config::hostname);
    // setPassword("") hashes the empty string and still enables authentication.
    if (Config::otaPasswordRequired) ArduinoOTA.setPassword(OtaSecrets::arduino_password);
    ArduinoOTA.setRebootOnSuccess(false);
    ArduinoOTA.onStart([] {
        // ArduinoOTA allocates Update first, but calls onStart before any write.
        // Reject U_SPIFFS here so a PlatformIO uploadfs cannot touch history.
        if (ArduinoOTA.getCommand() != U_FLASH || !prepare()) { Update.abort(); return; }
        Serial.println("OTA: historik sparad, matning pausad.");
    });
    ArduinoOTA.onEnd(scheduleReboot);
    ArduinoOTA.onError([](ota_error_t error) {
        Update.abort(); busy = false;
        Serial.printf("OTA avbruten, fel %u; befintlig firmware fortsatter.\n", unsigned(error));
    });
}

bool otaBusy() { return busy || rebootScheduled; }

void otaLoop() {
    if (rebootScheduled) {
        if (int32_t(millis() - rebootAt) >= 0) ESP.restart();
        return;
    }
    if (webSeen && !http->client().connected()) {
        if (busy) Update.abort();
        busy = false; resetWeb();
    }
    const bool connected = WiFi.status() == WL_CONNECTED;
    if (!connected) {
        if (started) { ArduinoOTA.end(); started = false; }
    }
    // A healthy setup AP is sufficient for a new owner to configure the router.
    // ArduinoOTA itself still starts only on a connected station interface.
    if (!connected && !wifiApReady()) wifiSince = 0;
    else if (!wifiSince) wifiSince = millis();
    if (pending) {
        if (wifiSince && millis() - wifiSince >= healthStableMs && enabled &&
            historyStorageHealthy() && flashLayoutOk()) {
            if (esp_ota_mark_app_valid_cancel_rollback() == ESP_OK) {
                pending = false;
                esp_timer_stop(healthTimer); esp_timer_delete(healthTimer); healthTimer = nullptr;
                disableLoopWDT();
                Serial.println("OTA halsokontroll OK: firmware godkand.");
            }
        }
        return; // No new upload while the current image awaits verification.
    }
    if (!enabled || !connected || busy || remoteReserved) return;
    if (!started) { ArduinoOTA.begin(); started = true; }
    ArduinoOTA.handle();
}

void otaStatus(JsonObject out) {
    out["enabled"] = enabled;
    out["passwordRequired"] = Config::otaPasswordRequired;
    out["pendingVerification"] = pending;
    out["busy"] = otaBusy();
    out["remoteReserved"] = remoteReserved;
    out["flashLayoutOk"] = flashLayoutOk();
    out["arduinoReady"] = started && !pending && WiFi.status() == WL_CONNECTED;
}

bool otaReserveRemote() {
    if (!enabled || pending || otaBusy() || remoteReserved || webSeen || !flashLayoutOk()) return false;
    remoteReserved = true;
    return true;
}
bool otaPrepareRemote() {
    if (!remoteReserved) return false;
    remoteReserved = false;
    const bool ready = prepare();
    remoteReserved = true;
    return ready;
}
void otaFinishRemote(bool installed) {
    if (!remoteReserved) return;
    if (installed) scheduleReboot();
    else if (busy) { Update.abort(); busy = false; }
    remoteReserved = false;
}
