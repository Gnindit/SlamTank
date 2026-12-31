#pragma once
class WebServer;
void wifiBegin();
void wifiLoop();
void wifiWebBegin(WebServer& server);
bool wifiApReady();
