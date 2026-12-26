#!/usr/bin/env bash
# Prints the id of an available simulator with the newest iOS.
# usage: pick_simulator.sh [iPhone|iPad]
set -euo pipefail
xcrun simctl list devices available -j | KIND="${1:-iPhone}" python3 -c '
import json, os, sys
best = None
for runtime, devices in json.load(sys.stdin)["devices"].items():
    if ".iOS-" not in runtime:
        continue
    version = tuple(int(x) for x in runtime.split(".iOS-")[1].split("-"))
    for d in devices:
        if d["name"].startswith(os.environ["KIND"]):
            key = (version, "Pro" in d["name"] and "Max" not in d["name"], d["name"])
            if best is None or key > best[0]:
                best = (key, d["udid"])
print(best[1])'
