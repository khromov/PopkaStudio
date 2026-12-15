#!/bin/bash
# rave_build.sh SKETCH [PORT] [--no-flash] — build one of the standalone lib/Halo sketches (firmware/PharmacyRave,
# firmware/MicEQ) for the Waveshare ESP32-S3-Touch-AMOLED-1.43C with the studio's own settings for that board
# (boards/amoled143c: its fqbn, -DHALO_BOARD_AMOLED143C, its partition table) and flash it over USB.
#   tools/rave_build.sh PharmacyRave                 (the port: /dev/cu.usbmodem101 unless given)
# The studio's Load puts PopkaStudio's own firmware back.
set -eo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
NAME="$(basename "${1:?which sketch: PharmacyRave or MicEQ}")"; SK="$ROOT/firmware/$NAME"
PORT="${2:-/dev/cu.usbmodem101}"; [ "$PORT" = "--no-flash" ] && PORT=/dev/cu.usbmodem101
FQBN="esp32:esp32:esp32s3:FlashSize=8M,PSRAM=opi,FlashMode=qio,PartitionScheme=default_8MB,USBMode=hwcdc,CDCOnBoot=cdc,UploadSpeed=921600"
OUT="$ROOT/build/$NAME"; LOG="$OUT.log"; mkdir -p "$OUT"
[ -f "$SK/$NAME.ino" ] || { echo "no sketch $SK/$NAME.ino"; exit 1; }
arduino-cli compile --fqbn "$FQBN" \
  --build-property "compiler.cpp.extra_flags=-DHALO_BOARD_AMOLED143C" --build-property "compiler.c.extra_flags=-DHALO_BOARD_AMOLED143C" \
  --build-property "recipe.hooks.prebuild.9.pattern=/bin/cp -f \"$ROOT/boards/amoled143c/partitions.csv\" \"{build.path}/partitions.csv\"" \
  --build-property "upload.maximum_size=5242880" \
  --libraries "$ROOT/lib" --build-path "$OUT" "$SK" > "$LOG" 2>&1 || { grep -E "$NAME.ino.*error" -A3 "$LOG" | head -40; tail -5 "$LOG"; exit 1; }
grep -E "^Sketch uses|^Global" "$LOG"
case " $* " in *" --no-flash "*) exit 0 ;; esac
arduino-cli upload -p "$PORT" --fqbn "$FQBN" --input-dir "$OUT"
