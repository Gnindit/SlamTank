#pragma once
#include <cstdio>
#include <cstdlib>
struct TestSerial { template<class... Args> void printf(const char*, Args...) {} };
static TestSerial Serial;
inline void configTzTime(const char*, const char*, const char*) {}
