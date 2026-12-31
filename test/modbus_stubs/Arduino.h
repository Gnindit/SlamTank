#pragma once
#include <cstdio>
struct TestSerial { template<class... Args> void printf(const char*, Args...) {} void println(const char*) {} };
static TestSerial Serial;
enum { OUTPUT, HIGH, LOW, SERIAL_8N1 };
inline void pinMode(int, int) {}
inline void digitalWrite(int, int) {}
struct HardwareSerial { explicit HardwareSerial(int) {} void begin(unsigned, int, int, int) {} };
