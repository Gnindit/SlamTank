#pragma once
#include <ArduinoJson.h>
#include <WebServer.h>
void historyBegin(bool filesystemReady);
void historyLoop();
void historyStatus(JsonObject target);
void historyResponse(WebServer& server);
bool historyFlushForUpdate();
bool historyStorageHealthy();
