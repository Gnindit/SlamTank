#pragma once
#include <ArduinoJson.h>
#include <WebServer.h>
void otaBootBegin(); // First operation in setup, before peripheral initialization.
void otaBegin(WebServer& server);
void otaLoop();
bool otaBusy();
void otaStatus(JsonObject target);
// Reserve updates during a remote check without pausing measurements.
bool otaReserveRemote();
bool otaPrepareRemote();
void otaFinishRemote(bool installed);
