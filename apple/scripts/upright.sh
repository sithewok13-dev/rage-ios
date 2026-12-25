#!/usr/bin/env bash
# Simulator screenshots show the portrait panel; turn them the way the app is held.
# usage: upright.sh FILE...
set -euo pipefail
for f in "$@"; do
  w=$(sips -g pixelWidth "$f" | awk '/pixelWidth/ {print $2}')
  h=$(sips -g pixelHeight "$f" | awk '/pixelHeight/ {print $2}')
  if [ "$h" -gt "$w" ]; then sips -r 270 "$f" >/dev/null; fi
done
