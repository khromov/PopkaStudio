#!/usr/bin/env bash
# PopkaStudio installer for macOS and Linux. Everything goes into PopkaStudio's own folder (.venv, .tools) — nothing
# system-wide, no administrator password (on Linux: only to let you use the USB port, once).
#
#   curl -fsSL https://raw.githubusercontent.com/PopaSpinka/PopkaStudio/main/install.sh | bash
#   or, in a copy you cloned:  ./install.sh          (run it again any time to update: your own changes to its files
#                                                     come along — studio/keep.py; `popkastudio back` — the version before)
#
# It installs: uv (Python and its libraries numpy, Pillow, pyserial), arduino-cli and the ESP32 core 4.0.0 (to build
# and upload the firmware), the fonts, and the command `popkastudio`.
set -euo pipefail

REPO="https://github.com/PopaSpinka/PopkaStudio.git"
CORE="esp32:esp32@4.0.0"
ESP_URL="https://espressif.github.io/arduino-esp32/package_esp32_index.json"

say() { printf '\n\033[1m▸ %s\033[0m\n' "$*"; }
note() { printf '  %s\n' "$*"; }
die() { printf '\n\033[31m✗ %s\033[0m\n' "$*" >&2; exit 1; }

OS="$(uname -s)"
case "$OS" in
  Darwin | Linux) ;;
  *) die "PopkaStudio runs on macOS and Linux." ;;
esac
command -v curl >/dev/null || die "curl is needed (Linux: sudo apt install curl)."

# ---------- 1. The code: this folder (a clone), or a fresh copy in ~/PopkaStudio ----------
HERE="$(cd "$(dirname "${BASH_SOURCE[0]:-$0}")" 2>/dev/null && pwd || true)"
# Up to 1.1 the launcher was PopkaStudio/popkastudio, and on a Mac ./install.sh run twice turned it into a link to its
# own folder ("popkastudio" and "PopkaStudio" are one name there): put it back, so the update can go in.
repair() {
  git -C "$1" checkout -q -- PopkaStudio/popkastudio 2>/dev/null || true
}
# The newest version into $DIR, with the changes made there by hand: the new version's own studio/keep.py does it (and
# runs the new install.sh — this one then has nothing left to do). Not on a branch of someone's own, not without Python:
# there as git does it, or not at all.
update() {
  say "Updating PopkaStudio in $DIR"
  repair "$DIR"
  local py="$DIR/.venv/bin/python" new code=0
  [ -x "$py" ] || py="$(command -v python3 || true)"
  if ! git -C "$DIR" fetch origin main; then
    note "(not updated: can't reach GitHub — going on with the version here)"
  elif [ -n "$py" ] && [ "$(git -C "$DIR" rev-parse --abbrev-ref HEAD)" = main ] && git -C "$DIR" cat-file -e FETCH_HEAD:studio/keep.py 2>/dev/null; then
    new="$(mktemp -d)"
    git -C "$DIR" show FETCH_HEAD:studio/keep.py > "$new/keep.py"
    "$py" "$new/keep.py" update "$DIR" --fetched || code=$?
    rm -rf "$new"
    exit "$code"
  else
    git -C "$DIR" pull --ff-only || note "(not updated: $DIR has changes of its own — kept as it is)"
  fi
}
if [ -n "$HERE" ] && { [ -f "$HERE/studio/studio.py" ] || [ -f "$HERE/PopkaStudio/studio.py" ]; }; then
  DIR="$HERE"
else
  DIR="${POPKASTUDIO_DIR:-$HOME/PopkaStudio}"
  command -v git >/dev/null || die "git is needed. macOS: xcode-select --install · Linux: sudo apt install git"
  if [ ! -d "$DIR/.git" ]; then
    say "Downloading PopkaStudio into $DIR"
    git clone --depth 1 "$REPO" "$DIR"
    POPKASTUDIO_UPDATING=1
  fi
fi
# (POPKASTUDIO_UPDATING: the files are the new version's already — keep.py runs this for what they need)
if [ "${POPKASTUDIO_UPDATING:-}" != 1 ] && [ -d "$DIR/.git" ] && command -v git >/dev/null; then update; fi
cd "$DIR"
mkdir -p .tools/bin
export PATH="$DIR/.tools/bin:$PATH"

# ---------- 2. Python and its libraries (uv: its own Python, in .venv) ----------
if ! command -v uv >/dev/null; then
  say "Installing uv (a Python manager) into .tools/bin"
  curl -LsSf https://astral.sh/uv/install.sh | env UV_INSTALL_DIR="$DIR/.tools/bin" UV_NO_MODIFY_PATH=1 sh >/dev/null
fi
say "Python and its libraries"
uv venv --quiet --python 3.12 --allow-existing .venv
uv pip install --quiet --python .venv/bin/python numpy pillow pyserial
PY="$DIR/.venv/bin/python"

# ---------- 3. arduino-cli and the ESP32 core (Load: build and upload the firmware) ----------
if ! command -v arduino-cli >/dev/null; then
  say "Installing arduino-cli into .tools/bin"
  curl -fsSL https://raw.githubusercontent.com/arduino/arduino-cli/master/install.sh | BINDIR="$DIR/.tools/bin" sh >/dev/null
fi
CLI="$(command -v arduino-cli)"
if ! "$CLI" core list 2>/dev/null | grep -Eq '^esp32:esp32 +4\.0\.0 '; then
  say "The ESP32 tools — the longest step (1.5–3 GB, 5–20 minutes)"
  "$CLI" core update-index --additional-urls "$ESP_URL"
  "$CLI" core install "$CORE" --additional-urls "$ESP_URL"
fi

# ---------- 4. The fonts (Google Sans Flex, Font Awesome Free: from their own repositories) ----------
say "Fonts"
"$PY" - <<'EOF'
import sys
sys.path.insert(0, "tools")
import halo_assets as h
for name in ("GoogleSansFlex.ttf", "fa-solid-900.ttf", "Nunito.ttf"):
    h.font_path(name)
EOF

# ---------- 5. Linux: the USB port (the board is /dev/ttyACM…, its group is dialout or uucp) ----------
RELOGIN=""
USER="${USER:-$(id -un)}"  # (not set in a container)
if [ "$OS" = Linux ]; then
  GROUP=dialout
  getent group dialout >/dev/null || GROUP=uucp
  if getent group "$GROUP" >/dev/null && ! id -nG "$USER" | tr ' ' '\n' | grep -qx "$GROUP"; then
    say "USB access: adding you to the '$GROUP' group (asks for your password once)"
    if sudo usermod -aG "$GROUP" "$USER"; then
      RELOGIN=1
    else
      note "Not done — run later: sudo usermod -aG $GROUP $USER"
    fi
  fi
fi

# ---------- 6. The command `popkastudio` (and a menu entry on Linux) ----------
# The launcher is bin/popkastudio: next to install.sh it would be the folder PopkaStudio/ on a Mac (same name there).
RUN="$DIR/bin/popkastudio"
[ -f "$RUN" ] || die "$RUN is missing — the update did not go in (see above). Run this installer again."
if [ -L "$DIR/PopkaStudio/popkastudio" ]; then rm -f "$DIR/PopkaStudio/popkastudio"; fi  # (left by installers ≤ 1.1)
chmod +x "$RUN"
mkdir -p "$HOME/.local/bin"
ln -sfn "$RUN" "$HOME/.local/bin/popkastudio"  # (-n: replace an old link, never follow it into a folder)
[ -x "$HOME/.local/bin/popkastudio" ] && [ -f "$HOME/.local/bin/popkastudio" ] ||
  die "$HOME/.local/bin/popkastudio does not lead to the launcher."
if [ "$OS" = Linux ]; then
  mkdir -p "$HOME/.local/share/applications"
  cat > "$HOME/.local/share/applications/popkastudio.desktop" <<EOF
[Desktop Entry]
Type=Application
Name=PopkaStudio
Comment=Watch screens for ESP32 boards
Exec="$RUN"
Icon=$DIR/studio/app/icon.png
Terminal=false
Categories=Development;
EOF
fi

say "PopkaStudio is ready"
case ":$PATH:" in
  *":$HOME/.local/bin:"*) note "Start it:  popkastudio" ;;
  *) note "Start it:  $RUN      (or add ~/.local/bin to your PATH and type popkastudio)" ;;
esac
note "It opens http://localhost:8466 in your browser. Connect the board with a USB-C cable and press Load."
[ -n "$RELOGIN" ] && note "Linux: log out and back in once, so the board's USB port opens for you."
exit 0
