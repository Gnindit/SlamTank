#pragma once
#include <cstdint>
struct esp_timer_create_args_t { void (*callback)(void*); const char* name; };
typedef void* esp_timer_handle_t;
static void (*deadlineCallback)(void*) = nullptr;
static bool timerActive = false;
inline int esp_timer_create(esp_timer_create_args_t* args, esp_timer_handle_t* timer) { deadlineCallback=args->callback; *timer=&timerActive; return 0; }
inline int esp_timer_start_once(esp_timer_handle_t, uint64_t) { timerActive=true; return 0; }
inline int esp_timer_stop(esp_timer_handle_t) { timerActive=false; return 0; }
inline int esp_timer_delete(esp_timer_handle_t) { return 0; }
