#pragma once
#include "FreeRTOS.h"
static void (*scheduledWorker)(void*) = nullptr;
inline int xTaskCreate(void (*worker)(void*), const char*, unsigned, void*, int, void*) { scheduledWorker = worker; return pdPASS; }
inline void vTaskDelete(void*) {}
inline void vTaskDelay(unsigned count) { fakeMillis += count; }
