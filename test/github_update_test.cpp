#include "../src/github_update.cpp"
#include <cassert>
bool reserved = false, preparingAllowed = true, installationSucceeded = false;
unsigned preparations = 0;
bool otaReserveRemote() { if (reserved) return false; reserved = true; return true; }
bool otaPrepareRemote() { ++preparations; return preparingAllowed; }
void otaFinishRemote(bool installed) { reserved = false; installationSucceeded = installed; if (!installed) Update.abort(); }
static time_t clockTime = 1800000000;
extern "C" time_t __wrap_time(time_t*) { return clockTime; }
std::string firmware(256, 'x');
std::string hash(const std::string& bytes) {
    uint8_t digest[32]; SHA256(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size(), digest);
    char text[65]; for (unsigned i = 0; i < 32; ++i) snprintf(text + i * 2, 3, "%02x", digest[i]); return text;
}
std::string metadata(const char* version = "v1.1.0", const char* asset = "slamtank-esp32s3.bin", const char* digest = nullptr) {
    const std::string checksum = digest ? digest : "sha256:" + hash(firmware);
    return std::string("{\"tag_name\":\"") + version + "\",\"draft\":false,\"prerelease\":false,\"assets\":[{\"name\":\"" + asset +
        "\",\"state\":\"uploaded\",\"size\":256,\"digest\":\"" + checksum + "\",\"browser_download_url\":\"" +
        GithubPolicy::assetPrefix + version + "/" + asset + "\"}]}";
}
void checkReply(const std::string& json) { replies.push_back({200, json, "", int(json.size())}); }
void completeWorker() { assert(scheduledWorker); auto task = scheduledWorker; scheduledWorker = nullptr; task(nullptr); githubLoop(); }
int main() {
    (void)ESP; (void)Serial; (void)loopWdt;
    firmware[0] = char(0xe9); firmware[12] = 9; firmware[13] = 0;
    WebServer server; githubBegin(server);
    action(false); assert(server.code == 403 && !active && httpGets == 0);
    server.args["token"] = token;
    clockTime = 0; action(false); assert(server.code == 409); clockTime = 1800000000;
    WiFi.state = 0; action(false); assert(server.code == 409); WiFi.state = WL_CONNECTED;
    action(true); assert(server.code == 409 && !active);
    checkReply(metadata()); action(false);
    assert(server.code == 202 && active && reserved && preparations == 0);
    action(false); assert(server.code == 409); // Only one operation at a time.
    completeWorker(); assert(available && !active && !reserved && latest.size == 256);
    state(); assert(server.code == 200 && strstr(server.body.c_str(), "v1.1.0"));
    server.args["release"] = "v1.0.0"; action(true); assert(server.code == 409);
    server.args["release"] = latest.tag;
    preparingAllowed = false; action(true); assert(server.code == 409 && !reserved); preparingAllowed = true;
    // HTTPS redirect to an unrelated host is rejected before fetching it.
    replies.push_back({302, "", "https://evil.example/firmware.bin", 0});
    action(true); assert(server.code == 202 && reserved); completeWorker();
    assert(!installationSucceeded && !restarting && !reserved && Update.commits == 0);
    // Declared size mismatch cannot begin writing flash.
    const unsigned before = Update.begins;
    replies.push_back({200, firmware, "", 255}); action(true); completeWorker();
    assert(Update.begins == before && Update.commits == 0);
    // Wrong chip rejects the image before Update.begin().
    auto otherChip = firmware; otherChip[12] = 0;
    replies.push_back({200, otherChip, "", 256}); action(true); completeWorker();
    assert(Update.begins == before && Update.commits == 0);
    // Complete but changed content cannot commit.
    auto changed = firmware; changed[100] = 'y';
    replies.push_back({200, changed, "", 256}); action(true); completeWorker();
    assert(!installationSucceeded && Update.commits == 0 && !reserved);
    // Interrupted body cannot commit.
    replies.push_back({200, firmware.substr(0, 100), "", 256}); action(true); completeWorker();
    assert(!installationSucceeded && Update.commits == 0);
    // Incomplete metadata never leaves a stale installable release.
    for (const auto& data : {metadata("v1.1.0", "firmware.bin"), metadata("v1.1.0", "slamtank-esp32s3.bin", ""), metadata("v1.1.0-rc1"), std::string("{")}) {
        checkReply(data); action(false); completeWorker(); assert(!available && !latest.tag[0]);
    }
    replies.push_back({404, "", "", 0}); action(false); completeWorker(); assert(!available);
    checkReply(metadata("v0.9.0")); action(false); completeWorker(); assert(!available);
    // Successful release pairing, permitted GitHub redirect, hash and commit.
    checkReply(metadata()); action(false); completeWorker(); assert(available);
    server.args["release"] = latest.tag;
    replies.push_back({302, "", "https://release-assets.githubusercontent.com/asset?token=test", 0});
    replies.push_back({200, firmware, "", 256});
    action(true); completeWorker();
    assert(installationSucceeded && restarting && Update.commits == 1 && received.load() == 256);
    assert(replies.empty() && restarts == 0);
    delete results;
    puts("GitHub updater: token, background reservation, release parsing, redirects, chip/size/hash, failures and commit: OK");
}
