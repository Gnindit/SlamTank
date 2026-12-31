import gzip
import json
from pathlib import Path
import re
import sys
import tempfile
import runpy
import contextlib
import io
from types import SimpleNamespace
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "scripts"))
from ota_tools import ASSETS, generate_assets, generate_secrets, read_secrets, read_password_required, flash_size

root = Path(__file__).resolve().parents[1]
encoded = generate_assets(root / "data")
for symbol, filename in ASSETS:
    values = re.search(r"\b" + symbol + r"\[\] PROGMEM = \{(.*?)\};", encoded, re.S)[1]
    compressed = bytes(int(v) for v in values.replace("\n", "").split(",") if v)
    assert gzip.decompress(compressed) == (root / "data" / filename).read_bytes()
assert encoded == generate_assets(root / "data")
with tempfile.TemporaryDirectory() as folder:
    path = Path(folder) / "ota_secrets.json"
    assert read_secrets(path) is None
    assert 'arduino_password[] = ""' in generate_secrets(None)
    data = dict(arduino_password="x" * 20, web_user="admin", web_password='abc"\\' * 4, upload_host="slam-tank.local")
    path.write_text(json.dumps(data))
    assert read_secrets(path) == data
    assert json.dumps(data["web_password"]) in generate_secrets(data)
    data["arduino_password"] = "a"
    data["web_password"] = "b"
    path.write_text(json.dumps(data))
    assert read_secrets(path) == data  # No minimum length policy beyond nonempty.
    data["arduino_password"] = ""
    path.write_text(json.dumps(data))
    try:
        read_secrets(path)
        raise AssertionError("Empty OTA password was accepted")
    except ValueError:
        pass
    assert read_secrets(path, False)["arduino_password"] == ""
    path.unlink()
    assert read_secrets(path, False) is None
assert flash_size("Detected flash size: 16MB") == 0x1000000
assert flash_size("Detected flash size: 8MB") == 0x800000
assert flash_size("No device") is None

# Execute upload setup against a fake SCons environment: never contact hardware.
class FakeEnv(dict):
    def __init__(self, folder, protocol):
        super().__init__(UPLOADERFLAGS=["--debug", "--progress", "-i", "$UPLOAD_PORT"])
        self.folder, self.protocol, self.actions = folder, protocol, {}
    def subst(self, text):
        return {"$PROJECT_DIR": str(self.folder), "$UPLOAD_PROTOCOL": self.protocol,
                "$PYTHONEXE": sys.executable, "$UPLOAD_PORT": "/test/serial"}[text]
    def Replace(self, **kwargs):
        self.update(kwargs)
    def Append(self, **kwargs):
        for key, value in kwargs.items():
            self.setdefault(key, []).extend(value)
    def AddPreAction(self, name, action):
        self.actions[name] = action
    def AutodetectUploadPort(self):
        pass
    def PioPlatform(self):
        return SimpleNamespace(get_package_dir=lambda name: str(self.folder))

with tempfile.TemporaryDirectory() as folder:
    folder = Path(folder)
    data = dict(arduino_password="test-password-123456", web_user="admin", web_password="web-password-123456", upload_host="tank.local")
    (folder / "ota_secrets.json").write_text(json.dumps(data))
    (folder / "include").mkdir()
    config = folder / "include/config.h"
    config.write_text("constexpr bool otaPasswordRequired = true; // false = no password\n")
    assert read_password_required(config)
    for protocol in ("espota", "esptool"):
        env = FakeEnv(folder, protocol)
        with patch("subprocess.run") as command:
            runpy.run_path(str(root / "scripts/ota_upload.py"), init_globals={"env": env, "Import": lambda name: None})
            command.assert_not_called()  # A build cannot reset or write the device.
            if protocol == "espota":
                assert "--auth=" + data["arduino_password"] in env["UPLOADERFLAGS"]
                assert "--debug" not in env["UPLOADERFLAGS"]
                assert env["UPLOAD_PORT"] == "tank.local"
                env.actions["upload"](None, None, env)
            else:
                command.return_value = SimpleNamespace(returncode=0, stdout="Detected flash size: 8MB", stderr="")
                try:
                    env.actions["upload"](None, None, env)
                    raise AssertionError("8 MiB hardware was accepted")
                except RuntimeError:
                    pass
                command.return_value.stdout = "Detected flash size: 16MB"
                with contextlib.redirect_stdout(io.StringIO()):
                    env.actions["upload"](None, None, env)
            for name in ("uploadfs", "uploadfsota"):
                try:
                    env.actions[name](None, None, env)
                    raise AssertionError("Filesystem upload was accepted")
                except RuntimeError:
                    pass
    config.write_text("constexpr bool otaPasswordRequired = false;\n")
    assert not read_password_required(config)
    for secrets_present in (True, False):
        if not secrets_present:
            (folder / "ota_secrets.json").unlink()
        env = FakeEnv(folder, "espota")
        runpy.run_path(str(root / "scripts/ota_upload.py"), init_globals={"env": env, "Import": lambda name: None})
        assert not any(flag.startswith("--auth") for flag in env["UPLOADERFLAGS"])
        env.actions["upload"](None, None, env)
print("Embedded UI equality, deterministic generation, secrets, uploader auth modes, flash and FS guards: OK")
