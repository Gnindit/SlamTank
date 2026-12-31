"""Upload-only guards. Never runs a device command during a build."""
Import("env")
from pathlib import Path
import subprocess
import sys
sys.path.insert(0, str(Path(env.subst("$PROJECT_DIR")) / "scripts"))
from ota_tools import read_secrets, read_password_required, flash_size
root = Path(env.subst("$PROJECT_DIR"))
password_required = read_password_required(root / "include/config.h")
secrets = read_secrets(root / "ota_secrets.json", password_required)

if env.subst("$UPLOAD_PROTOCOL") == "espota":
    if secrets:
        env.Replace(UPLOAD_PORT=secrets["upload_host"])
    # PlatformIO's default --debug prints every option, including the secret.
    env.Replace(UPLOADERFLAGS=[flag for flag in env["UPLOADERFLAGS"] if flag != "--debug"])
    if password_required and secrets:
        env.Append(UPLOADERFLAGS=["--auth=" + secrets["arduino_password"]])

    def require_secrets(target, source, env):
        if password_required and not secrets:
            raise RuntimeError("OTA disabled: configure ignored ota_secrets.json first")
    env.AddPreAction("upload", require_secrets)
else:
    def check_flash(target, source, env):
        env.AutodetectUploadPort()
        esptool = Path(env.PioPlatform().get_package_dir("tool-esptoolpy")) / "esptool.py"
        result = subprocess.run([env.subst("$PYTHONEXE"), str(esptool), "--chip", "esp32s3",
                                 "--port", env.subst("$UPLOAD_PORT"), "flash_id"],
                                capture_output=True, text=True, timeout=45)
        if result.returncode or flash_size(result.stdout) != 16 * 1024 * 1024:
            raise RuntimeError("USB upload stopped: could not verify 16 MiB physical flash.\n"
                               + result.stdout + result.stderr)
        print("Physical flash verified: 16 MiB (read-only flash_id).")
    env.AddPreAction("upload", check_flash)

# A filesystem image overwrites tank history; there is no OTA FS update path.
def block_fs_upload(target, source, env):
    raise RuntimeError("uploadfs blocked: it overwrites tank history. UI is embedded in firmware.")
env.AddPreAction("uploadfs", block_fs_upload)
env.AddPreAction("uploadfsota", block_fs_upload)
