#include <Arduino.h>
#include "config.h"
#include "wifi_manager.h"
#include "modbus_manager.h"
#include "web_server.h"
#include "history_manager.h"
#include "ota_manager.h"
#include "github_update.h"
void setup() {
    otaBootBegin();
    Serial.begin(115200);
    modbusBegin();
    wifiBegin();
    webBegin();
    // CAN init kan läggas till här i en separat modul i framtiden.
}
void loop() {
    otaLoop();
    githubLoop();
    if (otaBusy()) { webLoop(); delay(1); return; }
    modbusLoop();
    wifiLoop();
    historyLoop();
    webLoop();
    delay(1); // Ge RTOS/WiFi tid; ingen väntan på Modbus-svar.
}
