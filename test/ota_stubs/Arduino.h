#pragma once
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
class String {
    std::string value;
public:
    String(const char* text = "") : value(text) {}
    bool isEmpty() const { return value.empty(); }
    size_t length() const { return value.length(); }
    char operator[](size_t i) const { return value[i]; }
    String operator+(const char* text) const { return String((value + text).c_str()); }
    bool startsWith(const char* start) const { return value.compare(0, strlen(start), start) == 0; }
    bool endsWith(const char* end) const { const std::string s(end); return value.size() >= s.size() && value.compare(value.size()-s.size(), s.size(), s) == 0; }
    void replace(const char* from, const char* to) { auto p = value.find(from); if (p != std::string::npos) value.replace(p, strlen(from), to); }
    bool operator!=(const char* s) const { return value != s; }
    bool operator==(const char* s) const { return value == s; }
    const char* c_str() const { return value.c_str(); }
};
struct TestSerial {
    void println(const char*) {}
    template<class... T> void printf(const char*, T...) {}
};
static TestSerial Serial;
static uint32_t fakeMillis = 1;
inline uint32_t millis() { return fakeMillis; }
static bool loopWdt = false;
inline void enableLoopWDT() { loopWdt = true; }
inline void disableLoopWDT() { loopWdt = false; }
static unsigned restarts = 0;
struct TestEsp { void restart() { ++restarts; } };
static TestEsp ESP;
