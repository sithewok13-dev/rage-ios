#!/usr/bin/env bash
# Prints the id of an available iPhone simulator with the newest iOS.
set -euo pipefail
xcrun simctl list devices available -j | python3 -c '
import json, sys
best = None
for runtime, devices in json.load(sys.stdin)["devices"].items():
    if ".iOS-" not in runtime:
        continue
    version = tuple(int(x) for x in runtime.split(".iOS-")[1].split("-"))
    for d in devices:
        if d["name"].startswith("iPhone"):
            key = (version, "Pro" in d["name"] and "Max" not in d["name"], d["name"])
            if best is None or key > best[0]:
                best = (key, d["udid"])
print(best[1])'
