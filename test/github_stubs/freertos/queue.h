#pragma once
#include "FreeRTOS.h"
#include <vector>
struct FakeQueue { size_t size; std::vector<uint8_t> bytes; };
using QueueHandle_t = FakeQueue*;
inline QueueHandle_t xQueueCreate(unsigned, size_t size) { return new FakeQueue{size, {}}; }
inline int xQueueSend(QueueHandle_t queue, const void* in, unsigned) {
    const uint8_t* p = static_cast<const uint8_t*>(in); queue->bytes.assign(p, p + queue->size); return pdTRUE;
}
inline int xQueueReceive(QueueHandle_t queue, void* out, unsigned) {
    if (queue->bytes.empty()) return 0;
    memcpy(out, queue->bytes.data(), queue->size); queue->bytes.clear(); return pdTRUE;
}
