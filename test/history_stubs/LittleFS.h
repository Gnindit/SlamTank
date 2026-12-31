#pragma once
#include <map>
#include <string>
#include <vector>
#include <algorithm>
#include <cstring>
#include <limits>
extern size_t writeLimit;
class File {
    std::vector<uint8_t>* data = nullptr;
    size_t position = 0;
public:
    File() = default;
    explicit File(std::vector<uint8_t>* bytes) : data(bytes) {}
    explicit operator bool() const { return data != nullptr; }
    size_t size() const { return data ? data->size() : 0; }
    size_t read(uint8_t* out, size_t count) {
        if (!data) return 0;
        count = std::min(count, data->size() - position);
        std::memcpy(out, data->data() + position, count); position += count; return count;
    }
    size_t write(const uint8_t* in, size_t count) {
        if (!data) return 0;
        count = std::min(count, writeLimit); data->assign(in, in+count); return count;
    }
    void flush() {} void close() {}
};
struct TestFS {
    std::map<std::string, std::vector<uint8_t>> files;
    bool begin(bool) { return true; }
    size_t totalBytes() { return 1024 * 1024; }
    size_t usedBytes() {
        size_t used = 0;
        for (const auto& file : files) used += file.second.size();
        return used;
    }
    bool exists(const char* path) { return files.count(path); }
    File open(const char* path, const char* mode) {
        if (mode[0] == 'w') { files[path].clear(); return File(&files[path]); }
        return exists(path) ? File(&files[path]) : File();
    }
};
extern TestFS LittleFS;
