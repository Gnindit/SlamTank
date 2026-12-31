#pragma once
#include <vector>
#include <cstring>
static std::vector<uint8_t> savedWifi;
static bool nvsOpen = true, nvsWrite = true;
class Preferences {
public:
    bool begin(const char*, bool) { return nvsOpen; }
    void end() {}
    size_t getBytesLength(const char*) { return savedWifi.size(); }
    size_t getBytes(const char*, void* out, size_t count) {
        if (count != savedWifi.size()) return 0;
        memcpy(out, savedWifi.data(), count); return count;
    }
    size_t putBytes(const char*, const void* in, size_t count) {
        if (!nvsWrite) return 0;
        const auto* p = static_cast<const uint8_t*>(in);
        savedWifi.assign(p, p + count); return count;
    }
};
