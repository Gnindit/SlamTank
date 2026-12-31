#include "../src/wifi_manager.cpp"
#include <cassert>
bool busy = false;
bool otaBusy() { return busy; }
bool githubBusy() { return false; }
int main() {
    (void)ESP;
    WebServer server;
    wifiBegin(); wifiWebBegin(server);
    assert(WiFi.ap && WiFi.modeValue == WIFI_AP_STA && !WiFi.persistence);
    assert(wifiApReady());
    assert(WiFi.begins == 0); // Handover build has no compiled credentials.
    server.authorized = false;
    settingsPage(); assert(server.code == 401);
    settingsStatus(); assert(server.code == 401);
    saveSettings(); assert(server.code == 401 && savedWifi.empty());
    server.authorized = true;
    server.args["ssid"] = "New owner's WiFi";
    server.args["password"] = "test-password";
    saveSettings(); assert(server.code == 403 && savedWifi.empty());
    server.args["token"] = csrf;
    busy = true;
    saveSettings(); assert(server.code == 409 && savedWifi.empty()); busy = false;
    server.args["password"] = "short";
    saveSettings(); assert(server.code == 400 && savedWifi.empty());
    server.args.erase("password");
    saveSettings(); assert(server.code == 400 && savedWifi.empty());
    server.args["password"] = "test-password";
    nvsOpen = false;
    saveSettings(); assert(server.code == 500 && !current.ssid[0]); nvsOpen = true;
    nvsWrite = false;
    saveSettings(); assert(server.code == 500 && !current.ssid[0]); nvsWrite = true;
    saveSettings(); assert(server.code == 200 && applyPending && !savedWifi.empty());
    assert(WiFi.begins == 0); // Reply sent before radio changes.
    fakeMillis += 999; wifiLoop(); assert(WiFi.begins == 0);
    ++fakeMillis; wifiLoop();
    assert(WiFi.ap && WiFi.disconnects == 1 && WiFi.begins == 1 && !applyPending);
    assert(WiFi.ssid == "New owner's WiFi" && WiFi.password == "test-password");
    DynamicJsonDocument statusJson(1024);
    settingsStatus(); assert(!deserializeJson(statusJson, server.body.c_str()));
    assert(!statusJson["connected"].as<bool>() && statusJson["ip"] == "");
    WiFi.state = WL_CONNECTED; WiFi.ip = "0.0.0.0";
    settingsStatus(); assert(!deserializeJson(statusJson, server.body.c_str()));
    assert(!statusJson["connected"].as<bool>() && statusJson["ip"] == "");
    WiFi.ip = "192.0.2.1";
    settingsStatus(); assert(!deserializeJson(statusJson, server.body.c_str()));
    assert(statusJson["connected"].as<bool>() && statusJson["ip"] == "192.0.2.1");
    WiFi.ssid = "previous network";
    settingsStatus(); assert(!deserializeJson(statusJson, server.body.c_str()));
    assert(!statusJson["connected"].as<bool>() && statusJson["ip"] == "");
    WiFi.ssid = current.ssid;
    applyPending = true;
    settingsStatus(); assert(!deserializeJson(statusJson, server.body.c_str()));
    assert(!statusJson["connected"].as<bool>() && statusJson["ip"] == "");
    applyPending = false; WiFi.state = 0;
    settingsStatus();
    assert(server.code == 200 && !strstr(server.body.c_str(), "test-password"));
    settingsPage(); assert(server.code == 200 && !strstr(server.body.c_str(), "test-password"));
    fakeMillis += Config::wifiRetryMs; wifiLoop(); assert(WiFi.reconnects == 1 && WiFi.ap);
    current = {}; wifiBegin(); // Reboot restores settings.
    assert(strcmp(current.ssid, "New owner's WiFi") == 0);
    auto old = savedWifi;
    server.args["ssid"] = "different network"; nvsWrite = false;
    saveSettings(); assert(server.code == 500 && savedWifi == old);
    assert(strcmp(current.ssid, "New owner's WiFi") == 0); nvsWrite = true;
    assert(!valid("", "test-password") && !valid("test", "1234567"));
    assert(!valid(String(std::string(33, 'a').c_str()), "test-password"));
    assert(valid("test", "") && valid("test", "12345678"));
    assert(valid("test", String(std::string(64, 'a').c_str())));
    assert(!valid("test", String(std::string(64, 'z').c_str())));
    assert(!valid("test", "password\n"));
    WiFi.state = WL_CONNECTED;
    fakeMillis = apStartedAt + Config::wifiApWindowMs - 1;
    wifiLoop(); assert(wifiApReady());
    ++fakeMillis; wifiLoop();
    assert(!WiFi.ap && !wifiApReady() && WiFi.state == WL_CONNECTED);
    fakeMillis += Config::wifiRetryMs; wifiLoop(); assert(!WiFi.ap);
    wifiBegin(); assert(wifiApReady()); // Reboot opens a fresh five-minute window.
    fakeMillis = apStartedAt + Config::wifiApWindowMs - 1;
    wifiLoop(); assert(wifiApReady());
    ++fakeMillis; wifiLoop(); assert(!wifiApReady());
    // The timer also works across the millis() rollover.
    fakeMillis = UINT32_MAX - 1000; wifiBegin();
    fakeMillis += Config::wifiApWindowMs; wifiLoop(); assert(!wifiApReady());
    // Corrupt/unsupported NVS data must not be used as credentials.
    savedWifi[0] = 9; wifiBegin(); assert(!current.ssid[0]);
    savedWifi.assign(2, 0); wifiBegin(); assert(!current.ssid[0]);
    assert(restarts == 0 && !loopWdt);
    puts("WiFi setup: authentication, CSRF, validation, atomic saves, persistence and AP recovery: OK");
}
