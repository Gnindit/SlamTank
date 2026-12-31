#pragma once
enum { WL_CONNECTED = 3 };
struct TestIP { const char* toString() { return "192.0.2.1"; } };
struct TestWiFi { int state = WL_CONNECTED; int status() { return state; } TestIP localIP() { return {}; } };
static TestWiFi WiFi;
