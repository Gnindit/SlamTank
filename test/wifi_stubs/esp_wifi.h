#pragma once
#include <cstdint>
#include <cstring>
enum { WIFI_IF_STA = 0, ESP_OK = 0 };
struct wifi_config_t {
    struct { uint8_t ssid[32] = {}, password[64] = {}; } sta;
};
static wifi_config_t legacyConfig;
static bool legacyReadable = true;
inline int esp_wifi_get_config(int, wifi_config_t* out) {
    if (!legacyReadable) return -1;
    *out = legacyConfig;
    return ESP_OK;
}
