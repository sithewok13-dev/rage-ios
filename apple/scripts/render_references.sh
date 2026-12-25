#!/usr/bin/env bash
# usage: render_references.sh RAGE_PREVIEW OUT_DIR - what the app's captures should look like.
set -euo pipefail
mkdir -p "$2"
grep -v '^#' "$(dirname "$0")/poses.txt" | while read -r name pos yaw pitch extra; do
  "$1" --size 640x360 --supersample 4 --pos "$pos" --yaw "$yaw" --pitch "$pitch" ${extra:+--$extra} --out "$2/$name.png"
done
