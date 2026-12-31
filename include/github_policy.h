#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
namespace GithubPolicy {
constexpr char repository[] = "Gnindit/SlamTank";
constexpr char assetName[] = "slamtank-esp32s3.bin";
constexpr char assetPrefix[] = "https://github.com/Gnindit/SlamTank/releases/download/";
constexpr size_t slotSize = 0x300000;
inline bool prefix(const char* text, const char* start) { return strncmp(text, start, strlen(start)) == 0; }
inline bool downloadHost(const char* url) {
    return prefix(url, assetPrefix) || prefix(url, "https://release-assets.githubusercontent.com/") ||
        prefix(url, "https://objects.githubusercontent.com/");
}
inline bool sha256(const char* digest) {
    if (!digest || strlen(digest) != 64) return false;
    for (unsigned i = 0; i < 64; ++i)
        if (!((digest[i] >= '0' && digest[i] <= '9') || (digest[i] >= 'a' && digest[i] <= 'f'))) return false;
    return true;
}
inline bool image(const uint8_t* header, size_t count) {
    // ESP image magic + ESP32-S3 chip ID. Update performs the remaining image checks.
    return count >= 24 && header[0] == 0xe9 && header[12] == 9 && header[13] == 0;
}
inline bool version(const char* text, uint32_t parts[3]) {
    if (!text) return false;
    if (*text == 'v') ++text;
    for (unsigned i = 0; i < 3; ++i) {
        if (*text < '0' || *text > '9') return false;
        if (*text == '0' && text[1] >= '0' && text[1] <= '9') return false;
        uint32_t value = 0;
        do {
            value = value * 10 + unsigned(*text++ - '0');
            if (value > 65535) return false;
        } while (*text >= '0' && *text <= '9');
        parts[i] = value;
        if (i < 2 && *text++ != '.') return false;
    }
    return *text == 0;
}
inline bool newer(const char* candidate, const char* installed) {
    uint32_t a[3], b[3];
    if (!version(candidate, a)) return false;
    if (!version(installed, b)) return true; // Development firmware may install a stable release.
    for (unsigned i = 0; i < 3; ++i) if (a[i] != b[i]) return a[i] > b[i];
    return false;
}
}
