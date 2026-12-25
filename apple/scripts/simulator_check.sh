#!/usr/bin/env bash
# Runs the app in an iOS simulator: takes screenshots, checks that it draws and that walking works,
# and compares its pictures with the software renderer's.
# usage: simulator_check.sh APP_BUNDLE REFERENCE_DIR OUT_DIR
set -euo pipefail
app=$1 refs=$2 out=$3
here=$(cd "$(dirname "$0")" && pwd)
bundle=com.chihuahua2.rage
mkdir -p "$out"

udid=${SIMULATOR_UDID:-$(xcrun simctl list devices available -j | python3 -c '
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
print(best[1])')}
xcrun simctl list devices | grep "$udid"
xcrun simctl bootstatus "$udid" -b
trap 'xcrun simctl shutdown "$udid" || true' EXIT
xcrun simctl install "$udid" "$app"
docs=$(xcrun simctl get_app_container "$udid" $bundle data)/Documents

launch() {
  xcrun simctl terminate "$udid" $bundle 2>/dev/null || true
  rm -f "$docs/status.json" "$docs/capture.png"
  xcrun simctl launch "$udid" $bundle -RageStatus YES "$@"
}
wait_for() {  # wait_for FILE SECONDS
  for _ in $(seq "$2"); do [ -s "$1" ] && return 0; sleep 1; done
  echo "timed out waiting for $1"
  xcrun simctl spawn "$udid" log show --last 3m --style compact --predicate 'process == "Rage"' | tail -60 || true
  find ~/Library/Logs/DiagnosticReports -name 'Rage*' -exec head -c 6000 {} \; || true
  exit 1
}
screenshot() {
  xcrun simctl io "$udid" screenshot "$out/$1.png"
  # The simulator hands over the portrait panel; turn it the way the app is held.
  local w h
  w=$(sips -g pixelWidth "$out/$1.png" | awk '/pixelWidth/ {print $2}')
  h=$(sips -g pixelHeight "$out/$1.png" | awk '/pixelHeight/ {print $2}')
  if [ "$h" -gt "$w" ]; then sips -r 270 "$out/$1.png" >/dev/null; fi
}
check() {  # check PYTHON_EXPRESSION, with the status as s
  python3 - "$docs/status.json" "$1" <<'PY'
import json, sys
s = json.load(open(sys.argv[1]))
print(json.dumps(s))
if not eval(sys.argv[2], {"s": s}):
    sys.exit("status check failed: " + sys.argv[2])
PY
}

echo "== no game folder: instructions"
launch
wait_for "$docs/status.json" 90
sleep 4
screenshot instructions
check 's["panel"] and not s["folderFound"] and s["frames"] > 10 and not s["gpuError"]'

echo "== with a Rage folder"
mkdir -p "$docs/Rage/base"
launch
wait_for "$docs/status.json" 60
sleep 4
screenshot folder-found
check 's["panel"] and s["folderFound"]'
rm -rf "$docs/Rage"

echo "== walking through the test level"
launch -RageAutoStart YES -RageWalk 4.5
wait_for "$docs/status.json" 60
sleep 10
screenshot test-level
check 's["level"] == "Test level" and s["grounded"] and s["feet"][0] > 10 and s["drawsVisible"] > 3 and not s["gpuError"]'
cp "$docs/status.json" "$out/status.json"

compare() {  # compare NAME POSE LABEL [ARGS...]
  local name=$1 pose=$2 label=$3
  shift 3
  launch -RageAutoStart YES -RageCapture YES -RagePose "$pose" "$@"
  wait_for "$docs/capture.png" 60
  wait_for "$docs/status.json" 10
  cp "$docs/capture.png" "$out/capture-$label.png"
  python3 "$here/compare_images.py" "$refs/$name.png" "$out/capture-$label.png" "$out/diff-$label.png"
}
echo "== comparing with the software renderer"
while read -r name pos yaw pitch <&3; do
  compare "$name" "$pos,$yaw,$pitch" "$name"
  check 'not s["gpuError"]'
  if [ "$name" = yard ]; then
    sleep 2
    screenshot test-level-yard
    # Most iPhones cannot sample BC textures, so the expanding path must look the same.
    compare "$name" "$pos,$yaw,$pitch" "$name-expanded-bc" -RageExpandBC YES
    check 'not s["nativeBC"] and not s["gpuError"]'
  fi
done 3< <(grep -v '^#' "$here/poses.txt")
