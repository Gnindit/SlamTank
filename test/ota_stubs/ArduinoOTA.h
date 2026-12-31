#pragma once
#include <Update.h>
#include <functional>
typedef int ota_error_t;
struct TestArduinoOta {
    std::function<void()> start, finish;
    std::function<void(ota_error_t)> error;
    int command = U_FLASH;
    bool passwordSet = false;
    void setHostname(const char*) {}
    void setPassword(const char*) { passwordSet = true; }
    void setRebootOnSuccess(bool) {}
    void onStart(std::function<void()> fn) { start=fn; }
    void onEnd(std::function<void()> fn) { finish=fn; }
    void onError(std::function<void(ota_error_t)> fn) { error=fn; }
    int getCommand() { return command; }
    void begin() {}
    void end() {}
    void handle() {}
};
static TestArduinoOta ArduinoOTA;
