#!/bin/bash
# rave_build.sh SKETCH [PORT] [--no-flash] [--solo SCENE] — build one of the standalone lib/Halo sketches
# (firmware/PharmacyRave, firmware/MicEQ) for the Waveshare ESP32-S3-Touch-AMOLED-1.43C with the studio's own settings
# for that board (boards/amoled143c: its fqbn, -DHALO_BOARD_AMOLED143C, its partition table) and flash it over USB.
#   tools/rave_build.sh PharmacyRave                      (the port: /dev/cu.usbmodem101 unless given)
#   tools/rave_build.sh PharmacyRave --no-flash --solo dna  (that scene alone — a quick compile check; own build folder)
# The studio's Load puts PopkaStudio's own firmware back.
set -eo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
NAME="$(basename "${1:?which sketch: PharmacyRave or MicEQ}")"; shift; SK="$ROOT/firmware/$NAME"
PORT=/dev/cu.usbmodem101; FLASH=1; SOLO=""
while [ $# -gt 0 ]; do
  case "$1" in
    --no-flash) FLASH=0 ;;
    --solo) SOLO="$2"; shift ;;
    *) PORT="$1" ;;
  esac
  shift
done
FLAGS="-DHALO_BOARD_AMOLED143C"
if [ -n "$SOLO" ]; then
  ID=$(grep -E "^#define RAVE_ID_$(echo "$SOLO" | tr a-z A-Z) " "$SK/scenes.h" | awk '{print $3}')
  [ -n "$ID" ] || { echo "no scene '$SOLO' in scenes.h"; exit 1; }
  FLAGS="$FLAGS -DRAVE_SOLO=$ID"
fi
FQBN="esp32:esp32:esp32s3:FlashSize=8M,PSRAM=opi,FlashMode=qio,PartitionScheme=default_8MB,USBMode=hwcdc,CDCOnBoot=cdc,UploadSpeed=921600"
OUT="$ROOT/build/$NAME${SOLO:+-$SOLO}"; LOG="$OUT.log"; mkdir -p "$OUT"
[ -f "$SK/$NAME.ino" ] || { echo "no sketch $SK/$NAME.ino"; exit 1; }
arduino-cli compile --fqbn "$FQBN" \
  --build-property "compiler.cpp.extra_flags=$FLAGS" --build-property "compiler.c.extra_flags=$FLAGS" \
  --build-property "recipe.hooks.prebuild.9.pattern=/bin/cp -f \"$ROOT/boards/amoled143c/partitions.csv\" \"{build.path}/partitions.csv\"" \
  --build-property "upload.maximum_size=5242880" \
  --libraries "$ROOT/lib" --build-path "$OUT" "$SK" > "$LOG" 2>&1 || {
    grep -E "(error|Error)" -A3 "$LOG" | grep -v "^--$" | head -40; tail -3 "$LOG"; echo "(full log: $LOG)"; exit 1; }
grep -E "PharmacyRave/[a-z_]+\.(h|ino):[0-9]+:[0-9]+: warning" -A2 "$LOG" | head -20 || true
grep -E "^Sketch uses|^Global" "$LOG"
[ "$FLASH" = 1 ] || exit 0
[ -z "$SOLO" ] || { echo "(a --solo build is a check only: not flashed)"; exit 0; }
arduino-cli upload -p "$PORT" --fqbn "$FQBN" --input-dir "$OUT"
