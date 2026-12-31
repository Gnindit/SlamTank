#include "../src/wifi_manager.cpp"
#include <cassert>
bool otaBusy() { return false; }
bool githubBusy() { return false; }
int main() {
    (void)ESP; (void)loopWdt;
    const bool defaults = Config::wifiSsid[0] != 0;
    memcpy(legacyConfig.sta.ssid, "Legacy router", 13);
    memcpy(legacyConfig.sta.password, "legacy-password", 15);
    wifiBegin();
    const char* expected = defaults ? Config::wifiSsid : "Legacy router";
    assert(strcmp(current.ssid, expected) == 0 && WiFi.ssid == expected);
    assert(savedWifi.size() == sizeof(Credentials));
    Credentials stored;
    memcpy(&stored, savedWifi.data(), sizeof(stored));
    assert(validRecord(stored) && strcmp(stored.ssid, expected) == 0);
    // Owner-saved settings take precedence over defaults and older driver records.
    Credentials owner = {};
    owner.version = 1;
    memcpy(owner.ssid, "Owner network", 13);
    memcpy(owner.password, "owner-password", 14);
    const auto* bytes = reinterpret_cast<const uint8_t*>(&owner);
    savedWifi.assign(bytes, bytes + sizeof(owner));
    wifiBegin();
    assert(WiFi.ssid == "Owner network" && WiFi.password == "owner-password");
    assert(savedWifi == std::vector<uint8_t>(bytes, bytes + sizeof(owner)));
    // Failed migration writes must not prevent the existing network connection.
    savedWifi.clear(); nvsWrite = false;
    wifiBegin(); assert(WiFi.ssid == expected && savedWifi.empty());
    nvsWrite = true; wifiBegin(); assert(!savedWifi.empty());
    if (!defaults) {
        // A public build can reuse a previously migrated private-build record.
        savedWifi.assign(bytes, bytes + sizeof(owner));
        legacyReadable = false;
        wifiBegin(); assert(WiFi.ssid == "Owner network");
        savedWifi.clear(); wifiBegin(); assert(!current.ssid[0] && wifiApReady());
        legacyReadable = true;
        // Do not silently replace a corrupt owner record with an older router.
        savedWifi.assign(2, 0); wifiBegin();
        assert(!current.ssid[0] && savedWifi.size() == 2 && wifiApReady());
        // Driver fields may fill their entire fixed buffers without terminators.
        savedWifi.clear(); memset(legacyConfig.sta.ssid, 's', 32); memset(legacyConfig.sta.password, 'a', 64);
        wifiBegin(); assert(strlen(current.ssid) == 32 && strlen(current.password) == 64 && validRecord(current));
    }
    assert(restarts == 0);
    puts(defaults ? "Compiled WiFi defaults migrate to persistent settings and preserve owner overrides: OK" :
        "Public firmware migrates legacy WiFi, retains owner settings and handles missing/corrupt storage: OK");
}
