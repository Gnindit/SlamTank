#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
testdir=$(mktemp -d /tmp/slamtank-tests.XXXXXX)
trap 'rm -rf "$testdir"' EXIT
mkdir "$testdir/tank-enabled"
for header in include/*.h; do
    if [[ "$header" != include/wifi_secrets.h ]]; then cp "$header" "$testdir/tank-enabled/"; fi
done
sed 's/constexpr bool channel1Enabled = false;/constexpr bool channel1Enabled = true;/' \
    include/config.h > "$testdir/tank-enabled/config.h"
flags=(-std=c++11 -Wall -Wextra -Werror -I"$testdir/tank-enabled" -Iinclude)
json_include=.pio/libdeps/esp32-s3-main/ArduinoJson/src
if [[ ! -f "$json_include/ArduinoJson.h" ]]; then
    json_include=.pio/libdeps/esp32-s3-handover/ArduinoJson/src
fi
if [[ ! -f "$json_include/ArduinoJson.h" ]]; then
    echo 'Build esp32-s3-main or esp32-s3-handover before running host tests.' >&2
    exit 1
fi
g++ "${flags[@]}" src/sensor_manager.cpp test/sensor_test.cpp -o "$testdir/sensor"
"$testdir/sensor"
g++ "${flags[@]}" src/history_logic.cpp test/history_test.cpp -o "$testdir/history"
"$testdir/history"
g++ "${flags[@]}" -Itest/history_stubs -I"$json_include" \
    src/history_logic.cpp test/history_storage_test.cpp -Wl,--wrap=time -o "$testdir/storage"
"$testdir/storage"
g++ "${flags[@]}" -Itest/modbus_stubs src/sensor_manager.cpp test/modbus_channels_test.cpp -o "$testdir/modbus"
"$testdir/modbus"
g++ "${flags[@]}" -Itest/ota_stubs -Itest/history_stubs -I"$json_include" \
    test/channel_api_test.cpp -o "$testdir/channel-api"
"$testdir/channel-api"
g++ "${flags[@]}" -DSLAMTANK_NO_WIFI_DEFAULTS -Itest/wifi_stubs -Itest/ota_stubs \
    -I"$json_include" test/wifi_test.cpp -o "$testdir/wifi"
"$testdir/wifi"
g++ "${flags[@]}" -DSLAMTANK_NO_WIFI_DEFAULTS -Itest/wifi_stubs -Itest/ota_stubs \
    -I"$json_include" test/wifi_migration_test.cpp -o "$testdir/wifi-migration"
"$testdir/wifi-migration"
mkdir "$testdir/wifi-defaults"
cp "$testdir/tank-enabled/"*.h "$testdir/wifi-defaults/"
cat > "$testdir/wifi-defaults/wifi_secrets.h" <<'HEADER'
#pragma once
namespace Config {
constexpr char wifiSsid[] = "Build test network";
constexpr char wifiPassword[] = "build-test-password";
}
HEADER
g++ -I"$testdir/wifi-defaults" "${flags[@]}" -Itest/wifi_stubs -Itest/ota_stubs \
    -I"$json_include" test/wifi_migration_test.cpp -o "$testdir/wifi-defaults-test"
"$testdir/wifi-defaults-test"
g++ "${flags[@]}" test/github_policy_test.cpp -o "$testdir/github-policy"
"$testdir/github-policy"
g++ "${flags[@]}" -Wno-deprecated-declarations -Itest/github_stubs -Itest/ota_stubs \
    -I"$json_include" test/github_update_test.cpp -lcrypto -Wl,--wrap=time -o "$testdir/github-update"
"$testdir/github-update"
python3 test/package_release_test.py
python3 test/ci_release_test.py
mkdir "$testdir/all-enabled" "$testdir/all-disabled"
cp "$testdir/tank-enabled/"*.h "$testdir/all-enabled/"
cp "$testdir/tank-enabled/"*.h "$testdir/all-disabled/"
sed -E 's/(constexpr bool channel[1-4]Enabled = )false;/\1true;/' include/config.h > "$testdir/all-enabled/config.h"
sed -E 's/(constexpr bool channel[1-4]Enabled = )true;/\1false;/' include/config.h > "$testdir/all-disabled/config.h"
for mode in all-enabled all-disabled; do
    g++ -I"$testdir/$mode" "${flags[@]}" -Itest/modbus_stubs -DEXPECT_ALL_CHANNELS=$([[ "$mode" == all-enabled ]] && echo 1 || echo 0) \
        src/sensor_manager.cpp test/modbus_channels_test.cpp -o "$testdir/modbus-$mode"
    "$testdir/modbus-$mode"
done
g++ -I"$testdir/all-disabled" "${flags[@]}" -Itest/history_stubs -I"$json_include" \
    src/history_logic.cpp test/history_disabled_test.cpp -Wl,--wrap=time -o "$testdir/history-disabled"
"$testdir/history-disabled"
mkdir "$testdir/auth"
sed 's/constexpr bool otaPasswordRequired = false;/constexpr bool otaPasswordRequired = true;/' \
    include/config.h > "$testdir/auth/config.h"
g++ -I"$testdir/auth" "${flags[@]}" -Itest/ota_stubs -I"$json_include" \
    test/ota_test.cpp -o "$testdir/ota"
"$testdir/ota"
mkdir "$testdir/no-auth"
sed 's/constexpr bool otaPasswordRequired = true;/constexpr bool otaPasswordRequired = false;/' \
    include/config.h > "$testdir/no-auth/config.h"
g++ -I"$testdir/no-auth" "${flags[@]}" -DTEST_OTA_NO_AUTH -Itest/ota_stubs \
    -I"$json_include" test/ota_test.cpp -o "$testdir/ota-no-auth"
"$testdir/ota-no-auth"
python3 test/ota_build_test.py
python3 - <<'PY'
import os, time
from datetime import datetime, timezone
from zoneinfo import ZoneInfo
os.environ['TZ'] = 'CET-1CEST,M3.5.0/2,M10.5.0/3'
time.tzset()
for moment in ['2026-03-29T00:59:00', '2026-03-29T01:00:00', '2026-10-25T00:59:00', '2026-10-25T01:00:00']:
    utc = datetime.fromisoformat(moment).replace(tzinfo=timezone.utc)
    expected = utc.astimezone(ZoneInfo('Europe/Stockholm')).strftime('%Y-%m-%d %H:%M %z')
    assert time.strftime('%Y-%m-%d %H:%M %z', time.localtime(utc.timestamp())) == expected
print('Stockholm DST transitions: OK')
PY
if command -v gjs >/dev/null; then
    gjs test/wifi_page_test.js
    gjs -c 'const GLib = imports.gi.GLib; const ByteArray = imports.byteArray; const [ok, data] = GLib.file_get_contents("data/github.js"); new Function(ByteArray.toString(data)); print("GitHub UI JavaScript syntax: OK");'
    gjs -c 'const GLib = imports.gi.GLib; const ByteArray = imports.byteArray; const [ok, data] = GLib.file_get_contents("data/app.js"); new Function(ByteArray.toString(data)); print("JavaScript syntax: OK");'
    gjs test/web_render_test.js
fi
