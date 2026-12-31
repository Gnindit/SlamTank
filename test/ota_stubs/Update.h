#pragma once
#include <Arduino.h>
enum { U_FLASH = 0, U_SPIFFS = 100 };
#define UPDATE_SIZE_UNKNOWN 0xffffffff
struct TestUpdate {
    unsigned begins = 0, writes = 0, commits = 0, aborts = 0;
    bool active = false, failWrite = false, failEnd = false;
    bool begin(size_t, int) { ++begins; active = true; return true; }
    size_t write(uint8_t*, size_t count) { ++writes; return failWrite ? 0 : count; }
    bool end(bool) { active = false; if (failEnd) return false; ++commits; return true; }
    void abort() { active = false; ++aborts; }
};
static TestUpdate Update;
