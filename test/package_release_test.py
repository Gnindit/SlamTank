import hashlib
import json
from pathlib import Path
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "scripts"))
from package_release import package

with tempfile.TemporaryDirectory() as folder:
    build = Path(folder) / "build"
    build.mkdir()
    blob = bytearray(256)
    blob[0], blob[12] = 0xe9, 9
    (build / "firmware.bin").write_bytes(blob)
    info = dict(version="v1.0.0", public_wifi=True, environment="esp32-s3-handover",
                ota_password_required=False,
                size=len(blob), sha256=hashlib.sha256(blob).hexdigest())
    def metadata():
        (build / "firmware.json").write_text(json.dumps(info))
    def reject(version="v1.0.0"):
        metadata()
        try:
            package(version, build, Path(folder) / "bad")
        except ValueError:
            return
        raise AssertionError("Invalid release package accepted")
    metadata()
    asset = package("v1.0.0", build, Path(folder) / "release")
    assert asset.read_bytes() == blob and (asset.parent / "SHA256SUMS").exists()
    reject("v1.0.1")
    reject("../invalid")
    info["public_wifi"] = False; reject(); info["public_wifi"] = True
    info["ota_password_required"] = True; reject(); info["ota_password_required"] = False
    info["sha256"] = "0" * 64; reject()
    blob[12] = 0
    (build / "firmware.bin").write_bytes(blob)
    info["sha256"] = hashlib.sha256(blob).hexdigest(); reject()
print("Release packaging: matching version, public build, SHA-256, chip and asset: OK")
