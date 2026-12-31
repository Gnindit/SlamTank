#pragma once
#include "../ota_stubs/Arduino.h"
class Stream {
public:
    virtual ~Stream() = default;
    virtual int available() = 0;
    virtual int read() = 0;
    virtual int peek() = 0;
    virtual void flush() = 0;
    virtual size_t write(uint8_t) = 0;
    void setTimeout(unsigned) {}
    size_t readBytes(char* out, size_t count) {
        size_t got = 0;
        while (got < count) { int c = read(); if (c < 0) break; out[got++] = char(c); }
        return got;
    }
};
