"""Pure build helpers, also exercised by host tests."""
import gzip
import json
from pathlib import Path
import re

ASSETS = (("index_html", "index.html"), ("diagnostics_html", "diagnostics.html"),
          ("style_css", "style.css"), ("app_js", "app.js"), ("github_js", "github.js"))

def generate_assets(data):
    output = ["#pragma once\n#include <Arduino.h>\nnamespace WebAssets {\n"]
    for symbol, filename in ASSETS:
        content = gzip.compress((data / filename).read_bytes(), mtime=0)
        output.append("static const uint8_t " + symbol + "[] PROGMEM = {\n")
        output.extend(",".join(str(b) for b in content[i:i+32]) + ",\n"
                      for i in range(0, len(content), 32))
        output.append("};\n")
    return "".join(output) + "}\n"

def read_password_required(path):
    # The C++ setting is also used by the uploader; require an explicit literal.
    source = re.sub(r"/\*.*?\*/|//[^\n]*", "", path.read_text(), flags=re.S)
    matches = re.findall(r"\bconstexpr\s+bool\s+otaPasswordRequired\s*=\s*(true|false)\s*;", source)
    if len(matches) != 1:
        raise ValueError("config.h must define constexpr bool otaPasswordRequired = true or false")
    return matches[0] == "true"

def read_secrets(path, password_required=True):
    if not path.exists():
        return None  # OTA stays disabled without secrets unless explicitly opened in config.h.
    data = json.loads(path.read_text())
    if not isinstance(data, dict):
        raise ValueError("OTA configuration must be a JSON object")
    if not password_required:
        data = {"arduino_password": "", "web_user": "", "web_password": "",
                "upload_host": data.get("upload_host", "slam-tank.local")}
    for key in ("arduino_password", "web_user", "web_password", "upload_host"):
        if not isinstance(data.get(key), str) or (password_required and not data[key]) or any(ord(c) < 32 or ord(c) > 126 for c in data[key]):
            raise ValueError("Invalid OTA configuration field: " + key)
    # Passed through the PlatformIO command line; avoid shell/substitution syntax.
    if password_required and not re.fullmatch(r"[A-Za-z0-9_-]{1,128}", data["arduino_password"]):
        raise ValueError("ArduinoOTA password must use 1-128 letters, digits, underscores or hyphens")
    if not re.fullmatch(r"[A-Za-z0-9_.-]+", data["upload_host"]):
        raise ValueError("upload_host must be an IPv4 address or hostname")
    if ":" in data["web_user"] or len(data["web_user"]) + len(data["web_password"]) > 110:
        raise ValueError("Invalid HTTP credentials (username/password too long or colon in username)")
    return data

def generate_secrets(data):
    data = data or dict(arduino_password="", web_user="", web_password="")
    return "#pragma once\nnamespace OtaSecrets {\n" + "".join(
        "constexpr char " + key + "[] = " + json.dumps(data[key]) + ";\n"
        for key in ("arduino_password", "web_user", "web_password")) + "}\n"

def check_framework(framework):
    core = (framework / "cores/esp32/esp32-hal-misc.c").read_text()
    config = (framework / "tools/sdk/esp32s3/qio_opi/include/sdkconfig.h").read_text()
    if not re.search(r"bool verifyRollbackLater\(\) __attribute__\(\(weak\)\)", core) or "if(!verifyRollbackLater())" not in core:
        raise RuntimeError("Framework lacks the deferred rollback hook; review before changing framework/bootloader")
    for flag in ("CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE", "CONFIG_ESP_TASK_WDT_PANIC"):
        if "#define " + flag + " 1" not in config:
            raise RuntimeError("Required framework configuration missing: " + flag)

def flash_size(output):
    match = re.search(r"Detected flash size:\s*(\d+)MB", output)
    return int(match[1]) * 1024 * 1024 if match else None
