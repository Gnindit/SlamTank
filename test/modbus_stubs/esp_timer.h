#pragma once
#include <cstdint>
static int64_t fakeMicros = 1000;
inline int64_t esp_timer_get_time() { return fakeMicros; }
