#pragma once
#include <Arduino.h>
#include <cassert>
enum { WL_CONNECTED = 3, WIFI_AP = 2, WIFI_AP_STA = 3 };
struct IPAddress {
    IPAddress(int, int, int, int) {}
    bool operator==(const IPAddress&) const { return true; }
};
struct TestIP { String value; String toString() { return value; } };
struct TestWiFi {
    int state = 0, modeValue = 0;
    bool ap = false, persistence = true;
    unsigned begins = 0, reconnects = 0, disconnects = 0;
    String ssid, password;
    String ip = "192.0.2.1";
    int status() { return state; }
    TestIP localIP() { return {ip}; }
    String SSID() { return ssid; }
    void persistent(bool value) { persistence = value; }
    void mode(int value) { modeValue = value; }
    int getMode() { return modeValue; }
    IPAddress softAPIP() { return {192,168,4,1}; }
    void setHostname(const char*) {}
    void setAutoReconnect(bool) {}
    bool softAPConfig(IPAddress, IPAddress, IPAddress) { return true; }
    bool softAP(const char* name) { assert(strcmp(name, "SlamTank AP") == 0); return ap = true; }
    bool softAPdisconnect(bool off) { assert(off); ap = false; modeValue &= ~WIFI_AP; return true; }
    void begin(const char* name, const char* key) { ++begins; ssid = name; password = key; }
    void reconnect() { ++reconnects; }
    void disconnect(bool off, bool erase) { assert(!off && !erase); ++disconnects; state = 0; }
};
static TestWiFi WiFi;
