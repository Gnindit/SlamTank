#include "wifi_manager.h"
#include "config.h"
#include "ota_manager.h"
#include "github_update.h"
#include <Arduino.h>
#include <ArduinoJson.h>
#include <Preferences.h>
#include <WebServer.h>
#include <WiFi.h>
#include <esp_system.h>
#include <esp_wifi.h>
#include <cstring>

namespace {
constexpr char apName[] = "SlamTank AP";
// A single NVS blob keeps SSID/password together if power is lost during a save.
struct Credentials {
    uint8_t version;
    char ssid[33];
    char password[65];
};
Credentials current = {};
WebServer* http = nullptr;
char csrf[33] = {};
uint32_t lastTry = 0, applyAt = 0, apStartedAt = 0;
bool applyPending = false, wasConnected = false, apReady = false;

bool valid(const String& ssid, const String& password) {
    if (ssid.length() == 0 || ssid.length() > 32 || password.length() > 64) return false;
    // Reject embedded NULs instead of silently saving a different network/key.
    if (strlen(ssid.c_str()) != ssid.length() || strlen(password.c_str()) != password.length()) return false;
    if (password.length() == 64) {
        for (size_t i = 0; i < 64; ++i) {
            const char c = password[i];
            if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))) return false;
        }
    } else if (password.length() != 0) {
        if (password.length() < 8) return false;
        for (size_t i = 0; i < password.length(); ++i)
            if (password[i] < 32 || password[i] > 126) return false;
    }
    return true;
}
bool validRecord(const Credentials& record) {
    return record.version == 1 && memchr(record.ssid, 0, sizeof(record.ssid)) &&
        memchr(record.password, 0, sizeof(record.password)) && valid(record.ssid, record.password);
}
void connect() {
    if (current.ssid[0]) WiFi.begin(current.ssid, current.password);
    lastTry = millis();
}
bool authorize() {
    http->sendHeader("Cache-Control", "no-store");
    if (http->authenticate("admin", "admin")) return true;
    http->requestAuthentication(DIGEST_AUTH, "SlamTank WiFi");
    return false;
}
void settingsPage() {
    if (!authorize()) return;
    String page = R"HTML(<!doctype html><html lang="sv"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Slam tank · WiFi</title><link rel="stylesheet" href="/style.css"><style>label{display:block;margin:1rem 0}input{display:block;width:100%;max-width:28rem;padding:.7rem;font:inherit}button{padding:.7rem 1rem;font:inherit}#message{white-space:pre-wrap}.router-address{margin:1rem 0;padding:1rem;border:1px solid var(--line);border-radius:10px;background:#f1f6f2}.router-address[hidden]{display:none}#router-ip{font-size:1.6rem;overflow-wrap:anywhere}#router-link{text-decoration:underline;font-weight:600}</style></head><body>
<header><a class="brand" href="/">◉ SLAM TANK</a><nav><a href="/">Översikt</a><a href="/diagnostics">Diagnostik</a><a href="/wifi" aria-current="page">WiFi</a></nav></header>
<main><article class="card system"><h1>Anslut till ditt WiFi</h1><p>Ange det lokala nätverk som SlamTank ska ansluta till. Nätverket måste använda 2,4 GHz.</p>
<p><strong>SlamTank AP</strong> är tillgängligt i fem minuter efter start. Starta om enheten när du behöver öppna inställningarna via AP igen. Anslut till AP:n och öppna <a href="http://192.168.4.1/wifi">192.168.4.1/wifi</a>. Välj att stanna på nätverket även om telefonen visar ”inget internet”. Inloggning: admin / admin.</p>
<p id="ap-status" role="status"></p>
<p id="status" role="status">Hämtar anslutningsstatus…</p>
<section id="router-address" class="router-address" hidden aria-labelledby="router-heading">
<h2 id="router-heading">IP-adress från din router</h2><p><strong id="router-ip">—</strong></p>
<p>Anslut telefonen eller datorn till <strong id="router-ssid"></strong> och öppna adressen nedan. Spara gärna adressen som bokmärke.</p>
<p><a id="router-link" target="_blank" rel="noopener">Öppna SlamTank</a></p>
<p class="muted">Adressen går till översikten på ditt lokala nätverk. Routern kan ge en annan IP-adress i framtiden.</p></section>
<form id="settings"><label>Nätverksnamn (SSID)<input id="ssid" name="ssid" required autocomplete="off"></label>
<label>WiFi-lösenord<input id="password" name="password" type="password" maxlength="64" autocomplete="new-password" aria-describedby="password-help"></label>
<p id="password-help">Ange lösenordet varje gång du sparar. 8–63 utskrivbara ASCII-tecken eller 64 hextecken. Lämna tomt endast för ett öppet nätverk. Det sparade lösenordet visas aldrig.</p>
<button>Spara och anslut</button></form><p id="message" role="status"></p></article></main>
<script>
const form=document.getElementById('settings'), ssid=document.getElementById('ssid'), password=document.getElementById('password'), message=document.getElementById('message');
let loaded=false;
function renderConnection(s){
  const ready=s.connected&&!s.applying&&typeof s.ip==='string'&&s.ip!==''&&s.ip!=='0.0.0.0';
  document.getElementById('router-address').hidden=!ready;
  document.getElementById('router-ip').textContent=ready?s.ip:'—';
  document.getElementById('router-ssid').textContent=ready?s.ssid:'';
  const link=document.getElementById('router-link');
  if(ready){link.href='http://'+s.ip+'/';link.textContent='Öppna SlamTank · '+link.href;}
  else{link.removeAttribute('href');link.textContent='Öppna SlamTank';}
  document.getElementById('status').textContent=s.applying?'Sparat. Ansluter till det nya nätverket och väntar på en IP-adress…':ready?'Ansluten till '+s.ssid+'. Routerns IP-adress visas nedan.':'Inte ansluten till lokalt WiFi ännu. Väntar på routeranslutning och IP-adress. Kontrollera uppgifterna om anslutningen inte lyckas.';
}
async function refresh(){try{const r=await fetch('/api/wifi',{credentials:'same-origin',cache:'no-store'});if(!r.ok)throw Error();const s=await r.json();if(!loaded){ssid.value=s.ssid;loaded=true;}document.getElementById('ap-status').textContent=s.apReady?'AP stängs av om '+s.apRemainingSeconds+' sekunder. Routeranslutningen fortsätter.':'AP är avstängt. Starta om enheten för en ny femminutersperiod.';renderConnection(s);}catch(e){document.getElementById('status').textContent='Anslutningen bröts. Om routerns IP-adress redan visas nedan: anslut till ditt lokala WiFi och öppna den adressen. Annars: starta vid behov om enheten och öppna 192.168.4.1/wifi via SlamTank AP.';}}
form.onsubmit=async e=>{e.preventDefault();const button=form.querySelector('button');button.disabled=true;message.textContent='Sparar…';try{const r=await fetch('/api/wifi',{method:'POST',credentials:'same-origin',body:new URLSearchParams({ssid:ssid.value,password:password.value,token:'WIFI_CSRF_TOKEN'})});message.textContent=await r.text();if(r.ok){password.value='';renderConnection({applying:true});}}catch(e){message.textContent='Kunde inte bekräfta sparandet. Starta vid behov om enheten och kontrollera status via SlamTank AP.';}finally{button.disabled=false;}};
refresh();setInterval(refresh,3000);
</script></body></html>)HTML";
    page.replace("WIFI_CSRF_TOKEN", csrf);
    http->send(200, "text/html; charset=utf-8", page);
}
void settingsStatus() {
    if (!authorize()) return;
    StaticJsonDocument<512> status;
    const String ip = WiFi.localIP().toString();
    const bool connected = !applyPending && WiFi.status() == WL_CONNECTED &&
        WiFi.SSID() == current.ssid && !ip.isEmpty() && ip != "0.0.0.0";
    status["ssid"] = current.ssid;
    status["connected"] = connected;
    status["applying"] = applyPending;
    status["ip"] = connected ? ip : String();
    status["apReady"] = wifiApReady();
    const uint32_t elapsed = millis() - apStartedAt;
    status["apRemainingSeconds"] = apReady && elapsed < Config::wifiApWindowMs ?
        (Config::wifiApWindowMs - elapsed + 999) / 1000 : 0;
    char body[512];
    serializeJson(status, body, sizeof(body));
    http->send(200, "application/json; charset=utf-8", body);
}
void saveSettings() {
    if (!authorize()) return;
    if (http->arg("token") != csrf) {
        http->send(403, "text/plain; charset=utf-8", "Ogiltig sidtoken. Ladda om WiFi-sidan."); return;
    }
    if (otaBusy() || githubBusy()) { http->send(409, "text/plain", "Firmwareuppdatering pagar. Forsok senare."); return; }
    const String ssid = http->arg("ssid"), password = http->arg("password");
    if (!http->hasArg("password") || !valid(ssid, password)) {
        http->send(400, "text/plain; charset=utf-8", "Ogiltiga WiFi-uppgifter. SSID: 1–32 byte. Lösenord: 8–63 utskrivbara ASCII-tecken, 64 hextecken eller tomt för öppet nätverk."); return;
    }
    Credentials next = {};
    next.version = 1;
    memcpy(next.ssid, ssid.c_str(), ssid.length());
    memcpy(next.password, password.c_str(), password.length());
    Preferences prefs;
    if (!prefs.begin("slamtank-wifi", false)) {
        http->send(500, "text/plain", "Kunde inte oppna WiFi-lagringen. Inga uppgifter andrades."); return;
    }
    const bool saved = prefs.putBytes("credentials", &next, sizeof(next)) == sizeof(next);
    prefs.end();
    if (!saved) { http->send(500, "text/plain", "Kunde inte spara WiFi. Forsok igen."); return; }
    current = next;
    // Let the response leave the socket before changing the station connection.
    applyPending = true;
    applyAt = millis() + 1000;
    http->send(200, "text/plain; charset=utf-8", "Sparat. Ansluter till det nya nätverket. Vid fel: ändra uppgifterna via SlamTank AP. AP stängs av fem minuter efter start; starta om enheten för att öppna AP igen.");
}
}

void wifiBegin() {
    current = {};
    // Initialize the station interface before inspecting legacy driver settings.
    WiFi.persistent(false); // Our own NVS record is the source of station settings.
    WiFi.setHostname(Config::hostname);
    WiFi.mode(WIFI_AP_STA);
    WiFi.setAutoReconnect(true);
    Preferences prefs;
    bool recordPresent = false;
    if (prefs.begin("slamtank-wifi", true)) {
        Credentials saved = {};
        const size_t size = prefs.getBytesLength("credentials");
        recordPresent = size != 0;
        if (size == sizeof(saved) &&
            prefs.getBytes("credentials", &saved, sizeof(saved)) == sizeof(saved) && validRecord(saved)) current = saved;
        prefs.end();
    }
    if (!current.ssid[0] && valid(Config::wifiSsid, Config::wifiPassword)) {
        current.version = 1;
        memcpy(current.ssid, Config::wifiSsid, strlen(Config::wifiSsid));
        memcpy(current.password, Config::wifiPassword, strlen(Config::wifiPassword));
    }
    if (!current.ssid[0] && !recordPresent) {
        // Firmware predating the setup page may have stored credentials through
        // the ESP WiFi driver. Recover them without adding secrets to public builds.
        wifi_config_t legacy = {};
        if (esp_wifi_get_config(WIFI_IF_STA, &legacy) == ESP_OK) {
            Credentials recovered = {};
            recovered.version = 1;
            memcpy(recovered.ssid, legacy.sta.ssid, sizeof(legacy.sta.ssid));
            memcpy(recovered.password, legacy.sta.password, sizeof(legacy.sta.password));
            if (validRecord(recovered)) current = recovered;
        }
    }
    if (current.ssid[0] && !recordPresent) {
        // Save defaults/legacy settings before public OTA removes private defaults.
        bool saved = false;
        if (prefs.begin("slamtank-wifi", false)) {
            saved = prefs.putBytes("credentials", &current, sizeof(current)) == sizeof(current);
            prefs.end();
        }
        if (!saved) Serial.println("WiFi kunde inte sparas. Spara via /wifi fore byte till offentlig firmware.");
    }
    apReady = WiFi.softAPConfig(IPAddress(192,168,4,1), IPAddress(192,168,4,1), IPAddress(255,255,255,0)) &&
        WiFi.softAP(apName);
    apStartedAt = millis();
    if (apReady) Serial.println("SlamTank AP: http://192.168.4.1/wifi (admin/admin), tillgangligt i fem minuter.");
    else Serial.println("Kunde inte starta SlamTank AP.");
    connect();
}
void wifiLoop() {
    if (apReady && millis() - apStartedAt >= Config::wifiApWindowMs) {
        if (WiFi.softAPdisconnect(true)) {
            apReady = false;
            Serial.println("SlamTank AP avstangt. Starta om for en ny femminutersperiod.");
        }
    }
    if (applyPending && int32_t(millis() - applyAt) >= 0) {
        WiFi.disconnect(false, false); // Keep the AP running.
        connect();
        applyPending = false;
        wasConnected = false;
    }
    const bool connected = WiFi.status() == WL_CONNECTED;
    if (connected && !wasConnected) Serial.printf("WiFi IP: %s (hostname %s)\n", WiFi.localIP().toString().c_str(), Config::hostname);
    if (!connected && wasConnected) Serial.println("WiFi fran kopplat; Modbus fortsatter.");
    wasConnected = connected;
    if (!applyPending && !connected && current.ssid[0] && millis() - lastTry >= Config::wifiRetryMs) {
        WiFi.reconnect();
        lastTry = millis();
    }
}
void wifiWebBegin(WebServer& server) {
    http = &server;
    for (unsigned i = 0; i < 4; ++i) snprintf(csrf + i * 8, 9, "%08lx", static_cast<unsigned long>(esp_random()));
    http->on("/wifi", HTTP_GET, settingsPage);
    http->on("/api/wifi", HTTP_GET, settingsStatus);
    http->on("/api/wifi", HTTP_POST, saveSettings);
}
bool wifiApReady() {
    return apReady && (WiFi.getMode() & WIFI_AP) && WiFi.softAPIP() == IPAddress(192,168,4,1);
}
