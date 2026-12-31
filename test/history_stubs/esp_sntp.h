#pragma once
#include <sys/time.h>
inline void sntp_set_time_sync_notification_cb(void (*)(timeval*)) {}
inline void sntp_set_sync_interval(uint32_t) {}
