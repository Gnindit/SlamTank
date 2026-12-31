"""Prepare assets for a manually published GitHub release. Does not publish."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil

ROOT = Path(__file__).resolve().parents[1]

def package(version, build, destination):
    if not re.fullmatch(r"v?(0|[1-9][0-9]{0,4})\.(0|[1-9][0-9]{0,4})\.(0|[1-9][0-9]{0,4})", version):
        raise ValueError("Use a stable release version such as v1.0.0")
    if any(int(part) > 65535 for part in version.lstrip("v").split(".")):
        raise ValueError("Release version components must be in the range 0-65535")
    metadata = json.loads((build / "firmware.json").read_text())
    blob = (build / "firmware.bin").read_bytes()
    if metadata.get("version") != version or metadata.get("public_wifi") is not True or metadata.get("environment") != "esp32-s3-handover":
        raise ValueError("Build esp32-s3-handover with SLAMTANK_VERSION set to this release tag first")
    if metadata.get("ota_password_required") is not False:
        raise ValueError("Public releases must use otaPasswordRequired = false to exclude private OTA credentials")
    digest = hashlib.sha256(blob).hexdigest()
    if metadata.get("sha256") != digest or metadata.get("size") != len(blob):
        raise ValueError("Build metadata does not match firmware.bin; rebuild first")
    if not 24 <= len(blob) <= 0x300000 or blob[0] != 0xe9 or blob[12:14] != b"\x09\x00":
        raise ValueError("Expected an ESP32-S3 application image fitting the OTA slot")
    destination.mkdir(parents=True, exist_ok=True)
    asset = destination / "slamtank-esp32s3.bin"
    shutil.copyfile(build / "firmware.bin", asset)
    (destination / "SHA256SUMS").write_text(f"{digest}  {asset.name}\n")
    return asset

if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("version")
    args = parser.parse_args()
    try:
        asset = package(args.version, ROOT / ".pio/build/esp32-s3-handover", ROOT / "dist" / args.version)
    except (ValueError, OSError, KeyError) as error:
        parser.exit(1, str(error) + "\n")
    print(f"Upload {asset} to the public GitHub release tagged {args.version}.")
    print("SHA256SUMS is included for manual checks; GitHub supplies the device's SHA-256 digest.")
