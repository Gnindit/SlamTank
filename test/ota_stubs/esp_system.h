#pragma once
#include <Arduino.h>
inline void esp_restart() { ++restarts; }
inline uint32_t esp_random() { return 0x12345678; }
