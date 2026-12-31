#include "github_policy.h"
#include <cassert>
#include <string>
#include <cstdio>
int main() {
    using namespace GithubPolicy;
    assert(downloadHost("https://github.com/Gnindit/SlamTank/releases/download/v1.0.0/slamtank-esp32s3.bin"));
    assert(downloadHost("https://release-assets.githubusercontent.com/asset?token=test"));
    assert(!downloadHost("http://github.com/Gnindit/SlamTank/releases/download/file"));
    assert(!downloadHost("https://release-assets.githubusercontent.com.evil.example/asset"));
    assert(!downloadHost("https://release-assets.githubusercontent.com@evil.example/asset"));
    assert(!downloadHost("https://github.com/someone/another-project/releases/download/image.bin"));
    assert(sha256(std::string(64, 'a').c_str()));
    assert(!sha256(std::string(63, 'a').c_str()) && !sha256(std::string(64, 'z').c_str()));
    assert(newer("v1.1.0", "v1.0.9") && newer("v1.0.0", "development"));
    assert(!newer("v1.0.0", "1.0.0") && !newer("v0.9.9", "v1.0.0"));
    assert(!newer("v2.0.0-rc1", "v1.0.0") && !newer("v99999999999999999.0.0", "development"));
    assert(!newer("v01.0.0", "development") && !newer("v65536.0.0", "development"));
    uint8_t header[24] = {}; header[0] = 0xe9; header[12] = 9;
    assert(image(header, 24) && !image(header, 23));
    header[12] = 0; assert(!image(header, 24));
    puts("GitHub policy: HTTPS host boundaries, digest, stable versions and ESP32-S3 image: OK");
}
