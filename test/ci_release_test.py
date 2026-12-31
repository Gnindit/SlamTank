from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "scripts"))
from ci_release import release_context

for event in ("push", "pull_request", "workflow_dispatch"):
    assert release_context(event, {}) == {"version": "development", "publish": "false"}
release = {"action": "published", "release": {"tag_name": "v1.2.3", "draft": False, "prerelease": False}}
assert release_context("release", release) == {"version": "v1.2.3", "publish": "true"}
assert release_context("workflow_dispatch", {"inputs": {"release_tag": "v1.2.3"}}) == {"version": "v1.2.3", "publish": "true"}

def reject(event, payload):
    try:
        release_context(event, payload)
    except ValueError:
        return
    raise AssertionError("Unsafe/invalid release context accepted")

for tag in ("v1.0.0-rc1", "v01.0.0", "../../main", "v65536.0.0", "v1.0.0\nother=value", "$(id)"):
    reject("workflow_dispatch", {"inputs": {"release_tag": tag}})
for field in ("draft", "prerelease"):
    reject("release", {"action": "published", "release": {**release["release"], field: True}})
reject("release", {"action": "created", "release": release["release"]})
reject("release", {"action": "published", "release": {}})
reject("pull_request_target", {})
print("Release CI policy: stable tags, manual retry, no uploads on push/PR and rejected unsafe inputs: OK")
