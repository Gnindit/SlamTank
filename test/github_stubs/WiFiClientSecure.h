#pragma once
#include <Arduino.h>
#include <cassert>
class WiFiClientSecure : public Stream {
public:
    std::string bytes;
    size_t position = 0;
    void setCACert(const char* root) { assert(strstr(root, "BEGIN CERTIFICATE")); }
    void setHandshakeTimeout(unsigned) {}
    int available() override { return bytes.size() - position; }
    int read() override { return available() ? uint8_t(bytes[position++]) : -1; }
    int read(uint8_t* out, size_t count) {
        const size_t size = std::min(count, bytes.size() - position);
        memcpy(out, bytes.data() + position, size); position += size; return size;
    }
    int peek() override { return available() ? uint8_t(bytes[position]) : -1; }
    void flush() override {}
    size_t write(uint8_t) override { return 0; }
};
