#pragma once
#include <string>
#define CONTENT_LENGTH_UNKNOWN ((size_t)-1)
class WebServer {
public:
    std::string response;
    bool legacyRequest = false;
    bool allRequest = false;
    int status = 0;
    bool hasArg(const char* name) { return (legacyRequest && std::string(name) == "legacy") || (allRequest && std::string(name) == "all"); }
    void sendHeader(const char*, const char*) {}
    void setContentLength(size_t) {}
    void send(int code, const char*, const char* text) { status = code; response = text; }
    void sendContent(const char* text) { response += text; }
    void sendContent(const char* text, size_t count) { response.append(text, count); }
};
