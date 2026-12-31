// Exercise production handlers/callbacks with simulated HTTP, Update and boot state.
#include "../src/ota_manager.cpp"
#include <cassert>
static bool flushOk = true, storageHealthy = true;
static unsigned flushes = 0;
static bool setupApReady = false;
bool wifiApReady() { return setupApReady; }
bool historyFlushForUpdate() { ++flushes; return flushOk; }
bool historyStorageHealthy() { return storageHealthy; }

int main() {
    WebServer server;
    otaBootBegin(); otaBegin(server);
    assert(verifyRollbackLater());
    assert(enabled && ArduinoOTA.passwordSet == Config::otaPasswordRequired);
    server.authorized=false; server.get();
    if (Config::otaPasswordRequired) {
        assert(server.code == 401);
        server.chunk(); server.post();
        assert(server.code == 401 && Update.begins == 0 && flushes == 0);
        server.authorized=true;
    } else {
        assert(server.code == 200); // Empty credentials: no HTTP challenge or ArduinoOTA password.
    }
    updatePage();
    assert(server.code == 200 && strstr(server.body.c_str(), BuildInfo::version));
    assert(!strstr(server.body.c_str(), "CURRENT_FIRMWARE_VERSION"));
    server.token="wrong"; server.chunk(); server.post();
    assert(server.code == 400 && Update.begins == 0);
    server.contentType="application/octet-stream"; server.chunk(); server.post();
    assert(Update.begins == 0); // Raw POST callback has no upload object on hardware.
    server.contentType="multipart/form-data; boundary=test";
    server.token=csrf;
    flushOk=false; server.chunk(); server.post();
    assert(Update.begins == 0 && server.code == 400);
    flushOk=true;
    auto startFile = [&] { server.part.status=UPLOAD_FILE_START; server.part.totalSize=0; server.chunk(); };
    auto bytes = [&] { server.part.status=UPLOAD_FILE_WRITE; server.part.currentSize=64; server.chunk(); };
    auto endFile = [&] { server.part.status=UPLOAD_FILE_END; server.part.totalSize=64; server.chunk(); };
    startFile(); bytes();
    server.part.status=UPLOAD_FILE_ABORTED; server.chunk(); server.post();
    assert(Update.commits == 0 && !otaBusy());
    startFile(); bytes(); endFile();
    assert(Update.commits == 0); // A second multipart image must not commit the first.
    startFile(); server.post(); assert(Update.commits == 0 && server.code == 400);
    startFile(); bytes(); endFile(); server.connection.online=false; otaLoop();
    assert(Update.commits == 0 && !otaBusy()); // Disconnect after FILE_END, before final POST.
    server.connection.online=true;
    Update.failWrite=true; startFile(); bytes(); endFile(); server.post();
    assert(Update.commits == 0 && !otaBusy()); Update.failWrite=false;
    Update.failEnd=true; startFile(); bytes(); endFile(); server.post();
    assert(Update.commits == 0 && !otaBusy()); Update.failEnd=false;
    // ArduinoOTA calls onStart AFTER begin, before writing: FS commands must abort.
    ArduinoOTA.command=U_SPIFFS; Update.begin(100, U_SPIFFS); ArduinoOTA.start();
    assert(!Update.active && !otaBusy());
    ArduinoOTA.command=U_FLASH; flushOk=false; Update.begin(100, U_FLASH); ArduinoOTA.start();
    assert(!Update.active && !otaBusy()); flushOk=true;
    // Wrong physical flash or partition map cannot start an update.
    physicalFlash=0x800000; startFile(); server.post(); assert(!otaBusy()); physicalFlash=0x1000000;
    // Pending app cannot accept another update; confirmation requires all checks.
    imageState=ESP_OTA_IMG_PENDING_VERIFY; otaBootBegin();
    assert(pending && loopWdt && timerActive);
    startFile(); server.post(); assert(!otaBusy());
    storageHealthy=false; fakeMillis=100; otaLoop(); fakeMillis=11000; otaLoop();
    assert(confirmations == 0 && pending);
    WiFi.state=0; storageHealthy=true; otaLoop(); assert(pending);
    deadlineCallback(nullptr); assert(restarts == 1 && pending); // Reboot remains unconfirmed.
    WiFi.state=WL_CONNECTED; fakeMillis=12000; otaLoop(); fakeMillis=23000; otaLoop();
    assert(confirmations == 1 && !pending && !timerActive && !loopWdt);
    // AP-only handover must confirm without waiting for the owner's router.
    imageState=ESP_OTA_IMG_PENDING_VERIFY; otaBootBegin();
    WiFi.state=0; wifiSince=0; setupApReady=true;
    storageHealthy=false; fakeMillis=24000; otaLoop(); fakeMillis=35000; otaLoop();
    assert(pending && confirmations == 1); // AP does not bypass storage health.
    storageHealthy=true; otaLoop();
    assert(confirmations == 2 && !pending && !timerActive && !loopWdt);
    assert(otaReserveRemote() && !otaBusy()); // Check reserves OTA without pausing measurements.
    assert(!otaReserveRemote());
    startFile(); server.post(); assert(server.code == 409 && !otaBusy());
    flushOk=false; assert(!otaPrepareRemote()); otaFinishRemote(false); flushOk=true;
    assert(otaReserveRemote() && otaPrepareRemote() && otaBusy());
    const unsigned abortCount = Update.aborts;
    startFile(); server.post(); assert(server.code == 409 && Update.aborts == abortCount);
    otaFinishRemote(false); assert(!otaBusy() && !remoteReserved);
    startFile(); bytes(); endFile(); server.post();
    assert(server.code == 200 && Update.commits == 1 && otaBusy());
    fakeMillis += 1001; otaLoop(); assert(restarts == 2);
    puts("OTA auth, CSRF, flush failure, abort, multipart, filesystem rejection, health and commit: OK");
}
