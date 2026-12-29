#!/usr/bin/env bash
# Makes a simulator with the newest iOS, or for "oldest" with the oldest that is installed, and prints its id.
# usage: make_simulator.sh small|large|tablet|oldest
set -euo pipefail
{ xcrun simctl list runtimes available -j; xcrun simctl list devicetypes -j; } | python3 -c '
import json, sys
text, at, parts = sys.stdin.read(), 0, []
while at < len(text.rstrip()):
    part, end = json.JSONDecoder().raw_decode(text, at)
    parts.append(part)
    at = end + (len(text[end:]) - len(text[end:].lstrip()))
runtimes = [r for r in parts[0]["runtimes"] if ".iOS-" in r["identifier"]]
runtime = (min if sys.argv[1] == "oldest" else max)(runtimes, key=lambda r: tuple(int(x) for x in r["version"].split(".")))
# The first of these that this iOS still runs on; the last word is what any of the kind has in its name.
wanted = {"small": ["iPhone SE (3rd generation)", "iPhone 13 mini", "iPhone 17e", "iPhone 16e", "iPhone"],
          "large": ["iPhone 17 Pro Max", "iPhone 16 Pro Max", "iPhone 15 Pro Max", "Max"],
          "tablet": ["iPad Pro 13-inch (M4)", "iPad Air 13-inch (M2)", "iPad"],
          "oldest": ["iPhone SE (1st generation)", "iPhone 8", "iPhone SE (2nd generation)", "iPhone XR", "iPhone"]}[sys.argv[1]]
types = [t["name"] for t in runtime.get("supportedDeviceTypes", [])] or [t["name"] for t in parts[1]["devicetypes"]]
name = next(n for w in wanted for n in types if n == w or (w == wanted[-1] and w in n))
print(name)
print(runtime["identifier"])
' "$1" | { read -r name; read -r runtime; echo "$1: $name, $runtime" >&2; xcrun simctl create "look-$1" "$name" "$runtime"; }
