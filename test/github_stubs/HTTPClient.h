#pragma once
#include <WiFiClientSecure.h>
#include <deque>
enum { HTTPC_DISABLE_FOLLOW_REDIRECTS };
struct FakeResponse { int status; std::string body, location; int size; };
static std::deque<FakeResponse> replies;
static unsigned httpGets = 0;
class HTTPClient {
    WiFiClientSecure* tls = nullptr;
    FakeResponse reply = {0, "", "", 0};
public:
    void setConnectTimeout(int) {}
    void setTimeout(int) {}
    void setFollowRedirects(int mode) { assert(mode == HTTPC_DISABLE_FOLLOW_REDIRECTS); }
    void setUserAgent(const char*) {}
    void useHTTP10(bool value) { assert(value); }
    bool begin(WiFiClientSecure& client, String url) { assert(url.startsWith("https://")); tls = &client; return true; }
    void addHeader(const char*, const char*) {}
    void collectHeaders(const char**, unsigned) {}
    int GET() {
        assert(!replies.empty()); ++httpGets;
        reply = replies.front(); replies.pop_front();
        tls->bytes = reply.body; tls->position = 0; return reply.status;
    }
    void end() {}
    int getSize() { return reply.size; }
    String header(const char*) { return reply.location.c_str(); }
    WiFiClientSecure& getStream() { return *tls; }
    bool connected() { return tls->available() > 0; }
};
