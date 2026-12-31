#pragma once
#include <Arduino.h>
#include <functional>
#include <map>
#include <cassert>
enum { HTTP_GET, HTTP_POST, DIGEST_AUTH };
enum { UPLOAD_FILE_START, UPLOAD_FILE_WRITE, UPLOAD_FILE_END, UPLOAD_FILE_ABORTED };
struct HTTPUpload {
    int status = UPLOAD_FILE_START;
    String name = "firmware", filename = "firmware.bin";
    uint8_t buf[1024] = {};
    size_t currentSize = 0, totalSize = 0;
};
struct TestClient { bool online = true; bool connected() { return online; } };
class WebServer {
public:
    explicit WebServer(int = 80) {}
    bool authorized = true;
    String token;
    String contentType = "multipart/form-data; boundary=test";
    int code = 0;
    String body;
    std::map<std::string, String> args;
    HTTPUpload part;
    TestClient connection;
    std::function<void()> get, post, chunk;
    bool authenticate(const char*, const char*) { return authorized; }
    String arg(const char* key) { auto it = args.find(key); return it == args.end() ? String() : it->second; }
    bool hasArg(const char* key) { return args.count(key); }
    void requestAuthentication(int, const char*) { code = 401; }
    void send(int status, const char*, String text) { code = status; body = text; }
    void sendHeader(const char*, const char*) {}
    void collectHeaders(const char**, size_t) {}
    String header(const char* name) { return strcmp(name, "Content-Type") == 0 ? contentType : token; }
    HTTPUpload& upload() { assert(contentType.startsWith("multipart/form-data;")); return part; }
    TestClient& client() { return connection; }
    void on(const char*, int method, std::function<void()> fn) { if (method == HTTP_GET) get=fn; else post=fn; }
    void on(const char*, int, std::function<void()> fn, std::function<void()> upload) { post=fn; chunk=upload; }
    void onNotFound(std::function<void()>) {}
    void begin() {}
    void handleClient() {}
    void send_P(int status, const char*, const char*, size_t) { code = status; }
};
