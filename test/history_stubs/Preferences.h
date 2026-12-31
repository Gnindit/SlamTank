#pragma once
#include "LittleFS.h"
extern std::map<std::string, std::vector<uint8_t>> nvsValues;
class Preferences {
public:
    bool begin(const char*, bool) { return true; }
    size_t getBytesLength(const char* key) { return nvsValues[key].size(); }
    size_t getBytes(const char* key, void* out, size_t count) {
        count = std::min(count, nvsValues[key].size()); std::memcpy(out, nvsValues[key].data(), count); return count;
    }
    size_t putBytes(const char* key, const void* in, size_t count) {
        const auto* p = static_cast<const uint8_t*>(in); nvsValues[key].assign(p, p+count); return count;
    }
};
