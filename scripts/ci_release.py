"""Select a version and publication policy from a GitHub Actions event."""
import json
import os
from pathlib import Path
import re


def release_context(event_name, event):
    tag = ""
    if event_name == "release":
        release = event.get("release", {})
        if event.get("action") != "published" or release.get("draft") is not False or release.get("prerelease") is not False:
            raise ValueError("Only published stable releases may upload firmware")
        tag = release.get("tag_name", "")
        if not tag:
            raise ValueError("Release tag is missing")
    elif event_name == "workflow_dispatch":
        tag = event.get("inputs", {}).get("release_tag", "")
    elif event_name not in ("push", "pull_request"):
        raise ValueError("Unsupported workflow event")
    if tag:
        if not isinstance(tag, str) or not re.fullmatch(r"v?(0|[1-9][0-9]{0,4})\.(0|[1-9][0-9]{0,4})\.(0|[1-9][0-9]{0,4})", tag):
            raise ValueError("Use a stable release tag such as v1.0.0")
        if any(int(part) > 65535 for part in tag.lstrip("v").split(".")):
            raise ValueError("Release version components must be in the range 0-65535")
    return {"version": tag or "development", "publish": "true" if tag else "false"}


if __name__ == "__main__":
    event = json.loads(Path(os.environ["GITHUB_EVENT_PATH"]).read_text())
    values = release_context(os.environ["GITHUB_EVENT_NAME"], event)
    with Path(os.environ["GITHUB_OUTPUT"]).open("a") as output:
        for key, value in values.items():
            output.write(f"{key}={value}\n")
    print("Firmware version:", values["version"])
    print("Attach to existing release:", values["publish"])
