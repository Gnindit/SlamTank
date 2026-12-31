#pragma once
#include <cstdint>
static uint32_t physicalFlash = 0x1000000;
inline int esp_flash_get_size(void*, uint32_t* size) { *size=physicalFlash; return 0; }
