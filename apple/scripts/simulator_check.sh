#!/usr/bin/env bash
# Runs the app in an iOS simulator: takes screenshots, checks that it draws and that walking works,
# and compares its pictures with the software renderer's.
# usage: simulator_check.sh APP_BUNDLE REFERENCE_DIR OUT_DIR
set -euo pipefail
app=$1 refs=$2 out=$3
here=$(cd "$(dirname "$0")" && pwd)
bundle=com.chihuahua2.rage
mkdir -p "$out"

udid=${SIMULATOR_UDID:-$("$here/pick_simulator.sh")}
xcrun simctl list devices | grep "$udid"
xcrun simctl bootstatus "$udid" -b
trap 'xcrun simctl shutdown "$udid" || true' EXIT
xcrun simctl install "$udid" "$app"
docs=$(xcrun simctl get_app_container "$udid" $bundle data)/Documents

launch() {
  xcrun simctl terminate "$udid" $bundle 2>/dev/null || true
  rm -f "$docs/status.json" "$docs/capture.png"
  pid=
  local said
  said=$(xcrun simctl launch "$udid" $bundle -RageStatus YES "$@") || { echo "$said"; return 1; }
  echo "$said"
  pid=${said##* }
}
# Until the app has ended by itself; the next start would end it in the middle of what it writes.
gone() {
  for _ in $(seq 30); do kill -0 "$pid" 2>/dev/null || return 0; sleep 1; done
  echo "it is still running"
}
wait_for() {  # wait_for FILE SECONDS
  for _ in $(seq "$2"); do [ -s "$1" ] && return 0; sleep 1; done
  echo "timed out waiting for $1"
  echo "-- what the app says itself:"
  cat "$docs/Rage log.txt" || true
  screenshot timed-out || true
  xcrun simctl spawn "$udid" log show --last 3m --style compact --predicate 'process == "Rage"' | tail -60 || true
  find ~/Library/Logs/DiagnosticReports -name 'Rage*' -exec head -c 6000 {} \; || true
  exit 1
}
screenshot() {
  xcrun simctl io "$udid" screenshot "$out/$1.png"
  "$here/upright.sh" "$out/$1.png"
}
# The machine may be slow, and the app writes its status anew twice a second: so there is time for it to come true. An error
# of the GPU fails at once, where it counts.
check() {  # check PYTHON_EXPRESSION, with the status as s
  python3 - "$docs/status.json" "$1" <<'PY'
import json, sys, time
end = time.time() + 40
while True:
    s = json.load(open(sys.argv[1]))
    good = eval(sys.argv[2], {"s": s})
    if good or time.time() > end or (s.get("gpuError") and "gpuError" in sys.argv[2]):
        break
    time.sleep(0.5)
print(json.dumps(s))
if not good:
    sys.exit("status check failed: " + sys.argv[2])
PY
}
logged() {  # logged TEXT
  for _ in $(seq 40); do grep "$1" "$log" && return 0; sleep 1; done
  echo "the log does not say: $1"
  return 1
}

echo "== no game folder: instructions"
launch
wait_for "$docs/status.json" 90
sleep 4
screenshot instructions
check 's["panel"] and not s["folderFound"] and s["frames"] > 10 and not s["gpuError"]'

echo "== drawing in one pass does not work here, and two passes take over by themselves"
log="$docs/Rage log.txt"
check 's["twoPasses"] and s["onePassFailure"]'
logged "Drawing: trying one pass"
logged "Drawing: one pass does not work here"

echo "== with a Rage folder"
mkdir -p "$docs/Rage/base"
launch
wait_for "$docs/status.json" 60
sleep 4
screenshot folder-found
check 's["panel"] and s["folderFound"] and s["twoPasses"]'
logged "Drawing: two passes, as one did not work before"
rm -rf "$docs/Rage"

echo "== walking through the test level"
launch -RageAutoStart YES -RageWalk 4.5
wait_for "$docs/status.json" 60
sleep 10
screenshot test-level
check 's["level"] == "Test level" and s["grounded"] and s["feet"][0] > 10 and s["drawsVisible"] > 3 and not s["gpuError"]'
cp "$docs/status.json" "$out/status.json"

echo "== the first frame fails, and the picture is still right"
read -r name pos yaw pitch extra < <(grep -v '^#' "$here/poses.txt")
launch -RageAutoStart YES -RageTestDrawing fail -RageCapture YES -RagePose "$pos,$yaw,$pitch" $([ "$extra" = effects ] && echo "-RageEffects YES") $([ "$extra" = screen ] && echo "-RageScreen YES") $([ "$extra" = blasts ] && echo "-RageBlasts YES") $([ "$extra" = air ] && echo "-RageAir YES")
wait_for "$docs/capture.png" 60
wait_for "$docs/status.json" 10
check 's["twoPasses"] and "first frame" in s["onePassFailure"] and s["frames"] > 0 and not s["gpuError"]'
logged "does not work here (the first frame failed"
cp "$docs/capture.png" "$out/capture-switched.png"
python3 "$here/compare_images.py" "$refs/$name.png" "$out/capture-switched.png" "$out/diff-switched.png"

echo "== a later frame fails: two passes from the next start on"
launch -RageAutoStart YES -RageTestDrawing late
wait_for "$docs/status.json" 60
sleep 4
check 'not s["twoPasses"] and s["frames"] > 10 and not s["gpuError"]'
logged "an error in one pass, after it had worked"
launch
wait_for "$docs/status.json" 60
check 's["twoPasses"]'
logged "Drawing: two passes, as one did not work before"

echo "== the app ends while one pass is tried"
# On a slow machine it takes a while to get that far, and the next start would end it before.
tries() { grep -c "Drawing: trying one pass" "$log" || true; }
before=$(tries)
launch -RageTestDrawing die || true
for _ in $(seq 60); do [ "$(tries)" -gt "$before" ] && break; sleep 1; done
[ "$(tries)" -gt "$before" ] || { echo "it was never tried"; exit 1; }
gone
launch
wait_for "$docs/status.json" 60
check 's["twoPasses"]'
logged "the app ended while it was tried"

echo "== the log tells of a crash"
for how in signal exception; do
  launch -RageAutoStart YES -RageTestCrash $how
  for _ in $(seq 60); do grep -q -E 'CRASH|!! ERROR' "$log" && break; sleep 1; done
  gone
  launch
  wait_for "$docs/status.json" 60
  sleep 3
  if [ $how = signal ]; then
    screenshot after-crash
    check '"crashed (SIG" in s["lastEnd"] and "Test level" in s["lastEnd"]'
    grep -q 'CRASH .* at address 0x10' "$log"
  else
    check '"TestException" in s["lastEnd"]'
  fi
  cp "$log" "$out/log-$how.txt"
  rm "$log"
done
cat "$out"/log-*.txt

if [ -n "${PLAYABLE:-}" ]; then
  echo "== the made-up level twenty times: the memory in use does not climb"
  mkdir -p "$docs/again"
  (
    docs="$docs/again"
    launch -RageTestGame "$PLAYABLE" -RageTestDocuments "$docs" -RageTestLoads 20
    wait_for "$docs/status.json" 60
    for _ in $(seq 100); do
      python3 -c 'import json, sys; sys.exit(len(json.load(open(sys.argv[1]))["loads"]) < 20)' "$docs/status.json" && break
      sleep 1
    done
    # The first ones fill what is kept on purpose. After that ten more may make a difference of 10 MB, no more.
    check 'len(s["loads"]) == 20 and s["level"] != "Test level" and sum(s["loads"][15:]) / 5 - sum(s["loads"][5:10]) / 5 < 10 and not s["gpuError"]'
  )
  xcrun simctl terminate "$udid" $bundle || true
  rm -rf "$docs/again"
fi

echo "== comparing with the software renderer"
while read -r name pos yaw pitch extra <&3; do
  launch -RageAutoStart YES -RageCapture YES -RagePose "$pos,$yaw,$pitch" $([ "$extra" = effects ] && echo "-RageEffects YES") $([ "$extra" = screen ] && echo "-RageScreen YES") $([ "$extra" = blasts ] && echo "-RageBlasts YES") $([ "$extra" = air ] && echo "-RageAir YES")
  wait_for "$docs/capture.png" 60
  wait_for "$docs/status.json" 10
  check 's["frames"] > 0 and not s["gpuError"]'
  cp "$docs/capture.png" "$out/capture-$name.png"
  python3 "$here/compare_images.py" "$refs/$name.png" "$out/capture-$name.png" "$out/diff-$name.png"
  if [ "$name" = yard ]; then sleep 2; screenshot test-level-yard; fi
done 3< <(grep -v '^#' "$here/poses.txt")
