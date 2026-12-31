"""Embed unchanged UI + local credentials, and guard rollback assumptions."""
Import("env")

from pathlib import Path
import os
import json
import re
import hashlib
import sys

sys.path.insert(0, str(Path(env.subst("$PROJECT_DIR")) / "scripts"))
from ota_tools import generate_assets, generate_secrets, read_secrets, read_password_required, check_framework

root = Path(env.subst("$PROJECT_DIR"))
build = Path(env.subst("$BUILD_DIR"))
build.mkdir(parents=True, exist_ok=True)
framework = Path(env.PioPlatform().get_package_dir("framework-arduinoespressif32"))
check_framework(framework)
password_required = read_password_required(root / "include/config.h")
secrets = read_secrets(root / "ota_secrets.json", password_required)
version = os.environ.get("SLAMTANK_VERSION", "development")
if version != "development" and not re.fullmatch(r"v?(0|[1-9][0-9]{0,4})\.(0|[1-9][0-9]{0,4})\.(0|[1-9][0-9]{0,4})", version):
    raise ValueError("SLAMTANK_VERSION must be a stable version such as v1.0.0")
if version != "development" and any(int(part) > 65535 for part in version.lstrip("v").split(".")):
    raise ValueError("Release version components must be in the range 0-65535")
for name, content in (("web_assets.h", generate_assets(root / "data")),
                      ("build_info.h", '#pragma once\nnamespace BuildInfo { constexpr char version[] = ' + json.dumps(version) + '; }\n'),
                      ("ota_secrets_generated.h", generate_secrets(secrets))):
    path = build / name
    if not path.exists() or path.read_text() != content:
        path.write_text(content)
    if name == "ota_secrets_generated.h":
        path.chmod(0o600)
env.Append(CPPPATH=[str(build)])

def record_firmware(source, target, env):
    binary = Path(str(target[0]))
    blob = binary.read_bytes()
    if len(blob) > 0x300000:
        raise ValueError("Firmware does not fit the 3 MiB OTA partition")
    metadata = dict(version=version, environment=env.subst("$PIOENV"),
                    public_wifi=env.subst("$PIOENV") == "esp32-s3-handover",
                    ota_password_required=password_required,
                    size=len(blob), sha256=hashlib.sha256(blob).hexdigest())
    binary.with_suffix(".json").write_text(json.dumps(metadata, indent=2) + "\n")

env.AddPostAction("$BUILD_DIR/${PROGNAME}.bin", record_firmware)
