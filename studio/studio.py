"""PopkaStudio — the editor of Halo watch screens, in the browser; this is its helper on the Mac.

Run:   python3 studio/studio.py      (after ./install.sh: popkastudio, i.e. bin/popkastudio — it starts this and opens the page)
then open http://localhost:8466.

The page does the editing; it shows the screen with the board's own code built for the browser (engine/build.sh),
so it needs this helper only for what a browser can't do:
  * fonts and icons — made by tools/halo_assets.py (and tools/gen_icons.py for the weather icons), the
    same code that makes them for the board, so the page gets exactly the board's pixels;
  * the board: the list of connected boards, and Load — the project becomes the PopkaWatch sketch
    (firmware/PopkaWatch with its own layers.h and halo.conf, in build/PopkaStudio/PopkaWatch), arduino-cli compiles
    and uploads it;
  * the projects — a file each in projects/ (main.json, …) with its picture for the start window (main.png), so the
    work stays when the page is closed.

Other runs:
  studio.py --template   rewrite firmware/PopkaWatch's layers.h, assets and src from the default project (HaloWatch's
                         face) — after a change to what the generator writes
  studio.py --build      only build the page's engine (web/build/PopkaWatch.*)
  studio.py --port N     listen on port N instead of 8466 (--projects DIR: the projects from another folder)
"""
import contextlib
import datetime
import glob
import http.server
import importlib.util
import io
import json
import os
import re
import shlex
import shutil
import socket
import socketserver
import struct
import subprocess
import sys
import tempfile
import threading
import time
import unicodedata
import urllib.parse
import urllib.request
import zlib

import numpy as np

sys.dont_write_bytecode = True  # no __pycache__ next to tools/halo_assets.py and gen_icons.py
HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
PY = sys.executable
FIRMWARE = os.path.join(ROOT, "firmware/PopkaWatch")
WEB = os.path.join(HERE, "web")
ENGINE_OUT = os.path.join(WEB, "build")
BUILD = os.path.join(ROOT, "build/PopkaStudio")
SKETCH = os.path.join(BUILD, "PopkaWatch")  # what "Flash" compiles: firmware/PopkaWatch + the project's layers
PREVIEW = os.path.join(BUILD, "preview")      # halo_assets.py's previews of the fonts the page asked for
PROJECTS = os.path.join(ROOT, "projects")
PORT = 8466
WINDOWS = os.name == "nt"  # (Windows: COM ports, .exe tools, install.ps1 — the rest is the same everywhere)
TERMINAL = "PowerShell" if WINDOWS else "Terminal"  # (where the update's command goes when Update can't)
if WINDOWS:  # (the console's code page can't print "—" or "…": the log goes out as UTF-8, never a crash on a print)
    for _s in (sys.stdout, sys.stderr):
        with contextlib.suppress(AttributeError, ValueError):
            _s.reconfigure(encoding="utf-8", errors="replace")
    os.environ.setdefault("PYTHONUTF8", "1")  # (the Python tools it starts: as popkastudio.cmd sets it, also when started by hand)


MINE = ""  # (--mine DIR: another folder in place of own() — a test)


def own(*path):
    """The user's own folder, beside the studio's (~/PopkaStudio-mine): what an update, a reinstall or a deleted studio
    never touches."""
    return os.path.join(MINE or ROOT + "-mine", *path)


def bring_old_data():
    """Up to 2.0 the studio was the folder PopkaStudio/ with the user's own files inside (projects, the Wi-Fi password,
    saved firmwares, videos). They moved: projects/ at the top, the rest next to this file. Bring them along, once."""
    old = os.path.join(ROOT, "PopkaStudio")
    for name, new in (("projects", PROJECTS), ("secrets", os.path.join(HERE, "secrets")),
                      ("backups", os.path.join(HERE, "backups")), ("videos", os.path.join(HERE, "videos"))):
        src = os.path.join(old, name)
        if not os.path.isdir(src) or os.path.realpath(src) == os.path.realpath(new):
            continue
        os.makedirs(new, exist_ok=True)
        for f in os.listdir(src):
            if not os.path.lexists(os.path.join(new, f)):
                shutil.move(os.path.join(src, f), os.path.join(new, f))
        with contextlib.suppress(OSError):
            os.rmdir(src)


HOME_README = """This folder is yours. PopkaStudio ({studio}) keeps here what you make:

  projects/      your projects (and .copies in it: as they were before each newer version of PopkaStudio)
  development/   your own layers and screens, a folder each. New ones: a layer - Home, Development, New piece; a whole
                 screen - Development on the start window, New; or by hand
  changes/       your changes to PopkaStudio's own files that a newer version could not take

Updates never touch it. Delete PopkaStudio or install it anew - this folder stays, and the next one finds it.
How to make things of your own: {studio}{sep}DEVELOPMENT.md
"""
HOME_AGENTS = """# For an AI assistant working in this folder

This is the user's own folder of PopkaStudio, the screen editor for ESP32 boards in `{studio}`.

- Whatever you make goes into `development/<name>/` here, a folder each: a layer (`piece.h`), a whole screen (an `.ino`)
  or a ready project (`project.json`). Read `{studio}{sep}DEVELOPMENT.md` first: it is the whole guide.
- Do not edit the files in `{studio}`: every update replaces them.
- Check your work: `{run} check <name>` builds it for the page and for its board and names the file and the line of a
  mistake. With PopkaStudio open, its page shows each save by itself.
- `projects/*.json` are the user's projects, written by the page: change one only when asked to, with PopkaStudio closed.
"""
# In the studio's own folder. Not in git: whoever works there with an assistant may have files of these names already, and
# then no update could bring ours (git refuses to write over them)
ROOT_AGENTS = """# For an AI assistant working in this folder

This is PopkaStudio, the screen editor for ESP32 boards. The files here are its own: an update replaces them.

**Making something new** - a clock, a widget, a game, a tool, a whole screen: not in these files. It gets a folder of its
own, `{home}/<name>/`: PopkaStudio finds it by itself, and nothing here has to change for it.

1. Read `DEVELOPMENT.md` first: what goes into that folder and everything its code can do.
2. Start from a copy of `development/_starter` (a layer on any screen) or `development/_screen` (a whole screen: a firmware
   of its own).
3. After each change run `{run} check <name>`: it builds the piece for the page and for its board and names the file and
   the line of a mistake. What only the board shows - the touch, the speed, the sound - say so, don't guess.

**Changing PopkaStudio itself** - only when the user asks for exactly that: a button of the editor, a fix, a new board.
Read `CONTRIBUTING.md` (how the code is laid out, what must hold), keep the change small, and tell the user that it is in
PopkaStudio's own files: an update carries it over where it fits and asks where it does not.

Leave alone: `studio/secrets/` (the Wi-Fi password: never print or copy it) and the user's projects, `{projects}/*.json` (the
page writes them: change one only when asked to, with PopkaStudio closed).
"""
WROTE = "PopkaStudio wrote this file and keeps it up to date. Change it, and it stays as you left it"


def leave_word(path, text):
    """A file of ours in a place where its owner may have one too: written when there is none, renewed while it is as we
    wrote it (its last line tells), and theirs as soon as they changed it."""
    def whole(t):
        end = f"{WROTE}: {zlib.crc32(t.encode()):08x}"
        return t + (f"\n<!-- {end} -->\n" if path.endswith(".md") else f"\n({end})\n")

    if os.path.lexists(path):
        try:
            with open(path, encoding="utf-8", newline="") as f:
                have = f.read()
        except (OSError, ValueError):
            return
        if have == whole(text) or have != whole(have.rstrip("\n").rpartition("\n")[0]):
            return
    with open(path, "w", encoding="utf-8", newline="") as f:
        f.write(whole(text))


def leave_words():
    """What people — and the assistants they work with — read first, in the studio's folder and in their own."""
    rel = lambda path: os.path.relpath(path, ROOT).replace(os.sep, "/")
    words = {"studio": ROOT, "sep": os.sep, "run": os.path.join(ROOT, "bin", "popkastudio" + (".cmd" if WINDOWS else ""))}
    if os.path.isdir(own()):
        for name, text in (("README.txt", HOME_README), ("AGENTS.md", HOME_AGENTS)):
            leave_word(own(name), text.format(**words))
        leave_word(own("CLAUDE.md"), "@AGENTS.md\n")
    if os.path.isfile(os.path.join(ROOT, "DEVELOPMENT.md")):  # (not in the developer's repository: it has words of its own)
        leave_word(os.path.join(ROOT, "AGENTS.md"), ROOT_AGENTS.format(
            home=rel(piece_home()), projects=rel(PROJECTS), run="bin\\popkastudio.cmd" if WINDOWS else "bin/popkastudio"))
        leave_word(os.path.join(ROOT, "CLAUDE.md"), "@AGENTS.md\n")


def settle_in(link=not WINDOWS):
    """An installed copy's projects go to the user's own folder (own), at its first start: up to 3.10 they were inside the
    studio, and went with it when it was deleted. The old place becomes a link to the new one — for the version before this
    one (back) and for whoever knew it; on Windows there is none (PowerShell may delete what is behind it), and the way
    back puts them where they were (keep.projects_back). Anything goes wrong — they stay there, and are there the next time."""
    global PROJECTS
    old, new = os.path.join(ROOT, "projects"), own("projects")
    if os.path.islink(old) and os.path.realpath(old) != os.path.realpath(new):
        return  # (the user's own link: their projects live where they chose)
    if not os.path.islink(old) and os.path.isdir(old):
        if not os.path.isdir(new):
            os.makedirs(own(), exist_ok=True)
            os.rename(old, new)
        else:  # (this folder was here before this studio: a new install, or an older version ran in between)
            join_projects(old, new)
    os.makedirs(new, exist_ok=True)
    if link and not os.path.lexists(old):
        with contextlib.suppress(OSError):
            os.symlink(new, old, target_is_directory=True)
            exclude = os.path.join(ROOT, ".git", "info", "exclude")  # (git's "/projects/" is a folder, not a link: without this
            with contextlib.suppress(OSError), open(exclude, "a+", encoding="utf-8") as f:  # 3.10 would say its files are changed)
                f.seek(0)
                if "/projects" not in f.read().split():
                    f.write("\n/projects\n")
    PROJECTS = new
    os.makedirs(own("development"), exist_ok=True)


def join_projects(old, new):
    """The projects of one folder into another: what is there stays as it is, a project whose name is taken gets a free one."""
    def text(path):
        with open(path, "rb") as f:
            return f.read()

    for n in sorted(os.listdir(old)):
        src, stem, ext = os.path.join(old, n), *os.path.splitext(n)
        to, k = os.path.join(new, n), 2
        if n.startswith("."):
            if n in (".copies", ".trash") and os.path.isdir(to):
                for d in os.listdir(src):
                    shutil.move(os.path.join(src, d), keep.unique(os.path.join(to, d)))
            elif not os.path.exists(to):
                shutil.move(src, to)
            continue
        if ext != ".json":
            continue  # (its picture goes with it)
        same = os.path.exists(to) and text(src) == text(to)
        while not same and os.path.exists(to):
            to, k = os.path.join(new, f"{stem}-{k}{ext}"), k + 1
        if not same:
            shutil.move(src, to)
            with contextlib.suppress(OSError):
                shutil.move(src[:-5] + ".png", to[:-5] + ".png")
    left = [n for n in os.listdir(old) if not n.startswith(".") and not n.endswith((".json", ".png"))]
    if left:  # (something else of theirs: it stays, beside the projects)
        os.rename(old, keep.unique(os.path.join(os.path.dirname(old), "projects before")))
    else:
        shutil.rmtree(old)


VERSION = "3.14"  # PopkaStudio's version (the About window; the release notes)

sys.path.insert(0, os.path.join(ROOT, "tools"))
import halo_assets as ha  # noqa: E402 — the board's font and image code
import keep  # noqa: E402 — the user's own changes over an update, and the way back
import p4v  # noqa: E402 — a video into a clip for the P4's Video app
import pieces  # noqa: E402 — what people make: development/<name>/, each in a folder of its own
import screens  # noqa: E402 — those of them that are a whole firmware: one screen, a game
import stream  # noqa: E402 — the Video app's clips over Wi-Fi from here (the Stream switch)


def _load(name, path):
    spec = importlib.util.spec_from_file_location(name, path)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


gi = _load("gen_icons", os.path.join(ROOT, "tools/gen_icons.py"))  # the weather icons
assets_lock = threading.Lock()  # gen_icons keeps its scale in a module global; halo_assets writes previews

# ---------- The project: what is on the screen ----------
# Screens (firmware/PopkaWatch/face.h): the first is the watch face — the home; the others open over it. Each is a list
# of layers, bottom to top, of HaloWatch's parts: the watch face's date, clock and weather pill (projects/HaloWatch/
# face.h) and the Weather screen's clock along the top edge, city, icon, temperature, high/low, hourly pill and page
# dots (weather.h there; firmware/PopkaWatch/wxscreen.h). A layer has HaloWatch's look by default (assets/halo.conf and
# the code there): its font size, weight (wght), width (wdth), letter spacing and colors; the pills and the icon have
# a size k (1 — as on HaloWatch) instead of a font; the clock along the top edge — the radius of its letters. dx, dy —
# moved from HaloWatch's place of that part, px. A layer of the face may have a link: tap = {"to": screen id, "fx":
# "fade" | "zoom" | "slide"} — a tap opens that screen over the face (HaloWatch's pill: Fade), back — a swipe up from
# the bottom edge. x, y of a screen — its place on the editor's map.
# The gallery's parts (HaloWatch.ino there: the title, the cards, the button at the bottom edge, the scroll indicator;
# firmware/PopkaWatch/gallery.h) have HaloWatch's fonts and places (they don't move: the list places them) and their
# text: text (the title; a card's, the button's), subtitle (the line under a card's title), icon (a card's: a key of
# ICONS); a card or the button may have a link: tap = {"to": screen id, "fx": "a16"} — the Android 16 transition, back
# — a swipe from the left edge (none — a screen with its title). The project's "main" — the screen a swipe up on the
# face opens (HaloWatch's gallery), back — a swipe down from its top edge.
KINDS = {"date": 0, "clock": 1, "weather": 2,                                             # FL_* in face.h
         "arc": 3, "city": 4, "wxicon": 5, "wxtemp": 6, "wxhilo": 7, "hourly": 8, "dots": 9,
         "title": 10, "card": 11, "edge": 12, "scroll": 13, "steps": 14, "stars": 15, "feels": 17,
         "display": 18, "battery": 19, "stnum": 20, "stcap": 21, "stfoot": 22, "stchart": 23,
         "curve": 24, "stepring": 25, "weekarc": 26, "infoline": 27, "forecast": 28, "dateframe": 29, "dotclock": 30,
         "music": 31, "recorder": 32, "snkdots": 33, "snkspace": 34, "snkiso": 35, "batring": 36, "parrot": 37,
         "devcard": 38, "device": 39, "charge": 40, "video": 41, "shade": 42, "sclock": 43, "radio": 44,
         "rtime": 45, "rname": 46, "rsong": 47, "rbtn": 48, "rline": 49, "rrays": 50, "rplay": 51,
         "rbrowse": 52, "rfolder": 53, "rvolume": 54,
         "wxdigits": 55, "wxcurve": 56, "wxbaro": 57, "wxwear": 58, "wxbuddy": 59, "wxpixel": 60, "wxweek": 61,
         "pomodoro": 62, "agent": 63, "morph": 64, "flow": 65, "shift": 66, "fpart": 67, "vacuum": 68,
         "vpart": 69, "phone": 70, "presence": 71, "wface": 72, "aodset": 73,
         "talk": 74, "wlink": 75, "themeset": 76, "timer": 77, "tpart": 78, "updset": 79}
KINDS["gpsmap"] = 80  # (gpsmap.h FL_GPSMAP: the GPS map — the round 1.75 G's, PopkaMaps)
KINDS["piece"] = 81  # (piece.h FL_PIECE: a piece of development/<name>/ — the layer's "piece" says which, pieces.py)
KINDS["kpart"] = 82  # (talk.h FL_KPART: a part of the Agent's screens — TALK_KPARTS)
KINDS["mappick"] = 84  # (mappick.h FL_MAPPICK: the GPS map's picker on the board — "pick": the look or the theme)
KINDS["facepick"] = 85  # (facepick.h FL_FACEPICK: Watch faces — the deck of the faces picked in App → Watch faces, on the watch)
KINDS["mpart"] = 83  # (gpsmap.h GMP_*: a part of the GPS map — GPSMAP_PARTS; it never reaches the board as a layer: map_parts)
# The weather widgets (wxwidgets.h; web/mockups/weather-widgets.html, the variants the user kept on 14 Nov 2026): the
# round board's; only those a project has go into its firmware (FN_WXW: a bit a widget, from wxdigits)
WXW = ("wxdigits", "wxcurve", "wxbaro", "wxwear", "wxbuddy", "wxpixel", "wxweek")
GALLERY = ("title", "card", "edge", "scroll", "devcard")
TAPS = ("card", "edge", "devcard")  # the gallery's parts a tap on opens a screen (halo_nav_open)
# About (device.h): what a live card or a card's screen shows (p2: DV_CPU …) — the processor, the memory, the battery,
# the temperature, the sound, the motion
DEVS = ("cpu", "mem", "bat", "temp", "snd", "mot")
STEPS_SCREEN = ("stnum", "stcap", "stfoot", "stchart")  # the Steps screen's parts (stepscreen.h)
CURVES = ("weekday", "shortdate", "daymonth", "weather", "steps", "datesteps", "battery", "city")  # widgets.h CV_* (curved text; the city — only on a rectangle: its passport's curves)
INFOS = ("words", "short", "icons")                                             # widgets.h IF_* (the info line)
# The Radio's main screen, a layer a part (radio.h FL_RTIME …; web/mockups/radio7.html variant 8): only on the screen
# of the Radio's own layer ("radio": the stations, the swipes, the volume screen), and nothing else goes there. A
# button opens the stations or the volume (p2); the equalizer — on both sides, or one (p2)
RADIO_PARTS = ("rtime", "rname", "rsong", "rbtn", "rline", "rrays", "rplay")
# The Radio's other screens, each its own (a layer filling it): the catalog's folders (STATIONS opens it: the button's
# link), a folder's stations (the Stations screen's link), the volume screen (VOLUME's link: the map; on the board it
# shows over the main one). A Radio screen without them gets them (migrate)
RADIO_SCREENS = (("rbrowse", "Stations"), ("rfolder", "Folder"), ("rvolume", "Volume"))
RADIO_LINKED = ("rbtn", "rbrowse")  # the Radio's layers whose link the firmware takes (radio.h)
RADIO_WHAT, RADIO_SIDES = ("stations", "volume"), ("both", "left", "right")
RADIO_SCREEN = [("rrays", {}), ("rtime", {}), ("rname", {"dy": -2}), ("rsong", {}),  # (the user's tuning, 13 Nov 2026)
                ("rbtn", {"name": "Stations", "dx": -65, "dy": 5}), ("rline", {}),
                ("rbtn", {"name": "Volume", "what": "volume", "text": "VOLUME", "icon": "volume", "dx": 63, "dy": 5}), ("rplay", {})]
WHATS = {"curve": CURVES, "devcard": DEVS, "device": DEVS, "rbtn": RADIO_WHAT}  # what a layer may show, by its kind
# The quick settings panel's looks (shade_rect.h SH_*; web/mockups/rect-quick.html variants 1, 3, 7, 8): the whole
# screen (Android 16), two cards (left and right), a card in the corner, one row that pushes the home down; the round
# board's one — Wear OS 6 (now shade_watch.h's default there; web/mockups/round-quick3.html variant 23)
SHADE_LOOKS = ("full", "dual", "corner", "strip", "wear")
# The clocks of sixteen looks (sclock.h SC_*; web/mockups/clocks.html, the variants the user picked on 11 Nov 2026): a
# look's fonts — (file, size on the round watch, on a rectangle, letters, axes, effect baked in: glow, long shadow — its
# numbers times the size); the layer's scale multiplies the sizes. The page has the same list (state.js CLOCK_LOOKS)
GSF_DIGITS = 'digits ":"'
SC_LOOKS = {
    "hairline": [("GoogleSansFlex.ttf", 184, 400, "digits", "wght=110,ROND=100", None)],
    "tall": [("GoogleSansFlex.ttf", 290, 690, GSF_DIGITS, "wght=640,wdth=25,ROND=100", None)],
    "sport": [("GoogleSansFlex.ttf", 112, 250, GSF_DIGITS, "wght=1000,wdth=125,slnt=-10,ROND=100", None),
              ("GoogleSansFlex.ttf", 46, 96, "digits", "wght=1000,wdth=125,slnt=-10,ROND=100", None)],
    "serif": [("InstrumentSerif-Regular.ttf", 217, 478, GSF_DIGITS, "", None),
              ("InstrumentSerif-Italic.ttf", 217, 478, "digits", "", None),
              ("InstrumentSerif-Italic.ttf", 38, 64, '"a.mp"', "", None)],
    "terminal": [("JetBrainsMono.ttf", 118, 280, GSF_DIGITS, "wght=500", None),
                 ("JetBrainsMono.ttf", 40, 72, GSF_DIGITS, "wght=500", None),
                 ("JetBrainsMono.ttf", 26, 40, '"$ clock-ive"', "wght=400", None),
                 ("JetBrainsMono.ttf", 118, 280, GSF_DIGITS, "wght=500", ("glow", (4, 4), (8, 8)))],
    "lcd": [("GoogleSansFlex.ttf", 24, 46, '"AMP"', "wght=760,ROND=100", None)],
    "neon": [("GoogleSansFlex.ttf", 168, 380, GSF_DIGITS, "wght=230,ROND=100", None),
             ("GoogleSansFlex.ttf", 168, 380, "digits", "wght=340,ROND=100", ("glow", (3, 12), (7, 26)))],
    "sunset": [("GoogleSansFlex.ttf", 140, 300, GSF_DIGITS, "wght=900,wdth=110,ROND=100", None)],
    "shadow": [("GoogleSansFlex.ttf", 130, 290, GSF_DIGITS, "wght=900,wdth=110,ROND=100", None),
               ("GoogleSansFlex.ttf", 130, 290, GSF_DIGITS, "wght=900,wdth=110,ROND=100", ("shadow", (64, 0.85), (144, 0.85)))],
    "liquid": [("GoogleSansFlex.ttf", 140, 315, GSF_DIGITS, "wght=900,wdth=110,ROND=100", None)],
    "flip": [("GoogleSansFlex.ttf", 156, 300, "digits", "wght=700,ROND=100", None)],  # (rect: 340 made 28 wider than its card)
    "comet": [("GoogleSansFlex.ttf", 150, 300, GSF_DIGITS, "wght=660,ROND=100", None)],
    "stack": [("GoogleSansFlex.ttf", 200, 290, "digits", "wght=950,wdth=120,ROND=100", None)],
    "poster": [("GoogleSansFlex.ttf", 330, 520, "digits", "wght=800,ROND=100", None)],
    "hands": [],
    "bezel": [("GoogleSansFlex.ttf", 176, 280, "digits", "wght=700,ROND=100", None),
              ("GoogleSansFlex.ttf", 24, 30, "digits", "wght=660,ROND=100", None),
              ("GoogleSansFlex.ttf", 40, 48, "digits", "wght=660,ROND=100", None)],
}
SC_NAMES = tuple(SC_LOOKS)  # (their order: SC_* in sclock.h)
LOOKS = {"shade": SHADE_LOOKS, "sclock": SC_NAMES}  # what a layer's look may be, by its kind
# A gallery screen's look on the watch held wide (gallery_wide.h; web/mockups/watch206-gallery.html — the user kept 9
# Bento and 2 Drum of the looks tried on 26 Nov 2026; the Drum's kin from web/mockups/watch206-drum.html: the Drum
# bigger (1), Letters (8), Clock (9) — to try by hand; Band and the Grow transition removed 1 Dec 2026): the screen's
# "look", sent in its cards' p3 (its index; none — 4, the way's own: held wide Bento, held tall the pills). Offered only
# where the board's way's passport says "gallooks": true — Bento first (the default), a list — those, the first the default
# (the 2.06 held tall since 1 Dec 2026: "list" — its pills — then the wide ones). A card opens its screen one way: Material's
# shared axis (Slide)
GAL_LOOKS = ("bento", "drum", "letters", "clock")
GAL_OWN = len(GAL_LOOKS)  # (p3 of a gallery with no look of its own: the way's own)
# The Weather screen's look on the watch held wide (wxscreen_rect.h RW_LOOKS; web/mockups/watch206-weather10.html — the
# user kept 2 and 3 next to the pill on 7 Dec 2026; the picker — web/mockups/watch206-weather-look.html, 3): the screen's
# "wlook", sent in its paged layers' p3 (its index; none — 0, the pill). Offered where the way's passport says "wxlooks"
WX_SCREEN_LOOKS = ("pill", "curve", "row")
WX_PAGED = ("city", "wxicon", "wxtemp", "wxhilo", "hourly", "feels")
# The weather widgets' layouts on the 7-inch board (wxwidgets.h: p3 — the index; web/mockups/weather-widgets-rect.html:
# 1A; 2A, 2B; 3A, 3B; 4A, 4B; 5A, 5B; 6A, 6B; 7A, 7B); the round watch has one and ignores it. The digits' "band" is the
# WT32-SC01 Plus held wide's own (wt32-widgets.html 1B): the page offers a layout only where the passport's "wxlooks"
# lists it (state.js wxLooksOf); the 7-inch board draws the digits beside the clock whatever p3 says
WXLOOKS = {"wxdigits": ("side", "band"), "wxcurve": ("band", "side"), "wxbaro": ("side", "band"), "wxwear": ("side", "band"),
           "wxbuddy": ("side", "peek"), "wxpixel": ("whole", "band"), "wxweek": ("band", "side")}
LOOKS.update(WXLOOKS)
# The agent's looks and moods (agent.h AG_FACE, AG_ORB; AG_NAMES — the same order; the pages "Лица голосового агента",
# "Эмоции агента", 25 Nov 2026): a mood — p3, its index; "all" — 12, all of them in turn
AGENT_LOOKS = ("face", "orb")
AGENT_MOODS = {"face": ("idle", "happy", "laugh", "angry", "sad", "surprised", "love", "confused", "wink", "bored", "scared", "done"),
               "orb": ("idle", "listen", "think", "search", "speak", "happy", "angry", "sad", "surprised", "done", "error", "sleep")}
LOOKS["agent"] = AGENT_LOOKS
# Who is home (presence.h PR_LIST, PR_RAILS, PR_TABLE — the same order; web/mockups/square-presence.html 3, 4, 9, the
# user's picks of 3 Dec 2026): its look — p2
PRESENCE_LOOKS = ("list", "rails", "table")
LOOKS["presence"] = PRESENCE_LOOKS
# The GPS map (gpsmap.h; Layers → Maps, the round AMOLED boards — the project PopkaMaps, 14 Dec 2026): its zoom (p2:
# 0.6, 1.6, 3.6 px a metre) and the car's pace (p3: × 1, × 3). Its data — gpsmap_data.h: the centre of Manhattan
# (OpenStreetMap, ODbL — docs/credits.md), the same for everyone since 18 Dec 2026 (the YouTube project)
GPSMAP_ZOOMS = ("far", "near", "closest")  # (five till 23 Dec 2026: "normal" and "closer" open as the default, "near")
GPSMAP_PACES = ("normal", "fast")
# Its looks (gpsmap.h LK_*: the bicycle, 18 Dec 2026 — web/mockups/bikemap2.html): the layer's "look" (p3's tens); the
# screen Interface picks one on the board (mappick.h)
GPSMAP_LOOKS = ("road", "tilt", "wide")
LOOKS["gpsmap"] = GPSMAP_LOOKS  # (clean_layer keeps a look only its kind has)
# Its parts (kind "mpart", gpsmap.h GMP_* — the same order; state.js MAP_PARTS; 21 Dec 2026, the user's word: every element
# of the map, in every look, his to move, size and colour). A layer a part: what it holds itself is the look "look"'s, the
# other looks' — in "looks". A colour "" and a number -1 — the look's own. The letters — at their size: the base font
# (gm_*: ROUND_APP_FONTS) × the part's, by the look ("": any)
GPSMAP_PARTS = ("map", "car", "route", "end", "home", "panel", "homeicon", "homedist", "speed", "kmh", "turn", "dist",
                "street", "road", "neardist", "outline", "note")
GPSMAP_PART_FONTS = {"homedist": {"road": ("gm_t22",), "": ("gm_n26",)},
                     "speed": {"road": ("gm_d66",), "": ("gm_c132",)},
                     "kmh": {"road": ("gm_t18",), "": ("gm_t15",)}, "neardist": {"": ("gm_d54", "gm_n26")}, "note": {"": ("gm_t28",)},
                     "dist": {"tilt": ("gm_d56", "gm_n26"), "road": ("gm_d54", "gm_n26"), "": ("gm_n26",)},
                     "street": {"road": ("gm_t28", "gm_t22"), "": ("gm_t22",)}}
GPSMAP_PART_OWN = {"dx": 0, "dy": 0, "scale": 1, "color": "", "color2": "", "v": -1, "hidden": False, "gone": False}  # (as the look has it; gone — deleted from this look)
LOOKS["mpart"] = GPSMAP_LOOKS
GPSMAP_FILES = ("gpsmap.h", "gpsmap_data.h", "mappick.h", "mappick_rect.h")
# Its themes (gpsmap.h TH_* — the same order; 22 Dec 2026, web/mockups/navthemes.html): each look has its own (the layer's
# "th_road", "th_tilt", "th_wide" — p3's hundreds and up); a project from before them — what it looked like
GPSMAP_THEMES = ("standard", "day", "neon", "roadster", "fallout", "cyber", "gtanight", "gtaday")
GPSMAP_THEMES_WERE = {"th_road": "neon", "th_tilt": "standard", "th_wide": "neon"}
# Our own project PopkaMaps ("fixed") goes to the board with our own district instead (make_map.py's file, not in git)
# Watch face parts (wface.h WF_* — the same order; web/mockups/watch206-faces-wide10.html, the user's picks of 4 Dec
# 2026 from faces 1, 2, 3, 4 and 8): which part — p2
WFACE_PARTS = ("wxrow", "batpill", "wxstack", "datestack", "pxclock", "pxdate", "pxbat", "pxwx", "dateline", "frame",
               "pct", "wclock",
               # (the four styles of watch206-faces-styles10.html: cyberpunk, terminal, dots and glyphs, neon sign)
               "cyclock", "cydate", "cybat", "cywx", "cydeco", "tmtabs", "tmclock", "tmdate", "tmwx", "tmpwr",
               "dtclock", "dtdate", "dtpct", "dtglyph", "dtwx", "dtword", "nnclock", "nndate", "nnwx", "nnbat",
               # (24 Dec 2026: the pieces of the fourteen faces of dots, strips and glyphs — wfglyph.h; the user's picks
               # from web/mockups/watch206-faces-nothing.html)
               "dottime", "talltime", "thintime", "coil", "arrows", "starclock", "orbits", "hands", "tiletime",
               "dotline", "textdate", "rimweek", "discdate", "month", "dotsky", "linesky", "tilesky", "discdeg",
               "slashbat", "sqbat", "rimbat", "ringbat", "planetbat", "starbat", "orbbat", "rimdots", "tilebat",
               "rimhours", "hill", "dayrim", "seconds", "ribbon", "orbsun", "planet", "nightsky")
# Those wfglyph.h draws (FN_WFACE 2): all of these, and the strips of before; the rest bring gl_wf_* fonts (FN_WFACE 1)
WFACE_GLYPHS = {"dtglyph", *WFACE_PARTS[WFACE_PARTS.index("dottime"):]}
# What a part lets one choose (state.js WFACE_SHOWS, WFACE_CAN — the same order): what of it is shown (the first — by
# itself), which end of its line stands still, its dots, a black plate behind, its length, the degrees to the picture (%)
WFACE_TIME, WFACE_DATE = ("all", "h", "m"), ("all", "daynum", "nummon", "day", "num", "mon")
WFACE_SHOWS = {"dottime": WFACE_TIME, "talltime": WFACE_TIME, "thintime": WFACE_TIME, "arrows": ("room", "full"),
               "planet": ("room", "full"),
               "dotline": WFACE_DATE, "textdate": ("long", *WFACE_DATE, "stack"), "dotsky": ("all", "pic", "deg"),
               "linesky": ("all", "word", "pic", "deg", "stack")}
WFACE_ALIGN = ("middle", "left", "right")
WFACE_CAN = {"walign": ("dottime", "talltime", "thintime", "dotline", "textdate", "dotsky", "linesky"),
             "wdots": ("dottime", "talltime", "dotline", "dotsky", "tiletime", "tilesky", "discdate", "discdeg"),
             "wplate": ("dotline", "textdate", "dotsky", "linesky"), "wlen": ("dtglyph",), "wdeg": ("dotsky",)}
# The letters of such a part: its own font at its size (the size at 100 %, the letters, the weight); the sky's word — a
# second one. The mockup's cut — the optical size 18 whatever the size (the font's own at 148 px is a third thinner), 170
# and 560 there; a little heavier here: a computer's screen draws letters bolder than a panel does
WFACE_FONTS = {"thintime": (148, 'digits ":"', 190), "textdate": (25, "latin digits", 620), "linesky": (27, 'digits "°-−"', 620),
               "month": (19, "digits", 1000), "ribbon": (24, "digits", 620)}
WFACE_WORD = (25, "latin", 620)
# Vacuum's looks (vacuum.h VC_LOOK_*; web/mockups/watch206-vacuum2.html 6A and 9A, picked 30 Nov 2026): p2, its index
VACUUM_LOOKS = ("popka", "pages")
LOOKS["vacuum"] = VACUUM_LOOKS
# Vacuum's parts (kind "vpart", vacuum.h VP_* — the same order; state.js VACUUM_PARTS; 1 Dec 2026, the user's word): each
# element of Pages' three pages a layer of its own — dragged, sized, its colors; a text's font its size × the scale.
# (name, page, its font: size, weight, the letters — None: no text; the second font: size — the rooms' area)
VACUUM_TEXT = 'latin punct "·²"'
VACUUM_PARTS = {"robot": ("Robot", 0, None, None), "title": ("Status", 0, (32, 620, VACUUM_TEXT), None),
                "sub": ("Status line", 0, (18, 620, VACUUM_TEXT), None),
                "stats": ("Area and time", 0, (24, 660, 'digits " ·²min"'), None), "slider": ("Slider", 0, None, None),
                "wmop": ("Mop word", 0, (18, 620, VACUUM_TEXT), None), "wdock": ("Dock word", 0, (18, 620, VACUUM_TEXT), None),
                "wvac": ("Vacuum word", 0, (18, 620, VACUUM_TEXT), None), "dots": ("Page dots", -1, None, None),
                "lsuct": ("Suction caption", 1, (18, 620, VACUUM_TEXT), None), "suct": ("Suction", 1, (20, 620, VACUUM_TEXT), None),
                "lwater": ("Water caption", 1, (18, 620, VACUUM_TEXT), None), "water": ("Water", 1, (20, 620, VACUUM_TEXT), None),
                "room0": ("Living room", 2, (20, 620, VACUUM_TEXT), 18), "room1": ("Kitchen", 2, (20, 620, VACUUM_TEXT), 18),
                "room2": ("Bedroom", 2, (20, 620, VACUUM_TEXT), 18), "room3": ("Hall", 2, (20, 620, VACUUM_TEXT), 18),
                # a page's block: all of that page moved and sized together (on top of each part's own)
                "block0": ("Status block", 0, None, None), "block1": ("Mode block", 1, None, None),
                "block2": ("Rooms block", 2, None, None),
                "info": ("Info", 0, None, None)}  # (the status, its line, area and time together)
VACUUM_PART_KEYS = tuple(VACUUM_PARTS)
# The Agent's parts (kind "kpart", talk.h TKP_* — the same order; state.js TALK_KPARTS; 21 Dec 2026, the user's word:
# every element of the Agent's screens his to move, size and colour)
TALK_KPARTS = ("light", "question", "topq", "spot", "answer")
# Timer's parts (kind "tpart", timer.h TP_* — the same order; state.js TIMER_PARTS; 12 Dec 2026, the user's word: every
# element of every Timer screen his to move, size, stretch, round and colour). Each: its name, its fonts — gl_tm_* of
# WATCH_APP_FONTS["timer"] at its size × the part's (None — none; at 100 % none either: the built-in one). The tiles'
# parts (number, unit, "+", ×) — times the tiles' size too
TIMER_PARTS = {"tiles": ("Tiles", None, None), "tnum": ("Tile number", "n64", None), "tunit": ("Tile unit", "t18", None),
               "add": ("New tile", "ic44", None), "xbadge": ("Delete badge", "ic30", None), "done": ("Done", "t24", None),
               "ticks": ("Ticks", None, None), "ring": ("Ring", None, None),
               "nnum": ("Minutes", "n120", None), "ncap": ("Minutes caption", "t18", None),
               "start": ("Start button", "t30", "ic30"), "cancel": ("Cancel button", "ic30", None),
               "rtime": ("Time left", "n120", None), "rof": ("Length line", "t18", None),
               "pause": ("Pause button", "ic30", None), "plus": ("+1 button", "t30", "t18"), "stop": ("Stop button", "ic30", None),
               "ripples": ("Ripples", None, None), "ulabel": ("Time's up label", "t18", None), "ulen": ("Length", "n120", None),
               "uover": ("Overtime", "t24", None), "uplus": ("+1 min button", "t30", None), "ustop": ("Stop button", "t30", "ic30"),
               "etitle": ("Title", "t24", "ic30"), "etime": ("End time", "n120", None), "elen": ("Length line", "t18", None),
               "erestart": ("Restart button", "t30", None), "eok": ("OK button", "t30", None),
               "aclock": ("Time and date", "t24", "t18"), "amin": ("Minutes left", "n180", "t30"),
               "aends": ("Ends line", "t24", "ic30")}
TIMER_PART_KEYS = tuple(TIMER_PARTS)
TIMER_TILE_PARTS = ("tnum", "tunit", "add", "xbadge")  # (sized with the tiles: timer.h tm_parts_read)
# The pages' order, left to right (vacuum.h VC_ORDERS, state.js VACUUM_ORDERS — the same; the Vacuum layer's p3): by
# default the mode left, the status in the middle (it opens there), the rooms right
VACUUM_ORDERS = ("mode,status,rooms", "status,mode,rooms", "status,rooms,mode", "mode,rooms,status", "rooms,status,mode",
                 "rooms,mode,status")
# Dot morph (morph.h; the page "Живые точки 2.06", web/mockups/watch206-morph.html, 27 Nov 2026): one pool of dots that
# flows between pictures — the same order as morph.h's MO_ORB …, MO_SWIRL …, its palettes; the text up to 60 letters
MORPH_PICS = ("orb", "clock", "date", "weather", "text", "tour", "face")  # (face — Dot watch face: its own pages)
MORPH_WX = ("rain", "sun", "snow", "storm")
MORPH_FLY = ("wave", "swarm", "burst")  # (the swirl went, 27 Nov 2026: the user kept the wave)
MORPH_PALS = ("solid", "mint", "lavender", "sunset", "ocean", "rainbow", "meaning", "gradient")
MORPH_DENS = ("sparse", "normal", "dense")
MORPH_TEXT = 60
# Its fonts: the letters (Cyrillic from Nunito, as the Radio's words) and the digits — big masks the board samples its
# dots from at any size. Not seen as letters, only as dots: bolder than the house's 620 — a thin stroke had two dots
# across at a long text's size, and "н" read as "м" on the board (27 Nov 2026)
MORPH_FONT = 'GoogleSansFlex.ttf  64  digits latin cyrillic punct  @wght=760,wdth=104,ROND=100  +else=Nunito.ttf:900'
MORPH_DIGITS = 'GoogleSansFlex.ttf  112  digits latin ":°−- "  @wght=660,ROND=100'  # (latin: the date's words, lighter)
# Dot watch face's smart-home icons (morph.h MO_HOME_LINES — the same order): Material Symbols, filled — alarm, vacuum,
# ac_unit, doorbell, lightbulb, lock, local_laundry_service, kettle, curtains, thermostat
MORPH_ICONS = "MaterialSymbolsRounded.ttf  120  0xe855 0xefc5 0xeb3b 0xefff 0xe90f 0xe899 0xe54a 0xe2b9 0xec1e 0xf076  @FILL=1,wght=500"
MORPH_LANGS = ("ru", "en")  # (the face's lines)
# Dot flow (flow.h; Layers → Development; the stand "Точки под пальцем", web/mockups/watch206-flow.html, 27 Nov 2026):
# the 2.06 wide's watch face and its notifications out of one set of dots — the same order as flow.h's FW_FACE_NAMES,
# FB_*, FM_*, FP_*. Its letters are Dot morph's (Cyrillic); the digits with %; the icons it shows; thin digits (Minimal)
FLOW_FACES = ("classic", "big", "minimal", "luma")
FLOW_BGS = ("motes", "flies")  # (the two the user kept, 28 Nov 2026)
FLOW_FLY = ("swarm",)  # (the user kept only Swarm, 27 Nov 2026; the watch flies it always — flow.h ignores the number)
FLOW_PAIRS = ("elems", "elemsShort")  # (word to word, word short: the two the user kept, 28 Nov 2026)
# Its letters and dots (the stand "Пиксельные точки", 29 Nov 2026; flow.h fw_pixels): vector — the sampled letters as
# before, else a pixel font (pixelfonts.h PX_FONTS, the same order) — a pixel a dot; the dot's kind (FD_*); a big pixel —
# a grid of small dots or one big dot; the dot's size, % — in the layer's color: font + 8 × dot + 64 × one + 128 × size
FLOW_PFONTS = ("vector", "x5x8", "x6x13", "x7x13b", "ps2p", "dotgothic", "handjet")
FLOW_PDOTS = ("square", "disc", "smooth", "dense", "glow")
FLOW_PBIG = ("grid", "one")
# Its weather screen (the stand "Погода из точек", 29 Nov 2026; flow.h WV_*, WS_* — the same order): which of ten, which
# sky — in the layer's color2: screen + 16 × sky
FLOW_WVIEWS = ("big", "stack", "scene", "precip", "curve", "hours", "say", "range", "wind", "radar")
FLOW_WSKIES = ("sun", "partly", "cloud", "rain", "storm", "snow", "wind", "fog", "hurricane", "hail")
# Its panel (the stand "Шторка из точек", 30 Nov 2026; flow.h PL_* — the same order): its look, which edge opens it (the
# top — then the notifications from the left edge, or the left) — color2 + 256 × look + 4096 × (top)
FLOW_PLOOKS = ("ours", "board", "terminal", "vfd", "eq", "hybrid", "ind")
FLOW_PTOPS = ("notes", "panel")
# Its agent (the stand "Агент из точек" v3, 30 Nov 2026; flow.h AV_*, AT_* — the same order): its look, how its words
# come, its voice (the microphones or a demo's) — color2 + 8192 × look + 131072 × words + 524288 × (demo)
FLOW_AVARS = ("below", "above", "side", "rim", "horizon", "ribbon", "breath", "tide")
FLOW_ATEXTS = ("fade", "rise", "cursor", "condense")
FLOW_AVOICES = ("mic", "demo")
# its words' sizes (30 Nov 2026; flow.h FW_AGZ — the same order): × 1 … 2.5, the question's and the answer's each —
# color2 + 1048576 × the question's + 8388608 × the answer's
FLOW_ASIZES = ("100", "125", "150", "175", "200", "250")
# Dot flow's parts (kind "fpart", flow.h FPT_*: the same order): each a layer of its own — the editor drags it and sizes
# it, Dot flow builds it of its dots (28 Nov 2026); a face's own — FLOW_FACE_PARTS (state.js FLOW_FACE_PARTS, the same)
FLOW_PARTS = ("clock", "date", "weather", "battery", "steps", "heart", "next", "run")
FLOW_PART_NAMES = {"clock": "Clock", "date": "Date", "weather": "Weather", "battery": "Battery", "steps": "Steps",
                   "heart": "Heart", "next": "Next event", "run": "On battery"}
FLOW_FACE_PARTS = {"classic": ("clock", "date", "weather", "steps", "heart", "battery"),
                   "big": ("clock", "date", "weather", "battery", "run"), "minimal": ("clock", "next"), "luma": ()}
FLOW_DIGITS = 'GoogleSansFlex.ttf  112  digits ":°−-% "  @wght=660,ROND=100'
FLOW_THIN = 'GoogleSansFlex.ttf  112  digits ":"  @wght=380,ROND=100'
# rainy, notifications, event, shopping_cart, directions_car, check_circle, directions_walk, favorite, music_note; the
# sky: sunny, partly_cloudy_day, cloud, weather_snowy; the battery: its bars 0..6, full, charging; on battery:
# hourglass_bottom, power (the plug) (flow.h IC_*)
FLOW_ICONS = ("MaterialSymbolsRounded.ttf  120  0xf176 0xe7f4 0xe24f 0xe547 0xe531 0xe86c 0xe536 0xe87d 0xe3a1"
              " 0xe81a 0xf172 0xf15c 0xe2cd 0xebdc 0xebd9 0xebe0 0xebdd 0xebe2 0xebd4 0xebd2 0xe1a4 0xe1a3 0xea5c 0xe63c"
              "  @FILL=1,wght=500")
# Liquid and Focus (shift.h; Layers → Development; the stand "Перетекание", web/mockups/watch206-shift.html — the variants
# 1 and 2 the user kept, 27 Nov 2026): Dot flow's screens, each element one piece that flows into the next — the same
# order as shift.h's SL_* and its tempos. Letters — Dot morph's (Cyrillic), icons — Dot flow's; the digits big (the
# clock is 158 px: made from a font that size it stays crisp)
SHIFT_LOOKS = ("liquid", "focus", "glow", "land", "focus2")  # (+ Glow and Landing — the stand "Focus + Dot flow", 28 Nov 2026:
# Focus's look, Dot flow's rebuild; their carriers in shift.h; Focus 2.0 — Focus with Dot flow's pairing, letter by letter)
SHIFT_TEMPOS = ("calm", "normal", "fast")
LOOKS["shift"] = SHIFT_LOOKS  # (clean_layer keeps a look only its kind has: without this every Focus became Mercury)
SHIFT_DIGITS = 'GoogleSansFlex.ttf  160  digits ":°−-% "  @wght=660,ROND=100'


def sc_font(layer, i, rect=False):
    """Font i of a clock of sclock.h (its look's, at the layer's size) as a halo.conf line without the name; None — none."""
    fonts = SC_LOOKS.get(layer.get("look"), [])
    if i >= len(fonts):
        return None
    file, r, q, chars, axes, fx = fonts[i]
    k = float(layer.get("scale", 1))
    size = max(8, int((q if rect else r) * k + 0.5))
    spec = f"{file}  {size}  {chars}" + (f"  @{axes}" if axes else "")
    if fx:
        a, b = fx[2] if rect else fx[1]
        spec += f"  +{fx[0]}=" + (f"{a * k:.1f}:{b * k:.1f}" if fx[0] == "glow" else f"{max(4, int(a * k + 0.5))}:{b}")
    return spec


def uses_steps(layer, rect=False):
    """The layer shows today's steps (the motion chip's pedometer runs, Raise does not wake). A rectangle has no motion chip."""
    kind = layer["type"]
    return (not rect or rect == "watch") and (kind in ("steps", "stepring", "infoline") or kind in STEPS_SCREEN
            or (kind == "curve" and layer.get("what") in ("steps", "datesteps")))
FX = {"zoom": "HALO_FX_ZOOM", "fade": "HALO_FX_FADE", "slide": "HALO_FX_SLIDE"}  # lib/Halo: halo_nav_face_open
MAX_SCREENS, MAX_LAYERS = 48, 32  # what the page's engine has room for (engine/studio_api.h)
# The watch's Functions (firmware/PopkaWatch/power.h; the page: state.js FUNCTIONS — the same): Always On when idle
# (after idle s, the panel at bright of 255), what BOOT and PWR do (on: False — nothing) — act: "off" (the screen off),
# "aod" (Always On at once; the button again — back) or "lock" (Always On, locked; a long press of that button unlocks)
# Waking up (power.h: FN_WAKE_*): a touch (tap), picking it up (raise), a button (btn) — at least one is on; home —
# out of Always On on the watch face (power.h: FN_AOD_HOME), else where it was; palm — a palm over the screen puts the
# watch into Always On, or dark with it off (power.h: FN_AOD_PALM; only a board whose passport has "palm"); still —
# minutes lying still, then Always On goes dark, moved — Always On again (power.h: FN_AOD_STILL; 0 — never; only a
# board whose passport has "still", not with the Steps layer: its pedometer takes the motion sensor)
# A new project starts with Always On, the buttons and Wi-Fi off — each is switched on when wanted (Wi-Fi: picked for a
# clock's time or with the weather — the editor's Wi-Fi window; without it the time comes from the computer) (6 Nov 2026, the user's
# word: the first firmware is a base, the rest is added like Lego); Always On's burn-in shift (a few pixels every
# minute) is on with it
FUNCTIONS = {"aod": {"on": False, "idle": 15, "bright": 24, "tap": True, "raise": True, "btn": True, "home": False,
                     "shift": True, "palm": True, "still": 5,
                     # the Dock (the passport's "dock": the 2.06; power.h): Always On with the cable's power — the
                     # watch face in one colour, the panel at its own brightness (of 255)
                     "dock": False, "dockcolor": "#FF453A", "dockbright": 60},
             "boot": {"on": False, "act": "off"},
             "pwr": {"on": False, "act": "lock"}, "wifi": {"on": False}, "bt": {"on": False},
             # Theme (theme.h; the passport's functions list has it: the 2.06): the whole interface in one colour, at
             # its brightness (%); a schedule — from / to (minutes of the day), the days (bit 0 — Sunday)
             "theme": {"on": False, "color": "#FF453A", "bright": 100, "sched": False, "from": 1080, "to": 360, "days": 127},
             # The passport's "wxble": "client" — a watch (System → App: the iPhone app brings the weather and the
             # time over Bluetooth, takes the battery and the steps — wxble.h; every > 0 — visits by time too, the
             # firmware's own 15 min worn / 1 h dark, 0 — only when woken); "station" — the C6 keeps and shows the
             # weather (System → Weather: station.h)
             # beacon (the passport's "beacon" — the 2.06; System → App → Presence): the watch advertises all the time
             # for room trackers — 0 off, 1 Saver (beacon.h: between the visits, on the slow clock)
             "wx": {"on": False, "every": 15, "beacon": 0},
             # A room's receiver (the passport's "receiver" — the 4B; System → Receiver; receiver.h): the board hears
             # the watch's beacon — the watch's owner is home, in this board's room (the Presence layer's first person)
             "rx": {"on": False, "room": "living"},
             # Language (lang.h, 14 Dec 2026): the words on the screen — on: Russian, off: English (a layer's own
             # Language, "words", wins for its words)
             "lang": {"on": False}}
RX_ROOMS = ("bed", "kitchen", "living")  # (presence.h PR_KEYS — the same order)
# Wi-Fi (HaloClock: the time from the internet) and Bluetooth (bt.h) — off: not in the firmware at all. The time (the
# page: state.js ZONES, TIME): the zone (POSIX TZ for the board) and 12 or 24 hours; without Wi-Fi the board gets the
# computer's time over USB after Flash (the command time)
ZONES = {"Auto": "", "New York": "EST5EDT,M3.2.0,M11.1.0", "Chicago": "CST6CDT,M3.2.0,M11.1.0",
         "Denver": "MST7MDT,M3.2.0,M11.1.0", "Los Angeles": "PST8PDT,M3.2.0,M11.1.0",
         "London": "GMT0BST,M3.5.0/1,M10.5.0", "Paris": "CET-1CEST,M3.5.0,M10.5.0/3",
         "Berlin": "CET-1CEST,M3.5.0,M10.5.0/3", "Warsaw": "CET-1CEST,M3.5.0,M10.5.0/3",
         "Kyiv": "EET-2EEST,M3.5.0/3,M10.5.0/4", "Moscow": "MSK-3", "Istanbul": "<+03>-3",
         "Dubai": "<+04>-4", "Almaty": "<+05>-5", "Bangkok": "<+07>-7", "Singapore": "<+08>-8",
         "Tokyo": "JST-9", "Sydney": "AEST-10AEDT,M10.1.0,M4.1.0/3", "UTC": "UTC0"}
TIME = {"zone": "Auto", "h24": False}


def _posix_tz_name(offset_sec):
    sign = "+" if offset_sec >= 0 else "-"
    ah, rem = divmod(abs(offset_sec), 3600)
    am = rem // 60
    return f"<{sign}{ah:02d}>" if am == 0 else f"<{sign}{ah:02d}{am:02d}>"


def _posix_tz_offset(offset_sec):
    inv = -offset_sec  # POSIX TZ sign is inverted relative to UTC
    sign = "-" if inv < 0 else ""
    ah, rem = divmod(abs(inv), 3600)
    am = rem // 60
    return f"{sign}{ah}" if am == 0 else f"{sign}{ah}:{am:02d}"


def _posix_rule(utc_ts, offset_before_sec):
    local = datetime.datetime.fromtimestamp(utc_ts, datetime.timezone.utc) + datetime.timedelta(seconds=offset_before_sec)
    dow = (local.weekday() + 1) % 7  # POSIX: 0=Sun .. 6=Sat
    next_wk = local + datetime.timedelta(days=7)
    week = 5 if next_wk.month != local.month else ((local.day - 1) // 7 + 1)
    if local.minute:
        return f"M{local.month}.{week}.{dow}/{local.hour}:{local.minute:02d}"
    return f"M{local.month}.{week}.{dow}/{local.hour}"


def detect_local_posix_tz(year=None):
    """Build a POSIX.1-2001 TZ string for this computer's local timezone (including DST rules if any)."""
    y = int(year or datetime.datetime.now().year)
    start = int(datetime.datetime(y, 1, 1, 0, 0, tzinfo=datetime.timezone.utc).timestamp())
    end = int(datetime.datetime(y + 1, 1, 1, 0, 0, tzinfo=datetime.timezone.utc).timestamp())

    def off_at(ts):
        td = datetime.datetime.fromtimestamp(ts, datetime.timezone.utc).astimezone().utcoffset()
        return int(td.total_seconds()) if td is not None else 0

    samples = [(ts, off_at(ts)) for ts in range(start, end, 86400)]
    offsets = {o for _, o in samples}
    std_off = min(offsets)
    dst_off = max(offsets)
    base = f"{_posix_tz_name(std_off)}{_posix_tz_offset(std_off)}"
    if std_off == dst_off:
        return base
    dst_start_rule = dst_end_rule = None
    for (t0, o0), (t1, o1) in zip(samples, samples[1:]):
        if o0 == o1:
            continue
        lo, hi = t0, t1
        while hi - lo > 60:
            mid = (lo + hi) // 2
            if off_at(mid) == o0:
                lo = mid
            else:
                hi = mid
        rule = _posix_rule(hi, o0)
        if o1 > o0 and dst_start_rule is None:
            dst_start_rule = rule
        elif o1 < o0 and dst_end_rule is None:
            dst_end_rule = rule
    if not (dst_start_rule and dst_end_rule):
        return base
    dst_part = _posix_tz_name(dst_off) + ("" if (dst_off - std_off) == 3600 else _posix_tz_offset(dst_off))
    return f"{base}{dst_part},{dst_start_rule},{dst_end_rule}"


def resolve_tz(zone_name):
    """Resolve a ZONES name ('Auto' -> host computer's POSIX TZ) into a POSIX TZ string for ESP-IDF."""
    if zone_name and zone_name != "Auto" and zone_name in ZONES and ZONES[zone_name]:
        return ZONES[zone_name]
    try:
        return detect_local_posix_tz()
    except Exception:  # noqa: BLE001
        return "UTC0"
# The weather (the page: state.js CITY, WX_MAX): the cities — the Weather screen's pages (the first one — the face's
# pill too) — and °C or °F. Open-Meteo: free, no key, the whole world (geocoding — a city's name; a US ZIP — Zippopotam)
WX_MAX = 6  # firmware/PopkaWatch/weather.h: WX_MAX
CITY = {"name": "New York", "where": "New York, United States", "lat": 40.71427, "lon": -74.00597}
WX_AHEAD = 24  # hours of forecast the board keeps (weather.h)
WX_DAYS = 7  # days of forecast it keeps, today first (weather.h)
WX_KINDS = ("WX_PARTLY", "WX_SUN", "WX_CLOUD", "WX_RAIN")  # weather.h, in its order
DEFAULTS = {
    "date": {"name": "Date", "size": 41, "weight": 700, "width": 100, "spacing": 0, "color": "#C2C3CB"},
    "clock": {"name": "Clock", "size": 148, "weight": 580, "width": 106, "spacing": -1, "color": "#F8F7F9"},
    "weather": {"name": "Weather", "scale": 1, "spacing": 0, "color": "#2D2F2F", "color2": "#F8F7F9", "pill": True},
    # The Weather screen (projects/HaloWatch/weather.h and halo.conf: t24, t_title, w_now, w_hl, w_hour)
    "arc": {"name": "Top clock", "size": 24, "weight": 620, "width": 104, "spacing": 1, "radius": 219, "color": "#C6C6C6"},
    "city": {"name": "City", "size": 34, "weight": 620, "width": 104, "spacing": 0, "color": "#F9F9F9"},
    "wxicon": {"name": "Weather icon", "scale": 1},
    "wxtemp": {"name": "Temperature", "size": 91, "weight": 660, "width": 100, "spacing": 0, "color": "#F9F9F9"},
    "wxhilo": {"name": "High / low", "size": 37, "weight": 660, "width": 100, "spacing": 0, "color": "#F9F9F9",
               "color2": "#A2A2A2"},
    "hourly": {"name": "Hourly", "scale": 1, "spacing": 0, "color": "#2E3132", "color2": "#F9F9F9"},
    "dots": {"name": "Page dots", "color": "#FFFFFF", "color2": "#FFFFFF"},
    # HaloWatch's Settings sections (settings.h): each fills its screen, behind a gallery card
    "display": {"name": "Display"},
    "battery": {"name": "Battery"},
    "music": {"name": "Music"},  # HaloWatch's player (player.h, music.h): the music — the flash's "ffat" partition
    "recorder": {"name": "Recorder"},  # record, play back, forget (recorder.h): the microphones
    # Pomodoro (pomodoro.h), every board's: the minutes of Focus, the short and the long break, the long one after
    # this many focus intervals; the alert, Auto-start — the watch's starting settings (its own Settings change them)
    "pomodoro": {"name": "Pomodoro", "pm_focus": 25, "pm_short": 5, "pm_long": 15, "pm_after": 4, "pm_sound": True,
                 "pm_auto": False},
    # Vacuum (vacuum.h), the 2.06 held wide's: a robot vacuum's screen — Popka on the vacuum or three pages (its look)
    "vacuum": {"name": "Vacuum", "look": "pages", "order": "mode,status,rooms", "color": "#FFB547", "color2": "#7CC4FF", "color3": "#6DD58C"},
    # Phone (phone.h): pairing with the phone app — the boards with System → App (the 2.06, the round 1.75C / 1.75G)
    "phone": {"name": "Phone"},
    # Timer (timer.h), the 2.06's: saved timers as tiles, drums for a new one, the motor at the end
    "timer": {"name": "Timer"},
    # Watch (wlink.h): the room receiver finds the watch and keeps it — the square 4B with System → Receiver
    "wlink": {"name": "Watch"},
    # Always On's settings on the watch (aodset.h): the editor's Always On as chips and switches (the 2.06)
    "aodset": {"name": "Always On"},
    # Theme's switch and schedule on the watch (themeset.h): with System → Theme (the 2.06)
    "themeset": {"name": "Theme"},
    # Settings › Update on the watch (updset.h): the slider into Update mode — a PopkaWatch on a board with the updater
    "updset": {"name": "Update"},
    # Watch faces on the watch (facepick.h): the deck of the faces picked in the studio — a screen each, marked "wf"
    "facepick": {"name": "Watch faces", "subtitle": ""},  # (its second line: which ready face the home has — state.js deckRules)
    # Agent (talk.h; App → Agent, the 2.06's home): hold a finger on the face — ask, the answer comes (a demo for now)
    # Its screen (the studio's Agent screen, pages Question and Answer): the question's and the answer's sizes (their
    # fonts), the top question's size, the margins — px; -1 — talk.h's own (the 2.06 wide's mockup, in proportion)
    "talk": {"name": "Agent", "tk_qsize": 31, "tk_asize": 26, "tk_tsize": -1, "tk_qside": -1, "tk_left": -1, "tk_right": -1,
             "tk_top": -1, "tk_bottom": -1, "tk_edge": -1, "tk_gap": -1},  # (a round screen: the margin to the glass, the
    # largest gap between the question and the answer — talk.h TK_FIT)
    "gpsmap": {"name": "GPS map", "zoom": "near", "pace": "normal", "look": "road",  # (gpsmap.h: Layers → Maps)
               "th_road": "standard", "th_tilt": "standard", "th_wide": "standard"},
    "mappick": {"name": "Map picker", "pick": "theme"},  # (mappick.h)
    # The map's part (gpsmap.h GMP_*): which, the look it is set for, its size, its colours, one more number, the other looks
    "mpart": {"name": "Map part", "part": "map", "look": "road", "scale": 1, "color": "", "color2": "", "v": -1, "looks": {}},
    # Who is home (presence.h; Layers → Presence, the square's): its look, the two people's names and colors, the demo
    "presence": {"name": "Presence", "look": "list", "text": "Slava", "subtitle": "Nastya", "color": "#7CC4FF",
                 "color2": "#FF9EC4", "demo": True, "scale": 1},
    # A watch face's part (wface.h; Layers → Watch faces, the 2.06): which, its size, its ink, the dim ink (the frame's
    # track), the accent
    "wface": {"name": "Watch face part", "part": "wxrow", "scale": 1, "color": "#FFF8EE", "color2": "#8D8A84", "color3": "#FFB547",
              "wshow": "", "walign": "middle", "wdots": "round", "wplate": False, "wlen": 0, "wdeg": 0},  # (only those its part has: wface_own)
    "vpart": {"name": "Vacuum part", "part": "title", "scale": 1, "color": "#FFF8EE", "color2": "#6B6E74", "color3": "#D9C7A6"},
    # Timer's part (timer.h TP_*): which, its size, its stretch (a plate's width and height, a ring's thickness, a tick's
    # length — ×), its corners (px; -1 — the mockup's), its colors
    # The Agent's part (talk.h TKP_*): which, its size (the light, the spot), its colors
    "kpart": {"name": "Agent part", "part": "light", "scale": 1, "color": "#FFF8EE", "color2": "#6ED7FF"},
    "tpart": {"name": "Timer part", "part": "tiles", "scale": 1, "sw": 1, "sh": 1, "ri": -1, "ro": -1,
              "color": "#FFF8EE", "color2": "#9A9A9F", "color3": "#000000"},
    "video": {"name": "Video"},  # tiles and a player, clips from the microSD card (video.h): a board with a passport listing it
    # The Radio (radio.h, the round board's): the favourites — the tuner's scale at first — and Browse's folders of the
    # Radio Browser catalog. The defaults are only stations whose broadcasters publish these links for other players
    # (radioparadise.com/listen/stream-links; SRG's links for internet radios), MP3 over plain http (checked 13 Nov 2026).
    # Not here on purpose: SomaFM (no third-party apps), Radio France, the BBC (permission needed) — release/docs/credits.md
    "radio": {"name": "Radio", "stations": [
        {"name": "Radio Paradise", "url": "http://stream.radioparadise.com/mp3-192", "cc": "US", "tag": "eclectic", "kbps": 192, "col": "#FF8A65"},
        {"name": "RP Mellow Mix", "url": "http://stream.radioparadise.com/mellow-192", "cc": "US", "tag": "chillout", "kbps": 192, "col": "#7CC47F"},
        {"name": "RP Rock Mix", "url": "http://stream.radioparadise.com/rock-192", "cc": "US", "tag": "rock", "kbps": 192, "col": "#FF8A3D"},
        {"name": "RP Global Mix", "url": "http://stream.radioparadise.com/global-192", "cc": "US", "tag": "world", "kbps": 192, "col": "#8FB6FF"},
        {"name": "Radio Swiss Classic", "url": "http://stream.srg-ssr.ch/m/rsc_de/mp3_128", "cc": "CH", "tag": "classical", "kbps": 128, "col": "#C9A0FF"},
        {"name": "Radio Swiss Jazz", "url": "http://stream.srg-ssr.ch/m/rsj/mp3_128", "cc": "CH", "tag": "jazz", "kbps": 128, "col": "#7AA7FF"}],
        "folders": [
        {"name": "Favorites", "kind": "fav", "arg": "", "col": "#FF8BCB", "icon": "heart"},
        {"name": "Top", "kind": "top", "arg": "", "col": "#FF8A65", "icon": "fire"},
        {"name": "Jazz", "kind": "tag", "arg": "jazz", "col": "#7AA7FF", "icon": "note"},
        {"name": "News & Talk", "kind": "tag", "arg": "news", "col": "#FF6B6B", "icon": "mic"},
        {"name": "Ambient", "kind": "tag", "arg": "ambient", "col": "#7CC47F", "icon": "note"},
        {"name": "Classical", "kind": "tag", "arg": "classical", "col": "#C9A0FF", "icon": "note"},
        {"name": "Rock", "kind": "tag", "arg": "rock", "col": "#FF8A3D", "icon": "note"},
        {"name": "USA", "kind": "cc", "arg": "US", "col": "#8FB6FF", "icon": "globe"},
        {"name": "France", "kind": "cc", "arg": "FR", "col": "#8FB6FF", "icon": "globe"},
        {"name": "Russia", "kind": "cc", "arg": "RU", "col": "#8FB6FF", "icon": "globe"}]},
    # The Radio's main screen's parts (RADIO_PARTS): its look as the user picked it (radio7.html variant 8) — the time,
    # the station big, the song, STATIONS and VOLUME (a word, an icon over it), the line between them, the equalizer,
    # Play / Stop; the button's icon — a key of ICONS (gl_ic24: the gallery's icons)
    "rtime": {"name": "Time", "size": 24, "weight": 660, "width": 100, "spacing": 0, "color": "#FFF8EE"},
    "rname": {"name": "Station", "size": 55, "weight": 620, "width": 104, "spacing": 0, "span": 290, "span2": 286, "color": "#FFF8EE"},
    "rsong": {"name": "Song", "size": 22, "weight": 620, "width": 104, "spacing": 0, "span": 328, "color": "#9E9E9E"},
    "rbtn": {"name": "Button", "what": "stations", "text": "STATIONS", "icon": "menu", "size": 16, "weight": 620,
             "width": 104, "spacing": 2, "scale": 1.04, "color": "#FFB98A"},
    "rline": {"name": "Line", "span": 37, "color": "#3A3A40"},
    "rrays": {"name": "Equalizer", "sides": "both", "scale": 1.21, "color": "#FFB98A", "color2": "#FF8A3D", "color3": "#FFF1E4"},
    "rplay": {"name": "Play / Stop", "color": "#FF8A3D", "color2": "#2A1200"},
    "rbrowse": {"name": "Stations"}, "rfolder": {"name": "Folder"}, "rvolume": {"name": "Volume"},
    # the Games (games.h): self-playing snakes, each its own look
    "snkdots": {"name": "Dot Snake"}, "snkspace": {"name": "Comet"},
    "snkiso": {"name": "Voxel Snake"},
    # The Steps screen's parts (stepscreen.h; PopkaStudio's own): each on both pages — today and the week; the goal (the
    # same in each, and in the Steps pill), the chart's accent (the pill's ring too)
    "stnum": {"name": "Number", "size": 64, "weight": 660, "width": 100, "spacing": 0, "color": "#FFF8EE", "goal": 10000},
    "stcap": {"name": "Caption", "size": 20, "weight": 620, "width": 104, "spacing": 0, "color": "#9E9E9E", "goal": 10000},
    "stfoot": {"name": "Footer", "size": 20, "weight": 620, "width": 104, "spacing": 0, "color": "#FF8A80", "goal": 10000},
    "stchart": {"name": "Chart", "scale": 1, "color": "#FF8A80", "color2": "#4A4C52", "color3": "#7A7A7A", "goal": 10000},
    # The face's widgets from the twenty mockups (widgets.h): what a curved line says (CURVES) and where (angle), the
    # info line's format (INFOS); the editor's Face folder has them ready (state.js FACE_PRESETS)
    "curve": {"name": "Curved text", "what": "shortdate", "angle": 0, "radius": 196, "size": 19, "weight": 650,
              "width": 100, "spacing": 3, "color": "#9E9E9E"},
    "stepring": {"name": "Steps ring", "scale": 1, "radius": 224, "color": "#FF8A80", "color2": "#2A2B2E", "goal": 10000},
    # the battery's charge as Steps ring's (FL_BATRING): the radius goes in p
    "batring": {"name": "Battery ring", "scale": 1, "radius": 224, "color": "#6DD58C", "color2": "#2A2B2E"},
    "weekarc": {"name": "Week", "angle": 0, "radius": 190, "size": 18, "weight": 650, "width": 100, "spacing": 0,
                "color": "#9E9E9E", "color2": "#5E5F64", "color3": "#FF8A80"},
    "infoline": {"name": "Info line", "format": "words", "size": 18, "weight": 620, "width": 100, "spacing": 0,
                 "color": "#9E9E9E", "color3": "#FF8A80"},
    "forecast": {"name": "Forecast", "angle": 0, "scale": 0.5, "radius": 168, "size": 15, "weight": 700, "width": 100,
                 "spacing": 0, "color": "#FFF8EE", "color2": "#5E5F64"},
    "dateframe": {"name": "Date frame", "gap": 160, "size": 15, "weight": 650, "width": 100, "spacing": 4,
                  "color": "#9E9E9E", "color2": "#3A3B40"},
    "dotclock": {"name": "Dot clock", "scale": 1, "color": "#FFF8EE", "color2": "#1E1F23", "color3": "#FF8A80"},
    "feels": {"name": "Feels like", "size": 20, "weight": 620, "width": 104, "spacing": 0, "color": "#A2A2A2"},
    # The gallery (HaloWatch.ino: TEXT, CARD_HI, the scroll indicator's colors); a card — a plain one, to fill in
    "title": {"name": "Title", "text": "Gallery", "color": "#FFF8EE"},
    "card": {"name": "Card", "text": "Card", "subtitle": "Description", "icon": "star", "color": "#A8C7FA",
             "color2": "#2E3034", "live": False},  # (live: a rectangle's big weather card — gallery_rect.h)
    "edge": {"name": "More button", "text": "More", "color": "#2E3034"},
    "scroll": {"name": "Scroll indicator", "color": "#C6C6C6", "color2": "#333333"},
    # Steps (not on HaloWatch: PopkaStudio's, face.h FL_STEPS): the pill, its number, the ring and the shoe; the goal
    "steps": {"name": "Steps", "scale": 1, "spacing": 0, "color": "#2D2F2F", "color2": "#F8F7F9", "color3": "#FF8A80",
              "goal": 10000, "pill": True},
    # Stars (projects/Orbit's starry background, stars.h FL_STARS): how many, brightness (scale), twinkling, meteors/min
    "stars": {"name": "Stars", "scale": 1, "count": 90, "twinkle": 1, "meteors": 6, "color": "#C8DCFF"},
    # Pixel art drawn cell by cell (pixelart.h): Popka, the parrot — its size (scale), the turn (degrees), its notes
    # (sparkles: off, around it, all over the screen)
    "parrot": {"name": "Popka", "scale": 1, "angle": 0, "sparkles": "around"},
    # About (device.h; PopkaStudio's own, web/mockups/hardware.html variant 2): a gallery card with a live value and
    # picture (what — DEVS; its label, icon, accent, the card's color) and a card's own screen (what, the accent); Power —
    # variant 10's battery page
    "devcard": {"name": "Live card", "what": "cpu", "text": "Processor", "icon": "chip", "color": "#A8C7FA",
                "color2": "#1B1B1F"},
    "device": {"name": "Device screen", "what": "cpu", "color": "#A8C7FA"},
    "charge": {"name": "Power"},
    # The quick settings panel of a rectangle's home (shade_rect.h; App → Shade): its look and accent
    "shade": {"name": "Quick settings", "look": "full", "color": "#A8C7FA"},
    # A clock in one of sixteen looks (sclock.h; Layers → Clock): its look, size and three colors (what each is — the look's)
    "sclock": {"name": "Clock", "look": "hairline", "scale": 1, "color": "#FFF8EE", "color2": "#FF8A80",
               "color3": "#5E5F64"},
    # The agent's moods (agent.h; Layers → Agent): its look (a dot face or a dot orb), a mood of the look or "all", size, dots
    "agent": {"name": "Agent", "look": "face", "mood": "happy", "scale": 1, "color": "#FFA630"},
    # Dot morph (morph.h; Layers → Agent): what it shows, the weather's look, how the dots fly, their colors, how alive
    # they are (0..100), how fast they fly (%), how dense; its text; a replay count (the same picture flows again)
    "morph": {"name": "Dot morph", "picture": "orb", "weather": "rain", "flight": "wave", "palette": "solid", "life": 60,
              "speed": 100, "density": "normal", "text": "Привет, как дела?", "replay": 0, "lang": "ru", "scale": 1,
              "color": "#FFF8EE", "color2": "#8FB6FF"},
    # Dot flow (flow.h; Layers → Development): the face, the background, how the dots fly, who goes where, the finger's
    # touch, Move (a finger drags a widget); two counters — a press of "bring the notifications back" / "reset the
    # arrangement" adds one (Live: the board does it)
    # the motion's sliders: speed %, start (a push at the start) and end (0 — a long soft landing, 100 — fast, stopping
    # short), dots % (the sampling grid: fewer — bigger dots). The defaults — the user's own Load of 27 Nov 2026 (Project 3
    # rev 84, 17:48: "сделай по умолчанию"): Big, fireflies, 112 %, word to word, 200 / 41 / 69 / 42
    "flow": {"name": "Dot flow", "face": "big", "bg": "flies", "flight": "swarm", "pairing": "elems", "parts": False,
             "refill": 0, "scale": 1.12, "speed": 200, "ease_in": 41, "ease_out": 69, "dots": 42,
             "pfont": "vector", "pdot": "smooth", "pfill": 84, "pbig": "grid", "wview": "big", "wsky": "rain",
             "plook": "ours", "ptop": "notes",
             "avar": "below", "atext": "fade", "avoice": "mic", "aqsize": "100", "aasize": "100"},
    # Liquid / Focus (shift.h; Layers → Development): its look, its tempo; a counter — a press of "bring the
    # notifications back" adds one (Live: the board does it)
    "shift": {"name": "Mercury", "look": "liquid", "tempo": "normal", "refill": 0, "scale": 1, "grain": 35},  # (grain: Glow's, 0..100)
    # A part of Dot flow's face (flow.h FPT_*): which; where it stands and its size — as any layer (dx, dy, scale)
    "fpart": {"name": "Dot flow part", "part": "clock", "scale": 1},
    # The weather widgets (wxwidgets.h): the main font (size …) and a second one for the small words (size2); scale —
    # the icons' size (Curve, Week), the picture's (Wear, Buddy, Pixels)
    "wxdigits": {"look": "side", "name": "Weather digits", "size": 214, "weight": 760, "width": 100, "spacing": -6, "size2": 16,
                 "color": "#FFF8EE", "color2": "#9E9E9E", "lines": True},
    "wxcurve": {"look": "band", "name": "Temperature curve", "scale": 0.48, "size": 18, "weight": 660, "width": 100, "spacing": 0,
                "size2": 13, "color": "#FFF8EE", "color2": "#9E9E9E"},
    "wxbaro": {"look": "side", "name": "Barometer", "size": 13, "weight": 620, "width": 104, "spacing": 0, "size2": 19,
               "color": "#FF8A80", "color2": "#5E5F64", "color3": "#C8A464"},
    "wxwear": {"look": "side", "name": "What to wear", "scale": 1, "size": 24, "weight": 620, "width": 104, "spacing": 1, "size2": 17,
               "color": "#9E9E9E"},
    "wxbuddy": {"look": "side", "name": "Weather buddy", "scale": 1, "size": 30, "weight": 660, "width": 100, "spacing": 0, "size2": 20,
                "color": "#2D2F2F", "color2": "#FFF8EE"},
    "wxpixel": {"look": "whole", "name": "Pixel weather", "scale": 1, "size": 14, "weight": 620, "width": 104, "spacing": 3,
                "color": "#9E9E9E", "color3": "#FFF8EE", "clock": True},
    "wxweek": {"look": "band", "name": "Week ahead", "scale": 0.55, "size": 16, "weight": 660, "width": 100, "spacing": 0, "size2": 14,
               "color": "#FFF8EE", "color2": "#9E9E9E", "color3": "#FF8A80"},
}
DEFAULTS["piece"] = {"name": "Piece", "scale": 1, "piece": "", "vals": {}}  # (which; its fields' values — pieces.values)
PIXEL_ART = ["parrot"]  # the pixel art layers: what is around the picture (p2), its trail (p3)
# The gallery's icons: Font Awesome (tools/fonts/fa-solid-900.ttf) at HaloWatch's ic24 size; the first five — the
# icons of HaloWatch's cards (Pages, Alarm, Music, Weather, Settings). The page has the same list (state.js: ICONS)
ICONS = {"chevron": 0xF054, "bell": 0xF0F3, "music": 0xF001, "sun": 0xF185, "gear": 0xF013, "heart": 0xF004,
         "moon": 0xF186, "gauge": 0xF624, "clock": 0xF017, "calendar": 0xF073, "envelope": 0xF0E0, "phone": 0xF095,
         "wifi": 0xF1EB, "location": 0xF3C5, "user": 0xF007, "house": 0xF015, "search": 0xF002, "play": 0xF04B,
         "radio": 0xF8D7, "chart": 0xF201, "pulse": 0xF21E, "battery": 0xF240, "bolt": 0xF0E7, "volume": 0xF028, "contrast": 0xF042,
         "gamepad": 0xF11B, "camera": 0xF030, "coffee": 0xF0F4, "run": 0xF70C, "snow": 0xF2DC, "drop": 0xF043,
         "cloud": 0xF0C2, "fire": 0xF06D, "star": 0xF005, "bulb": 0xF0EB, "car": 0xF1B9, "plane": 0xF072,
         "stopwatch": 0xF2F2, "image": 0xF03E, "chat": 0xF086, "wrench": 0xF0AD, "lock": 0xF023, "menu": 0xF0C9,
         "tv": 0xF26C, "mic": 0xF130, "chip": 0xF2DB, "memory": 0xF538, "thermo": 0xF2C9, "download": 0xF019, "palette": 0xF53F}
# HaloWatch's fonts of the gallery (its halo.conf: t_title, t24, t20, ic24) — in every PopkaWatch, as gl_*
GALLERY_FONTS = [
    "font  gl_title  GoogleSansFlex.ttf  34  latin punct \"é\"  @wght=620,wdth=104,ROND=100   # the gallery: titles, stubs",
    "font  gl_t24    GoogleSansFlex.ttf  24  latin punct \"é\"  @wght=620,wdth=104,ROND=100   # cards' titles, the button",
    "font  gl_t20    GoogleSansFlex.ttf  20  latin punct  @wght=620,wdth=104,ROND=100   # the line under a card's title",
    "font  gl_ic24   fa-solid-900.ttf    24  " + " ".join(f"0x{c:04x}" for c in ICONS.values())
    + " 0xf067 0xf068   # cards' icons; the player's + and −",
]
# Display's and Battery's own (HaloWatch's ic32, n48, ic18): only in a firmware with them (and in the template — the
# page's engine draws every project)
SETTINGS_FONTS = {
    "display": ["font  gl_ic32   fa-solid-900.ttf    32  0xf068 0xf067   # Display: the slider's minus and plus"],
    "battery": ["font  gl_n92    GoogleSansFlex.ttf  92  digits \"%-\" @wght=660,ROND=100   # Battery: the percent"],
    "stchart": ["font  gl_t16    GoogleSansFlex.ttf  16  digits \"APMTWFS\" @wght=620,wdth=104,ROND=100   # Steps: hours, days"],
    "recorder": ["font  gl_n44    GoogleSansFlex.ttf  44  digits \":\" @wght=660,ROND=100   # Recorder: the timer",
                 "font  gl_rc32   fa-solid-900.ttf    32  0xf04b 0xf04c 0xf028   # Recorder: play, pause, the volume"],
    ("devcard", "device", "charge"): [
        "font  gl_n80    GoogleSansFlex.ttf  80  digits \"%.,°−-\" @wght=660,ROND=100   # About, Power: the big number",
        "font  gl_n34    GoogleSansFlex.ttf  34  digits punct \"KBdg\" @wght=660,ROND=100   # About: a card's value",
        "font  gl_c16    GoogleSansFlex.ttf  16  digits punct \"ABCDEFGHIJKLMNOPQRSTUVWXYZ\" @wght=620,wdth=104,ROND=100"
        "   # About, Power: the words along the arc, small captions"],
}
# A rectangle's own (gallery_rect.h): written into its firmware and, for its page, built by engine/build.sh
RECT_FONTS = [
    "font  gl_r_title  GoogleSansFlex.ttf  36  latin punct \"é\"  @wght=620,wdth=104,ROND=100   # the gallery's title",
    "font  gl_r_t28    GoogleSansFlex.ttf  28  latin punct \"é\"  @wght=620,wdth=104,ROND=100   # cards' titles",
    "font  gl_r_ic28   fa-solid-900.ttf    28  " + " ".join(f"0x{c:04x}" for c in ICONS.values()) + "   # cards' icons",
    "font  gl_r_n64    GoogleSansFlex.ttf  64  digits \"°-\"  @wght=660,ROND=100   # the live card's temperature",
    "font  gl_r_t32    GoogleSansFlex.ttf  32  latin punct \"é\"  @wght=620,wdth=104,ROND=100   # the player's artist, Settings' rows, a game's card",
]
# A rectangle's apps (player_rect.h, recorder_rect.h, settings_rect.h, device_rect.h): only in a firmware with them
RECT_APP_FONTS = {
    ("music", "recorder", "display", "device"): [
        "font  gl_r_ic36   fa-solid-900.ttf    36  0xf185 0xf2db 0xf538 0xf2c9 0xf130 0xf028 0xf004 0xf04b 0xf04c   # the apps' icons"],
    "music": ["font  gl_r_t56    GoogleSansFlex.ttf  56  latin punct \"é\"  @wght=620,wdth=104,ROND=100   # Music: the title"],
    ("music", "video", "radio"): ["font  gl_r_n24    GoogleSansFlex.ttf  24  digits \":\" @wght=660,ROND=100   # Music, Video, Radio: the time"],
    "video": ["font  gl_r_v24    GoogleSansFlex.ttf  24  digits latin punct @wght=620,wdth=104,ROND=100   # Video: the tiles' titles",
              "font  gl_r_n21    GoogleSansFlex.ttf  21  digits \":\" @wght=660,ROND=100   # Video: the tiles' lengths",
              "font  gl_r_n26    GoogleSansFlex.ttf  26  digits \":\" @wght=660,ROND=100   # Video: the clock",
              "font  gl_r_n40    GoogleSansFlex.ttf  40  digits @wght=660,ROND=100   # Video: the volume",
              "font  gl_r_ic64   fa-solid-900.ttf    64  0xf04b 0xf04c 0xf028   # Video: play, pause, the volume"],
    "recorder": ["font  gl_r_n190   GoogleSansFlex.ttf  190  digits \":\" @wght=660,ROND=100   # Recorder: the timer"],
    # Pomodoro (pomodoro_rect.h: variant B and settings S2 of web/mockups/pomodoro-rect.html): the time, the modes'
    # icons (Font Awesome's eye, mug-hot, umbrella-beach), the buttons' (forward-step, rotate-left, gear, xmark, minus,
    # plus), the settings' values, the small words (DURATION, the units); a small rectangle's — COMPACT_APP_FONTS
    "pomodoro": ["font  gl_r_pm_n190  GoogleSansFlex.ttf  190  digits \":\" @wght=660,ROND=100   # Pomodoro: the time",
                 "font  gl_r_pm_ic44  fa-solid-900.ttf    44  0xf06e 0xf7b6 0xf5ca   # Pomodoro: the modes' icons",
                 "font  gl_r_pm_ic30  fa-solid-900.ttf    30  0xf051 0xf0e2 0xf013 0xf00d 0xf068 0xf067   # Pomodoro: the buttons",
                 "font  gl_r_pm_n40   GoogleSansFlex.ttf  40  digits @wght=660,ROND=100   # Pomodoro: the settings' values",
                 "font  gl_r_pm_t18   GoogleSansFlex.ttf  18  latin punct @wght=620,wdth=104,ROND=100   # Pomodoro: the small words"],
    # The quick settings panel (shade_rect.h): the clock, the weather, the tiles' labels; Font Awesome's wifi, clock,
    # volume-xmark, lock, power-off, music, microphone, film, sun, gear, play, pause, volume-high, the sky (4)
    "shade": ["font  gl_sh_n64    GoogleSansFlex.ttf  64  digits \":\" @wght=660,ROND=100   # Shade: the big clock",
              "font  gl_sh_n40    GoogleSansFlex.ttf  40  digits \"°-\" @wght=660,ROND=100   # Shade: the temperature",
              "font  gl_sh_n32    GoogleSansFlex.ttf  32  digits \":°-\" @wght=660,ROND=100   # Shade: the small clock",
              "font  gl_sh_t22    GoogleSansFlex.ttf  22  digits latin punct \"é°·\" @wght=620,wdth=104,ROND=100   # Shade: labels, the date",
              "font  gl_sh_t20    GoogleSansFlex.ttf  20  digits latin punct \"é°·\" @wght=620,wdth=104,ROND=100   # Shade: a pod's label",
              "font  gl_sh_t18    GoogleSansFlex.ttf  18  digits latin punct \"é°·\" @wght=620,wdth=104,ROND=100   # Shade: the lines under",
              "font  gl_sh_t16    GoogleSansFlex.ttf  16  digits latin punct \"é°·\" @wght=620,wdth=104,ROND=100   # Shade: a pod's line",
              "font  gl_sh_ic26   fa-solid-900.ttf    26  0xf1eb 0xf017 0xf6a9 0xf023 0xf011 0xf001 0xf130 0xf008 0xf185 0xf013 "
              "0xf04b 0xf04c 0xf028 0xf6c4 0xf0c2 0xf73d   # Shade: the icons",
              "font  gl_sh_ic44   fa-solid-900.ttf    44  0xf001 0xf6c4 0xf185 0xf0c2 0xf73d   # Shade: the note, the sky"],
    "display": ["font  gl_r_n72    GoogleSansFlex.ttf  72  digits \"%\" @wght=660,ROND=100   # Settings: the percent",
                "font  gl_r_t44    GoogleSansFlex.ttf  44  \"Brightnes\" @wght=620,wdth=104,ROND=100   # Settings: its label"],
    "device": ["font  gl_r_n110   GoogleSansFlex.ttf  110  digits \"%.,°−-\" @wght=660,ROND=100   # About: the big number",
               "font  gl_r_n36    GoogleSansFlex.ttf  36  digits punct \"KBdg\" @wght=660,ROND=100   # About: the list's values"],
}
# A small rectangle (a passport's "compact": the WT32-SC01 Plus, 320 x 480 either way up) shows a rectangle's screens at
# 0.7 of their size (face.h: RK): the same fonts, under the same names, made at 0.7 of their sizes — and one more of its
# own, the line under a card's title (the watch's 20 px would be as big as the title here)
COMPACT_K = 0.7
COMPACT_FONTS = ["font  gl_c_t14    GoogleSansFlex.ttf  14  latin punct  @wght=620,wdth=104,ROND=100   # the line under a card's title"]
# A small rectangle's own fonts of an app, in place of its RECT_APP_FONTS × 0.7 (that would not fit): Pomodoro's time
# (the WT32's; the square's — SQUARE_APP_FONTS), icons, values (pomodoro_rect.h)
COMPACT_APP_FONTS = {
    "pomodoro": ["font  gl_c_pm_n84   GoogleSansFlex.ttf  84  digits \":\" @wght=660,ROND=100   # Pomodoro: the time",
                 "font  gl_c_pm_ic24  fa-solid-900.ttf    24  0xf06e 0xf7b6 0xf5ca   # Pomodoro: the modes' icons",
                 "font  gl_c_pm_ic22  fa-solid-900.ttf    22  0xf051 0xf0e2 0xf013 0xf00d 0xf068 0xf067   # Pomodoro: the buttons",
                 "font  gl_c_pm_n24   GoogleSansFlex.ttf  24  digits @wght=660,ROND=100   # Pomodoro: the settings' values"],
}


# Russian on the screen (lang.h, 14 Dec 2026): the fonts that have any Latin letter (words, or units beside numbers: "min",
# "KB", "V", "hPa") get the Cyrillic letters — capitals only for a font of capitals (the date's, the arcs'), all of them
# for one with small letters too. Google Sans Flex has none: they
# come from Nunito (+else=, its capitals as tall; Nunito's weight a step above, as the Radio's and the Agent's fonts have
# it). A font of digits alone and an icon font stay as they are
CYR_UPPER = "АБВГДЕЁЖЗИЙКЛМНОПРСТУФХЦЧШЩЪЫЬЭЮЯ"
# A font of a few Latin letters (a unit, one word): only the letters of its Russian word — a big number font with the
# whole alphabet for "КБ" grew by 15 KB (lang.h: the words these fonts draw)
CYR_FEW = {"BKdg": "КБд",          # About's values: 84 КБ, −63 дБ, 1,00 g
           "V": "В",               # Power's values: 4,08 В
           "Pah": "гПа",           # the barometer's: 1023 гПа
           "AMNPow": "Сейчас",     # Hourly: Сейчас (the hours: 24, digits)
           "AMP": "",              # Forecast's hours: digits in Russian
           "Feikls": "Ощуаетсяо",  # Feels like: Ощущается
           "Beghinrst": "Яркость",  # Settings' label
           "z": ""}                # the weather buddy's sleep
_cyr_has = {}


def _font_has_cyrillic(file):
    if file not in _cyr_has:
        try:
            _cyr_has[file] = 0x0416 in ha.font_cmap(ha.font_path(file))  # (Ж)
        except Exception:
            _cyr_has[file] = False
    return _cyr_has[file]


def cyrillic(line):
    """A halo.conf font line (or a spec without "font NAME") with the Cyrillic letters its words need (see above);
    anything else — as it is."""
    code, comment = line, ""
    quote = False
    for i, c in enumerate(line):  # (the comment: a # after a space, outside quotes)
        if c == '"':
            quote = not quote
        elif c == "#" and not quote and i and line[i - 1].isspace():
            code, comment = line[:i].rstrip(), " " + line[i:]
            break
    try:
        p = shlex.split(code)
    except ValueError:
        return line
    if not p:
        return line
    if p[0] == "font":
        p = p[2:]
    if len(p) < 2 or not p[0].endswith(".ttf") or p[0].startswith(("fa-", "Material")):
        return line
    chars, weight, alt, named = "", 620, None, False
    for s in p[2:]:
        if s.startswith("@"):
            m = re.search(r"wght=(\d+)", s)
            weight = int(m.group(1)) if m else weight
        elif s.startswith("+else="):
            alt = s
        elif s.startswith("+"):
            continue
        else:
            named = named or s in ("latin", "lower", "upper")
            chars += chr(int(s, 16)) if re.fullmatch(r"0x[0-9a-fA-F]+", s) else ha.SETS.get(s, s)
    if any("Ѐ" <= c <= "ӿ" for c in chars):
        return line  # (it has them already: the Radio's, the Agent's)
    lower = sum(c.islower() and c.isascii() for c in set(chars))
    upper = sum(c.isupper() and c.isascii() for c in set(chars))
    comma = "." in chars and "," not in chars  # (Russian fractions: «4,08» — lang_comma)
    few = None if named else CYR_FEW.get("".join(sorted({c for c in chars if c.isascii() and c.isalpha()})))
    if few is not None:
        add = f'"{few}{"," if comma else ""}"' if few or comma else ""
        if not add:
            return line
    elif lower:
        add = "cyrillic" + (' ","' if comma else "")
    elif upper:
        add = f'"{CYR_UPPER}{"," if comma else ""}"'
    elif comma:
        return f'{code} ","{comment}'
    else:
        return line
    if not alt and not _font_has_cyrillic(p[0]):
        add += f" +else=Nunito.ttf:{min(1000, max(200, round(weight * 1.15 / 50) * 50))}"
    return f"{code} {add}{comment}"


def lang_bits(project):
    """The words' language as lang.h takes it (engine.js langBits — the same): a bit a kind of layer — its words in Russian
    (any of its layers in Russian: its own Language, else the project's; a part's words are its app's), bit 127 — the
    project's own. -> (16 bytes, any Russian at all)"""
    ru = clean_functions(project)["lang"]["on"]
    seen = {}
    for scr in clean_screens(project):
        for layer in scr["layers"]:
            kind = WORDS_OWNER.get(layer["type"], layer["type"])
            seen[kind] = seen.get(kind, False) or layer.get("words") == "ru" or (layer.get("words") != "en" and (ru or kind in RU_FIRST))
    bits = bytearray(16)
    for kind, k in KINDS.items():
        if kind != "piece" and seen.get(kind, ru):  # (a piece asks the project's own: piece.h russian())
            bits[k >> 3] |= 1 << (k & 7)
    if ru:
        bits[15] |= 0x80
    return bytes(bits), any(bits)


OWN_CYRILLIC = ("shift", "morph")  # (their letters are Dot morph's: MORPH_FONT has the Russian ones already)


def lang_letters(project):
    """Do the firmware's fonts need the Russian letters (cyrillic()): Russian words in any kind but those that carry their
    own — a Focus alone (Russian unless its layer says EN: RU_FIRST) leaves every other font as it was."""
    bits = lang_bits(project)[0]
    own = {KINDS[k] for k in OWN_CYRILLIC if k in KINDS}
    return any(bits[k >> 3] >> (k & 7) & 1 for k in range(128) if k not in own)


with open(os.path.join(HERE, "web/js/words-ru.json"), encoding="utf-8") as _f:
    WORDS_RU = {k: v for k, v in json.load(_f).items() if k != "_"}  # (the studio's own words in Russian — engine.js too)


def localize(project, screens):
    """The studio's own words on the board's screen (a card's title and line, a screen's name, a button's word) in
    Russian where that layer speaks it (lang.h; words-ru.json); a word the user typed stays. -> screens, changed in place;
    each layer's "_ru" — its language, so Live sees a change of it (live_key)."""
    ru = clean_functions(project)["lang"]["on"]
    for scr in screens:
        if ru:
            scr["name"] = WORDS_RU.get(scr["name"], scr["name"])
        for layer in scr["layers"]:
            mine = layer.get("words") == "ru" or (layer.get("words") != "en" and ru)
            layer["_ru"] = mine
            if mine:
                for key in ("text", "subtitle"):
                    if isinstance(layer.get(key), str) and layer["type"] != "morph":
                        layer[key] = WORDS_RU.get(layer[key], layer[key])
    return screens


def cyj(lines):
    """Font lines for a page's engine: always with the Russian letters (lang.h), one a line."""
    return "\n".join(cyrillic(line) if line.startswith("font") else line for line in lines)


WORDS_OWNER = {"tpart": "timer", "vpart": "vacuum", "fpart": "flow", "kpart": "talk", "mpart": "gpsmap"}  # (a part's words: its app's — lang.h)
RU_FIRST = {"shift"}  # (Liquid / Focus spoke Russian before Language came: Russian unless their layer says EN)


def compact_fonts(lines, k=COMPACT_K):
    """A rectangle's font lines at a small rectangle's sizes (COMPACT_K; none under 10 px) — or at k of their sizes: a
    small watch's interface (its passport's "fonts_k": the LCD 1.83's 0.585 of the 2.06's — WATCH_SX in the firmware)."""
    return [re.sub(r"^(font\s+\S+\s+\S+\s+)(\d+)(?=\s)", lambda m: m.group(1) + str(max(10, round(int(m.group(2)) * k))), line)
            for line in lines]


def is_compact(board, way=None):
    return bool(variant(board, way).get("compact"))


# A square (the 4″ 480 x 480 board: a small rectangle as wide as it is tall — HALO_SQUARE in its port) has its own
# layouts of some screens (web/mockups/square-screens.html) and the few fonts they need beyond the small rectangle's:
# the launcher's icons (2D), its weather tile's sky and temperature; About's icons with the battery (6C); Power's
# tiles' numbers (square-battery.html 2B); the Recorder's timer (square-media.html 2B)
SQUARE_FONTS = [
    "font  gl_q_ic30   fa-solid-900.ttf    30  " + " ".join(f"0x{c:04x}" for c in ICONS.values()) + "   # the gallery's tiles: icons",
    "font  gl_q_ic48   fa-solid-900.ttf    48  0xf6c4 0xf185 0xf0c2 0xf73d   # the gallery's weather tile: the sky",
    "font  gl_q_n28    GoogleSansFlex.ttf  28  digits \"°-\"  @wght=660,ROND=100   # the gallery's weather tile: the temperature"]
SQUARE_APP_FONTS = {
    "device": ["font  gl_q_ic22   fa-solid-900.ttf    22  0xf2db 0xf538 0xf2c9 0xf130 0xf240   # About: the rows' icons"],
    "charge": ["font  gl_q_n34    GoogleSansFlex.ttf  34  digits \". °V—\"  @wght=660,ROND=100   # Power: the tiles' numbers"],
    "recorder": ["font  gl_q_n64    GoogleSansFlex.ttf  64  digits \":\"  @wght=660,ROND=100   # Recorder: the timer"],
    "pomodoro": ["font  gl_q_pm_n104  GoogleSansFlex.ttf  104  digits \":\" @wght=660,ROND=100   # Pomodoro: the time"],
    # Who is home (presence.h): names, the rooms' words, "since 21:54"; Font Awesome's bed, kitchen-set, couch, door-open
    "presence": ["font  gl_pr_t24   GoogleSansFlex.ttf  24  latin  @wght=620,wdth=104,ROND=100   # Presence: List's names",
                 "font  gl_pr_t22   GoogleSansFlex.ttf  22  latin  @wght=620,wdth=104,ROND=100   # Presence: List's rooms, Table's names",
                 "font  gl_pr_t17   GoogleSansFlex.ttf  17  latin  @wght=620,wdth=104,ROND=100   # Presence: Rails' names and rooms",
                 "font  gl_pr_t15   GoogleSansFlex.ttf  15  latin \"·\"  @wght=620,wdth=104,ROND=100   # Presence: since, Table's rooms",
                 "font  gl_pr_ic26  fa-solid-900.ttf    26  0xf236 0xe51a 0xf4b8 0xf52b   # Presence: List's icons",
                 "font  gl_pr_ic22  fa-solid-900.ttf    22  0xf236 0xe51a 0xf4b8 0xf52b   # Presence: Rails' and Table's icons"],
}


def is_square(board, way=None):
    p = variant(board, way)
    return bool(p.get("compact")) and p.get("shape") == "rect" and p.get("w") == p.get("h")


# A rectangular watch (a passport's "watch": the 2.06, 410 x 502 — HALO_WATCH in its port) lays some screens out as
# watch screens (web/mockups/watch206-look.html, direction B): pills the whole width, the round watch's sizes. The fonts
# they need beyond the small rectangle's: a pill's title, its icon (with the live weather's sky), the hourly pill's degrees
WATCH_FONTS = [
    "font  gl_w_t28    GoogleSansFlex.ttf  28  latin punct \"é\"  @wght=620,wdth=104,ROND=100   # a pill's title",
    "font  gl_w_ic30   fa-solid-900.ttf    30  " + " ".join(f"0x{c:04x}" for c in ICONS.values()) + " 0xf6c4 0xf73d 0xf01e   # a pill's icon, the sky, Power's Restart",
    "font  gl_w_n26    GoogleSansFlex.ttf  26  digits \"°-\"  @wght=660,ROND=100   # Weather: the hourly pill's degrees",
    "font  gl_w_n30    GoogleSansFlex.ttf  30  digits \" .:%°V—−-KBdgOfmsnAuto\"  @wght=660,ROND=100   # About's tiles, Power's pills: the values"]


# The watch held wide's gallery (gallery_wide.h): Bento's small lines and numbers, its tall tiles' numbers; the Drum's
# and its kin's titles, numbers and icons — in every firmware of the watch held wide (a look can be picked by Live: no Load)
WATCH_WIDE_FONTS = [
    "font  gl_gw_t46   GoogleSansFlex.ttf  46  latin punct \"é\"  @wght=620,wdth=104,ROND=100   # the Drum, Clock: a row's title",
    "font  gl_gw_t52   GoogleSansFlex.ttf  52  latin punct \"é\"  @wght=620,wdth=104,ROND=100   # Band, Letters: a row's title",
    "font  gl_gw_n40   GoogleSansFlex.ttf  40  digits \" .,%°:V\u2014\u2212-OfmsnAuto\"  @wght=660,ROND=100   # the Drum and its kin: a row's number",
    "font  gl_gw_ic38  fa-solid-900.ttf    38  " + " ".join(f"0x{c:04x}" for c in ICONS.values()) + " 0xf6c4 0xf73d   # the Drum: a row's icon, the sky",
    "font  gl_gw_t17   GoogleSansFlex.ttf  17  latin punct \"é\"  @wght=620,wdth=104,ROND=100   # the gallery's looks: small lines",
    "font  gl_gw_n22   GoogleSansFlex.ttf  22  digits \" .,%°:V\u2014\u2212-OfmsnAuto\"  @wght=660,ROND=100   # the gallery's looks: small numbers (Ofms: Always On's \"15 s\", \"1 m\", \"Off\"; nAuto: Theme's \"On\", \"Auto\")",
    "font  gl_gw_n60   GoogleSansFlex.ttf  60  digits \" .,%°:V\u2014\u2212-OfmsnAuto\"  @wght=660,ROND=100   # the gallery's Bento: a tall tile's number",
]


# A rectangular watch's own fonts of an app (only with its layer): the Recorder's timer, Pomodoro's time — the square's
# (recorder_rect.h, pomodoro_rect.h)
WATCH_APP_FONTS = {
    "recorder": ["font  gl_q_n64    GoogleSansFlex.ttf  64  digits \":\"  @wght=660,ROND=100   # Recorder: the timer"],
    "pomodoro": ["font  gl_q_pm_n104  GoogleSansFlex.ttf  104  digits \":\" @wght=660,ROND=100   # Pomodoro: the time"],
    # Timer (timer.h; web/mockups/watch206-timer10.html, layout 2 — tiles; watch206-timer-aod.html, Always On 3)
    "timer": ["font  gl_tm_n120  GoogleSansFlex.ttf  120  digits \":\"  @wght=660,ROND=100   # Timer: Time's up, Timer ended",
              "font  gl_tm_n180  GoogleSansFlex.ttf  180  digits \"<\"  @wght=600,ROND=100   # Timer: Always On's minutes left",
              "font  gl_tm_t30   GoogleSansFlex.ttf  30  latin digits \"+\"  @wght=620,wdth=104,ROND=100   # Timer: Start, Stop, +1 min, min",
              "font  gl_tm_n64   GoogleSansFlex.ttf  64  digits \":\"  @wght=660,ROND=100   # Timer: a tile, the time left",
              "font  gl_tm_t24   GoogleSansFlex.ttf  24  latin digits punct \"+<\u00b7'\"  @wght=620,wdth=104,ROND=100   # Timer: titles, buttons, Always On's line",
              "font  gl_tm_t18   GoogleSansFlex.ttf  18  latin digits \":'\"  @wght=620,wdth=104,ROND=100   # Timer: units, OF 05:00, TIME'S UP, the date",
              "font  gl_tm_ic30  fa-solid-900.ttf    30  0xf067 0xf04b 0xf04c 0xf04d 0xf00c 0xf00d 0xf252   # Timer: the buttons' icons",
              "font  gl_tm_ic44  fa-solid-900.ttf    44  0xf067 0xf252   # Timer: + and the hourglass"],
    "display": ["font  gl_w_n76    GoogleSansFlex.ttf  76  digits \"%\" @wght=660,ROND=100   # Settings held wide: the percent"],
    # Watch face parts (wface.h; the weights are the mockup's — watch206-faces-wide10.html — not the interface's one
    # style: the user picked these faces by their type); Material Symbols outlined: partly, sunny, cloud, rainy, snowy
    "wface": ["font  gl_wf_t27   GoogleSansFlex.ttf  27  latin digits \"°%-\"  @wght=420,ROND=100   # Watch faces: a row's words and numbers",
              "font  gl_wf_b26   GoogleSansFlex.ttf  26  latin  @wght=700,ROND=100   # Watch faces: the date line's day",
              "font  gl_wf_b34   GoogleSansFlex.ttf  34  latin digits  @wght=600,ROND=100   # Watch faces: the date stack's \"28 Aug\"",
              "font  gl_wf_n50   GoogleSansFlex.ttf  50  digits \"°-\"  @wght=300,ROND=100   # Watch faces: the weather stack's degrees",
              "font  gl_wf_t22   GoogleSansFlex.ttf  22  latin  @wght=450,ROND=100   # Watch faces: a stack's dim line",
              "font  gl_wf_m23   JetBrainsMono.ttf   23  latin \"°\"  @wght=500   # Watch faces: the pixel date and percent, the terminal's rows",
              "font  gl_wf_n20   GoogleSansFlex.ttf  20  digits \"%-\"  @wght=600,ROND=100   # Watch faces: the percent alone",
              "font  gl_wf_w94   GoogleSansFlex.ttf  94  digits \":\"  @wght=260,wdth=151,ROND=100   # Watch faces: the wide clock",
              "font  gl_wf_ic34  MaterialSymbolsRounded.ttf  34  0xf172 0xe81a 0xf15c 0xf176 0xe2cd  @FILL=0,wght=300   # Watch faces: the sky",
              "font  gl_wf_ic46  MaterialSymbolsRounded.ttf  46  0xf172 0xe81a 0xf15c 0xf176 0xe2cd  @FILL=0,wght=300   # Watch faces: the stack's sky",
              # (the four styles: the fonts' effects are baked — halo_assets.py +skew, +tube)
              "font  gl_wf_cy172 GoogleSansFlex.ttf  172  digits \":\"  @wght=820,wdth=78,ROND=100  +skew=7   # Cyberpunk: the clock",
              "font  gl_wf_cy21  GoogleSansFlex.ttf  21  latin  @wght=820,ROND=100   # Cyberpunk: the date, the percent",
              "font  gl_wf_cy25  GoogleSansFlex.ttf  25  latin \"°\"  @wght=800,ROND=100   # Cyberpunk: the weather",
              "font  gl_wf_m17   JetBrainsMono.ttf   17  latin  @wght=500   # Cyberpunk: SYS//OK",
              "font  gl_wf_m19   JetBrainsMono.ttf   19  latin  @wght=700   # Terminal: the tabs",
              "font  gl_wf_m122  JetBrainsMono.ttf   122  digits \":\"  @wght=300   # Terminal: the clock",
              "font  gl_wf_m21   JetBrainsMono.ttf   21  latin  @wght=500   # Dots and glyphs: the date, the percent, the word",
              "font  gl_wf_nn146 GoogleSansFlex.ttf  146  digits \":\"  @wght=560,ROND=100  +tube=3.5:2.5   # Neon: the clock",
              "font  gl_wf_nn30  GoogleSansFlex.ttf  30  latin \"·\"  @wght=520,ROND=100  +tube=1.5:1.5   # Neon: the date",
              "font  gl_wf_nn34  GoogleSansFlex.ttf  34  digits \"°%-\"  @wght=480,ROND=100  +tube=1.6:1.5   # Neon: the degrees, the percent"],
    # Vacuum (vacuum.h, the 2.06 held wide): the status, the lines under it and the slider's words, the pages' words, a
    # caption, the battery, the numbers; Font Awesome's couch, kitchen-set, bed, door-open — and check, bolt, angle-down
    "vacuum": ["font  gl_vc_t32   GoogleSansFlex.ttf  32  latin punct  @wght=620,wdth=104,ROND=100   # Vacuum: the status",
               "font  gl_vc_t18   GoogleSansFlex.ttf  18  latin punct \"·²\"  @wght=620,wdth=104,ROND=100   # Vacuum: lines, the slider's words",
               "font  gl_vc_t20   GoogleSansFlex.ttf  20  latin punct  @wght=620,wdth=104,ROND=100   # Vacuum: the mode's and the rooms' words",
               "font  gl_vc_t14   GoogleSansFlex.ttf  14  latin  @wght=620,wdth=104,ROND=100   # Vacuum: a caption",
               "font  gl_vc_n26   GoogleSansFlex.ttf  26  digits \"%\"  @wght=660,ROND=100   # Vacuum: the battery",
               "font  gl_vc_n24   GoogleSansFlex.ttf  24  digits \" ·²min\"  @wght=660,ROND=100   # Vacuum: area and time",
               "font  gl_vc_ic28  fa-solid-900.ttf    28  0xf4b8 0xe51a 0xf236 0xf52b   # Vacuum: the rooms' icons",
               "font  gl_vc_ic16  fa-solid-900.ttf    16  0xf00c 0xf0e7 0xf107   # Vacuum: check, bolt, angle-down",
               "font  gl_vc_ic30  fa-solid-900.ttf    30  0xf015 0xf043   # Vacuum: the knob's house (Dock) and drop (Mop)"],
}


# The rectangular watch's own quick settings panel (shade_watch.h; web/mockups/watch206-shade.html, picked 26 Nov 2026):
# built in the studio — the icons a button may have (Font Awesome; the studio's picker: state.js QS_ICONS, the same list
# and order), baked at two sizes (a size between — the bigger one scaled down); the status line's own icons; the names'
# letters at three sizes, the status line's digits at two
QS_ICONS = {
    "wifi": 0xf1eb, "bluetooth": 0xf294, "volume-high": 0xf028, "volume-low": 0xf027, "volume-xmark": 0xf6a9, "bell": 0xf0f3,
    "bell-slash": 0xf1f6, "moon": 0xf186, "sun": 0xf185, "clock": 0xf017, "power-off": 0xf011, "lock": 0xf023,
    "lock-open": 0xf3c1, "lightbulb": 0xf0eb, "house": 0xf015, "music": 0xf001, "play": 0xf04b, "pause": 0xf04c,
    "forward": 0xf04e, "backward": 0xf04a, "microphone": 0xf130, "radio": 0xf8d7, "stopwatch": 0xf2f2, "hourglass": 0xf254,
    "person-walking": 0xf554, "heart": 0xf004, "bolt": 0xf0e7, "plane": 0xf072, "gear": 0xf013, "fan": 0xf863, "plug": 0xf1e6,
    "tv": 0xf26c, "door-open": 0xf52b, "key": 0xf084, "star": 0xf005, "eye": 0xf06e, "eye-slash": 0xf070,
    "circle-half-stroke": 0xf042, "hand": 0xf256, "gamepad": 0xf11b, "robot": 0xf544, "calendar": 0xf133, "phone": 0xf095,
    "envelope": 0xf0e0, "headphones": 0xf025, "camera": 0xf030, "location-dot": 0xf3c5, "cloud-sun": 0xf6c4,
    "temperature-half": 0xf2c9, "droplet": 0xf043, "fire": 0xf06d, "mug-hot": 0xf7b6, "car": 0xf1b9, "mobile-screen": 0xf3cf,
    "arrows-rotate": 0xf021, "sliders": 0xf1de, "battery-full": 0xf240, "shoe-prints": 0xf54b, "laptop-code": 0xf5fc,
}
RADIO_LETTERS = 'latin cyrillic punct "àáâãäåæçèéêëìíîïñòóôõöøùúûüýÿÀÁÂÃÄÅÆÇÈÉÊËÌÍÎÏÑÒÓÔÕÖØÙÚÛÜÝßœŒšŠžŽłŁńśźżąęćőűĞğİıŞşŢţ’‘€£¥©®™"'  # (the Radio's words; the shade's names)
QS_BRANDS = {"bluetooth"}  # (in Font Awesome's brands: their own small fonts)
_QS_SOLID = " ".join(f"0x{c:04x}" for c in sorted({c for k, c in QS_ICONS.items() if k not in QS_BRANDS}
                                                  | {0xf240, 0xf241, 0xf242, 0xf243, 0xf244, 0xf068, 0xf067, 0xf715,  # (+ the slash: the phone's chip;
                                                     0xf00d, 0xf104, 0xf105, 0xf107}))  # the vacuum's xmark and chevrons)
WATCH_SHADE_FONTS = [
    f"font  gl_qs_ic32  fa-solid-900.ttf    32  {_QS_SOLID}   # Shade: the icons",
    f"font  gl_qs_ic48  fa-solid-900.ttf    48  {_QS_SOLID}   # Shade: the big icons",
    "font  gl_qs_br32  fa-brands-400.ttf   32  0xf294   # Shade: Bluetooth",
    "font  gl_qs_br48  fa-brands-400.ttf   48  0xf294   # Shade: Bluetooth, big",
    f"font  gl_qs_t16   GoogleSansFlex.ttf  16  digits {RADIO_LETTERS} \"°·\" @wght=620,wdth=104,ROND=100 +else=Nunito.ttf:700   # Shade: small names",
    f"font  gl_qs_t20   GoogleSansFlex.ttf  20  digits {RADIO_LETTERS} \"°·\" @wght=620,wdth=104,ROND=100 +else=Nunito.ttf:700   # Shade: the names",
    f"font  gl_qs_t26   GoogleSansFlex.ttf  26  digits {RADIO_LETTERS} \"°·\" @wght=620,wdth=104,ROND=100 +else=Nunito.ttf:700   # Shade: big names",
    "font  gl_qs_n18   GoogleSansFlex.ttf  18  digits \":%°- \" @wght=660,ROND=100   # Shade: the status line's numbers",
    "font  gl_qs_n24   GoogleSansFlex.ttf  24  digits \":%°- \" @wght=660,ROND=100   # Shade: the big numbers",
]
QS_ACTIONS = ("wifi", "mute", "aod", "off", "lock", "vol", "studio", "theme", "nfs", "mapc", "roam", "maphome", "mapdemo", "mapgps")  # (the GPS map, gpsmap.h: nfs — NFS ⇄ classic, mapc — classic, roam — the free ride)
QS_PIECES = ("time", "date", "bat", "pct", "wifi", "bt", "steps", "wx", "mute", "chg", "aod")


def qs_default_items(side):
    """Today's panel (3A) as items — shade_watch.h's qs_default, the same numbers: the brightness the whole width, six
    buttons 3 x 2 (state.js shadeDefault)."""
    if side == "round":  # (the round boards' old Wear OS panel, as it was)
        sx, sy, sw, sh, bx, by, bw, bh, dx, dy = 73, 52, 320, 78, 42, 140, 122, 102, 130, 110
    elif side == "wide":
        sx, sy, sw, sh, bx, by, bw, bh, dx, dy = 22, 34, 458, 84, 22, 130, 146, 100, 156, 110
    else:
        sx, sy, sw, sh, bx, by, bw, bh, dx, dy = 14, 58, 382, 90, 14, 168, 122, 108, 130, 120
    items = [{"k": "s", "x": sx, "y": sy, "w": sw, "h": sh, "look": "seg", "what": "b"}]
    if side != "round":  # (the 2.06 since 3 Dec 2026: the brightness alone)
        return items
    for k, (icon, act) in enumerate((("wifi", "wifi"), ("volume-xmark", "mute"), ("clock", "aod"), ("power-off", "off"),
                                     ("lock", "lock"), ("volume-high", "vol"))):
        items.append({"k": "b", "x": bx + (k % 3) * dx, "y": by + (k // 3) * dy, "w": bw, "h": bh, "shape": "p", "icon": icon,
                      "isize": 30, "tsize": 19, "label": "n", "tap": act, "morph": True})
    return items


def qs_lines(layer, index):
    """The shade layer's lines for shade_watch.h (the command qs; layers.h's QS_LINES): its items and status line; index —
    a screen's id → its number (a button's link). Without items — none: the firmware's own today's panel (state.js
    shadeLines makes the same for the page)."""
    if "items" not in layer:
        return []
    col = lambda v: (v or "-").lstrip("#").upper() if v else "-"
    clean = lambda t, n: re.sub(r" (#[0-9a-fA-F]{2})$", r"\1", "".join(c for c in (t or "") if c not in "|\n\r")[:n])  # (" #1f" at a line's end is its sum)
    say = lambda w: WORDS_RU.get(w, w) if layer.get("_ru") and isinstance(w, str) else w  # (Russian — localize)
    def act(a):
        if not a:
            return "-"
        if a.startswith("s:"):
            i = index.get(a[2:], -1)
            return f"s{i}" if i > 0 else "-"
        return a if a in QS_ACTIONS else "-"
    st = layer.get("status") or {}
    pieces = lambda ps: ",".join(p for p in ps if p in QS_PIECES) or "-"
    lines = ["reset", f"st {st.get('where', 'b')} {st.get('bat', 'i')} {int(st.get('size', 18))} {col(st.get('ink'))} "
                      f"{col(st.get('chip'))} {pieces(st.get('left', []))} {pieces(st.get('right', []))}"]
    pages = [pg for pg in (layer.get("pages") or []) if isinstance(pg, dict)][:6] or [{"id": "main"}]
    pindex = {pg.get("id"): k for k, pg in enumerate(pages)}
    main = pindex.get("main", 0)
    if len(pages) > 1:  # (sideways pages, the main one comes out first: shade.js — the same)
        lines.append(f"pg {len(pages)} {main}" + "".join("|" + clean(say(pg.get("name")), 15) for pg in pages))
        mk = layer.get("marks") or {}  # (the 2.06: where the dots and the name are, their sizes — shade.js, the same)
        d, n = mk.get("dots") or {}, mk.get("name") or {}
        v = lambda o, k: str(int(round(float(o[k])))) if isinstance(o.get(k), (int, float)) else "-"
        lines.append(f"pl {v(d, 'x')} {v(d, 'y')} {v(d, 's')} {v(n, 'x')} {v(n, 'y')} {v(n, 's')}")
    if isinstance(layer.get("unlock"), (int, float)) and int(layer["unlock"]) != 6:  # (locked: hold this long — shade.js)
        lines.append(f"lk {max(0, min(30, int(layer['unlock'])))}")
    if layer.get("motion") == "fade":  # (round: it comes as the gallery does — shade.js shadeLines the same)
        lines.append("mo f")
    page = lambda it: pindex.get(it.get("pg") or "main", main)
    own = [o for o in (layer.get("own") or []) if isinstance(o, dict) and len(o.get("hex") or []) == 48][:12]
    oindex = {o.get("id"): k for k, o in enumerate(own)}
    for k, o in enumerate(own):  # (own icons: 48 x 48 masks, three rows a line — shade.js, the same)
        lines.append(f"ic {k}")
        lines += [f"ib {k} {r} {''.join(o['hex'][r:r + 3])}" for r in range(0, 48, 3)]
    def icon(it):
        name = str(it.get("icon") or "")
        if name.startswith("own:"):
            return f"o{oindex[name[4:]]}" if name[4:] in oindex else "0"
        return f"{QS_ICONS.get(name, 0):x}"
    for i, it in enumerate(layer["items"][:24]):
        box = " ".join(str(int(round(float(it.get(k) or 0)))) for k in ("x", "y", "w", "h"))
        if it["k"] == "v":  # (the robot vacuum: c — the cell, b — the bar; its page)
            lines.append(f"v {i} {box} {it.get('look') if it.get('look') in ('b', 't') else 'c'} {page(it)} {col(it.get('color'))}")
        elif it["k"] == "m":  # (the player: its colours, its page)
            lines.append(f"m {i} {box} {col(it.get('color'))} {col(it.get('on'))} {col(it.get('ink'))} {page(it)}")
        elif it["k"] == "s":
            lines.append(f"s {i} {box} {it.get('look', 'seg')} {it.get('what', 'b')} {col(it.get('color'))} {col(it.get('on'))} {col(it.get('ink'))} {page(it)}")
        else:
            # (shade_watch.h QsItem: the name 48 bytes, the line 40 — a Russian letter takes 2)
            text, sub = clean(say(it.get("text")), 47), clean(say(it.get("sub")), 39)
            while len(text.encode()) > 47: text = text[:-1]
            while len(sub.encode()) > 39: sub = sub[:-1]
            lines.append(f"b {i} {box} {it.get('shape', 'p')} {icon(it)} {col(it.get('color'))} "
                         f"{col(it.get('on'))} {col(it.get('ink'))} {col(it.get('onink'))} {int(float(it.get('isize') or 30))} "
                         f"{int(float(it.get('tsize') or 19))} {it.get('label', 'n')} {act(it.get('tap'))} {act(it.get('hold'))} "
                         f"{1 if it.get('morph', True) else 0} {page(it)}|{text}|{sub}")
    lines.append(f"n {min(24, len(layer['items']))}")
    return lines


# Load over Wi-Fi (ota.h; web/mockups/ota206.html 4B): the watch's "Updating", the percent, "Restarting" — only in a
# firmware that listens
OTA_FONTS = [
    "font  gl_ota_t28   GoogleSansFlex.ttf  28  \"Updating\"  @wght=620,wdth=104,ROND=100   # Load over Wi-Fi: Updating",
    "font  gl_ota_t40   GoogleSansFlex.ttf  40  \"Restarting\"  @wght=620,wdth=104,ROND=100   # Load over Wi-Fi: Restarting",
    "font  gl_ota_n128  GoogleSansFlex.ttf  128  digits \"%\"  @wght=660,ROND=100   # Load over Wi-Fi: the percent"]
# The weather station's screen (station.h — the C6 with System → Weather): the date, the time, the weather, the watch
STATION_FONTS = [
    "font  gl_st_n56   GoogleSansFlex.ttf  56  digits \":-\"  @wght=620,ROND=100   # the weather station: the time",
    "font  gl_st_n38   GoogleSansFlex.ttf  38  digits \"°-\"  @wght=620,ROND=100   # the weather station: the temperature",
    "font  gl_st_n24   GoogleSansFlex.ttf  24  digits \"%-\"  @wght=640,ROND=100   # the weather station: the watch's battery",
    "font  gl_st_n20   GoogleSansFlex.ttf  20  digits \"dhm -ready\"  @wght=600,ROND=100   # the weather station: the watch's run (2d 4h)",
    "font  gl_st_t14   GoogleSansFlex.ttf  14  latin \"°·\"  @wght=580,ROND=100   # the weather station: the date, the city",
    "font  gl_st_t11   GoogleSansFlex.ttf  11  latin \"°·\"  @wght=540,ROND=100   # the weather station: small words",
    "font  gl_st_ic30  fa-solid-900.ttf    30  0xf185 0xf6c4 0xf0c2 0xf73d 0xf2dc   # the weather station: the sky",
    "font  gl_st_ic13  fa-solid-900.ttf    13  0xf0e7   # the weather station: charging"]
OTA_KEY_FILE = os.path.join(HERE, "secrets/ota_key")  # (this Mac's key: only its studio may load its watches over Wi-Fi)
OTA_PORT, OTA_HELLO = 3232, 3233  # (ota.h: TCP — a firmware, UDP — who is here)


def ota_key():
    """This studio's key for the Load over Wi-Fi (made once; secrets/ — never in git, never in the public copy)."""
    try:
        with open(OTA_KEY_FILE, encoding="utf-8") as f:
            key = f.read().strip()
        if re.fullmatch(r"[0-9a-f]{32}", key):
            return key
    except OSError:
        pass
    import secrets as pysecrets
    key = pysecrets.token_hex(16)
    os.makedirs(os.path.dirname(OTA_KEY_FILE), exist_ok=True)
    with open(os.open(OTA_KEY_FILE, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600), "w", encoding="utf-8") as f:
        f.write(key + "\n")
    return key


def ota_in(project, folder, meta, wifi):
    """Does this build listen for a Load over Wi-Fi (ota.h): a Load (not the page's engine, not the folder in git) of a
    project with Wi-Fi on a board whose passport says "ota" (web/mockups/ota206.html 5A: no switch of its own)."""
    return (bool(wifi) and meta is not None and os.path.abspath(folder) != os.path.abspath(FIRMWARE)
            and bool(passport(project.get("board")).get("ota")))


def is_watch(board, way=None):
    return bool(variant(board, way).get("watch"))


def shade_own(board, way=None):
    """A board whose quick settings panel is built in the studio (shade_watch.h): the 2.06, and since 2 Dec 2026 the round
    boards (their old Wear OS panel is its default)."""
    return is_watch(board, way) or variant(board, way).get("shape") == "round"


# The round board's apps of its own: only in a firmware with them; the page's engine — always (build.sh)
ROUND_APP_FONTS = {
    # The quick settings panel — the watch's, built in the studio (shade_watch.h, since 2 Dec 2026): its fonts, and the
    # status line along the top arc's icons at their own size (an arc mask isn't scaled)
    "shade": WATCH_SHADE_FONTS + [
        "font  gl_qs_ic20  fa-solid-900.ttf    20  0xf1eb 0xf6a9 0xf017 0xf0e7 0xf54b 0xf6c4 0xf240 0xf241 0xf242 0xf243 0xf244   # Shade: the arc's icons",
        "font  gl_qs_br20  fa-brands-400.ttf   20  0xf294   # Shade: the arc's Bluetooth"],
}
# Pomodoro (pomodoro.h): the time and the −/+ value, the settings' values; Font Awesome's eye, mug-hot, umbrella-beach,
# forward-step, rotate-left, gear, xmark, chevron-right, chevron-left, minus, plus
ROUND_APP_FONTS["pomodoro"] = [
    "font  gl_pm_n84   GoogleSansFlex.ttf  84  digits \":\" @wght=660,ROND=100   # Pomodoro: the time",
    "font  gl_pm_n40   GoogleSansFlex.ttf  40  digits @wght=660,ROND=100   # Pomodoro: the settings' values",
    "font  gl_pm_ic30  fa-solid-900.ttf    30  0xf06e 0xf7b6 0xf5ca 0xf051 0xf0e2 0xf013 0xf00d 0xf054 0xf053 0xf068 0xf067"
    "   # Pomodoro: the modes' icons, the buttons'"]
# Vacuum (vacuum.h, the round boards' since 2 Dec 2026 — VC_ROUND): the watch's own fonts, the same
ROUND_APP_FONTS["vacuum"] = WATCH_APP_FONTS["vacuum"]
# The GPS map (gpsmap.h): the HUD — the speed, the turn's distance, the street, the N; the turns' icons and home
# (Material Symbols Rounded: turn left / right, slight, sharp, straight, flag, home)
ROUND_APP_FONTS["gpsmap"] = [
    "font  gm_n26   GoogleSansFlex.ttf  26  digits latin punct  @wght=660,ROND=100   # GPS map: the turn's distance",
    "font  gm_t15   GoogleSansFlex.ttf  15  latin digits punct \"…·\"  @wght=620,wdth=104,ROND=100   # GPS map: the street, km/h",
    "font  gm_t22   GoogleSansFlex.ttf  22  latin digits punct \"…·\"  @wght=660,wdth=104,ROND=100   # GPS map, the looks: the street's sign",
    "font  gm_c132  GoogleSansFlex.ttf  132  digits  @wght=660,wdth=62,ROND=100   # GPS map, the looks: the speed in the wide strip",
    "font  gm_d56   GoogleSansFlex.ttf  56  digits punct  @wght=660,ROND=100   # GPS map, Tilt: the metres to the turn",
    "font  gm_d66   GoogleSansFlex.ttf  66  digits \"–\"  @wght=660,ROND=100   # GPS map, Road: the speed",
    "font  gm_d54   GoogleSansFlex.ttf  54  digits punct \"NowHere\"  @wght=660,ROND=100   # GPS map, Road: the metres to the turn, Now, Here",
    "font  gm_t28   GoogleSansFlex.ttf  28  latin digits punct \"…·\"  @wght=660,wdth=104,ROND=100   # GPS map, Road: the street along the rim, the message",
    "font  gm_t18   GoogleSansFlex.ttf  18  \"km/h\"  @wght=620,wdth=104,ROND=100   # GPS map, Road: km/h",
    "icon  gm_ic_left      MaterialSymbolsRounded.ttf  84  0xeba6",
    "icon  gm_ic_right     MaterialSymbolsRounded.ttf  84  0xebab",
    "icon  gm_ic_sleft     MaterialSymbolsRounded.ttf  84  0xeba4",
    "icon  gm_ic_sright    MaterialSymbolsRounded.ttf  84  0xeb9a",
    "icon  gm_ic_hleft     MaterialSymbolsRounded.ttf  84  0xeba7",
    "icon  gm_ic_hright    MaterialSymbolsRounded.ttf  84  0xebaa",
    "icon  gm_ic_straight  MaterialSymbolsRounded.ttf  84  0xeb95",
    "icon  gm_ic_finish    MaterialSymbolsRounded.ttf  75  0xf06e",
    "icon  gm_ic_home      MaterialSymbolsRounded.ttf  30  0xe88a",
    "icon  gm_ic_homeb     MaterialSymbolsRounded.ttf  84  0xe88a"]
# The 7-inch board's map (gpsmap.h GM_RECT, 24 Dec 2026): the same names, bigger letters
GPSMAP_RECT_SIZES = {"gm_n26": 40, "gm_t15": 26, "gm_t22": 32, "gm_c132": 230, "gm_d56": 96, "gm_d66": 132, "gm_d54": 84, "gm_t28": 38,
                     "gm_t18": 30, "gm_ic_home": 44}
RECT_APP_FONTS["gpsmap"] = [re.sub(r"^(\w+\s+(\S+)\s+\S+\s+)(\d+)", lambda m: m[1] + str(GPSMAP_RECT_SIZES.get(m[2], m[3])), line)
                            for line in ROUND_APP_FONTS["gpsmap"]]
RECT_APP_FONTS["gpsmap"] += ["font  gm_sh_ic  fa-solid-900.ttf  26  0xf1b9 0xf074 0xf04b 0xf015   # the map's panel: a car, shuffle, play, a house (shade_rect.h)"]
# (mappick.h: the pictures of the themes and the looks — tools/map_pictures.py; ~0.8 MB)
ROUND_APP_FONTS["mappick"] = [
    f"pal   mp_{n:9} {shlex.quote(os.path.join(FIRMWARE, 'mappick', n + '.png').replace(chr(92), '/'))}"
    for n in ("night", "day", "neon", "roadster", "fallout", "cyber", "gtanight", "gtaday", "wide", "tilt")]
RECT_APP_FONTS["mappick"] = ROUND_APP_FONTS["mappick"] + [  # (mappick_rect.h)
    "font  mp_t22  GoogleSansFlex.ttf  19  latin digits  @wght=620,wdth=100,ROND=100   # the map's themes: their names"]
SQUARE_APP_FONTS["vacuum"] = WATCH_APP_FONTS["vacuum"]  # (the square 4B's since 3 Dec 2026 — VC_SQ: the same fonts)
# Phone (phone.h): the button's and the paired line's words, Font Awesome's check for the steps and the big one — the
# 2.06's and the round boards', the same
PHONE_FONTS = ["font  gl_ph_t28   GoogleSansFlex.ttf  28  latin punct  @wght=660,wdth=104,ROND=100   # Phone: the button, the paired line",
               "font  gl_ph_ic22  fa-solid-900.ttf    22  0xf00c   # Phone: a step done",
               "font  gl_ph_ic60  fa-solid-900.ttf    60  0xf00c   # Phone: paired"]
WATCH_APP_FONTS["phone"] = ROUND_APP_FONTS["phone"] = PHONE_FONTS
# Always On's settings (aodset.h): Font Awesome's moon, clock, arrows-left-right, hand — the pills' dots
# Settings › Update (updset.h): Font Awesome's microchip, wifi — the rows' dots; download — the slider's knob
WATCH_APP_FONTS["updset"] = ["font  gl_up_ic26  fa-solid-900.ttf    26  0xf2db 0xf1eb   # Update: the rows' icons",
                             "font  gl_up_ic34  fa-solid-900.ttf    34  0xf019   # Update: the knob's arrow"]
WATCH_APP_FONTS[("aodset", "themeset")] = ["font  gl_ao_ic22  fa-solid-900.ttf    22  0xf186 0xf017 0xf07e 0xf256 0xf53f   # Always On, Theme: the pills' icons"]
# Watch faces (facepick.h): the name under the deck, the tick (Font Awesome's check), the name on the gallery's card
WATCH_APP_FONTS["facepick"] = [
    "font  gl_fp_t26   GoogleSansFlex.ttf  26  latin punct \"é\"  @wght=620,wdth=104,ROND=100   # Watch faces: the face's name",
    "font  gl_fp_n22   GoogleSansFlex.ttf  22  latin punct \"é\"  @wght=660,ROND=100   # Watch faces: the gallery's card — the face that is on",
    "font  gl_fp_ic20  fa-solid-900.ttf    20  0xf00c   # Watch faces: the tick"]
# Agent (talk.h): the question in five weights (a word fills from the thin one to the bold one), the answer and its
# letters with their glow baked (a new letter's flash)
# letters with their glow baked (a new letter's flash) — at the sizes of the project's Agent (its Question size and
# Answer size; the page's engine is built with 31 and 26 and asks /api/font for others: talk_font)
TALK_PARTS = ("q0", "q1", "q2", "q3", "q4", "a", "ag")


# The signs an agent's answer carries beyond letters (21 Dec 2026: "20–21" came out as "2021" — the dash was not in the
# font, talk.h tk_tidy): the dashes, the degree, the quotes, the ellipsis, the number sign, money
TALK_SIGNS = 'punct "“”‘’„№€£₽×±≈•"'


def talk_font(part, qsize=31, asize=26):
    """One of the Agent's fonts as a halo.conf line without the name (part: TALK_PARTS)."""
    # (Google Sans Flex has no Cyrillic — 7 Dec 2026, the Agent heard Russian and drew empty boxes: its letters come from
    # Nunito, as the Radio's and the shade's do, each weight by its own)
    if part in TALK_PARTS[:5]:
        k = int(part[1])
        return (f"GoogleSansFlex.ttf  {qsize}  latin cyrillic {TALK_SIGNS} @wght={(110, 240, 370, 495, 620)[k]},wdth=104,ROND=100"
                f" +else=Nunito.ttf:{(200, 300, 450, 600, 700)[k]}")
    return (f"GoogleSansFlex.ttf  {asize}  latin cyrillic {TALK_SIGNS} @wght=620,wdth=104,ROND=100 +else=Nunito.ttf:700"
            + (" +glow=1.5:5" if part == "ag" else ""))


def talk_fonts(qsize=31, asize=26):
    return [f"font  gl_tk_{part}  {talk_font(part, qsize, asize)}   # Agent: " + (f"the question, weight {k}" if k < 5 else
            "the answer" if part == "a" else "a new letter's flash") for k, part in enumerate(TALK_PARTS)]


WATCH_APP_FONTS["talk"] = talk_fonts()
# Timer's base fonts by their short names (n120, t18, ic30 …): file, size, the rest of the line — a part's font is the
# same at its size (timer_font)
TIMER_FONT_BASE = {m.group(1): (m.group(2), int(m.group(3)), m.group(4)) for m in
                   (re.match(r"font\s+gl_tm_(\w+)\s+(\S+)\s+(\d+)\s+(.*?)\s+#", line) for line in WATCH_APP_FONTS["timer"]) if m}
ROUND_APP_FONTS["talk"] = WATCH_APP_FONTS["talk"]  # (the round boards' page draws the Agent's screens: its engine's fonts)
SQUARE_APP_FONTS["talk"] = WATCH_APP_FONTS["talk"]  # (the 4B's Agent since 7 Dec 2026 — the watch's look one to one)
# Watch (wlink.h, the 4B's room receiver — 9 Dec 2026): the kept watch's name and the button, the pills' words, the
# small lines (the battery, "heard 2 s ago"), Font Awesome's magnifying-glass
SQUARE_APP_FONTS["wlink"] = [
    "font  gl_wl_t28   GoogleSansFlex.ttf  28  latin punct  @wght=660,wdth=104,ROND=100   # Watch: the name, Find watch",
    "font  gl_wl_t22   GoogleSansFlex.ttf  22  latin punct \"·…\"  @wght=620,wdth=104,ROND=100   # Watch: the pills, Connect",
    "font  gl_wl_t17   GoogleSansFlex.ttf  17  latin punct \"·\"  @wght=620,wdth=104,ROND=100   # Watch: the small lines",
    "font  gl_wl_ic26  fa-solid-900.ttf    26  0xf002   # Watch: Find's magnifying glass"]
ROUND_APP_FONTS["radio"] = [  # the Radio (radio.h): names and songs from anywhere in the world
    f"font  gl_ra_n52   GoogleSansFlex.ttf  52  {RADIO_LETTERS} @wght=620,wdth=104,ROND=100 +else=Nunito.ttf:700   # Radio: the station (big)",
    f"font  gl_ra_n32   GoogleSansFlex.ttf  32  {RADIO_LETTERS} @wght=620,wdth=104,ROND=100 +else=Nunito.ttf:700   # Radio: a long station, the lists' heads",
    f"font  gl_ra_t24   GoogleSansFlex.ttf  24  {RADIO_LETTERS} @wght=620,wdth=104,ROND=100 +else=Nunito.ttf:700   # Radio: the cards, the time, the button",
    f"font  gl_ra_t20   GoogleSansFlex.ttf  20  {RADIO_LETTERS} @wght=620,wdth=104,ROND=100 +else=Nunito.ttf:700   # Radio: the song, the cards' lines",
    f"font  gl_ra_t14   GoogleSansFlex.ttf  14  {RADIO_LETTERS} @wght=620,wdth=104,ROND=100 +else=Nunito.ttf:700   # Radio: the small words",
    "font  gl_ra_ic24  fa-solid-900.ttf    24  0xf004 0xf06d 0xf001 0xf0ac 0xf130 0xf04b 0xf04d 0xf0c9 0xf028   # Radio: icons"]
# A rectangle's Radio (radio_rect.h, variant 10 of web/mockups/radio-touch.html — two knobs, as on a radio set): the
# station, the song and the logos' letters, the names under the scale, the knobs' words, the band keys; Font Awesome's
# heart, backward-step, forward-step, play, stop
RECT_APP_FONTS["radio"] = [
    f"font  gl_rr_n48   GoogleSansFlex.ttf  48  digits {RADIO_LETTERS} @wght=620,wdth=104,ROND=100 +else=Nunito.ttf:700   # Radio: the station",
    f"font  gl_rr_t24   GoogleSansFlex.ttf  24  digits {RADIO_LETTERS} @wght=620,wdth=104,ROND=100 +else=Nunito.ttf:700   # Radio: the song, the logos' letters",
    f"font  gl_rr_t18   GoogleSansFlex.ttf  18  digits {RADIO_LETTERS} @wght=620,wdth=104,ROND=100 +else=Nunito.ttf:700   # Radio: the names under the scale",
    "font  gl_rr_t15   GoogleSansFlex.ttf  15  \"VOLUMETNIG\" @wght=620,wdth=104,ROND=100   # Radio: the knobs' words",
    f"font  gl_rr_t12   GoogleSansFlex.ttf  12  digits {RADIO_LETTERS} @wght=620,wdth=104,ROND=100 +else=Nunito.ttf:700   # Radio: the band keys",
    "font  gl_rr_ic48  fa-solid-900.ttf    48  0xf004 0xf048 0xf051 0xf04b 0xf04d   # Radio: the buttons' icons"]
RADIO_KINDS, RADIO_ICONS = ("fav", "top", "tag", "cc"), ("heart", "fire", "note", "mic", "globe")
RADIO_MAX_STATIONS, RADIO_MAX_FOLDERS = 16, 16
TEXT_LEN = 40  # (engine/studio_api.h has room for 40 bytes)
# The letters each kind needs (halo.conf of HaloWatch)
CHARS = {"date": 'digits "ABCDEFGHIJKLMNOPQRSTUVWXYZ, "', "clock": 'digits ":-"', "weather": 'digits "°-"',
         "arc": 'digits ":-"', "city": "latin", "wxtemp": 'digits "°-"', "wxhilo": 'digits "-"', "hourly": 'digits "APM:"', "feels": 'digits "Feelsik °-"',
         "steps": 'digits ", "', "stnum": 'digits ", "', "stcap": 'digits latin punct', "stfoot": 'digits latin punct',
         "curve": 'digits latin punct', "weekarc": '"MTWFS"', "infoline": 'digits latin punct',
         "forecast": 'digits "APM°-"', "dateframe": 'digits latin'}
# The Radio's parts: names and songs from anywhere in the world (Cyrillic — Nunito's: RADIO_WORDS), the button's word
CHARS.update({"rtime": 'digits ":"', "rname": f"digits {RADIO_LETTERS}", "rsong": f"digits {RADIO_LETTERS}",
              "rbtn": "digits latin punct"})
# The weather widgets (wxwidgets.h): the main font's letters; the second font's (size2) — WXW_SMALL
CHARS.update({"wxdigits": 'digits "°-"', "wxcurve": 'digits "°-"', "wxbaro": '"ACDEFGHILMNORSTVY ."',
              "wxwear": '"ABCDEFGHIJKLMNOPQRSTUVWXYZ "', "wxbuddy": 'digits "°-"', "wxpixel": '"ACDILNOPRSTUWY "',
              "wxweek": 'digits "°-"'})
WXW_SMALL = {"wxdigits": "digits latin punct", "wxcurve": "digits latin", "wxbaro": 'digits "°-hPa "',
             "wxwear": "digits latin punct", "wxbuddy": '"z"', "wxweek": "latin punct"}
RADIO_WORDS = ("rname", "rsong")
# On a rectangle two kinds say more (wxscreen_rect.h): the sky in words beside the high/low, "Now" and "2 PM" under the chart
CHARS_RECT = {**CHARS, "wxhilo": 'latin "°"', "hourly": 'digits "NowAPM :"'}
CHARS_RECT["forecast"] = 'digits "°-"'  # (the degrees; the hours — its second font)
# The pills' text: its size on the mockup x 1.2 (FACE_SCALE, WX_SCALE), times k; HaloWatch: 58 px, 28 px
PILL_FONT = {"weather": (48 * 1.2, 700), "hourly": (23 * 1.2, 700), "steps": (48 * 1.2, 700)}
STEPS_ICON = (34, 0xF54B)  # the Steps pill's shoe: Font Awesome's shoe-prints, px at size 1
WEATHER_ICONS = ("partly", "sun", "cloud", "rain")  # in the order of WX_PARTLY ... (weather.h)
WX5_ICONS = WEATHER_ICONS + ("snow",)  # the weather widgets' small ones (wxwidgets.h: WX_SNOW)
WEAR_ICONS = ("jacket", "glasses", "hoodie", "umbrella", "hat")  # what to wear (wxwidgets.h: WG_JACKET …)


def icon_names(iset):
    """The icons of a set, in their order."""
    return WEAR_ICONS if iset == "wear" else WX5_ICONS if iset == "wx5" else WEATHER_ICONS
LIMITS = {"size": (8, 300, int), "weight": (1, 1000, int), "width": (25, 151, int), "spacing": (-30, 60, int),
          "scale": (0.2, 3, float), "radius": (60, 260, float), "dx": (-500, 500, float), "dy": (-500, 500, float),
          "goal": (100, 100000, int), "count": (10, 200, int), "twinkle": (0, 3, float), "meteors": (0, 30, float),
          "angle": (-180, 180, float), "rainbow": (1, 5, float), "gap": (40, 330, int), "span": (2, 466, int), "span2": (2, 466, int),
          "size2": (8, 120, int),
          "sw": (0.2, 4, float), "sh": (0.2, 4, float), "ri": (-1, 250, int), "ro": (-1, 300, int),  # (Timer's parts)
          "pm_focus": (1, 90, int), "pm_short": (1, 30, int), "pm_long": (1, 60, int), "pm_after": (2, 8, int),  # (pomodoro.h PM_ROWS)
          # the Agent (talk.h): its sizes, its margins (-1 — its own)
          "tk_qsize": (16, 60, int), "tk_asize": (14, 48, int), "tk_tsize": (-1, 40, int), "tk_qside": (-1, 160, int),
          "tk_left": (-1, 160, int), "tk_right": (-1, 160, int), "tk_top": (-1, 160, int), "tk_bottom": (-1, 200, int),
          "tk_edge": (-1, 80, int), "tk_gap": (-1, 160, int)}


SPARKLES = {"off": 0, "around": 1, "screen": 2}  # what is around a pixel art picture (pixelart.h: p2)


def wface_own(layer):
    """A watch face's part: which — one there is; of its choices — only those the part has, each a known one (the rest go:
    a layer of before stays as it was)."""
    if layer["part"] not in WFACE_PARTS:
        layer["part"] = DEFAULTS["wface"]["part"]
    part, shows = layer["part"], WFACE_SHOWS.get(layer["part"], ())
    if not shows or layer["wshow"] not in shows or layer["wshow"] == shows[0]:
        del layer["wshow"]
    if part not in WFACE_CAN["walign"] or layer["walign"] not in WFACE_ALIGN[1:]:
        del layer["walign"]
    if part not in WFACE_CAN["wdots"] or layer["wdots"] != "square":
        del layer["wdots"]
    if part not in WFACE_CAN["wplate"] or not layer["wplate"]:
        del layer["wplate"]
    else:
        layer["wplate"] = True
    for key, lo, hi in (("wlen", 100, 460), ("wdeg", 40, 250)):  # (0 — by itself)
        try:
            v = int(round(float(layer[key]))) if part in WFACE_CAN[key] else 0
        except (TypeError, ValueError):
            v = 0
        if v > 0:
            layer[key] = min(max(v, lo), hi)
        else:
            del layer[key]


def wface_numbers(layer):
    """A watch face's part's own choices as the firmware reads them (wfglyph.h; state.js wfaceNumbers — the same): p, p3."""
    shows = WFACE_SHOWS.get(layer["part"], ())
    p3 = (shows.index(layer["wshow"]) if layer.get("wshow") in shows else 0) + 16 * WFACE_ALIGN.index(layer.get("walign", "middle"))
    p3 += 64 * int(layer.get("wdots") == "square") + 128 * int(bool(layer.get("wplate")))
    return layer.get("wlen", 0) or layer.get("wdeg", 0), p3


def new_layer(kind, n=0):
    layer = {"id": f"{kind}{n}", "type": kind, "hidden": False, "dx": 0, "dy": 0}
    layer.update(json.loads(json.dumps(DEFAULTS[kind])))
    return layer


def default_project(board="amoled175", way=None):
    """A new project (6 Nov 2026, the user's word): an empty watch face — a black screen, nothing on it — and the
    Functions off (FUNCTIONS): its first Load is the base Live needs; what the watch shows is added like Lego."""
    project = {"format": "popkastudio/2", "board": board,
               "screens": [{"id": "face", "name": passport(board).get("home", "Watch face"), "x": 0, "y": 0, "layers": [],
                            "face": "blankface"}]}
    way = orientation_of({"board": board, "orientation": way})
    return {**project, "orientation": way} if way else project


def halowatch_project():
    """HaloWatch's face: the date, the clock and the pill at their places (the firmware folder's own default)."""
    return {"format": "popkastudio/2", "board": "amoled175",
            "screens": [{"id": "face", "name": "Watch face", "x": 0, "y": 0,
                         "layers": [new_layer("date", 1), new_layer("clock", 1), new_layer("weather", 1)]}]}


def map_spot(frm, screens, w=466, gap=260):
    """A free place on the editor's map right of screen frm (web/js/state.js freeSpot: the same steps)."""
    m, step = gap / 2, w + gap
    num = lambda q, k: float(q.get(k, 0) or 0)  # noqa: E731
    busy = lambda x, y: any(x < num(q, "x") + w + m and x + w + m > num(q, "x") and y < num(q, "y") + w + m and y + w + m > num(q, "y")
                            for q in screens if isinstance(q, dict))  # noqa: E731
    for c in range(12):
        for r in (0, 1, -1, 2, -2, 3):
            x, y = num(frm, "x") + w + gap + c * step, num(frm, "y") + r * step
            if not busy(x, y):
                return x, y
    return num(frm, "x") + w + gap, num(frm, "y")


def migrate(project):
    """popkastudio/1 (one face: {"face": {"layers"}}) -> popkastudio/2 (screens)."""
    if "screens" not in project:
        layers = project.pop("face", {}).get("layers", [])
        project["screens"] = [{"id": "face", "name": "Watch face", "x": 0, "y": 0, "layers": layers}]
        project["format"] = "popkastudio/2"
    if is_rect(project.get("board"), orientation_of(project)):  # (a rectangle's Radio is one screen of one layer: radio_rect.h)
        return project
    for scr in project.get("screens", []):  # (a Radio screen of one layer, before 13 Nov 2026: its parts over it)
        layers = scr.get("layers") if isinstance(scr, dict) else None
        if not isinstance(layers, list) or not any(isinstance(l, dict) and l.get("type") == "radio" for l in layers) \
                or any(isinstance(l, dict) and l.get("type") in RADIO_PARTS for l in layers):
            continue
        at = next(i for i, l in enumerate(layers) if isinstance(l, dict) and l.get("type") == "radio") + 1
        for k, (kind, look) in enumerate(RADIO_SCREEN):
            layer = new_layer(kind)
            layer.update(look, id=f"{kind}r{k}{scr.get('id', '')}", tap=None)
            layers.insert(at + k, layer)
    screens = [scr for scr in project.get("screens", []) if isinstance(scr, dict) and isinstance(scr.get("layers"), list)]
    for scr in screens:  # (a Radio screen without its other screens, before 13 Nov 2026: they are made and linked)
        btns = [l for l in scr["layers"] if isinstance(l, dict) and l.get("type") == "rbtn"]
        if not any(isinstance(l, dict) and l.get("type") == "radio" for l in scr["layers"]) or \
                any(isinstance(l, dict) and l.get("type") == "rbrowse" for q in screens for l in q["layers"]):
            continue
        made, frm = {}, scr
        for kind, name in RADIO_SCREENS:  # (each on the map where nothing is: as the page's freeSpot — a 466 px screen, 260 apart)
            layer = new_layer(kind)
            layer.update(id=f"{kind}l{scr.get('id', '')}", tap=None)
            x, y = map_spot(frm, project["screens"])
            made[kind] = {"id": f"{kind}{scr.get('id', '')}", "name": name, "x": x, "y": y, "layers": [layer]}
            project["screens"].append(made[kind])
            frm = made[kind] if kind == "rbrowse" else frm
        made["rbrowse"]["layers"][0]["tap"] = {"to": made["rfolder"]["id"], "fx": "a16"}
        for b in btns:
            b["tap"] = {"to": made["rvolume" if b.get("what") == "volume" else "rbrowse"]["id"], "fx": "a16"}
    return project


def clean_layer(raw):
    """A layer from the page, checked: a known kind, numbers in range (None — not a layer)."""
    kind = raw.get("type")
    if kind not in KINDS:
        return None
    layer = new_layer(kind)
    layer["tap"] = None
    for key in layer:
        if key in raw:
            layer[key] = raw[key]
    for key, (lo, hi, cast) in LIMITS.items():
        if key in layer:
            layer[key] = cast(min(max(float(layer[key]), lo), hi))
    for key in ("color", "color2", "color3"):
        if key in layer and not re.fullmatch(r"#[0-9a-fA-F]{6}", str(layer[key])):
            layer[key] = DEFAULTS[kind][key]
    if kind == "forecast" and re.fullmatch(r"#[0-9a-fA-F]{6}", str(raw.get("color3", ""))):  # (a rectangle's: its line)
        layer["color3"] = raw["color3"]
    if raw.get("words") in ("en", "ru"):  # (the layer's own Language — lang.h; none — the project's)
        layer["words"] = raw["words"]
    if kind == "mpart":
        def own(d):  # (what a look has of it: checked, only what is there)
            q = {}
            for key, was in GPSMAP_PART_OWN.items():
                v = d.get(key, was) if isinstance(d, dict) else was
                if key in ("hidden", "gone"):
                    q[key] = bool(v)
                elif key in ("color", "color2"):
                    q[key] = v if re.fullmatch(r"#[0-9a-fA-F]{6}", str(v)) else ""
                else:
                    lo, hi = (-1, 900) if key == "v" else LIMITS[key][:2]
                    try:
                        v = min(max(float(v), lo), hi)
                    except (TypeError, ValueError):
                        v = was
                    q[key] = v if key == "scale" else int(round(v)) if v == v else was
            return q
        layer.update({k: v for k, v in own(raw).items() if k != "hidden"})
        if layer["part"] not in GPSMAP_PARTS:
            return None  # (a part there is no more: Road's street band, 22 Dec 2026)
        looks = layer["looks"] if isinstance(layer["looks"], dict) else {}
        layer["looks"] = {k: own(looks[k]) for k in GPSMAP_LOOKS if k in looks}
    if kind == "presence":  # (its names: Latin or Russian, up to 12 letters — the square's fonts gl_pr_*)
        for key in ("text", "subtitle"):
            name = "".join(c for c in str(layer[key]) if " " <= c <= "~" or "\u0400" <= c <= "\u04ff").strip()[:12]
            layer[key] = name or DEFAULTS["presence"][key]
        layer["demo"] = bool(layer["demo"])
    if kind == "gpsmap":
        for key, names in (("zoom", GPSMAP_ZOOMS), ("pace", GPSMAP_PACES), ("look", GPSMAP_LOOKS)):
            layer[key] = layer[key] if layer[key] in names else DEFAULTS["gpsmap"][key]
        for key, was in GPSMAP_THEMES_WERE.items():
            layer[key] = was if key not in raw else layer[key] if layer[key] in GPSMAP_THEMES else DEFAULTS["gpsmap"][key]
    if kind == "mappick" and layer["pick"] not in ("look", "theme", "both"):
        layer["pick"] = "theme"
    if kind == "piece":  # (one that is not here, or is broken, is no layer: the page keeps it apart — state.js setApart)
        p = all_pieces().get(str(layer["piece"]))
        if not p or p["form"] != "layer" or p["error"]:
            return None
        layer["vals"] = pieces.values(p, layer["vals"])
    if kind == "wface":
        wface_own(layer)
    if kind == "morph":  # (its own fonts have Cyrillic: up to 60 letters, one line of them)
        layer["text"] = utf8_cut("".join(c for c in " ".join(str(layer["text"]).split()) if c >= " ")[:MORPH_TEXT], 180)
        for key, names in (("picture", MORPH_PICS), ("weather", MORPH_WX), ("flight", MORPH_FLY), ("palette", MORPH_PALS),
                           ("density", MORPH_DENS), ("lang", MORPH_LANGS)):
            if layer[key] not in names:
                layer[key] = DEFAULTS["morph"][key]
        for key, lo, hi in (("life", 0, 100), ("speed", 50, 200), ("replay", 0, 63)):
            try:
                layer[key] = int(min(max(float(layer[key]), lo), hi))
            except (TypeError, ValueError):
                layer[key] = DEFAULTS["morph"][key]
    if kind == "flow":
        for key, names in (("face", FLOW_FACES), ("bg", FLOW_BGS), ("flight", FLOW_FLY), ("pairing", FLOW_PAIRS),
                           ("pfont", FLOW_PFONTS), ("pdot", FLOW_PDOTS), ("pbig", FLOW_PBIG), ("wview", FLOW_WVIEWS),
                           ("wsky", FLOW_WSKIES), ("plook", FLOW_PLOOKS), ("ptop", FLOW_PTOPS), ("avar", FLOW_AVARS),
                           ("atext", FLOW_ATEXTS), ("avoice", FLOW_AVOICES), ("aqsize", FLOW_ASIZES), ("aasize", FLOW_ASIZES)):
            if layer[key] not in names:
                layer[key] = DEFAULTS["flow"][key]
        for key, lo, hi in (("speed", 50, 200), ("ease_in", 0, 100), ("ease_out", 0, 100), ("dots", 30, 120), ("pfill", 30, 100)):
            try:
                layer[key] = int(min(max(float(layer[key]), lo), hi))
            except (TypeError, ValueError):
                layer[key] = DEFAULTS["flow"][key]
        for key in ("refill",):
            try:
                layer[key] = int(float(layer[key])) % 16
            except (TypeError, ValueError):
                layer[key] = 0
        try:  # (the parts' version: 0 — none, 1 — made, 2 — with On battery: state.js flowParts)
            layer["parts"] = int(min(max(int(layer["parts"]), 0), 9))
        except (TypeError, ValueError):
            layer["parts"] = 0
    if kind == "fpart" and layer["part"] not in FLOW_PARTS:
        layer["part"] = "clock"
    if kind == "vacuum" and layer.get("order") not in VACUUM_ORDERS:
        layer["order"] = VACUUM_ORDERS[0]
    if kind == "vpart" and layer["part"] not in VACUUM_PARTS:
        layer["part"] = "title"
    if kind == "tpart" and layer["part"] not in TIMER_PARTS:
        layer["part"] = "tiles"
    if kind == "kpart" and layer["part"] not in TALK_KPARTS:
        layer["part"] = "light"
    if kind == "shift":
        for key, names in (("look", SHIFT_LOOKS), ("tempo", SHIFT_TEMPOS)):
            if layer[key] not in names:
                layer[key] = DEFAULTS["shift"][key]
        try:
            layer["refill"] = int(float(layer["refill"])) % 16
        except (TypeError, ValueError):
            layer["refill"] = 0
        try:
            layer["grain"] = min(100, max(0, int(round(float(layer["grain"])))))
        except (TypeError, ValueError):
            layer["grain"] = DEFAULTS["shift"]["grain"]
    for key in ("text", "subtitle"):  # the gallery's fonts have Latin letters (and punctuation)
        if key in layer and kind != "morph":
            layer[key] = "".join(c for c in str(layer[key]) if " " <= c <= "~")[:TEXT_LEN - 1]
    if "sparkles" in layer:  # (before: on or off — on was "around")
        v = layer["sparkles"]
        layer["sparkles"] = v if v in SPARKLES else "off" if v is False else "screen"
    if "what" in layer and layer["what"] not in WHATS.get(kind, ()):
        layer["what"] = DEFAULTS[kind]["what"]
    if "look" in layer and layer["look"] not in LOOKS.get(kind, ()):
        layer["look"] = DEFAULTS[kind]["look"]
    if kind == "agent" and layer["mood"] not in (*AGENT_MOODS[layer["look"]], "all"):
        layer["mood"] = "idle"
    if "sides" in layer and layer["sides"] not in RADIO_SIDES:
        layer["sides"] = DEFAULTS[kind]["sides"]
    if "format" in layer and layer["format"] not in INFOS:
        layer["format"] = DEFAULTS[kind]["format"]
    if "icon" in layer and layer["icon"] not in ICONS:
        layer["icon"] = DEFAULTS[kind]["icon"]
    for key in ("lines", "clock", "pm_sound", "pm_auto"):  # (the weather widgets' switches; Pomodoro's)
        if key in layer:
            layer[key] = bool(layer[key])
    if kind == "shade" and isinstance(raw.get("items"), list):  # (the watch's own panel, as built: shade_watch.h)
        p = shade_clean({"items": raw["items"], "status": raw.get("status"), "side": raw.get("side"), "pages": raw.get("pages"),
                         "own": raw.get("own")}, "")
        layer["items"], layer["status"], layer["side"] = p["items"], p["status"], p["side"]
        if "pages" in p:
            layer["pages"] = p["pages"]
        if "own" in p:
            layer["own"] = p["own"]
    if kind == "shade" and raw.get("motion") == "fade":  # (round: it comes as the gallery does — qs_lines "mo f")
        layer["motion"] = "fade"
    if kind == "radio":
        layer["stations"], layer["folders"] = clean_stations(raw.get("stations")), clean_folders(raw.get("folders"))
    tap = layer["tap"]
    fx = "a16" if kind in GALLERY or kind in RADIO_LINKED else tap.get("fx") if isinstance(tap, dict) and tap.get("fx") in FX else "fade"
    layer["tap"] = {"to": str(tap["to"]), "fx": fx} if isinstance(tap, dict) and tap.get("to") else None
    return layer


# ---------- Pieces: development/<name>/ — what people make, each in a folder of its own (pieces.py) ----------
def piece_home():
    """Where this person's own pieces live: beside an installed studio (own) — no update touches them; in the developer's
    repository — its development/, in git."""
    return own("development") if MINE or is_installed() else os.path.join(ROOT, "development")


def all_pieces():
    """{id: piece} — the person's own first, then the ones that came with PopkaStudio."""
    home, came = piece_home(), os.path.join(ROOT, "development")
    return pieces.scan([(home, True)] + ([(came, False)] if came != home else []), BOARDS)


def pieces_info():
    """All of them for the page (js/pieces.js): what it shows and packs; can — is the page's engine built here."""
    keys = ("id", "name", "about", "author", "form", "stage", "boards", "way", "of", "fields", "at", "made_for", "shelf", "ru", "mine", "stamp", "error",
            "edited", "pictured")
    return {"home": nice_path(piece_home()), "can": bool(empp_env()),
            "pieces": [{k: p[k] for k in keys} for p in sorted(all_pieces().values(), key=lambda p: p["name"].lower())]}


def open_folder(path):
    """A folder in the computer's own window (Finder, Explorer, the files of Linux)."""
    try:
        if WINDOWS:
            os.startfile(path)
        else:
            subprocess.Popen(["open" if sys.platform == "darwin" else "xdg-open", path], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        return True
    except OSError:
        return False


# The code editors a file opens in, the first there is: its app on a Mac, its command — inside the app too (a link —
# "vscode://file…" — works as well, but it asks every time)
EDITORS = (("Visual Studio Code", "vscode", "code", "Resources/app/bin/code"), ("Cursor", "cursor", "cursor", "Resources/app/bin/cursor"),
           ("Zed", "zed", "zed", "MacOS/cli"))


def mac_apps(name):
    """Where this app is on this Mac (a * in its name: Xcode, Xcode-beta)."""
    return [p for d in ("/Applications", os.path.expanduser("~/Applications")) for p in sorted(glob.glob(os.path.join(d, name + ".app")))]


def open_file(path, line=0):
    """A file of a piece in this person's editor: a code editor, if there is one here — at the line; else the computer's own
    for text (a Mac with Xcode, a line asked for: there). Never the Arduino IDE for an .ino in a folder of another name: it
    moves the file into a folder of its own."""
    asked, line = bool(line), max(1, int(line or 1))
    words = path.lower().endswith((".ino", ".cpp", ".c", ".cc", ".json", ".md", ".txt", ".conf", *pieces.HEADERS))
    ways = []
    if words:
        for app, link, command, inside in EDITORS:
            apps = mac_apps(app) if sys.platform == "darwin" else []
            tool = next((t for t in (os.path.join(a, "Contents", inside) for a in apps) if os.path.isfile(t)), None) or shutil.which(command)
            if tool:
                ways.append([tool, *(["-g"] if command != "zed" else []), f"{path}:{line}"])
            elif apps:
                ways.append(["open", f"{link}://file{urllib.parse.quote(path)}:{line}"])
        if asked and sys.platform == "darwin":
            ways += [[t, "--line", str(line), path] for t in (os.path.join(a, "Contents/Developer/usr/bin/xed") for a in mac_apps("Xcode*")) if os.path.isfile(t)]
    theirs = not path.lower().endswith(".ino") or os.path.basename(path)[:-4] == os.path.basename(os.path.dirname(path))
    if sys.platform == "darwin":
        ways.append(["open", "-t", path] if words else ["open", path])
    elif WINDOWS:
        ways += [path] * theirs + ([["notepad", path]] if words else [])
    else:
        ways += [["xdg-open", path]] * theirs
    for way in ways:
        try:
            if isinstance(way, str):
                os.startfile(way)
                return True
            p = subprocess.Popen(way, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                                 **({"creationflags": subprocess.CREATE_NO_WINDOW} if WINDOWS else {}))
            try:
                if not p.wait(3):
                    return True
            except subprocess.TimeoutExpired:  # (the editor itself: it runs as long as it is open)
                return True
        except OSError:
            continue
    return open_folder(os.path.dirname(path))


def layer_pieces(screens):
    """The pieces among these layers, each once, and the size each one's fonts are baked at: its layer's, the biggest."""
    layers = [layer for scr in screens for layer in scr["layers"] if layer["type"] == "piece"]
    have = all_pieces()
    used = [have[i] for i in dict.fromkeys(layer["piece"] for layer in layers)]
    return used, {p["id"]: pieces.share_of(p, max(layer["scale"] for layer in layers if layer["piece"] == p["id"])) for p in used}


def broken_pieces(project):
    """What is wrong with this project's pieces, for a person: None — they are all right."""
    have = all_pieces()
    for scr in project.get("screens", []):
        for raw in scr.get("layers", []) if isinstance(scr, dict) else []:
            if isinstance(raw, dict) and raw.get("type") == "piece" and not raw.get("hidden"):
                p = have.get(str(raw.get("piece")))
                if p and p["error"]:
                    return f"{p['name']}: {p['error']}"
    return None


def utf8_cut(text, n):
    """text in at most n bytes of UTF-8, cut between letters."""
    out = str(text)
    while len(out.encode("utf-8")) > n:
        out = out[:-1]
    return out


def clean_stations(raw):
    """The Radio's favourites: name, an http(s) address, the catalog's id, country, tag, kbps, colour."""
    out = []
    for st in raw if isinstance(raw, list) else DEFAULTS["radio"]["stations"]:
        if not isinstance(st, dict) or not re.fullmatch(r"https?://\S{3,195}", str(st.get("url", ""))):
            continue
        col = str(st.get("col", ""))
        out.append({"name": utf8_cut(" ".join(str(st.get("name") or "Radio").split()), 47) or "Radio",
                    "url": str(st["url"]), "uuid": re.sub(r"[^0-9a-f-]", "", str(st.get("uuid", "")).lower())[:39],
                    "cc": re.sub(r"[^A-Z]", "", str(st.get("cc", "")).upper())[:2],
                    "tag": utf8_cut(str(st.get("tag", "")).split(",")[0].strip(), 19),
                    "kbps": int(min(max(float(st.get("kbps") or 128), 8), 512)),
                    "col": col if re.fullmatch(r"#[0-9a-fA-F]{6}", col) else ""})
        if len(out) == RADIO_MAX_STATIONS:
            break
    return out


def clean_folders(raw):
    """Browse's folders: name, kind (fav, top, tag, cc), its tag or country, colour, icon. Favorites always first."""
    out = []
    for fo in raw if isinstance(raw, list) else DEFAULTS["radio"]["folders"]:
        if not isinstance(fo, dict) or fo.get("kind") not in RADIO_KINDS:
            continue
        col = str(fo.get("col", ""))
        out.append({"name": utf8_cut(str(fo.get("name") or fo["kind"]).strip(), 39) or "Folder", "kind": fo["kind"],
                    "arg": utf8_cut(str(fo.get("arg", "")).strip(), 40), "col": col if re.fullmatch(r"#[0-9a-fA-F]{6}", col) else "#8FB6FF",
                    "icon": fo.get("icon") if fo.get("icon") in RADIO_ICONS else "note"})
    favs = [f for f in out if f["kind"] == "fav"][:1] or [dict(DEFAULTS["radio"]["folders"][0])]
    return (favs + [f for f in out if f["kind"] != "fav"])[:RADIO_MAX_FOLDERS]


def write_radiodata(screens, folder):
    """radiodata.h: the Radio layer's favourites and Browse's folders (radio.h); the template — the defaults."""
    layer = next((l for scr in screens for l in scr["layers"] if l["type"] == "radio"), None)
    st = clean_stations(layer["stations"] if layer else None)
    fo = clean_folders(layer["folders"] if layer else None)
    num = lambda c: f"0x{c[1:].upper()}" if c else "0"  # noqa: E731 — (no colour: the board picks one by the name)
    h = ["// Generated by PopkaStudio (studio.py) from the editor's project — do not edit by hand.",
         "// The Radio layer (radio.h): its favourites (name, address, the catalog's id, country, tag, kbps, colour) — the scale",
         "// at first — and the folders of Browse (Favorites, the most listened, a tag or a country of Radio Browser).",
         "#pragma once", "", f"#define RD_FAV_N {len(st)}",
         f"#define RD_FAV_HASH 0x{zlib.crc32(json.dumps(st, sort_keys=True).encode()):08X}u  // (the board keeps its own hearts until this list changes)",
         f"static const RdDef RD_FAVDEF[{max(1, len(st))}] = {{"]
    for x in st:
        h.append(f"    {{{c_string(x['name'])}, {c_string(x['url'])}, {c_string(x['uuid'])}, {c_string(x['cc'])}, "
                 f"{c_string(x['tag'])}, {x['kbps']}, {num(x['col'])}}},")
    if not st:
        h.append('    {"", "", "", "", "", 0, 0},')
    h += ["};", f"#define RD_FOLDER_N {len(fo)}", "static const RdFolder RD_FOLDER[RD_FOLDER_N] = {"]
    for x in fo:
        name = WORDS_RU.get(x["name"], x["name"]) if layer and layer.get("_ru") else x["name"]  # (Russian — localize)
        h.append(f"    {{{c_string(name)}, RF_{x['kind'].upper()}, {c_string(x['arg'])}, {num(x['col'])}, "
                 f"{RADIO_ICONS.index(x['icon'])}}},")
    h.append("};")
    with open(os.path.join(folder, "radiodata.h"), "w", encoding="utf-8") as f:
        f.write("\n".join(h) + "\n")


def clean_screens(project):
    """The screens of a project from the page, checked; the first is the watch face."""
    out = []
    for raw in migrate(dict(project)).get("screens", [])[:MAX_SCREENS]:
        layers = [layer for layer in map(clean_layer, raw.get("layers", [])[:MAX_LAYERS]) if layer]
        layers = [layer for layer in layers if layer["type"] != "piece" or
                  pieces.fits(all_pieces()[layer["piece"]], project.get("board") or HOME_BOARD)]
        look = raw.get("look") if raw.get("look") in GAL_LOOKS else None  # (none — the way's own)
        for layer in layers:  # (a gallery's look: in its cards' p3 — layer_numbers; Live sends it too)
            if layer["type"] == "card":
                layer["glook"] = look
        wlook = raw.get("wlook") if raw.get("wlook") in WX_SCREEN_LOOKS[1:] else None  # (none — the pill)
        for layer in layers:  # (the Weather's look: in its paged layers' p3 — layer_numbers)
            if layer["type"] in WX_PAGED:
                layer["wlook"] = wlook
        if popkawatch(project):  # (PopkaWatch: no battery chip in the panel — shade.js shadeLines the same; 24 Dec 2026)
            for layer in layers:
                if layer["type"] == "shade":
                    layer["status"] = {**(layer.get("status") or {}), "where": "n"}
        face = {"wf": raw["wf"]} if out and re.fullmatch(r"[\w-]{1,40}", str(raw.get("wf") or "")) else {}  # (a watch face of the deck: which preset it was)
        out.append({"id": str(raw.get("id", f"screen{len(out)}")), "name": str(raw.get("name", "Screen")),
                    "layers": layers, **({"look": look} if look else {}), **({"wlook": wlook} if wlook else {}), **face})
    return out or [{"id": "face", "name": "Watch face", "layers": []}]


# System → App / Weather over Bluetooth (the passport's "wxble"): (the watch takes it from the phone, this board is the
# station) — the Radio keeps the watch's Wi-Fi (both don't fit with Bluetooth)
def wx_roles(project, fn=None, radio=False):
    fn = fn or clean_functions(project)
    role = passport(project.get("board")).get("wxble") if fn["wx"]["on"] else None
    return role == "client" and not radio, role == "station"


# What on the home screen shows the weather (the watch: then Always On keeps it fresh — FN_WX_FACE)
WX_FACE_KINDS = {"weather", "city", "wxicon", "wxtemp", "wxhilo", "hourly", "feels", "forecast", "infoline", "morph", *WXW}


def face_shows_weather(project):
    scrs = project.get("screens") or []
    face = next((s for s in scrs if s.get("id") == "face"), scrs[0] if scrs else None)
    layers = [layer for layer in (face or {}).get("layers", []) if not layer.get("hidden")]
    parts = [layer for layer in layers if layer["type"] == "fpart"]
    for layer in layers:
        kind = layer["type"]
        if kind in WX_FACE_KINDS or (kind == "curve" and "weather" in str(layer.get("what", ""))):
            return True
        if kind == "fpart" and layer.get("part") == "weather":
            return True
        if kind in ("flow", "shift") and not parts:  # (Dot flow's own face has the weather)
            return True
    return False


def clean_functions(project):
    """The project's Functions, checked; missing ones — FUNCTIONS."""
    raw = project.get("functions") if isinstance(project.get("functions"), dict) else {}
    out = json.loads(json.dumps(FUNCTIONS))
    out["aod"]["bright"] = passport(project.get("board")).get("aod_bright", out["aod"]["bright"])  # (the board's own Normal)
    for key, f in out.items():
        got = raw.get(key) if isinstance(raw.get(key), dict) else {}
        f["on"] = bool(got.get("on", f["on"]))
        if "idle" in f:
            f["idle"] = int(min(max(float(got.get("idle", f["idle"])), 5), 600))
            f["bright"] = int(min(max(float(got.get("bright", f["bright"])), 1), 255))
            for way in ("tap", "raise", "btn", "home", "shift", "palm"):
                f[way] = bool(got.get(way, f[way]))
            f["still"] = int(min(max(float(got.get("still", f["still"])), 0), 60))
            f["dock"] = bool(got.get("dock", f["dock"])) and bool(passport(project.get("board")).get("dock"))
            f["dockcolor"] = got.get("dockcolor") if re.fullmatch(r"#[0-9A-Fa-f]{6}", str(got.get("dockcolor"))) else f["dockcolor"]
            f["dockbright"] = int(min(max(float(got.get("dockbright", f["dockbright"])), 1), 255))
        elif "sched" in f:
            f["on"] = f["on"] and "theme" in (passport(project.get("board")).get("functions") or [])
            f["color"] = got.get("color") if re.fullmatch(r"#[0-9A-Fa-f]{6}", str(got.get("color"))) else f["color"]
            f["bright"] = int(min(max(float(got.get("bright", f["bright"])), 5), 100))
            f["sched"] = bool(got.get("sched", f["sched"]))
            for way in ("from", "to"):
                f[way] = int(min(max(float(got.get(way, f[way])), 0), 1439))
            f["days"] = (int(got.get("days", f["days"])) & 127) or 127
        elif "act" in f:
            f["act"] = got.get("act") if got.get("act") in ("off", "aod", "lock") else f["act"]
        elif "every" in f:
            f["every"] = int(min(max(float(got.get("every", f["every"])), 0), 180))
            f["beacon"] = int(min(max(float(got.get("beacon", 0) or 0), 0), 1)) if passport(project.get("board")).get("beacon") else 0
        elif "room" in f:
            f["room"] = got.get("room") if got.get("room") in RX_ROOMS else f["room"]
            f["on"] = f["on"] and bool(passport(project.get("board")).get("receiver"))
    if not (out["aod"]["tap"] or out["aod"]["raise"] or out["aod"]["btn"]):  # (no way to wake: buttons do)
        out["aod"]["btn"] = True
    if out["wifi"]["on"] and out["bt"]["on"] and not passport(project.get("board")).get("coex"):
        out["bt"]["on"] = False  # one at a time (internal memory: bt.h) — Wi-Fi keeps the time right; a board whose
        # radio takes both (its passport's "coex": the C6) — together, Wi-Fi in, Bluetooth out (bridge.h)
    return out


def clean_time(project):
    """The project's time: the zone (a ZONES name) and 12 or 24 hours."""
    raw = project.get("time") if isinstance(project.get("time"), dict) else {}
    return {"zone": raw.get("zone") if raw.get("zone") in ZONES else TIME["zone"],
            "h24": bool(raw.get("h24", TIME["h24"]))}


def clean_weather(project):
    """The project's weather: its cities (1..WX_MAX; none — CITY) and the units ("C" or "F")."""
    raw = project.get("weather") if isinstance(project.get("weather"), dict) else {}
    cities = []
    for c in raw.get("cities") or []:
        try:
            lat, lon = float(c["lat"]), float(c["lon"])
        except (KeyError, TypeError, ValueError):
            continue
        if -90 <= lat <= 90 and -180 <= lon <= 180:
            cities.append({"name": ascii_name(c.get("name")) or "City", "where": str(c.get("where") or "")[:80],
                           "lat": round(lat, 4), "lon": round(lon, 4)})
    return {"cities": cities[:WX_MAX] or [dict(CITY)], "units": "F" if raw.get("units") == "F" else "C"}


def ascii_name(name):
    """A city's name as the watch can draw it: Latin letters (its font — tools/halo_assets.py "latin"), 23 at most."""
    s = unicodedata.normalize("NFKD", str(name or "")).encode("ascii", "ignore").decode()
    return "".join(c for c in s if " " <= c <= "~").strip()[:23]


def kind_of(wmo):
    """Open-Meteo's sky (a WMO code) as one of the watch's four icons (weather.h: wx_kind_of — the same)."""
    wmo = int(wmo if wmo is not None else 3)
    if wmo <= 1:
        return 1  # sun
    if wmo == 2:
        return 0  # partly
    if wmo in (3, 45, 48) or 71 <= wmo <= 77 or wmo in (85, 86):
        return 2  # cloud (snow too)
    return 3  # rain: drizzle, rain, showers, thunder


def snow_of(wmo):
    """Snow (its kind is cloud: the other screens have four icons; weather.h: wx_snow_of — the same)."""
    wmo = int(wmo if wmo is not None else 3)
    return 71 <= wmo <= 77 or wmo in (85, 86)


def fetch_json(url):
    req = urllib.request.Request(url, headers={"User-Agent": "PopkaStudio"})
    with urllib.request.urlopen(req, timeout=8) as r:
        return json.loads(r.read().decode())


def geo_search(q):
    """A city by its name (Open-Meteo geocoding), or a US ZIP (5 digits — Zippopotam: the ZIP's own middle)."""
    q = q.strip()
    if re.fullmatch(r"\d{5}", q):
        try:
            d = fetch_json(f"https://api.zippopotam.us/us/{q}")
        except Exception:  # noqa: BLE001 — no such ZIP: 404
            return []
        return [{"name": ascii_name(pl["place name"]), "where": f"{pl['state abbreviation']} {q}, United States",
                 "lat": float(pl["latitude"]), "lon": float(pl["longitude"])} for pl in d.get("places", [])[:5]]
    if len(q) < 2:
        return []
    d = fetch_json("https://geocoding-api.open-meteo.com/v1/search?count=8&language=en&format=json&name="
                   + urllib.parse.quote(q))
    out = []
    for r in d.get("results", []):
        where = ", ".join(x for x in (r.get("admin1"), r.get("country")) if x)
        out.append({"name": ascii_name(r.get("name")) or r.get("name", ""), "where": where,
                    "lat": float(r["latitude"]), "lon": float(r["longitude"])})
    return out


wx_cache = {}  # (cities' places, units) -> (when, the answer)


def weather_for(cities, units):
    """What each city's weather is now — the fields the board asks for itself (wxfetch.h): now, feels like, today's
    high and low, the sky now and for the next WX_AHEAD hours (kinds) and their temperatures; for the weather widgets —
    the pressure now and by the hour, snow, the next WX_DAYS days; cached for 10 minutes."""
    key = (tuple((c["lat"], c["lon"]) for c in cities), units)
    if key in wx_cache and time.time() - wx_cache[key][0] < 600:
        return wx_cache[key][1]
    url = ("http://api.open-meteo.com/v1/forecast?latitude=" + ",".join(f"{c['lat']:.4f}" for c in cities)
           + "&longitude=" + ",".join(f"{c['lon']:.4f}" for c in cities)
           + "&current=temperature_2m,apparent_temperature,weather_code,pressure_msl"
           + "&hourly=weather_code,temperature_2m,pressure_msl&daily=weather_code,temperature_2m_max,temperature_2m_min"
           + f"&timezone=auto&forecast_days={WX_DAYS}&forecast_hours={WX_AHEAD}"
           + "&timeformat=unixtime" + ("&temperature_unit=fahrenheit" if units == "F" else ""))
    d = fetch_json(url)
    d = d if isinstance(d, list) else [d]
    rnd = lambda v: None if v is None else int(round(v))  # noqa: E731
    out = []
    for c, e in zip(cities, d):
        cur, hourly, daily = e.get("current", {}), e.get("hourly", {}), e.get("daily", {})
        out.append({"now": rnd(cur.get("temperature_2m")), "feels": rnd(cur.get("apparent_temperature")),
                    "hi": rnd((daily.get("temperature_2m_max") or [None])[0]),
                    "lo": rnd((daily.get("temperature_2m_min") or [None])[0]),
                    "k": kind_of(cur.get("weather_code")), "t0": (hourly.get("time") or [0])[0],
                    "hk": [kind_of(w) for w in (hourly.get("weather_code") or [])][:WX_AHEAD],
                    "ht": [rnd(v) for v in (hourly.get("temperature_2m") or [])][:WX_AHEAD],
                    "p": rnd(cur.get("pressure_msl")), "s": int(snow_of(cur.get("weather_code"))),
                    "hp": [rnd(v) for v in (hourly.get("pressure_msl") or [])][:WX_AHEAD],
                    "hs": sum(1 << j for j, w in enumerate((hourly.get("weather_code") or [])[:WX_AHEAD]) if snow_of(w)),
                    "dk": [kind_of(w) for w in (daily.get("weather_code") or [])][:WX_DAYS],
                    "dhi": [rnd(v) for v in (daily.get("temperature_2m_max") or [])][:WX_DAYS],
                    "dlo": [rnd(v) for v in (daily.get("temperature_2m_min") or [])][:WX_DAYS],
                    "ds": sum(1 << j for j, w in enumerate((daily.get("weather_code") or [])[:WX_DAYS]) if snow_of(w))})
    wx_cache[key] = (time.time(), out)
    return out


def write_wxdata(project, folder):
    """wxdata.h: the cities and the weather the editor has now (the board shows it until it gets its own)."""
    wx = clean_weather(project)
    data = [{} for _ in wx["cities"]]  # (the template in git: no numbers — "--" until the board gets its own)
    if os.path.abspath(folder) != os.path.abspath(FIRMWARE):
        try:
            data = weather_for(wx["cities"], wx["units"])
        except Exception:  # noqa: BLE001 — no internet: "--" until the board gets its own
            pass
    num = lambda v: "WX_NONE" if v is None else str(v)  # noqa: E731
    lacks = passport(project.get("board")).get("without", [])
    more = any(layer.get("type") in WXW and not layer.get("hidden") and layer["type"] not in lacks  # (as FN_WXW counts them)
               for scr in project.get("screens", [])[:MAX_SCREENS] for layer in scr.get("layers", []))
    h = ["// Generated by PopkaStudio (studio.py) from the editor's project — do not edit by hand.",
         "// The cities (the Weather screen's pages; the first — the watch face's pill too) with the weather the editor had",
         "// at Flash (Open-Meteo); with Wi-Fi the board asks for fresh weather itself (wxfetch.h).",
         "#pragma once", f"#define WXD_N {len(wx['cities'])}", f"#define WXD_F {1 if wx['units'] == 'F' else 0}  // 1 — Fahrenheit",
         "static WxCity wx_city[WX_MAX] = {"]
    for c, d in zip(wx["cities"], data):
        hk = ", ".join(str(k) for k in d.get("hk", []))
        ht = ", ".join(num(v) for v in (d.get("ht", []) + [None] * WX_AHEAD)[:WX_AHEAD])  # (unknown — WX_NONE, not 0°)
        hp = ", ".join(str(0 if v is None else min(255, max(1, v - 900))) for v in d.get("hp", []))  # (hPa − 900; 0 — unknown)
        days = lambda key, f: ", ".join(f(v) for v in (d.get(key, []) + [None] * WX_DAYS)[:WX_DAYS])  # noqa: E731
        dk = days("dk", lambda v: str(2 if v is None else v))
        extra = (f", {num(d.get('p'))}, {{{hp}}}, {d.get('s', 0)}, {d.get('hs', 0)}u, {{{dk}}}, {{{days('dhi', num)}}}, "
                 f"{{{days('dlo', num)}}}, {d.get('ds', 0)}") if more else ""  # (the weather widgets': weather.h WX_MORE)
        h.append(f"    {{{c_string(c['name'])}, {c['lat']}f, {c['lon']}f, {num(d.get('now'))}, {num(d.get('feels'))}, "
                 f"{num(d.get('hi'))}, {num(d.get('lo'))}, {WX_KINDS[d.get('k', 2)]}, {d.get('t0', 0)}u, {{{hk}}}, {{{ht}}}"
                 f"{extra}}},  // {c['where']}")
    h.append("};")
    with open(os.path.join(folder, "wxdata.h"), "w", encoding="utf-8") as f:
        f.write("\n".join(h) + "\n")


# ---------- Wi-Fi: the board's network — kept on this Mac only (secrets/wifi.json: not in git, never in a project) ----------
WIFI_FILE = os.path.join(HERE, "secrets/wifi.json")  # {"current": ssid, "nets": {ssid: password}}


def wifi_read():
    try:
        with open(WIFI_FILE, encoding="utf-8") as f:
            data = json.load(f)
        return {"current": str(data.get("current") or ""),
                "nets": {str(k): str(v) for k, v in dict(data.get("nets") or {}).items()}}
    except (OSError, ValueError):
        return {"current": "", "nets": {}}


def wifi_write(data):
    os.makedirs(os.path.dirname(WIFI_FILE), exist_ok=True)
    tmp = WIFI_FILE + ".tmp"
    with open(os.open(tmp, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600), "w", encoding="utf-8") as f:
        json.dump(data, f, indent=1, ensure_ascii=False)
    os.replace(tmp, WIFI_FILE)


def shared_ssid():
    """The shared network every sketch of a bigger repository may have (HaloClock.h) — the board's until one is
    picked here; none — ""."""
    return ""


def wifi_pick():
    """(ssid, password) picked in the editor; None — the shared network (HaloClock.h), if any."""
    data = wifi_read()
    ssid = data["current"]
    return (ssid, data["nets"][ssid]) if ssid and ssid in data["nets"] else None


def wifi_info():
    data, pick = wifi_read(), wifi_pick()
    return {"current": pick[0] if pick else shared_ssid(), "saved": sorted(data["nets"])}


# ---------- The board over USB: a command and its answer (the port opened without resetting the board) ----------
board_lock = threading.Lock()


COM_SEEN = {"at": 0.0, "ports": set()}  # (Windows: the COM ports, asked at most every 0.5 s — Live asks every 30 ms)


def port_present(port):
    """The board's port is there (after a restart: back): a file on Mac and Linux (/dev/…), a COM name on Windows."""
    if not WINDOWS:
        return os.path.exists(port)
    try:
        if time.time() - COM_SEEN["at"] > 0.5:
            from serial.tools import list_ports
            COM_SEEN["ports"], COM_SEEN["at"] = {p.device.upper() for p in list_ports.comports()}, time.time()
        return port.upper() in COM_SEEN["ports"]
    except Exception:  # noqa: BLE001 — no pyserial: just try to open it
        return True


def board_open(port):
    import serial  # pyserial (tools/boardio.py has it too)
    s = serial.Serial()
    s.port, s.baudrate, s.timeout = port, 115200, 0.2
    s.dtr, s.rts = True, False  # so opening the port doesn't reset the board (tools/monitor.py)
    s.exclusive = True  # (a second studio, or anything that locks it too, gets "busy" — not half of the board's answers)
    s.write_timeout = 2  # (a board that never reads USB — a sketch of one's own — leaves a write waiting for the port
                         #  to be writable forever: the handle stays open, its exclusive lock with it, and a Load finds
                         #  the port busy; two seconds is enough for any write to a board of ours)
    s.open()
    return s


def board_read(s, seconds, until=None):
    buf, end = b"", time.time() + seconds
    while time.time() < end:
        buf += s.read(4096)
        if until and until in buf:
            break
    return buf.decode("utf-8", "replace")


# ---------- The quick settings panel's presets (the 2.06's own panel: shade.js; App → Shade) ----------
# Saved ones — everyone's projects share them, per board: projects/.shades.json (private, as projects). Built-in ones
# beyond the studio's own (shade.js builtinPresets) — studio/presets/shades.json: in the repository, they go out with a
# release ("To the release" on a saved card moves one there)
SHADES_BUILTIN = os.path.join(HERE, "presets", "shades.json")
shades_lock = threading.Lock()  # (two windows saving at once)


def shades_file(builtin=False):
    return SHADES_BUILTIN if builtin else os.path.join(PROJECTS, ".shades.json")


def shades_load(builtin=False):
    try:
        with open(shades_file(builtin), encoding="utf-8") as f:
            data = json.load(f)
        return data if isinstance(data, list) else []
    except OSError:
        return []
    except ValueError:  # (damaged: kept aside, not written over)
        with contextlib.suppress(OSError):
            os.replace(shades_file(builtin), shades_file(builtin) + ".broken")
        return []


def shades_store(items, builtin=False):
    path = shades_file(builtin)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    tmp = path + ".tmp"
    with open(tmp, "w", encoding="utf-8") as f:
        json.dump(items, f, ensure_ascii=False, indent=1)
    os.replace(tmp, path)


def shade_clean(p, board):
    """A preset as sent by the page, kept to what a preset is (nothing else gets into the files)."""
    if not isinstance(p, dict) or not isinstance(p.get("items"), list):
        raise ValueError("not a preset")
    fields = ("k", "x", "y", "w", "h", "shape", "icon", "color", "on", "ink", "onink", "isize", "tsize", "label", "text", "sub",
              "tap", "hold", "morph", "look", "what", "pg")
    def item(it):
        out = {k: v for k, v in it.items() if k in fields}
        for k, lo, hi in (("x", -200, 1200), ("y", -200, 1200), ("w", 8, 1200), ("h", 8, 1200), ("isize", 12, 64), ("tsize", 10, 36)):
            if k in out:
                try:
                    out[k] = round(min(max(float(out[k]), lo), hi))
                except (TypeError, ValueError):
                    del out[k]
        for k in ("color", "on", "ink", "onink"):
            if k in out and not re.fullmatch(r"#[0-9a-fA-F]{6}", str(out[k])):
                out[k] = ""
        for k in ("text", "sub", "icon", "tap", "hold", "shape", "label", "look", "what", "k", "pg"):
            if k in out:
                out[k] = str(out[k])[:40]
        return out
    items = [item(it) for it in p["items"][:24] if isinstance(it, dict) and it.get("k") in ("b", "s", "m", "v")]
    st = p.get("status") if isinstance(p.get("status"), dict) else {}
    st = {k: st[k] for k in ("where", "bat", "size", "ink", "chip", "left", "right") if k in st}
    pages = [{"id": str(pg.get("id"))[:20], "name": str(pg.get("name") or "")[:15]} for pg in (p.get("pages") or [])[:6]
             if isinstance(pg, dict) and pg.get("id")]
    own = [{"id": str(o.get("id"))[:20], "hex": [str(r) for r in o["hex"]]} for o in (p.get("own") or [])[:12]
           if isinstance(o, dict) and isinstance(o.get("hex"), list) and len(o["hex"]) == 48
           and all(re.fullmatch(r"[0-9a-f]{48}", str(r)) for r in o["hex"])]
    return {"id": str(p.get("id") or f"sh{int(time.time() * 1000):x}")[:40], "name": str(p.get("name") or "Shade")[:40],
            "board": board, "side": p.get("side") if p.get("side") in ("wide", "round") else "tall", "color": str(p.get("color") or "#A8C7FA")[:7],
            "items": items, "status": st, **({"pages": pages} if len(pages) > 1 else {}), **({"own": own} if own else {})}


# ---------- Live (the page: the box in Edit): the layers' numbers onto the board at once, over USB (live.h) or ----------
# ---------- Wi-Fi (a watch that loads over Wi-Fi: ota.h) ----------
class LiveAir:
    """Live without a cable (ota.h): one TCP connection to the watch (OTA_PORT), opened with this studio's key — the
    proof of a Load ("LIVE <sha256 of key:nonce>"); on it the watch takes only Live's lines (live …, qs …, live ?, ping,
    bye) and says its map at once, "pong", "SLEEP" going to sleep (Wi-Fi off on battery). For LiveLink.run it is as the
    serial port: read() — what came (b"" — nothing yet; closed — OSError), write(), close().
    LookupError("old") — a watch from before 26 Nov 2026 (its "POPKA-OTA 1": a Load only)."""

    def __init__(self, ip):
        import hashlib
        self.sock = socket.create_connection((ip, OTA_PORT), timeout=4)
        try:
            hello = b""
            while not hello.endswith(b"\n") and len(hello) < 120:  # (it says it and waits: nothing after it yet)
                got = self.sock.recv(120 - len(hello))
                if not got:
                    raise OSError("the watch closed it")
                hello += got
            parts = hello.decode("utf-8", "replace").split()
            if len(parts) != 3 or parts[0] != "POPKA-OTA":
                raise LookupError("other")
            if parts[1] == "1":
                raise LookupError("old")
            proof = hashlib.sha256(f"{ota_key()}:{parts[2]}".encode()).hexdigest()
            self.sock.sendall(f"LIVE {proof}\n".encode())
            self.sock.settimeout(0)
        except BaseException:
            self.sock.close()
            raise

    def read(self, n=4096):
        try:
            data = self.sock.recv(n)
        except (BlockingIOError, InterruptedError):
            return b""
        if not data:
            raise OSError("the watch closed it")
        return data

    def write(self, data):
        self.sock.settimeout(3)  # (a few lines: never long — a watch gone stops it here)
        try:
            self.sock.sendall(data)
        finally:
            self.sock.settimeout(0)

    def close(self):
        with contextlib.suppress(OSError):
            self.write(b"bye\n")  # (it lets go now — not after its 10 s of quiet)
        self.sock.close()


class LiveLink:
    """One connection to the board while Live is on (opening the port again and again can hang the chip): its USB port,
    or — the page's board is a watch on Wi-Fi ("wifi:<MAC>", as a Load) — LiveAir. The page sends its project as it
    changes; each layer the board has (its map — "live ?") gets a line when its numbers change: every 30 ms at most, 6
    lines at a time, and once more when the editing stops (a line lost on the way is put right). What the board doesn't
    have as it is (a new layer, another font, a text, a link…) goes to `needs` — the page shows it until a Load. Load,
    the time and Wi-Fi scan take the port for a while (pause); a page silent for 6 s turns Live off. A watch on Wi-Fi
    asleep (Wi-Fi off on battery): "asleep" — Live waits, and once it answers again it gets all of it."""

    def __init__(self):
        self.cv = threading.Condition()
        self.on, self.port, self.project, self.version = False, "", None, 0
        # off | connecting | live | noboard | old (a firmware without Live) | asleep (a watch on Wi-Fi, Wi-Fi off) |
        # key (a watch with another studio's key)
        self.state, self.needs = "off", []
        self.paused, self.holding, self.seen, self.thread = 0, False, 0.0, None

    def holds_usb(self):
        """Live on over USB: the port is its (BoardWatch doesn't ask it)."""
        return self.on and not self.port.startswith("wifi:")

    def status(self):
        with self.cv:
            return {"on": self.on, "state": self.state, "needs": list(self.needs), "air": self.port.startswith("wifi:")}

    def set(self, on, port="", project=None):
        with self.cv:
            self.seen = time.time()
            self.port = port or self.port
            if project is not None:
                self.project, self.version = project, self.version + 1
            if on and not self.on:
                self.on, self.state, self.needs = True, "connecting", []
            elif not on:
                self.on, self.state, self.needs = False, "off", []
            if self.on and not self.thread:
                self.thread = threading.Thread(target=self.run, daemon=True)
                self.thread.start()
            self.cv.notify_all()
        return self.status()

    @contextlib.contextmanager
    def pause(self):
        with self.cv:
            self.paused += 1
            self.cv.notify_all()
            while self.holding:  # (until the thread has closed the port)
                self.cv.wait(0.1)
        try:
            yield
        finally:
            with self.cv:
                self.paused -= 1
                self.cv.notify_all()

    def mark(self, state, needs=None):
        with self.cv:
            if self.on:
                self.state = state
                if needs is not None:
                    self.needs = needs

    @staticmethod
    def parse(line):
        """The board's "LIVE 1 <shape> <screen=layer:kind:key,…;…>" — its shape and each screen's layers, in order."""
        parts = line.split(" ", 3)
        if len(parts) < 3 or parts[1] != "1":
            return None
        screens = []
        for chunk in parts[3].split(";") if len(parts) > 3 and parts[3] else []:
            sid, _, rest = chunk.partition("=")
            screens.append((sid, [(a, int(b), c) for a, b, c in (x.split(":") for x in rest.split(",") if x)]))
        return {"shape": parts[2], "screens": screens}

    @staticmethod
    def plan(project, board):
        """For the board's layers: their lines ((screen, layer) -> line: its numbers, or "-" — hide it: gone or hidden
        here) and what only a Load brings (the names: a new layer, one changed beyond its numbers, the order)."""
        screens = localize(project, clean_screens(project))
        map_parts(screens, is_rect(project.get("board"), orientation_of(project)))
        part_scales(screens)
        face_deck(screens, is_rect(project.get("board"), orientation_of(project)))  # (Watch faces: its list — a new face, a name)
        by_id = {scr["id"]: scr for scr in screens}
        lines, needs, have = {}, [], set()
        for si, (sid, blayers) in enumerate(board["screens"]):
            mine = {layer["id"]: layer for layer in by_id[sid]["layers"]} if sid in by_id else {}
            for li, (lid, kind, key) in enumerate(blayers):
                have.add((sid, lid))
                layer = mine.get(lid)
                if layer is None or layer["hidden"]:
                    lines[(si, li)] = LiveLink.line(f"{si} {li} {kind} -")
                elif KINDS.get(layer["type"]) != kind or live_key(layer, si == 0 or "wf" in by_id[sid], is_rect(project.get("board"), orientation_of(project))) != key:
                    needs.append(layer["name"])
                else:
                    n = layer_numbers(layer)
                    if layer["type"] == "morph":  # (its text first: a picture of text that comes with it shows this one)
                        lines[(si, li, "T")] = LiveLink.line(f"T {si} {li} {kind} {layer['text']}")
                    g = ".9g" if layer["type"] == "piece" else ".6g"  # (a piece's are packed: 24 bits, every digit counts)
                    lines[(si, li)] = LiveLink.line(
                        f"{si} {li} {kind} {n['dx']:.6g} {n['dy']:.6g} {n['k']:.6g} {n['c']:x} {n['c2']:x} {int(n['sp'])} "
                        f"{n['p']:{g}} {n['c3']:x} {n['p2']:{g}} {n['p3']:{g}} 0")
            order = [lid for lid, _, _ in blayers]
            shown = [layer["id"] for layer in by_id[sid]["layers"] if not layer["hidden"]] if sid in by_id else []
            if [lid for lid in shown if lid in order] != [lid for lid in order if lid in shown]:
                needs.append(f"the order on {by_id[sid]['name']}")
        for scr in screens:
            needs += [layer["name"] for layer in scr["layers"] if not layer["hidden"] and (scr["id"], layer["id"]) not in have]
        # The watch's own quick settings panel (shade_watch.h): its items and status line — the whole panel at once (the
        # board takes it on its last line), each line with its sum
        home_id = board["screens"][0][0] if board["screens"] else None
        shade = next((layer for layer in by_id[home_id]["layers"] if layer["type"] == "shade" and not layer["hidden"]), None) \
            if home_id in by_id else None
        if shade and shade_own(project.get("board"), orientation_of(project)):
            ql = qs_lines(shade, {scr["id"]: i for i, scr in enumerate(screens)})
            if ql:  # (each own icon apart, before the panel: only a changed one goes again — 17 lines each)
                sent = lambda xs: "\n".join(f"qs {x} #{sum(x.encode()) & 255:02x}" for x in xs)
                icons = [x for x in ql if x.startswith(("ic ", "ib "))]
                for k in sorted({x.split()[1] for x in icons}, key=int):
                    lines[("qsic", k)] = sent([x for x in icons if x.split()[1] == k])
                lines[("qs",)] = sent([x for x in ql if not x.startswith(("ic ", "ib "))])
        if live_shape(project, screens) != board["shape"]:
            needs.append("Functions, cities or screens")
        return lines, list(dict.fromkeys(needs))

    @staticmethod
    def line(body):
        """A line for the board's live command: its last word — the sum of the bytes before it (live.h checks it)."""
        return f"live {body} {sum(body.encode()) & 255:02x}"

    def target(self):
        """Where Live goes now: the page's board — a watch on Wi-Fi as it is, a USB port while it is there, else the
        first USB board."""
        if self.port.startswith("wifi:"):
            return self.port
        return self.port if self.port and port_present(self.port) else next((p["port"] for p in usb_ports()), "")

    def connect(self, port, slept):
        """The link to port: serial (USB) or LiveAir (Wi-Fi) -> (link, air); not there — the seconds to wait (marked why)."""
        if not port.startswith("wifi:"):
            try:
                if not port:
                    raise OSError("no board")
                ser = board_open(port)
                ser.timeout = 0
                return ser, False
            except Exception:  # noqa: BLE001 — not connected (or busy): again in a moment
                self.mark("noboard", [])
                return 1.5
        w = wifiwatch.find(port)  # (heard in the last few seconds: awake, listening)
        if not w or w["at"] <= slept:  # (it said SLEEP: not before it answers again)
            self.mark("asleep", [])
            return 1.0
        try:
            return LiveAir(w["ip"]), True
        except LookupError as e:  # (a firmware without Live over Wi-Fi: a Load brings it — not every moment)
            self.mark("old" if str(e) == "old" else "noboard", [])
            return 10.0
        except Exception:  # noqa: BLE001 — gone to sleep just now, the network: again in a moment
            self.mark("asleep", [])
            return 1.5

    def run(self):
        link, air, link_port, board, buf, sent, queue, burst, again = None, False, "", None, b"", {}, {}, {}, {}
        asked, changed, done, tries, heard, pinged, slept, said, retry = 0.0, 0.0, -1, 0, 0.0, 0.0, 0.0, False, 0.0
        while True:
            with self.cv:
                if self.on and time.time() - self.seen > 6:  # (the page is gone)
                    self.on, self.state, self.needs = False, "off", []
                stop = not self.on or self.paused
                port = self.target() if not stop else link_port
                if link and (stop or port != link_port):  # (off, paused, or the page picked another board)
                    with contextlib.suppress(Exception):
                        link.close()
                    link, self.holding = None, False
                    self.cv.notify_all()
                if not self.on:
                    self.thread = None
                    return
                if stop or (link is None and port == link_port and time.time() < retry):
                    self.cv.wait(0.2)  # (paused, or not there a moment ago: Live off meanwhile — at once)
                    continue
                project, version = self.project, self.version
            if link is None:
                got = self.connect(port, slept if port == link_port else 0.0)
                link_port = port
                if not isinstance(got, tuple):
                    retry = time.time() + got
                    continue
                link, air = got
                with self.cv:
                    self.holding = True
                board, buf, sent, queue, burst, again, tries = None, b"", {}, {}, {}, {}, 0
                asked = heard = pinged = time.time() if air else 0.0  # (over Wi-Fi its map comes by itself)
                said = False  # (it answered hello: ours, or "unknown command" — ours, older)
                self.mark("connecting")
            try:
                buf += link.read(4096)
                now = time.time()
                while b"\n" in buf:
                    raw, buf = buf.split(b"\n", 1)
                    line = raw.decode("utf-8", "replace").strip()
                    heard = now
                    if line.startswith("POPKA ") and not air:  # (hello: who it is — for the board's button)
                        boards.heard(port, BoardWatch.parse(line) or "other")
                        said = True
                    elif "unknown command: hello" in line:
                        boards.heard(port, "old")
                        said = True
                    elif line.startswith("LIVE "):
                        board, done, sent, queue = self.parse(line), -1, {}, {}  # (all of it once: the editor moved on)
                    elif "unknown command: live" in line:
                        self.mark("old", [])
                    elif line == "QSEDIT 1":  # (the quick settings panel edited on the watch: shade_watch.h — the page offers to take it)
                        with boards.lock:
                            if isinstance(boards.ports.get(port), dict):
                                boards.ports[port]["qsedit"] = True
                    elif line == "NO key" and air:  # (Loaded by another studio: its key — a Load by USB once)
                        raise LookupError("key")
                    elif line == "SLEEP" and air:  # (on battery, asleep: Wi-Fi off — until it answers again)
                        slept = now
                        raise LookupError("asleep")
                    elif line.endswith(" start") or line == "setup done":  # it started again: ask it again
                        board, asked, tries, said = None, 0.0, 0, False
                buf = buf[-4096:]
                if air and now - pinged > 2:  # (the watch: "pong"; nothing for 6 s — it's gone, asleep)
                    link.write(b"ping\n")
                    pinged = now
                if air and now - heard > 6:
                    raise LookupError("asleep")
                if board is None:
                    if now - asked > 2:
                        link.write(b"hello\nlive ?\n" if tries == 0 and not air else b"live ?\n")
                        asked, tries = now, tries + 1
                        if tries > 3:
                            self.mark("old", [])
                            if tries == 4 and not said and not air:  # (not a word to hello either: other firmware — once)
                                boards.heard(port, "other")
                else:
                    if version != done and project is not None:
                        lines, needs = self.plan(project, board)
                        done, changed = version, now
                        self.mark("live", needs)
                        queue.update({k: v for k, v in lines.items() if sent.get(k) != v})
                    if not queue and burst and now - changed > 0.4:  # the editing stopped: the last lines once more
                        again, burst = dict(burst), {}
                    out = []
                    for key in list(queue)[:6]:
                        line = queue.pop(key)
                        out.append(line)
                        sent[key] = burst[key] = line
                    out += [again.pop(key) for key in (list(again)[:6] if not queue else [])]
                    if out:
                        link.write("".join(x + "\n" for x in out).encode())
            except Exception as e:  # noqa: BLE001 — unplugged, asleep, the network: again when it is back
                with self.cv:
                    with contextlib.suppress(Exception):
                        link.close()
                    link, self.holding = None, False
                    self.cv.notify_all()
                self.mark(str(e) if isinstance(e, LookupError) and str(e) in ("key", "asleep") else "asleep" if air else "noboard",
                          [])
                retry = time.time() + (10 if str(e) == "key" else 1)
                continue
            with self.cv:
                self.cv.wait(0.03)


live = LiveLink()


def board_command(cmd, until, seconds, port=""):
    """Send cmd to the board on USB (port — the page's one; none said — the first), read its answer until `until`
    (bytes) or seconds; LookupError — no board."""
    port = next((p["port"] for p in usb_ports() if not port or p["port"] == port), "")
    if not port:
        raise LookupError("No board")
    with live.pause(), board_lock:
        s = board_open(port)
        try:
            s.reset_input_buffer()
            s.write(cmd.encode() + b"\n")
            return board_read(s, seconds, until)
        finally:
            s.close()


def wifi_scan(port=""):
    """The networks the board sees (HaloClock: wifi scan) and how its last sync went."""
    text = board_command("wifi scan", b"wifi: scan done", 15, port)
    if "wifi: scan done" not in text:
        raise LookupError("Flash with Wi-Fi on")
    nets, status = {}, None
    for line in text.splitlines():
        m = re.search(r"wifi: net (-?\d+) ([01]) (.+?)\s*$", line)
        if m and (m.group(3) not in nets or nets[m.group(3)]["rssi"] < int(m.group(1))):
            nets[m.group(3)] = {"ssid": m.group(3), "rssi": int(m.group(1)), "lock": m.group(2) == "1"}
        m = re.search(r"wifi: status (\w+) ?(.*?)\s*$", line)
        if m:
            status = {"state": m.group(1), "ssid": m.group(2)}
    return {"networks": sorted(nets.values(), key=lambda n: -n["rssi"]), "status": status, **wifi_info()}


# What a board says when it has just started, a line each: "PopkaWatch start", "halo: started, free internal …". Not any
# " start" in its words: the running watch tells its phone "audio never started" six seconds after a start — a Load of
# PopkaWatch waited 20 s more for a "setup done" said long ago (from 1 to 20 Dec 2026)
STARTING = re.compile(r"^(?:[^:\n]+ start|halo: started\b.*)\s*$", re.M)


def board_boot(s):
    """The board's first words after a restart; caught in the middle of its start — to the end of its setup."""
    boot = board_read(s, 1.5)
    if STARTING.search(boot) and "setup done" not in boot:
        boot += board_read(s, 20, b"setup done")
    return boot


def set_board_time(port, log):
    """After Flash: wait for the board's start, send it the computer's time (the command time)."""
    time.sleep(1)
    for _ in range(40):  # the board restarts: its port comes back
        if port_present(port):
            break
        time.sleep(0.25)
    with board_lock:
        for attempt in range(4):
            try:
                s = board_open(port)
                break
            except Exception:  # noqa: BLE001 — (not back yet)
                if attempt == 3:
                    raise
                time.sleep(0.5)
        try:
            board_boot(s)
            s.write(f"time {int(time.time())}\n".encode())
            ok = "time: set" in board_read(s, 1.5, b"time: set")
        finally:
            s.close()
    log("Time: set by this computer" if ok else "Time: the board did not answer")

# The player's music (firmware/music/music.bin: 20 s of four free recordings — music/README.md): written into the
# flash's "ffat" partition by a Load with the player, once — when the board has no tracks (the command music)
MUSIC_BIN, MUSIC_AT = os.path.join(ROOT, "firmware/music/music.bin"), 0x910000


def esptool_cmd():
    """esptool: the one in the ESP32 core arduino-cli installed (Mac, Linux, Windows), else one on the PATH / in this Python."""
    homes = ["~/Library/Arduino15", "~/.arduino15"]
    if WINDOWS:
        homes = [os.path.join(os.environ.get("LOCALAPPDATA", os.path.expanduser("~/AppData/Local")), "Arduino15")]
    exe = "esptool.exe" if WINDOWS else "esptool"
    for home in homes:
        hits = sorted(glob.glob(os.path.join(os.path.expanduser(home), "packages/esp32/tools/esptool_py/*/" + exe)))
        if hits:
            return [hits[-1]]
    for name in ("esptool", "esptool.py"):  # (after the core's: one on the PATH may be an old 4.x — other words, other answers)
        if shutil.which(name):
            return [shutil.which(name)]
    return [PY, "-m", "esptool"]


def board_ask(port, command, answer, seconds=1.5):
    """After a restart: wait for the board's start, send it a command, give back what it said (until answer)."""
    time.sleep(1)
    for _ in range(40):  # the board restarts: its port comes back
        if port_present(port):
            break
        time.sleep(0.25)
    with board_lock:
        for attempt in range(4):
            try:
                s = board_open(port)
                break
            except Exception:  # noqa: BLE001 — (not back yet)
                if attempt == 3:
                    raise
                time.sleep(0.5)
        try:
            board_boot(s)
            s.write((command + "\n").encode())
            return board_read(s, seconds, answer.encode())
        finally:
            s.close()


def board_music(port, log, board):
    """The player's tracks onto the board — only when it has none (a board with HaloWatch's music keeps it)."""
    m = re.search(r"music: (\d+) tracks", board_ask(port, "music", "tracks"))
    if m and int(m.group(1)) > 0:
        return log(f"Music: {m.group(1)} tracks on the board")
    log("Music: writing the tracks (once, ~1 MB) …")
    chip = board["chip"].lower().replace("-", "")
    r = subprocess.run(esptool_cmd() + ["--chip", chip, "--port", port, "--baud", "921600", "write_flash",
                                         hex(board.get("music_at", MUSIC_AT)), MUSIC_BIN], capture_output=True, text=True)
    if r.returncode:
        raise RuntimeError((r.stdout + r.stderr).strip().splitlines()[-1] if (r.stdout + r.stderr).strip() else "esptool failed")
    log("Music: written")


def main_index(project, screens):
    """Which screen a swipe up on the face opens (the gallery): its index, -1 — none."""
    ids = [scr["id"] for scr in screens]
    main = project.get("main")
    return ids.index(main) if main in ids[1:] else -1


def main_side(project):
    """The project's swipes sideways ("swipe": "side"): the gallery by a swipe to the left on the home screen, back — to
    the right from the left edge (halo_nav_side). No "swipe" or "up" — up, as before."""
    return project.get("swipe") == "side"


def c_string(text):
    """A C string literal of a UTF-8 text (bytes past ASCII as octal escapes: a hex one would eat the next letter)."""
    out = ""
    for b in text.encode("utf-8"):
        c = chr(b)
        out += "\\" + c if c in '"\\' else c if 0x20 <= b < 0x7F else f"\\{b:03o}"
    return f'"{out}"'


def is_rect(board, way=None):
    """A rectangle's board → True, a rectangular watch's → "watch" (a rectangle too, with some of the round's ways). By
    its way up when given."""
    p = variant(board, way)
    return False if p.get("shape") == "round" else "watch" if p.get("watch") else True


def font_spec(layer, rect=False):
    """A layer's font as a halo.conf line without the name — the same line goes to the board and to the page (None —
    the layer has no text: the icon, the dots)."""
    kind = layer["type"]
    if kind == "sclock":
        return sc_font(layer, 0, rect)
    if kind in ("morph", "flow", "shift"):  # (its letters: the board samples its dots from them; Liquid's masks)
        return MORPH_FONT
    if kind == "vpart":  # (Vacuum's part with words: its size × the scale)
        f = VACUUM_PARTS.get(layer.get("part"), (0, 0, None, None))[2]
        if not f:
            return None
        size = max(8, int(f[0] * float(layer.get("fscale", layer.get("scale", 1))) + 0.5))  # (fscale: × its block's)
        return f"GoogleSansFlex.ttf  {size}  {f[2]}  @wght={f[1]}" + (",wdth=104" if f[1] == 620 else "") + ",ROND=100"
    if kind == "tpart":  # (Timer's part with words: its base font at its size; at 100 % — the built-in one)
        return timer_font(layer, 1)
    if kind == "wface":
        return wface_font(WFACE_FONTS.get(layer.get("part")), layer)
    chars = CHARS_RECT if rect else CHARS
    if kind not in chars:
        return None
    if kind in PILL_FONT:
        size, weight, width = int(PILL_FONT[kind][0] * layer["scale"] + 0.5), PILL_FONT[kind][1], 100
    else:
        size, weight, width = layer["size"], layer["weight"], layer["width"]
    axes = f"wght={weight}" + (f",wdth={width}" if width != 100 else "") + ",ROND=100"
    return f"GoogleSansFlex.ttf  {size}  {chars[kind]}  @{axes}" + ("  +else=Nunito.ttf:700" if kind in RADIO_WORDS else "")


FACE_EXTRAS = ("shade", "talk", "kpart")  # (what of the home is not a face — facepick.h fp_extra, state.js FACE_EXTRAS)


def face_deck(screens, rect):
    """Watch faces (facepick.h): the deck's layer gets its list as its text — a line a face: its screen, its number in the
    project (hex: the same after a Load, so the watch keeps its pick), its name. The home's own face is the first, by the
    name of the ready face it is (the deck's second line), else the home's; one of the picked that is the same as it —
    not twice (engine.js faceList does the same for the page). -> the deck's layer (None — no deck)."""
    deck = next((layer for scr in screens for layer in scr["layers"] if layer["type"] == "facepick"), None)
    if not deck:
        return None

    def looks(scr):  # (a face by what is seen of it)
        return [[layer["type"], sorted(layer_numbers(layer).items(), key=str), font_spec(layer, rect), font2_spec(layer, rect),
                 layer.get("text"), layer.get("subtitle")] for layer in scr["layers"] if not layer["hidden"] and layer["type"] not in FACE_EXTRAS]

    def number(text):  # (FNV-1a)
        n = 2166136261
        for b in text.encode("utf-8"):
            n = ((n ^ b) * 16777619) & 0xFFFFFFFF
        return n
    own = looks(screens[0])
    twin = next((scr for scr in screens[1:] if scr.get("wf") and own and looks(scr) == own), None)
    rows = []
    for i, scr in enumerate(screens):
        if (i and not scr.get("wf")) or (twin and scr is twin):
            continue
        name = "".join(c for c in (scr["name"] if i else twin["name"] if twin else deck.get("subtitle") or scr["name"]) if " " <= c <= "~" or "\u0400" <= c <= "\u04ff" or c == "é").strip()
        rows.append(f"{i} {number(scr['id']):x} {utf8_cut(name, 39) or 'Face'}")
    deck["text"] = "\n".join(rows)
    return deck


def wface_font(base, layer):
    """The letters of a watch face's part at its size as a halo.conf line without the name (None — it has none)."""
    if not base:
        return None
    return f"GoogleSansFlex.ttf  {min(300, max(8, int(base[0] * float(layer.get('scale', 1)) + 0.5)))}  {base[1]}  @wght={base[2]},opsz=18,ROND=100"


def timer_font(layer, n):
    """Timer's part's font n (1, 2) as a halo.conf line without the name: its base gl_tm_* (WATCH_APP_FONTS) at the
    part's size — fscale: its own × the tiles' for theirs (write_sketch); None — it has none, or at 100 %."""
    base = TIMER_PARTS.get(layer.get("part"), (0, None, None))[n]
    k = float(layer.get("fscale", layer.get("scale", 1)))
    if not base or abs(k - 1) < 0.005:
        return None
    m = TIMER_FONT_BASE[base]
    return f"{m[0]}  {max(8, int(m[1] * k + 0.5))}  {m[2]}"


def map_part_font(part, look, scale, n, rect=False):
    """The map's part's font n (0, 1) in a look as a halo.conf line without the name: its base (GPSMAP_PART_FONTS) at the
    part's size; None — it has none, or at 100 %: the look's own."""
    of = GPSMAP_PART_FONTS.get(part, {})
    names = of.get(look) or of.get("", ())
    if n >= len(names) or abs(scale - 1) < 0.005:
        return None
    m = next(re.match(r"font\s+\w+\s+(\S+)\s+(\d+)\s+(.*?)\s+#", line) for line in (RECT_APP_FONTS if rect else ROUND_APP_FONTS)["gpsmap"] if line.split()[1] == names[n])
    return f"{m[1]}  {min(300, max(8, int(int(m[2]) * scale + 0.5)))}  {m[3]}"


def map_parts(screens, rect=False):
    """The GPS map's parts (kind "mpart") off the screens and into their map's own layer: "_mp" — what they say, as
    gpsmap.h set_parts reads it (state.js mapPartsText writes the same for the page), "_mpf" — the fonts it counts."""
    for scr in screens:
        parts = [layer for layer in scr["layers"] if layer["type"] == "mpart"]
        if not parts:
            continue
        scr["layers"] = [layer for layer in scr["layers"] if layer["type"] != "mpart"]
        mine = next((layer for layer in scr["layers"] if layer["type"] == "gpsmap"), None)
        if not mine:
            continue
        said, specs = [], []
        for layer in sorted(parts, key=lambda q: GPSMAP_PARTS.index(q["part"])):
            for li, look in enumerate(GPSMAP_LOOKS):
                q = layer if look == layer["look"] else layer["looks"].get(look)
                if not q or all(q[k] == v for k, v in GPSMAP_PART_OWN.items()):
                    continue
                nums = [GPSMAP_PARTS.index(layer["part"]), li, int(round(q["dx"])), int(round(q["dy"])), int(round(q["scale"] * 100)),
                        *(int(q[c][1:], 16) if q[c] else -1 for c in ("color", "color2")), int(q["v"]), 0 if q["hidden"] or q["gone"] else 1]
                for n in (0, 1):
                    spec = map_part_font(layer["part"], look, float(q["scale"]), n, rect)
                    if spec and spec not in specs:
                        specs.append(spec)
                    nums.append(specs.index(spec) if spec else -1)
                said.append(",".join(map(str, nums)) + ";")
        mine["_mp"], mine["_mpf"] = "".join(said), specs


def font2_spec(layer, rect=False):
    """A layer's second font (the Steps pill's shoe) as a halo.conf line without the name; None — it has none."""
    if layer["type"] == "sclock":
        return sc_font(layer, 1, rect)
    if layer["type"] == "tpart":  # (its second font: an icon, a smaller word)
        return timer_font(layer, 2)
    if layer["type"] == "wface":  # (the sky's word)
        return wface_font(WFACE_WORD if layer.get("part") == "linesky" and layer.get("wshow") == "word" else None, layer)
    if layer["type"] == "vpart":  # (a room's area)
        f2 = VACUUM_PARTS.get(layer.get("part"), (0, 0, None, None))[3]
        if not f2:
            return None
        return f"GoogleSansFlex.ttf  {max(8, int(f2 * float(layer.get('fscale', layer.get('scale', 1))) + 0.5))}  {VACUUM_TEXT}  @wght=620,wdth=104,ROND=100"
    if layer["type"] == "morph":  # (its digits)
        return MORPH_DIGITS
    if layer["type"] == "flow":
        return FLOW_DIGITS
    if layer["type"] == "shift":
        return SHIFT_DIGITS
    if rect and layer["type"] == "weekarc":  # (widgets_rect.h: the days' numbers under the letters)
        return f"GoogleSansFlex.ttf  {round(layer['size'] * 54 / 28)}  digits  @wght=660,ROND=100"
    if rect and layer["type"] == "forecast":  # (its hours)
        return f'GoogleSansFlex.ttf  {round(layer["size"] * 26 / 38)}  digits "APM "  @wght=620,wdth=104,ROND=100'
    if rect and layer["type"] == "infoline" and layer.get("format") == "icons":  # (the arrows: the day's high and low)
        return f"fa-solid-900.ttf  {int(layer['size'] * 0.95 + 0.5)}  0xf0d8 0xf0d7"
    if layer["type"] == "infoline" and layer.get("format") == "icons":  # (the shoe in the line)
        return f"fa-solid-900.ttf  {int(layer['size'] * 0.95 + 0.5)}  0x{STEPS_ICON[1]:04x}"
    if layer["type"] in WXW_SMALL:  # (the weather widgets' small words)
        return f"GoogleSansFlex.ttf  {layer['size2']}  {WXW_SMALL[layer['type']]}  @wght=620,wdth=104,ROND=100"
    if layer["type"] == "rname":  # (a long name: three lines, smaller — as 32 px is to 52)
        small = dict(layer, size=max(8, round(layer["size"] * 32 / 52)))
        return font_spec(small, rect)
    if layer["type"] != "steps":
        return None
    return f"fa-solid-900.ttf  {int(STEPS_ICON[0] * layer['scale'] + 0.5)}  0x{STEPS_ICON[1]:04x}"


def more_fonts(layer, rect=False):
    """A clock of sclock.h: its third and fourth fonts; Dot morph: its icons (Dot watch face) (None — none)."""
    if layer["type"] == "morph":
        return [MORPH_ICONS, None]
    if layer["type"] == "flow":  # (its icons; Minimal's thin digits)
        return [FLOW_ICONS, FLOW_THIN]
    if layer["type"] == "shift":  # (Dot flow's icons)
        return [FLOW_ICONS, None]
    if layer["type"] != "sclock":
        return [None, None]
    return [sc_font(layer, 2, rect), sc_font(layer, 3, rect)]


# The weather icons of a layer: which set (the face's pill — gen_icons.face_icon; the Weather screen's big icon and the
# hourly pill's small ones — icon_img and weather_icon_img) and at what size (1 — HaloWatch's); None — no icons
ICON_SETS = {"weather": "face", "wxicon": "big", "hourly": "small"}


def icon_set(layer, rect=False):
    kind = layer["type"]
    if rect is True and kind == "hourly":  # (a line and captions: no icons; a watch's — a pill with them, as the round's)
        return None
    if kind == "forecast":  # (the hourly pill's small ones)
        return ("small", float(layer["scale"]))
    if kind in ("wxcurve", "wxweek"):  # (the small ones, and snow)
        return ("wx5", float(layer["scale"]))
    if kind == "wxwear":  # (what to wear: a jacket, sunglasses, a hoodie, an umbrella, a hat; on the 7-inch board bigger
        # beside the clock, smaller in a row — wxwidgets.h)
        return ("wear", round(float(layer["scale"]) * ((1.4 if layer.get("look") != "band" else 0.95) if rect else 1), 4))
    if kind == "infoline":  # (with icons: as tall as its letters)
        return ("small", round(layer["size"] / 22, 2)) if layer.get("format") == "icons" else None
    return (ICON_SETS[kind], float(layer["scale"])) if kind in ICON_SETS else None


def make_icons(iset, scale, folder, prefix):
    """Four weather icons (WEATHER_ICONS) of a set at this size, as tools/gen_icons.py makes them → PNG
    paths. The big ones are as tall as the Weather screen's temperature digits (w_now) times the size."""
    paths = []
    with assets_lock, contextlib.redirect_stdout(io.StringIO()):
        saved = gi.FACE_SCALE
        try:
            if iset == "face":
                gi.FACE_SCALE = 1.2 * scale  # gen_icons.FACE_SCALE: HaloWatch's face is 1.2x the mockup
            elif iset == "big":
                target = round(gi.digit_band("w_now") * scale)
            for kind in icon_names(iset):
                path = os.path.join(folder, f"{prefix}_{kind}.png")
                if iset == "face":
                    gi.face_icon(kind, path)
                elif iset == "wear":
                    gi.wear_icon_img(kind, scale).save(path)
                else:
                    make = gi.icon_img if kind == "partly" else lambda sc, kind=kind: gi.weather_icon_img(kind, sc)
                    if iset == "big":
                        img = gi.fit_height(make, target, gi.BIG_SCALE * scale)
                    else:
                        img = make(gi.SMALL_SCALE * scale)
                    img.save(path)
                paths.append(path)
        finally:
            gi.FACE_SCALE = saved
    return paths


# ---------- Fonts and icons for the page: halo_assets.py's data, packed for the engine (engine/studio_api.h) ----------
class Capture(ha.Out):
    """halo_assets.Out that keeps the arrays as numbers instead of writing C."""

    def __init__(self):
        super().__init__()
        self.arrays = {}

    def arr(self, ctype, name, data, per_line=24):
        self.arrays[name] = data


def run_line(line):
    out = Capture()
    os.makedirs(PREVIEW, exist_ok=True)
    with assets_lock, contextlib.redirect_stdout(io.StringIO()):
        ha.do_line(out, FIRMWARE, line, PREVIEW)
    return out, "\n".join(out.c)


def font_blob(spec):
    """HFNT: size, line, ascent, count, the codes, the glyphs (w, h, ox, oy, adv, offsets), the bits, the ext."""
    out, text = run_line(f"font  f  {cyrillic(spec)}")  # (the page: always with the Russian letters — lang.h)
    size, line_h, ascent, count = map(int, re.search(r"const HaloFont f = \{(-?\d+), (-?\d+), (-?\d+), (\d+),", text).groups())
    codes = [int(v) for v in re.search(r"f_codes\[\] = \{([^}]*)\}", text).group(1).split(",") if v.strip()]
    glyphs = re.findall(r"\{(-?\d+), (-?\d+), (-?\d+), (-?\d+), (-?\d+), f_bits \+ (\d+), f_ext \+ (\d+)\}", text)
    assert len(codes) == count == len(glyphs)
    bits, ext = out.arrays["f_bits"], out.arrays["f_ext"]
    b = struct.pack("<4shhhHII", b"HFNT", size, line_h, ascent, count, len(bits), len(ext))
    b += struct.pack(f"<{count}I", *codes)
    for g in glyphs:
        w, h, ox, oy, adv, bo, eo = map(int, g)
        b += struct.pack("<hhhhhhII", w, h, ox, oy, adv, 0, bo, eo)
    return b + bytes(bits) + bytes(ext)


def image_entry(path, native=False):
    out, text = run_line(f"image  i  {shlex.quote(path)}")
    w, h = map(int, re.search(r"const HaloImage i = \{(\d+), (\d+),", text).groups())
    px, alpha, ext = out.arrays["i_px"], out.arrays["i_alpha"], out.arrays["i_ext"]
    if native:  # (halo_assets.py writes the round board's byte order, high byte first)
        px = [((p & 0xFF) << 8) | (p >> 8) for p in px]
    b = struct.pack("<hhIII", w, h, len(px), len(alpha), len(ext))
    b += struct.pack(f"<{len(px)}H", *px) + bytes(alpha) + bytes(ext)
    return b + bytes(-len(b) % 4)


def icons_blob(iset, scale, native=False):
    """HIMS: a set's four icons at this size."""
    folder = os.path.join(BUILD, "icons")
    os.makedirs(folder, exist_ok=True)
    paths = make_icons(iset, scale, folder, f"{iset}{scale:.4f}")
    return struct.pack("<4sI", b"HIMS", len(paths)) + b"".join(image_entry(p, native) for p in paths)


blob_cache = {}


def cached(key, make):
    if key not in blob_cache:
        blob_cache[key] = make()
    return blob_cache[key]


# ---------- A layer's numbers on the board: what Load writes into layers.h and Live sends (live.h) ----------
C3_KINDS = ("vacuum", "vpart", "steps", "weekarc", "dotclock", "infoline", "stchart", "sclock", "rrays", "wxbaro", "wxpixel", "wxweek", "wface")  # those that have a third color (FaceLayer.color3)


def wface_parts(layers):
    """FN_WFACE: 1 — a part with wface.h's own fonts, 2 — one of wfglyph.h's, 3 — both, 0 — none."""
    parts = {layer["part"] for layer in layers if layer["type"] == "wface"}
    return int(bool(parts - WFACE_GLYPHS)) + 2 * int(bool(parts & WFACE_GLYPHS))


def layer_numbers(layer):
    """FaceLayer's numbers (face.h) for a layer: moved by dx, dy; the size k; color, color2, the letter spacing; p (the
    goal, the stars' count, a radius, a picture's turn, the date frame's gap); color3; p2, p3 — what each kind keeps there."""
    kind = layer["type"]
    p2 = p3 = 0
    if kind == "piece":  # (its fields, packed: pieces.numbers — piece.h reads them)
        n = pieces.numbers(all_pieces()[layer["piece"]], layer["vals"])
        return {"dx": layer["dx"], "dy": layer["dy"], "k": layer["scale"], "sp": 0, **n}
    if kind in ("steps", "weather"):  # (p2: 1 — no pill behind)
        p2 = 0 if layer.get("pill", True) else 1
    elif kind == "card":  # (a rectangle's live weather card: gallery_rect.h; the watch held wide's look — gallery_wide.h)
        p2 = 1 if layer.get("live") else 0
        p3 = GAL_LOOKS.index(layer["glook"]) if layer.get("glook") in GAL_LOOKS else GAL_OWN
    elif kind in WX_PAGED:  # the Weather screen's look (0 — the pill)
        p3 = WX_SCREEN_LOOKS.index(layer["wlook"]) if layer.get("wlook") in WX_SCREEN_LOOKS else 0
    elif kind == "curve":  # what it says, where (degrees from 12 o'clock); the radius goes in p
        p2, p3 = CURVES.index(layer["what"]), layer["angle"]
    elif kind == "stepring":  # the radius; the goal goes in p
        p2 = layer["radius"]
    elif kind in ("weekarc", "forecast"):  # where, as a curved line's
        p3 = layer.get("angle", 0)
    elif kind == "infoline":  # the format
        p2 = INFOS.index(layer["format"])
    elif kind == "stars":  # twinkling, meteors a minute (how many — p, brightness — k)
        p2, p3 = layer["twinkle"], layer["meteors"]
    elif kind in PIXEL_ART:  # what is around it, its trail (the turn — p, the size — k)
        p2, p3 = SPARKLES[layer["sparkles"]], layer.get("rainbow", 1)
    elif kind in ("devcard", "device"):  # About: what it shows
        p2 = DEVS.index(layer["what"])
    elif kind == "shade":  # the quick settings panel: its look (the accent — color)
        p2 = SHADE_LOOKS.index(layer["look"])
    elif kind == "sclock":  # a clock of sclock.h: its look
        p2 = SC_NAMES.index(layer["look"])
    elif kind == "wface":  # a watch face's part (wface.h WF_*): which
        p2, (wf_p, p3) = WFACE_PARTS.index(layer["part"]), wface_numbers(layer)
    elif kind == "gpsmap":  # the GPS map (gpsmap.h): the zoom, the car's pace (× 1, × 3)
        p2, p3 = GPSMAP_ZOOMS.index(layer["zoom"]), (1, 3)[GPSMAP_PACES.index(layer["pace"])]
        p3 += 10 * GPSMAP_LOOKS.index(layer["look"])
        p3 += sum(GPSMAP_THEMES.index(layer[f"th_{look}"]) * 100 * 10 ** i for i, look in enumerate(GPSMAP_LOOKS))
    elif kind == "mappick":  # the map's picker (mappick.h): Interface or Theme
        p2 = 1 if layer["pick"] == "theme" else 0
    elif kind == "presence":  # who is home (presence.h): its look; p3 1 — the demo
        p2, p3 = PRESENCE_LOOKS.index(layer["look"]), 1 if layer.get("demo") else 0
    elif kind == "agent":  # the agent (agent.h): its look, its mood (12 — all in turn)
        p2 = AGENT_LOOKS.index(layer["look"])
        p3 = 12 if layer["mood"] == "all" else AGENT_MOODS[layer["look"]].index(layer["mood"])
    elif kind == "vacuum":  # Vacuum (vacuum.h): its look
        p2 = VACUUM_LOOKS.index(layer.get("look", "pages")) if layer.get("look", "pages") in VACUUM_LOOKS else 1
        p3 = VACUUM_ORDERS.index(layer["order"]) if layer.get("order") in VACUUM_ORDERS else 0  # (the pages' order)
    elif kind == "morph":  # Dot morph (morph.h): the picture; the weather + 8 × the flight + 32 × the density + 128 × replays
        p2 = MORPH_PICS.index(layer["picture"])
        p3 = (MORPH_WX.index(layer["weather"]) + 8 * MORPH_FLY.index(layer["flight"]) + 32 * MORPH_DENS.index(layer["density"])
              + 128 * (int(layer.get("replay", 0)) % 64) + 8192 * MORPH_LANGS.index(layer.get("lang", "ru")))
    elif kind == "flow":  # Dot flow (flow.h): p2 — the face + 16 × the background; p3 — the flight + 16 × the pairing +
        # 512 × the face of parts + 1024 × the notifications' count (under a million: Live)
        p2 = FLOW_FACES.index(layer["face"]) + 16 * FLOW_BGS.index(layer["bg"])
        p3 = (FLOW_FLY.index(layer["flight"]) + 16 * FLOW_PAIRS.index(layer["pairing"]) + 512 * int(bool(layer.get("parts")))
              + 1024 * (int(layer["refill"]) % 16))  # (512: the face of its screen's part layers)
    elif kind == "fpart":  # Dot flow's part (flow.h FPT_*): which
        p2 = FLOW_PARTS.index(layer["part"])
    elif kind == "vpart":  # Vacuum's part (vacuum.h VP_*): which; p3 1 — hidden (it stays on the board: else at its place)
        p2 = VACUUM_PART_KEYS.index(layer["part"])
        p3 = 1 if layer.get("hidden") else 0
    elif kind == "tpart":  # Timer's part (timer.h TP_*): which + 256 hidden; its stretch; its corners — tpart_numbers
        p2, p3 = tpart_numbers(layer)[:2]
    elif kind == "kpart":  # the Agent's part (talk.h TKP_*): which + 256 hidden
        p2 = TALK_KPARTS.index(layer["part"]) + (256 if layer.get("hidden") else 0)
    elif kind == "shift":  # Liquid / Focus / Glow / Landing (shift.h): p2 — the look + 4 × the tempo; p3 — "bring the
        p2 = SHIFT_LOOKS.index(layer["look"]) + 8 * SHIFT_TEMPOS.index(layer["tempo"])  # notifications back" + 16 × (Glow's grain + 1)
        p3 = int(layer["refill"]) % 16 + 16 * (int(layer.get("grain", 35)) + 1)
    elif kind == "rname":  # the station's top line: its width (a word that doesn't fit there goes down)
        p2 = layer["span2"]
    elif kind == "rbtn":  # what the Radio's button opens
        p2 = RADIO_WHAT.index(layer["what"])
    elif kind == "rrays":  # the equalizer's sides
        p2 = RADIO_SIDES.index(layer["sides"])
    elif kind == "wxdigits":  # the lines under the digits: 0 — shown, 1 — the digits alone
        p2 = 0 if layer.get("lines", True) else 1
    elif kind == "wxpixel":  # the time over it
        p2 = 1 if layer.get("clock", True) else 0
    if kind in WXLOOKS:  # its layout on the 7-inch board
        p3 = WXLOOKS[kind].index(layer["look"]) if layer.get("look") in WXLOOKS[kind] else 0
    color = lambda key: int(layer.get(key, "#000000")[1:], 16)
    p = next((layer[key] for key in ("goal", "count", "radius", "angle", "gap", "span") if key in layer), 0)
    if kind == "flow":  # (the speed in p; start + 256 × end + 65536 × dots in color3 — flow.h fw_motion)
        pix = (FLOW_PFONTS.index(layer.get("pfont", "vector")) + 8 * FLOW_PDOTS.index(layer.get("pdot", "smooth"))
               + 64 * FLOW_PBIG.index(layer.get("pbig", "grid")) + 128 * int(layer.get("pfill", 84)))  # (flow.h fw_pixels)
        wxv = (FLOW_WVIEWS.index(layer.get("wview", "big")) + 16 * FLOW_WSKIES.index(layer.get("wsky", "rain"))
               + 256 * FLOW_PLOOKS.index(layer.get("plook", "ours")) + 4096 * FLOW_PTOPS.index(layer.get("ptop", "notes"))
               + 8192 * FLOW_AVARS.index(layer.get("avar", "below")) + 131072 * FLOW_ATEXTS.index(layer.get("atext", "fade"))
               + 524288 * FLOW_AVOICES.index(layer.get("avoice", "mic"))
               + 1048576 * FLOW_ASIZES.index(layer.get("aqsize", "100")) + 8388608 * FLOW_ASIZES.index(layer.get("aasize", "100")))  # (fw_wxset)
        return {"dx": layer["dx"], "dy": layer["dy"], "k": layer.get("scale", 1), "c": pix, "c2": wxv, "sp": 0,
                "p": layer["speed"], "c3": layer["ease_in"] + 256 * layer["ease_out"] + 65536 * layer["dots"], "p2": p2, "p3": p3}
    if kind == "wface":  # (its length, or the degrees to the picture: wfglyph.h)
        p = wf_p
    if kind == "tpart":  # (timer.h tm_parts_read: the corners in p)
        return {"dx": layer["dx"], "dy": layer["dy"], "k": layer.get("scale", 1), "c": color("color"), "c2": color("color2"),
                "sp": 0, "p": tpart_numbers(layer)[2], "c3": color("color3"), "p2": p2, "p3": p3}
    if kind == "talk":  # (talk.h TkCfg: the question's sides in p, the answer's left and right in p2, p3, the top and the
        # bottom in dx, dy, the top question's size in k; -1 — its own)
        g = lambda key: layer.get(key, -1)
        return {"dx": g("tk_top"), "dy": g("tk_bottom"), "k": g("tk_tsize"), "c": g("tk_edge") + 1, "c2": g("tk_gap") + 1, "sp": 0,
                "p": g("tk_qside"), "c3": 0, "p2": g("tk_left"), "p3": g("tk_right")}
    if kind == "morph":  # (the palette in p, life in the spacing, the speed in color3)
        return {"dx": layer["dx"], "dy": layer["dy"], "k": layer.get("scale", 1), "c": color("color"), "c2": color("color2"),
                "sp": layer["life"], "p": MORPH_PALS.index(layer["palette"]), "c3": layer["speed"], "p2": p2, "p3": p3}
    return {"dx": layer["dx"], "dy": layer["dy"], "k": layer.get("scale", 1), "c": color("color"), "c2": color("color2"),
            "sp": layer.get("spacing", 0), "p": p, "c3": color("color3") if kind in C3_KINDS or (kind == "forecast" and "color3" in layer) else 0, "p2": p2, "p3": p3}


def tpart_numbers(layer):
    """A Timer part's p2 (which + 256 when hidden), p3 (width % + 1000 × height %), p (inner + 1 + 1000 × (outer + 1)
    px) — timer.h tm_parts_read; state.js tpartNumbers — the same."""
    pct = lambda key: int(min(max(round(float(layer.get(key, 1)) * 100), 20), 400))
    rad = lambda key: int(min(max(round(float(layer.get(key, -1))), -1), 300)) + 1
    return (TIMER_PART_KEYS.index(layer["part"]) + (256 if layer.get("hidden") else 0), pct("sw") + 1000 * pct("sh"),
            rad("ri") + 1000 * rad("ro"))


def live_hash(parts, digits):
    return f"{zlib.crc32(json.dumps(parts, default=str, sort_keys=True).encode()) & ((1 << 4 * digits) - 1):0{digits}x}"


def live_key(layer, home, rect=False):
    """What only a Load brings for a layer (Live sends just its numbers): its kind, fonts, icons, texts, its link, whether
    it counts steps — 4 hex digits; the firmware keeps it (LIVE_MAP) and Live compares."""
    kind = layer["type"]
    tap = layer["tap"] if home or kind in TAPS or kind in RADIO_LINKED or kind == "display" else None  # (a rectangle's Settings: its row About)
    text = None if kind == "morph" else layer.get("text")  # (Dot morph's text: Live sends it — live.h "live T")
    items = [kind, font_spec(layer, rect), font2_spec(layer, rect), *(f for f in more_fonts(layer, rect) if f), icon_set(layer, rect), text,
             layer.get("subtitle"), layer.get("icon"), tap, uses_steps(layer, rect)] + ([1] if layer.get("_ru") else [])
    if kind == "talk":  # (the Agent's fonts: its two sizes)
        items.append([layer.get("tk_qsize", 31), layer.get("tk_asize", 26)])
    if kind == "gpsmap" and layer.get("_mp"):  # (what its parts say, their fonts)
        items.append([layer["_mp"], layer["_mpf"]])
    if kind == "piece":  # (its code, its fonts, its pictures; its words)
        n = layer_numbers(layer)
        items.append([layer["piece"], all_pieces()[layer["piece"]]["stamp"], n["t"], n["u"]])
    return live_hash(items, 4)


def live_shape(project, screens):
    """What only a Load brings for the whole watch: the screens and their order, the gallery, the Functions, the clock,
    the cities — 8 hex digits (LIVE_SHAPE)."""
    side = [1] if main_side(project) else []  # (only when sideways: a project without it keeps the number it had)
    return live_hash([[scr["id"] for scr in screens], main_index(project, screens), clean_functions(project),
                      clean_time(project), clean_weather(project)] + side, 8)


# ---------- The board sketch from a project ----------
def cfloat(v):
    """A float literal that is exactly this float32 (9 digits are enough to come back to the same float)."""
    s = format(float(np.float32(v)), ".9g")
    if not re.search(r"[.e]", s):
        s += ".0"
    return s + "f"


def part_scales(screens):
    """The fonts' sizes of the parts that stand in a block (fscale): a Load bakes them, Live compares by them."""
    for scr in screens:  # (a Timer tile part's font: its size × the tiles' — timer.h tm_parts_read)
        tiles = next((float(layer.get("scale", 1)) for layer in scr["layers"] if layer["type"] == "tpart" and layer["part"] == "tiles"), 1)
        for layer in scr["layers"]:
            if layer["type"] == "tpart":
                layer["fscale"] = float(layer.get("scale", 1)) * (tiles if layer["part"] in TIMER_TILE_PARTS else 1)
    for scr in screens:  # (a Vacuum part's font: its size × its page's block's — vacuum.h VP_BLOCK0)
        blocks = {layer["part"]: float(layer.get("scale", 1)) for layer in scr["layers"]
                  if layer["type"] == "vpart" and (layer["part"].startswith("block") or layer["part"] == "info") and not layer["hidden"]}
        for layer in scr["layers"]:
            if layer["type"] == "vpart" and not layer["part"].startswith("block") and layer["part"] != "info":
                pg = VACUUM_PARTS[layer["part"]][1]
                layer["fscale"] = float(layer.get("scale", 1)) * blocks.get(f"block{pg}", 1) * (
                    blocks.get("info", 1) if layer["part"] in ("title", "sub", "stats") else 1)


def write_sketch(project, folder, meta=None):
    """firmware/PopkaWatch with the project's screens into folder: layers.h, assets/halo.conf, icons, src/. meta — the
    project's id and revision (a Load): into config.h, for the board's hello (hello.h)."""
    screens = localize(project, clean_screens(project))
    map_parts(screens, is_rect(project.get("board"), orientation_of(project)))  # (before the hidden ones go: a part of the map hidden is said too)
    lacks = set(passport(project.get("board")).get("without", []))  # (the round board: no Video — it needs the P4)
    for scr in screens:
        scr["layers"] = [layer for layer in scr["layers"] if (not layer["hidden"] or layer["type"] in ("vpart", "tpart", "kpart")) and layer["type"] not in lacks]
    if not any(layer["type"] == "flow" for scr in screens for layer in scr["layers"]):  # (Dot flow's parts: only with it,
        for scr in screens:                                                            # face.h HAS_FLOW)
            scr["layers"] = [layer for layer in scr["layers"] if layer["type"] != "fpart"]
    if not any(layer["type"] == "vacuum" for scr in screens for layer in scr["layers"]):  # (Vacuum's parts: only with it)
        for scr in screens:
            scr["layers"] = [layer for layer in scr["layers"] if layer["type"] != "vpart"]
    if not any(layer["type"] == "timer" for scr in screens for layer in scr["layers"]):  # (Timer's parts: only with it)
        for scr in screens:
            scr["layers"] = [layer for layer in scr["layers"] if layer["type"] != "tpart"]
    if not any(layer["type"] == "talk" for scr in screens for layer in scr["layers"]):  # (the Agent's parts: only with it)
        for scr in screens:
            scr["layers"] = [layer for layer in scr["layers"] if layer["type"] != "kpart"]
    if not any(layer["type"] == "gpsmap" for scr in screens for layer in scr["layers"]):  # (the map's pickers: only with it)
        for scr in screens:
            scr["layers"] = [layer for layer in scr["layers"] if layer["type"] != "mappick"]
    part_scales(screens)
    deck = face_deck(screens, is_rect(project.get("board"), orientation_of(project)))  # (Watch faces: its list)
    index = {scr["id"]: i for i, scr in enumerate(screens)}
    main = main_index(project, screens)
    os.makedirs(os.path.join(folder, "assets"), exist_ok=True)
    if os.path.abspath(folder) != os.path.abspath(FIRMWARE):
        for name in ("PopkaWatch.ino", "lang.h", "face.h", "weather.h", "wxble.h", "voice.h", "agentnet.h", "beacon.h", "station.h", "station_proto.h", "wxscreen.h", "gallery.h", "wxscreen_rect.h", "gallery_rect.h", "player_rect.h", "recorder_rect.h", "settings_rect.h", "device_rect.h", "game_dots_rect.h", "power.h", "steps.h", "stars.h",
                     "pixelart.h", "parrot.h", "bt.h", "bridge.h", "wxfetch.h", "settings.h", "stepscreen.h", "widgets.h", "widgets_rect.h", "wxwidgets.h",
                     "music.h", "music_sd.h", "player.h", "pomodoro.h", "pomodoro_rect.h", "timer.h", "apphead.h", "phone.h", "wlink.h", "aodset.h", "theme.h", "themeset.h", "updset.h", "vacuum.h", "vacuum_px.h", "sound.h", "volume.h", "recorder.h", "radio.h", "radio_net.h", "radio_rect.h", "video.h", "video_hw.h", "video_net.h", "snake.h", "games.h", "game_dots.h",
                     "game_space.h", "game_iso.h", "live.h", "device.h", "hello.h", "ota.h", "energy.h", "boots.h", "gallery_wide.h", "gallery_value.h", "wifiscan.h", "shade_rect.h", "shade_watch.h",
                     "sclock.h", "agent.h", "morph.h", "flow.h", "pixelfonts.h", "shift.h", "presence.h", *GPSMAP_FILES, "receiver.h", "wface.h", "wfglyph.h", "wfglyph_data.h", "facepick.h", "talk.h", "updmode.h", "piece.h"):
            shutil.copy(os.path.join(FIRMWARE, name), os.path.join(folder, name))
    fonts, icons = {}, {}  # spec -> name, (set, scale) -> name
    all_layers = [layer for scr in screens for layer in scr["layers"]]
    # (the shade's robot vacuum — Add → Vacuum, 3 Dec 2026: vacuum.h's robot and its fonts without the Vacuum app)
    shade_vac = any(layer["type"] == "shade" and not layer["hidden"] and any(it.get("k") == "v" for it in layer.get("items") or [])
                    for layer in all_layers)
    radio = any(layer["type"] == "radio" or layer["type"] in RADIO_PARTS or layer["type"] in dict(RADIO_SCREENS) for layer in all_layers)
    made, shares = layer_pieces(screens)  # (development/: their headers into src/pieces/, pieces_in.h beside layers.h)
    if made:
        pieces.put(made, shares, folder, "src/pieces")
    else:
        shutil.rmtree(os.path.join(folder, "src", "pieces"), ignore_errors=True)
        with contextlib.suppress(FileNotFoundError):
            os.remove(os.path.join(folder, "pieces_in.h"))
    ota = ota_in(project, folder, meta, (clean_functions(project)["wifi"]["on"] or radio) and not popkawatch(project))  # (Load over Wi-Fi: ota.h)
    pomo = next((layer for layer in all_layers if layer["type"] == "pomodoro" and not layer["hidden"]), None)  # (pomodoro.h)
    rect = is_rect(project.get("board"), orientation_of(project))
    for layer in all_layers:
        if font_spec(layer, rect):
            fonts.setdefault(font_spec(layer, rect), f"font{len(fonts)}")
        if font2_spec(layer, rect):
            fonts.setdefault(font2_spec(layer, rect), f"font{len(fonts)}")
        for spec in more_fonts(layer, rect):
            if spec:
                fonts.setdefault(spec, f"font{len(fonts)}")
        if icon_set(layer, rect):
            icons.setdefault(icon_set(layer, rect), f"icons{len(icons)}")
    map_said = next((layer for layer in all_layers if layer.get("_mp")), None)  # (the GPS map's parts: map_parts)
    for spec in map_said["_mpf"] if map_said else []:
        fonts.setdefault(spec, f"font{len(fonts)}")
    conf = ["# Generated by PopkaStudio (studio.py) from the editor's project — do not edit by hand.",
            "# The fonts and icons of the screens' layers (face.h, wxscreen.h), at the sizes picked in the editor; the",
            "# gallery's (gallery.h) — HaloWatch's, always."]
    for spec, name in fonts.items():
        used = ", ".join(sorted({layer["name"] for layer in all_layers
                                 if spec in (font_spec(layer, rect), font2_spec(layer, rect), *more_fonts(layer, rect))}))
        used = used or "GPS map: a part's letters at their size"
        conf.append(f"font  {name}  {spec}   # {used}")
    ui_at = len(conf)  # (from here the interface's own fonts: a small watch's at its share — below; the layers' are theirs)
    conf += GALLERY_FONTS
    if rect:
        small = is_compact(project.get("board"), orientation_of(project))
        fit = compact_fonts if small else (lambda lines: lines)
        conf += fit(RECT_FONTS) + (COMPACT_FONTS if small else [])
        square = is_square(project.get("board"), orientation_of(project))
        # (a watch held its own way: its way's passport says — the 2.06 held wide lays out as a small wide rectangle,
        # its gallery as the square's launcher)
        way_watch = variant(project.get("board"), orientation_of(project)).get("watch")
        watch = bool(way_watch)
        conf += SQUARE_FONTS if square or way_watch == "wide" else []
        conf += WATCH_FONTS if watch else []
        conf += WATCH_WIDE_FONTS if way_watch == "wide" or variant(project.get("board"), orientation_of(project)).get("gallooks") else []
        if watch and any(layer["type"] == "shade" for layer in all_layers):
            conf += WATCH_SHADE_FONTS  # (a rectangular watch's own panel: shade_watch.h)
        if watch and any(layer["type"] == "radio" for layer in all_layers):
            conf += ROUND_APP_FONTS["radio"]  # (a rectangular watch's radio poster: the round one's words — radio_rect.h)
        for key, lines in [*RECT_APP_FONTS.items(), *(SQUARE_APP_FONTS.items() if square else []),
                           *(WATCH_APP_FONTS.items() if watch else [])]:
            kinds = key if isinstance(key, tuple) else (key,)
            if key == "talk":  # (the Agent: at its sizes)
                talk = next((layer for layer in all_layers if layer["type"] == "talk"), None)
                conf += talk_fonts(talk.get("tk_qsize", 31), talk.get("tk_asize", 26)) if talk else []
                continue
            if key == "wface" and not wface_parts(all_layers) & 1:  # (wfglyph.h's pieces: their layers' own fonts)
                continue
            if key == "facepick" and deck and re.search("[\u0400-\u04ff]", deck["text"]):  # (a Russian name in an English watch)
                conf += [cyrillic(line) for line in lines]
                continue
            if any(layer["type"] in kinds for layer in all_layers) or ("vacuum" in kinds and shade_vac):
                conf += (lines if lines in SQUARE_APP_FONTS.values() or lines in WATCH_APP_FONTS.values()
                         else COMPACT_APP_FONTS[key] if small and key in COMPACT_APP_FONTS else fit(lines))
    else:  # (the round board's own: only with their layer; not in the template — the page's engine builds them itself)
        for kind, lines in ROUND_APP_FONTS.items():
            if kind != "talk" and any(layer["type"] == kind or (kind == "radio" and (layer["type"] in RADIO_PARTS or layer["type"] in dict(RADIO_SCREENS))) for layer in all_layers):
                conf += lines
    for kinds, lines in SETTINGS_FONTS.items():
        kinds = kinds if isinstance(kinds, tuple) else (kinds,)
        if os.path.abspath(folder) == os.path.abspath(FIRMWARE) or any(layer["type"] in kinds for layer in all_layers):
            conf += lines
    conf += OTA_FONTS if ota else []
    conf += STATION_FONTS if wx_roles(project)[1] else []  # (the weather station's screen: station.h)
    fonts_k = variant(project.get("board"), orientation_of(project)).get("fonts_k")
    if fonts_k:  # (a small watch: the interface's fonts in proportion — no passport says so but the LCD 1.83's)
        conf[ui_at:] = compact_fonts(conf[ui_at:], fonts_k)
    for old in glob.glob(os.path.join(folder, "assets/icons*_*.png")):
        os.remove(old)
    for (iset, scale), name in icons.items():
        for path in make_icons(iset, scale, os.path.join(folder, "assets"), name):
            conf.append(f"image {os.path.splitext(os.path.basename(path))[0]}  assets/{os.path.basename(path)}")
    if lang_letters(project) or os.path.abspath(folder) == os.path.abspath(FIRMWARE) or any(  # (Russian words, or a
            re.search("[\u0400-\u04ff]", f"{layer.get('text')}{layer.get('subtitle')}") for layer in all_layers if layer["type"] not in ("morph", "facepick")):  # Russian name: the
        conf = [cyrillic(line) if line.startswith("font") else line for line in conf]  # letters; the template — the page's)
    for p in made:  # (a piece's own fonts and pictures, at its layer's size; the Russian letters — if its words or the watch need them)
        ru = clean_functions(project)["lang"]["on"] or any(re.search("[\u0400-\u04ff]", str(v)) for layer in all_layers
                                                           if layer["type"] == "piece" and layer["piece"] == p["id"] for v in layer["vals"].values())
        conf += [cyrillic(line) if ru and line.startswith("font") else line for line in pieces.conf([p], shares)]
    with open(os.path.join(folder, "assets/halo.conf"), "w", encoding="utf-8") as f:
        f.write("\n".join(conf) + "\n")

    h = ["// Generated by PopkaStudio (studio.py) from the editor's project — do not edit by hand.",
         "// The screens (0 — the watch face, the home) and their layers, bottom to top (FaceLayer in face.h): kind,",
         "// moved from HaloWatch's place (dx, dy), the size k, colors, letter spacing, font, icons, a tap opens",
         "// screen (-1 — no link) with the transition, the radius of the clock along the top edge; the gallery's text.",
         "#pragma once", "", f"#define SCREEN_N {len(screens)}",
         f"#define MAIN_SCREEN {main} // the gallery: a swipe up on the face (-1 — none)"]
    if main_side(project):  # (only then: a project without it builds the same sketch)
        h.append("#define MAIN_SIDE 1 // the swipes sideways: the gallery to the left, back from the left edge")
    fn = clean_functions(project)
    radio = any(layer["type"] == "radio" or layer["type"] in RADIO_PARTS or layer["type"] in dict(RADIO_SCREENS) for layer in all_layers)
    wifi = fn["wifi"]["on"] or radio  # (the Radio brings Wi-Fi along — and Bluetooth goes: both don't fit)
    wxble, station = wx_roles(project, fn, radio)
    if wxble:  # (the watch's weather and time over Bluetooth from the station: no Wi-Fi at all)
        wifi = False
    if station:  # (the station's own weather and time come from the internet)
        wifi = True
    pw_kind = popkawatch(project)  # (a PopkaWatch project: no Wi-Fi at all, not even the networks scan — 9 Dec 2026)
    if pw_kind:
        wifi = False
    stscreen = any(layer["type"] in STEPS_SCREEN for layer in all_layers)
    steps = any(uses_steps(layer, rect) for layer in all_layers)  # (the pedometer runs)
    act = lambda f: 0 if not f["on"] else {"off": 1, "lock": 2, "aod": 3}[f["act"]]
    without = passport(project.get("board")).get("without", [])  # (what this board has not got)
    can_raise = fn["aod"]["raise"] and not steps and "raise" not in without
    h += ["// The Functions (power.h): Always On when idle, after idle s, the panel in it (of 255); BOOT and PWR: 0 — nothing,",
          "// 1 — the screen off, 2 — lock (Always On, the touch off; a long press of that button unlocks), 3 — Always On",
          f"#define FN_AOD {1 if fn['aod']['on'] else 0}", f"#define FN_AOD_IDLE {fn['aod']['idle']}",
          f"#define FN_AOD_BRIGHT {fn['aod']['bright']}",
          f"#define FN_AOD_HOME {1 if fn['aod']['home'] else 0} // out of Always On on the watch face (1) or where it was",
          f"#define FN_AOD_SHIFT {1 if fn['aod']['shift'] and 'burnin' not in without else 0} // Always On: a few pixels elsewhere every minute (burn-in)",
          f"#define FN_AOD_PALM {1 if fn['aod']['palm'] and passport(project.get('board')).get('palm') else 0} // a palm over the screen: Always On (or dark)",
          f"#define FN_AOD_STILL {fn['aod']['still'] if passport(project.get('board')).get('still') and not steps else 0} // minutes lying still: dark; moved — Always On again",
          f"#define FN_DOCK {1 if fn['aod']['on'] and fn['aod']['dock'] else 0} // Always On with the cable's power: the watch face in one colour",
          f"#define FN_DOCK_COLOR 0x{fn['aod']['dockcolor'][1:].upper()}",
          f"#define FN_DOCK_BRIGHT {fn['aod']['dockbright']}",
          f"#define FN_BOOT {act(fn['boot'])}",
          f"#define FN_PWR {0 if 'pwr' in without else act(fn['pwr'])}",
          "// Waking up from Always On or dark (power.h): a touch, picking it up (off, or the Steps layer has the motion",
          "// sensor — not at all), a button; a way that is off does not wake the screen",
          f"#define FN_WAKE_TAP {1 if fn['aod']['tap'] else 0}",
          f"#define FN_WAKE_RAISE {1 if can_raise else 0}",
          f"#define FN_WAKE_BTN {1 if fn['aod']['btn'] or not (fn['aod']['tap'] or can_raise) else 0}",
          "// HaloWatch's Settings sections (settings.h): only with their layer",
          f"#define FN_DISPLAY {1 if any(layer['type'] == 'display' for layer in all_layers) else 0}",
          f"#define FN_BATTERY {1 if any(layer['type'] == 'battery' for layer in all_layers) else 0}",
          f"#define FN_MUSIC {1 if any(layer['type'] == 'music' for layer in all_layers) else 0}",
          f"#define FN_RECORDER {1 if any(layer['type'] == 'recorder' for layer in all_layers) else 0}",
          f"#define FN_POMODORO {1 if pomo else 0}",
          f"#define FN_VACUUM {1 if shade_vac or any(layer['type'] == 'vacuum' and not layer['hidden'] for layer in all_layers) else 0}",
          f"#define FN_PHONE {1 if any(layer['type'] == 'phone' for layer in all_layers) else 0}",
          f"#define FN_TIMER {1 if any(layer['type'] == 'timer' for layer in all_layers) else 0}",
          f"#define FN_WLINK {1 if any(layer['type'] == 'wlink' for layer in all_layers) else 0}",
          f"#define FN_AODSET {1 if any(layer['type'] == 'aodset' for layer in all_layers) else 0}",
          f"#define FN_THEMESET {1 if fn['theme']['on'] and any(layer['type'] == 'themeset' for layer in all_layers) else 0}",
          f"#define FN_UPDSET {1 if updater_in(project) and any(layer['type'] == 'updset' for layer in all_layers) else 0}",
          *(["// Pomodoro's starting settings (pomodoro.h): minutes, the long break after N, the alert, Auto-start",
             f"#define FN_PM_FOCUS {pomo['pm_focus']}", f"#define FN_PM_SHORT {pomo['pm_short']}",
             f"#define FN_PM_LONG {pomo['pm_long']}", f"#define FN_PM_AFTER {pomo['pm_after']}",
             f"#define FN_PM_SOUND {1 if pomo['pm_sound'] else 0}", f"#define FN_PM_AUTO {1 if pomo['pm_auto'] else 0}"]
            if pomo else []),
          f"#define FN_VIDEO {1 if any(layer['type'] == 'video' for layer in all_layers) else 0}",
          "// The Radio (radio.h, radio_net.h): only with its layer — it needs Wi-Fi (on with it) and not Bluetooth",
          f"#define FN_RADIO {1 if radio else 0}",
          "// The quick settings panel of the home (shade_rect.h, shade_watch.h): only with its layer",
          f"#define FN_SHADE {1 if any(layer['type'] == 'shade' for layer in all_layers) else 0}",
          "// About and Power (device.h): only with their layers (About: the microphones and the motion sensor only while",
          "// something on screen shows them)",
          f"#define FN_ABOUT {1 if any(layer['type'] in ('devcard', 'device') for layer in all_layers) else 0}",
          f"#define FN_CHARGE {1 if any(layer['type'] == 'charge' for layer in all_layers) else 0}",
          "// The Games (games.h): only the snakes added",
          *[f"#define FN_{k.upper()} {1 if any(layer['type'] == k for layer in all_layers) else 0}"
            for k in ("snkdots", "snkspace", "snkiso")],
          "// Steps (steps.h): only with a Steps layer or the Steps screen — then the motion chip's pedometer counts;",
          "// the screen (stepscreen.h) — only with it (and the hours and the days kept in flash)",
          f"#define FN_STEPS {1 if steps else 0}",
          f"#define FN_STEPSCR {1 if stscreen else 0}",
          "// Stars (stars.h): only with a Stars layer",
          f"#define FN_STARS {1 if any(layer['type'] == 'stars' for layer in all_layers) else 0}",
          "// Pixel art (pixelart.h): only the pictures added",
          f"#define FN_PARROT {1 if any(layer['type'] == 'parrot' for layer in all_layers) else 0}",
          ]
    write_wxdata(project, folder)
    write_radiodata(screens, folder)
    tm = clean_time(project)
    cfg = ["// Generated by PopkaStudio (studio.py) from the editor's project — do not edit by hand.",
           "// The Functions that decide what is built at all (included first): Wi-Fi (HaloClock: the time from the internet,",
           "// the networks the board sees), Bluetooth (bt.h); the time zone and the clock's 12 or 24 hours.",
           "#pragma once", f"#define FN_WIFI {1 if wifi else 0}",
           "// The networks scan for the editor's Wi-Fi window (wifiscan.h): never in a PopkaWatch project (no Wi-Fi there),",
           "// nor with the GPS map and the phone link together (21 Dec 2026: the map left the link's Bluetooth no room)",
           f"#define FN_WIFISCAN {0 if pw_kind or (wxble and any(layer['type'] == 'gpsmap' for layer in all_layers)) else 1}",
           "// Update mode (updmode.h): a PopkaWatch project loads over Wi-Fi through the updater in the other app slot",
           f"#define FN_UPDATER {1 if updater_in(project) else 0}",
           f"#define FN_BT {1 if fn['bt']['on'] and not radio and not (wxble or station) else 0}",
           "// The phone link (System → App): the watch visits the iPhone app over Bluetooth (wxble.h) — every",
           "// FN_WX_EVERY minutes in Always On if the home screen shows it (FN_WX_FACE), and when woken if it is that old;",
           "// the station keeps its watch's weather and shows it (station.h)",
           f"#define FN_WXBLE {1 if wxble else 0}", f"#define FN_STATION {1 if station else 0}",
           f"#define FN_BEACON {fn['wx']['beacon'] if wxble else 0}  // the beacon between the visits (beacon.h): 1 — Saver",
           f"#define FN_WX_EVERY {fn['wx']['every']}", f"#define FN_WX_FACE {1 if wxble and face_shows_weather(project) else 0}",
           f"#define TZ {c_string(resolve_tz(tm['zone']))}  // {tm['zone']}", f"#define CLOCK_24H {1 if tm['h24'] else 0}",
           "// The clocks of sixteen looks (sclock.h): a bit a look the project has (none — not in the firmware)",
           f"#define FN_SCLOCK 0x{sum(1 << SC_NAMES.index(look) for look in {layer['look'] for layer in all_layers if layer['type'] == 'sclock'}):04X}",
           "// The weather widgets (wxwidgets.h): a bit a widget the project has, from wxdigits (none — not in the firmware)",
           f"#define FN_WXW 0x{sum(1 << WXW.index(k) for k in {layer['type'] for layer in all_layers} if k in WXW):02X}",
           "// The agent's moods (agent.h): a bit a look the project has — 1 the dot face, 2 the dot orb (none — not in the firmware)",
           f"#define FN_AGENT {sum(1 << AGENT_LOOKS.index(look) for look in {layer['look'] for layer in all_layers if layer['type'] == 'agent'})}",
           "// Dot morph (morph.h): 1 — the project has it (none — not in the firmware)",
           f"#define FN_MORPH {int(any(layer['type'] == 'morph' for layer in all_layers))}",
           "// Dot flow (flow.h): 1 — the project has it (none — not in the firmware)",
           f"#define FN_FLOW {int(any(layer['type'] == 'flow' for layer in all_layers))}",
           "// Liquid / Focus (shift.h): 1 — the project has them (none — not in the firmware)",
           f"#define FN_SHIFT {int(any(layer['type'] == 'shift' for layer in all_layers))}",
           "// Who is home (presence.h): the project has it",
           f"#define FN_PRESENCE {int(any(layer['type'] == 'presence' for layer in all_layers))}",
           f"#define FN_GPSMAP {int(any(layer['type'] == 'gpsmap' for layer in all_layers))}",
           f"#define FN_MAPPICK {int(any(layer['type'] == 'mappick' for layer in all_layers))}",
           *(["// Its parts as the studio has them (gpsmap.h set_parts), their letters' fonts",
              f"#define GPSMAP_PARTS {c_string(map_said['_mp'])}",
              "#define GPSMAP_PART_FONTS " + "".join(f"&{fonts[spec]}, " for spec in map_said["_mpf"])] if map_said else []),
           "// The map's Demo button is in the shade (gpsmap.h): the car drives by itself only when it is on; none — always",
           f"#define FN_MAPDEMO {int(any(it.get('tap') == 'mapdemo' for layer in all_layers for it in (layer.get('items') or []) if isinstance(it, dict)))}",
           "// Pieces (piece.h): what lives in development/<name>/ — the project has one",
           f"#define FN_PIECES {1 if made else 0}",
           "// Watch face parts: 1 — wface.h's own, with their fonts; 2 — wfglyph.h's; 3 — both; 0 — none",
           f"#define FN_WFACE {wface_parts(all_layers)}",
           f"#define FN_FACEPICK {1 if deck else 0}  // Watch faces: the deck of the picked ones on the watch (facepick.h)",
           f"#define FN_THEME {1 if fn['theme']['on'] else 0}  // Theme: the whole interface in one colour (theme.h)",
           f"#define FN_THEME_COLOR 0x{fn['theme']['color'][1:].upper()} // Theme (theme.h): its colour, brightness (%), schedule",
           f"#define FN_THEME_BRIGHT {fn['theme']['bright']}", f"#define FN_THEME_SCHED {1 if fn['theme']['sched'] else 0}",
           f"#define FN_THEME_FROM {fn['theme']['from']}", f"#define FN_THEME_TO {fn['theme']['to']}",
           f"#define FN_THEME_DAYS {fn['theme']['days']}",
           "// Agent (talk.h): the project has it on show",
           f"#define FN_TALK {int(any(layer['type'] == 'talk' and not layer['hidden'] for layer in all_layers))}",
           "// A room's receiver (receiver.h): 0 — not one; 1 bedroom, 2 kitchen, 3 living room",
           f"#define FN_RECEIVER {RX_ROOMS.index(fn['rx']['room']) + 1 if fn['rx']['on'] and not (fn['bt']['on'] or wxble or station) else 0}",
           "// The words' language (lang.h): 1 — some are Russian; a bit a kind of layer (FL_*), bit 127 — the project's own",
           f"#define FN_LANG {1 if lang_bits(project)[1] else 0}",
           f"#define FN_LANG_RU {{{', '.join(f'0x{b:02X}' for b in lang_bits(project)[0])}}}"]
    if ota:  # (Load over Wi-Fi: listening while awake, this studio's key — ota.h)
        cfg += ["// Load over Wi-Fi (ota.h): the watch listens while awake; only this studio's key loads it",
                "#define FN_OTA 1", f"#define FN_OTA_KEY {c_string(ota_key())}"]
    if meta is not None:  # (a Load: who this firmware is — the board's answer to hello, hello.h)
        pid = str(meta.get("pid") or "")
        cfg += ["// Who this firmware is: the board's answer to hello (hello.h) — the editor tells its own boards",
                f"#define POPKA_BOARD {c_string(project.get('board') or 'amoled175')}",
                f"#define POPKA_VERSION {c_string(VERSION)}",
                f"#define POPKA_PROJECT {c_string(pid if PROJECT_ID.fullmatch(pid) else '-')}",
                f"#define POPKA_REV {int(meta.get('rev') or 0)}",
                f"#define POPKA_LOADED {c_string(time.strftime('%Y-%m-%dT%H:%M'))}"]
    with open(os.path.join(folder, "config.h"), "w", encoding="utf-8") as f:
        f.write("\n".join(cfg) + "\n")
    # The network picked in the editor: only into the build copy (never firmware/PopkaWatch: it is in git)
    net, pick = os.path.join(folder, "wifi_net.h"), wifi_pick()
    if os.path.abspath(folder) != os.path.abspath(FIRMWARE) and wifi and pick:
        with open(os.open(net, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600), "w", encoding="utf-8") as f:
            f.write("// The board's Wi-Fi, picked in PopkaStudio (secrets/wifi.json) — written for this build only.\n"
                    "#pragma once\n"
                    f"#define PW_WIFI_SSID {c_string(pick[0])}\n#define PW_WIFI_PASS {c_string(pick[1])}\n")
    elif os.path.exists(net):
        os.remove(net)
    if os.path.abspath(folder) != os.path.abspath(FIRMWARE) and updater_in(project) and pick:  # (Settings › Update shows
        with open(os.path.join(folder, "config.h"), "a", encoding="utf-8") as f:              # the updater's network; its name only)
            f.write(f"#define UM_NET {c_string(pick[0])}\n")
    for (iset, scale), name in icons.items():
        h.append(f"static const HaloImage *const {name}[{len(icon_names(iset))}] = {{" +
                 ", ".join(f"&{name}_{k}" for k in icon_names(iset)) + "};")
    # Live (live.h): what this firmware has — for the page to send each layer's numbers to its place and to tell what
    # only a Load brings: the shape; each screen's id and its layers' ids, kinds and keys (live_key)
    live_map = ";".join(f"{scr['id']}=" + ",".join(f"{layer['id']}:{KINDS[layer['type']]}:{live_key(layer, i == 0 or 'wf' in scr, rect)}"
                                                   for layer in scr["layers"]) for i, scr in enumerate(screens))
    h += ["// Live (live.h): what this firmware has, for the editor's Live to check its project against",
          f"#define LIVE_SHAPE {c_string(live_shape(project, screens))}", f"#define LIVE_MAP {c_string(live_map)}"]
    shade = next((layer for layer in screens[0]["layers"] if layer["type"] == "shade"), None) if screens else None
    if shade and shade_own(project.get("board"), orientation_of(project)) and qs_lines(shade, index):  # (the watch's own panel: shade_watch.h)
        h += ["// The quick settings panel as built in the editor (shade_watch.h: the command qs)",
              "#define QS_LINES " + ", ".join(c_string(line) for line in qs_lines(shade, index))]
    for i, scr in enumerate(screens):
        h += ["", f"// {scr['name']}" + (" — the home" if i == 0 else " — a watch face" if "wf" in scr else ""),
              f"static {'const ' if deck else ''}FaceLayer screen{i}_layers[] = {{"]
        for layer in scr["layers"]:
            kind = layer["type"]
            n = layer_numbers(layer)
            font = f"&{fonts[font_spec(layer, rect)]}" if font_spec(layer, rect) else "nullptr"
            ic = icons[icon_set(layer, rect)] if icon_set(layer, rect) else "nullptr"
            # Links: from the watch face (halo_nav_face_open) and from the gallery's cards and button (halo_nav_open);
            # neither opens the face, the gallery or (a card) its own screen
            tap = layer["tap"] if i == 0 or "wf" in scr or kind in TAPS or kind in RADIO_LINKED or kind == "display" else None
            to = index.get(tap["to"], -1) if tap else -1
            if to in (0, main, i if i else -1):
                to = -1
            fx = FX[tap["fx"]] if tap and to > 0 and tap["fx"] in FX else "HALO_FX_FADE"
            if kind in GALLERY:  # its text: the title, the line under it, the icon
                icon = chr(ICONS[layer["icon"]]) if "icon" in layer else ""
                text = ", " + ", ".join(c_string(v) if v is not None else "nullptr"
                                        for v in (layer.get("text"), layer.get("subtitle"), icon or None))
                if kind == "devcard" or (kind == "card" and (n["p2"] or n["p3"])):  # (what it shows: p2 — a rectangle's live card; p3 — the look)
                    text += f", 0x000000, nullptr, {cfloat(n['p2'])}, {cfloat(n['p3'])}"
            elif kind == "rbtn":  # (the Radio's button: its word and icon; p2 — what it opens)
                text = (f", {c_string(layer.get('text') or '')}, nullptr, {c_string(chr(ICONS[layer['icon']]))}, 0x{n['c3']:06X}, "
                        f"nullptr, {cfloat(n['p2'])}, {cfloat(n['p3'])}")
            elif kind == "piece":  # (a piece: its words, its name; its fields packed — pieces.numbers)
                text = (f", {c_string(n['t'])}, {c_string(n['u'])}, {c_string(layer['piece'])}, 0x{n['c3']:06X}, nullptr, "
                        f"{cfloat(n['p2'])}, {cfloat(n['p3'])}")
            elif kind == "facepick":  # (Watch faces: the list — face_deck)
                text = f", {c_string(layer['text'])}, nullptr, nullptr, 0x000000, nullptr, 0.0f, 0.0f"
            elif kind == "presence":  # (who is home: the two names; p2 — the look, p3 — the demo)
                text = (f", {c_string(layer['text'])}, {c_string(layer['subtitle'])}, nullptr, 0x000000, nullptr, "
                        f"{cfloat(n['p2'])}, {cfloat(n['p3'])}")
            elif kind == "morph":  # (Dot morph: its text; the speed in color3, the digits' font, p2, p3)
                text = (f", {c_string(layer['text'])}, nullptr, nullptr, 0x{n['c3']:06X}, &{fonts[font2_spec(layer, rect)]}, "
                        f"{cfloat(n['p2'])}, {cfloat(n['p3'])}")
            else:  # no text; the third color, the second font (the Steps pill's shoe, the info line's), p2, p3
                f2 = f"&{fonts[font2_spec(layer, rect)]}" if font2_spec(layer, rect) else "nullptr"
                text = f", nullptr, nullptr, nullptr, 0x{n['c3']:06X}, {f2}, {cfloat(n['p2'])}, {cfloat(n['p3'])}"
            if kind in ("sclock", "morph", "flow", "shift"):  # (a clock's third and fourth fonts; Dot morph's icons; Dot flow's)
                text += "".join(f", &{fonts[spec]}" if spec else ", nullptr" for spec in more_fonts(layer, rect))
            h.append(f"    {{FL_{kind.upper()}, {cfloat(n['dx'])}, {cfloat(n['dy'])}, {cfloat(n['k'])}, "
                     f"0x{n['c']:06X}, 0x{n['c2']:06X}, {n['sp']}, {font}, {ic}, {to if to > 0 else -1}, {fx}, "
                     f"{cfloat(n['p'])}, false{text}}},  // {layer['name']}")
        if not scr["layers"]:
            h.append("    {},  // (empty: the array needs one)")
        h += ["};"]
        if not rect:  # (a rectangle's board adds PSRAM to the heap only after the constructors: layers_alloc, from setup())
            h += [f"static FaceRun (&screen{i}_run)[{max(1, len(scr['layers']))}] = face_runs<{max(1, len(scr['layers']))}>();"]
    # the name: shown by a screen without layers (as HaloWatch's stub of a card) — in the gallery's font: Latin only
    latin = lambda scr: c_string("".join(c for c in scr["name"] if " " <= c <= "~")[:39])  # noqa: E731
    if deck:  # (a screen a face: too many for the internal memory — face.h face_table: this list in flash, the screens in PSRAM)
        h += ["", "static const FaceIn SCREENS_IN[SCREEN_N] = {"]
        h += [f"    {{screen{i}_layers, {len(scr['layers'])}, {latin(scr)}}},  // {scr['name']}" for i, scr in enumerate(screens)]
        h += ["};", "#define SCREENS_MADE 1", "static FaceScreen *screens;", "", "static void layers_alloc() {",
              "  screens = face_table(SCREENS_IN, SCREEN_N);", "}"]
    else:
        h += ["", "static FaceScreen screens[SCREEN_N] = {"]
        h += [f"    {{screen{i}_layers, {'nullptr' if rect else f'screen{i}_run'}, {len(scr['layers'])}, {latin(scr)}}},  // {scr['name']}"
              for i, scr in enumerate(screens)]
        h.append("};")
    if rect and not deck:
        h += ["", "static void layers_alloc() {"]
        h += [f"  screens[{i}].run = face_alloc({max(1, len(scr['layers']))});" for i, scr in enumerate(screens)]
        h.append("}")
    with open(os.path.join(folder, "layers.h"), "w", encoding="utf-8") as f:
        f.write("\n".join(h) + "\n")
    env = {**os.environ, **({"HALO_PX_LE": "1"} if passport(project.get("board")).get("px") == "le" else {})}
    r = subprocess.run([PY, os.path.join(ROOT, "tools/halo_assets.py"), folder], capture_output=True, text=True, env=env)
    if r.returncode:
        raise RuntimeError("halo_assets.py: " + (r.stderr or r.stdout)[-2000:])
    return r.stdout


# ---------- The page's engine: firmware/PopkaWatch built for the browser ----------
def engine_sources(board):
    files = glob.glob(os.path.join(ROOT, "lib/Halo/src/*")) + glob.glob(os.path.join(ROOT, "lib/Halo/src/ports/*/board.h"))
    files += glob.glob(os.path.join(HERE, "engine/**/*"), recursive=True)
    files += glob.glob(os.path.join(FIRMWARE, "**/*"), recursive=True)
    files.append(os.path.join(ROOT, "boards", board["id"], "board.json"))  # (its size, its defines)
    files.append(os.path.join(ROOT, "tools/halo_assets.py"))  # (the engines' own fonts are baked by it: tabular digits)
    files.append(os.path.join(HERE, "pieces.py"))  # (it writes pieces_in.h)
    return [f for f in files if os.path.isfile(f)]


def empp_env():
    """Where Emscripten is: on the PATH, or the copy in .tools/emsdk (a developer's own) -> the environment to run it in
    (None — there is none)."""
    if shutil.which("em++"):
        env = dict(os.environ)
    else:
        sdk = os.path.join(ROOT, ".tools", "emsdk")
        # On Windows emsdk ships em++.exe / em++.bat, not an extensionless `em++` binary.
        empp = os.path.join(sdk, "upstream", "emscripten", "em++")
        if not any(os.path.exists(empp + ext) for ext in ("", ".exe", ".bat")):
            return None
        env = {**os.environ, "PATH": os.path.join(sdk, "upstream", "emscripten") + os.pathsep + os.environ.get("PATH", ""),
               "EM_CONFIG": os.path.join(sdk, ".emscripten"), "EMSDK": sdk}
    # em++'s launcher searches PATH for Python and on Windows hits the Microsoft Store stub first (which prints
    # "Python" and exits 0). Pin the active interpreter and UTF-8 output (halo_assets.py prints arrows).
    if WINDOWS:
        env.setdefault("EMSDK_PYTHON", sys.executable)
        env.setdefault("PYTHONIOENCODING", "utf-8")
    return env


_installed = []


def is_installed():
    """installed_copy(), asked of git once: it is needed at every request for an engine or for the pieces."""
    if not _installed:
        _installed.append(installed_copy())
    return _installed[0]


# The pieces of development/ are in the page's engine too: the ones for the boards that share it. PopkaWatch.wasm has
# pieces.json beside it — {"pieces": {id: its stamp}, "bad": {id: {"stamp", "error"}}}: what it was built with and what did
# not compile (built without it: one piece never stops the studio). An installed copy keeps the engine the release
# brought — rebuilt in its place it would differ from git's, and the update would see PopkaStudio's own files changed
# (found on a test update, 6 Nov 2026); with the person's own pieces and Emscripten here one more is built beside, into
# build/PopkaStudio/engines/ — the page gets that one while it is as new as the pieces. No Emscripten — their place and
# their name in the page (piece.h PieceStub), on the board they are themselves
def engine_boards(folder):
    return [b["id"] for b in BOARDS if any(v["engine"] == folder for _, v in variants(b))]


def engine_pieces(folder, shipped=False):
    """The pieces for an engine, by name (shipped — only those that came with PopkaStudio: the release's engines)."""
    ids = engine_boards(folder)
    return [p for p in sorted(all_pieces().values(), key=lambda p: p["id"]) if p["form"] == "layer" and not p["error"]
            and any(pieces.fits(p, b) for b in ids) and not (shipped and p["folder"] != os.path.join(ROOT, "development", p["id"]))]


def engine_made(path):
    """What an engine was built with: its pieces.json ({} — an engine before 20 Dec 2026)."""
    try:
        with open(os.path.join(path, "pieces.json"), encoding="utf-8") as f:
            made = json.load(f)
        return made if isinstance(made, dict) else {}
    except (OSError, ValueError):
        return {}


def engine_has(path, want):
    """Is every one of these pieces in the engine as it is now (or known not to compile as it is now)?"""
    made = engine_made(path)
    have, bad = made.get("pieces", {}), made.get("bad", {})
    return all(have.get(p["id"]) == p["stamp"] or bad.get(p["id"], {}).get("stamp") == p["stamp"] for p in want)


def engine_home(board):
    """Where this engine is built on demand: an installed copy's (and a test's, --mine) — beside, web/ stays as it came."""
    return os.path.join(BUILD, "engines", board["engine"]) if MINE or is_installed() else os.path.join(WEB, board["engine"])


def engine_new(path, board):
    """Is the engine there, and as new as its sources? (The release's own in an installed copy — always.)"""
    out = os.path.join(path, "PopkaWatch.wasm")
    if not os.path.exists(out):
        return False
    return is_installed() and path.startswith(WEB + os.sep) or os.path.getmtime(out) >= max(os.path.getmtime(f) for f in engine_sources(board))


def engine_served(folder):
    """The folder the page gets this engine from: web/, or the one built beside when only it has the pieces."""
    came, v = os.path.join(WEB, folder), ENGINES.get(folder)
    home = engine_home(v) if v else came
    if home == came or engine_new(came, v) and engine_has(came, engine_pieces(folder)):
        return came
    return home if engine_new(home, v) else came


def engine_needed(board, force=False, quiet=False, pieces_too=True):
    """Does the page's engine of one board, one way up, need building: "ready" (there, and as new as its sources —
    pieces_too: the pieces of development/ among them), "off" (missing, and nothing to build it with), "build"."""
    came, home = os.path.join(WEB, board["engine"]), engine_home(board)
    out = os.path.join(came, "PopkaWatch.wasm")
    env = empp_env()
    if not force and os.path.exists(out):
        want = engine_pieces(board["engine"]) if pieces_too else []
        if not env:  # (no Emscripten: the engine that came with PopkaStudio — only a developer rebuilds it)
            return "ready"
        if any(engine_new(at, board) and engine_has(at, want) for at in dict.fromkeys((came, home))):
            return "ready"
    if not env:  # (one board without its engine does not stop the others: it is shown as not ready)
        quiet or print(f"The page's engine is missing ({os.path.relpath(out, ROOT)}) and Emscripten (em++) is not installed "
              f"to build it: {board['short']} is off. Get PopkaStudio again (git pull / install.sh), or install Emscripten.",
              flush=True)
        return "off"
    return "build"


def build_engines(passports, force=False, ship=False):
    """The pages' engines of these passports (every board, every way up), the stale ones built side by side (12 Dec 2026:
    one after another, 13 engines took ~4 minutes after every change of the firmware; each em++ uses one core) ->
    {engine folder: False — there is none}. Passports sharing an engine folder build it once: the first one's."""
    jobs, state = {}, {}
    for v in passports:
        if v["engine"] in state:
            continue
        state[v["engine"]] = engine_needed(v, force)
        if state[v["engine"]] == "build":
            jobs[v["engine"]] = v
    if jobs:
        import concurrent.futures
        started = time.time()
        workers = max(1, min(len(jobs), (os.cpu_count() or 4) - 2, 8))
        print(f"building the page's engine for {len(jobs)} board{'s' if len(jobs) > 1 else ''} ({workers} at a time) …",
              flush=True)
        with concurrent.futures.ThreadPoolExecutor(workers) as pool:
            for f in concurrent.futures.as_completed([pool.submit(build_engine, v, ship) for v in jobs.values()]):
                f.result()
        print(f"the pages' engines are built in {time.time() - started:.0f} s", flush=True)
    return {e: s != "off" for e, s in state.items()}


# Engines on demand (12 Dec 2026, the user's word: "why wait for boards I don't work on"): studio.py starts without
# building any; an engine older than the firmware is built when the page asks for it — its board's project is opened
# (~20 s, once) — and the last edited project's right after the start, in the background. The others wait for their turn
# however many boards there are. studio.py --build [ID…] builds them all now, as before.
ENGINES = {}  # engine folder (as the page asks for it) -> the first passport with it
engine_locks, engine_locks_lock = {}, threading.Lock()


ENGINE_FILES = ("PopkaWatch.js", "PopkaWatch.wasm", "pieces.json")  # (one build's: the page must get all of the same one)
engine_swap = threading.Lock()  # (they change places together: build_engine)
engine_taken = {}  # (folder, the page's number of this loading) -> {its name: the file}: the last few loadings


def engine_work(board):
    """Where engine/build.sh builds this engine, in build/PopkaStudio/."""
    return "engine" + ("" if board["engine"] == "build" else "-" + os.path.basename(board["engine"]))


def ensure_engine(folder, first=False):
    """The page asks for this engine's files: built first if it is older than its sources (one build of it at a time;
    a request that waited finds it new). A build that fails leaves the old engine to be served. first — the page is
    starting: an engine that lacks only a changed piece of development/ will do, at once — it asks for the new one after."""
    v = ENGINES.get(folder)
    if not v or first and engine_needed(v, quiet=True, pieces_too=False) == "ready":
        return
    with engine_locks_lock:
        lock = engine_locks.setdefault(folder, threading.Lock())
    with lock, pieces.alone(os.path.join(BUILD, engine_work(v))):
        if engine_needed(v, quiet=True) == "build":
            try:
                build_engine(v)
            except Exception as e:  # (shown in the log; the page gets what is there)
                print(f"{e}", flush=True)


def engine_file(folder, name, load, first):
    """One of an engine's files for the page; load — the page's number of this loading (its ?v=): all it gets under one
    number is of one build, however many builds go on meanwhile."""
    key = (folder, load)
    if key not in engine_taken:
        ensure_engine(folder, first)
    with engine_swap:
        files = engine_taken.get(key)
        if files is None:
            at, files = engine_served(folder), {}
            for n in ENGINE_FILES:
                with contextlib.suppress(OSError), open(os.path.join(at, n), "rb") as f:
                    files[n] = f.read()
            if load:
                engine_taken[key] = files
                for old in list(engine_taken)[:-4]:
                    del engine_taken[old]
    return files.get(name)


def put_pieces(board, want, folder):
    """These pieces into the folder engine/build.sh takes them from (PIECES): their code and pieces_in.h, the list of their
    fonts and pictures — each at the size a new layer of it has on this board."""
    shares = {p["id"]: pieces.share_of(p, pieces.fit(p, min(board["w"], board["h"]))) for p in want}
    os.makedirs(os.path.join(folder, "assets"), exist_ok=True)
    with open(os.path.join(folder, "assets", "halo.conf.new"), "w", encoding="utf-8") as f:
        f.write(cyj(pieces.conf(want, shares)) + "\n")
    pieces.put(want, shares, folder)
    return {"PIECES": folder, "PIECES_LE": "1" if board.get("px") == "le" else ""}


def build_engine(board, ship=False):
    """Build the page's engine of one board, one way up (engine/build.sh), with the pieces for it; its compiler's output is
    shown only when it fails (its warnings filled the app's loading window). A piece that doesn't compile is left out and
    named in pieces.json. ship — the engine that goes with PopkaStudio (--build): into web/, with its own pieces only."""
    env = empp_env()
    started = time.time()
    out, want = os.path.join(WEB, board["engine"]) if ship else engine_home(board), engine_pieces(board["engine"], ship and is_installed())
    mine = os.path.join(BUILD, engine_work(board), "pieces")
    square = board.get("compact") and board.get("shape") == "rect" and board.get("w") == board.get("h")  # (this way up's: is_square)
    fonts = ("round" if board.get("shape") == "round" else "square" if square else "watch" if board.get("watch")
             else "compact" if board.get("compact") else "rect")
    # Windows cannot execute .sh directly; invoke Git Bash explicitly instead of System32's WSL bash stub.
    cmd = [os.path.join(HERE, "engine/build.sh"), board["id"], board["engine"], fonts,
           *board.get("engine_defines", board.get("defines", []))]
    if WINDOWS:
        git = shutil.which("git")
        candidates = []
        if git:
            candidates.append(os.path.join(os.path.dirname(os.path.dirname(git)), "bin", "bash.exe"))
        local_app = os.environ.get("LOCALAPPDATA")
        if local_app:
            candidates.append(os.path.join(local_app, "Programs", "Git", "bin", "bash.exe"))
        candidates += [os.path.join(r"C:\Program Files\Git", "bin", "bash.exe"),
                       os.path.join(r"C:\Program Files (x86)\Git", "bin", "bash.exe")]
        git_bash = next((q for q in candidates if os.path.exists(q)), None)
        if not git_bash:
            bash = shutil.which("bash")
            if bash and "system32" not in bash.lower():
                git_bash = bash
        if not git_bash:
            raise RuntimeError("Git Bash (bash.exe) not found: install Git for Windows to build WASM engines")
        cmd = [git_bash, *cmd]
    k = {"HALO_FONTS_K": str(board["fonts_k"])} if board.get("fonts_k") else {}  # (a small watch: its fonts at its share)
    new = os.path.join(os.path.dirname(mine), "new")  # (built aside: its files come to the page's folder together)
    name, bad = f"{board['short']}{' (' + board['way'] + ')' if board.get('way') else ''}", {}
    while True:
        good = [p for p in want if p["id"] not in bad]
        r = subprocess.run(cmd, env={**env, "PY": PY, **k, **put_pieces(board, good, mine), "ENGINE_OUT": new}, stdout=subprocess.PIPE,
                           stderr=subprocess.STDOUT, text=True, encoding="utf-8", errors="replace")
        if not r.returncode:
            break
        wrong = pieces.blame(r.stdout, {p["id"] for p in good})  # (a piece's own mistake: the engine without it)
        if not wrong:  # (whose it is — not said: without those that changed since the engine there is)
            was, line = engine_made(out).get("pieces", {}), re.search(r"^.*\berror:.*$", r.stdout, re.M)
            wrong = {p["id"]: line.group(0).strip()[:300] if line else "it did not build" for p in good if was.get(p["id"]) != p["stamp"]}
        if not wrong:
            print(r.stdout[-20000:], flush=True)
            raise RuntimeError(f"the page's engine for {name} did not build (engine/build.sh: code {r.returncode})")
        for pid, error in wrong.items():
            print(f"  development/{pid} — {error}", flush=True)
            bad[pid] = error
    with open(os.path.join(new, "pieces.json"), "w", encoding="utf-8") as f:
        json.dump({"pieces": {p["id"]: p["stamp"] for p in want if p["id"] not in bad},
                   "bad": {p["id"]: {"stamp": p["stamp"], "error": bad[p["id"]]} for p in want if p["id"] in bad}}, f, indent=1)
    with contextlib.suppress(OSError):  # (as new as its sources were when the build began: one saved meanwhile builds it again)
        os.utime(os.path.join(new, "PopkaWatch.wasm"), (started, started))
    os.makedirs(out, exist_ok=True)
    with engine_swap:
        for n in ENGINE_FILES:
            os.replace(os.path.join(new, n), os.path.join(out, n))
    print(f"  {name}: built in {time.time() - started:.0f} s", flush=True)


# ---------- Updates (6 Nov 2026): a newer PopkaStudio on GitHub — what changed since this one, and the update ----------
# The page asks /api/update: the releases of github.com/PopaSpinka/PopkaStudio newer than VERSION, with their notes as
# written for GitHub (the developer keeps them in release/releases/). GitHub is asked at most once an hour
# (projects/.update.json keeps its answer) or right now — "Check for updates" (?now=1). Nothing about the user goes
# there: one GET with a plain User-Agent, as git pull does. Only an installed copy — a clone of that repository
# (install.sh) — checks by itself and can update itself; any other folder (the developer's own repository) checks only
# when asked and can't update. The update: git fetch, then the new version goes into the folder with the user's own
# changes to PopkaStudio's files in it (keep.py, 20 Dec 2026 — it used to refuse and send them to git stash), then
# install.sh — what the new version needs (Python libraries, the ESP32 core, the fonts, the command) — and a check that it
# starts (--selfcheck); anything wrong — all back as it was. Then a restart of this program in place (os.execv): the same
# port, the page reloads itself. The way back to the version before: About → Go back, or `popkastudio back`.
UPDATE_REPO = "PopaSpinka/PopkaStudio"
RELEASES_URL = os.environ.get("POPKASTUDIO_RELEASES_URL",
                              f"https://api.github.com/repos/{UPDATE_REPO}/releases?per_page=30")  # (a test: a file:// list)
PRETEND = os.environ.get("POPKASTUDIO_PRETEND_VERSION", "")  # (a test: the window as an older copy sees it — never updates)
UPDATE_ROOM = 500 << 20  # (free space an update asks for: git's objects, the files, the tools)
UPDATE_EVERY = 3600  # (was a day: a copy that had just asked missed a release out that day — found on the 1.3 → 1.4 test)
upd_lock = threading.Lock()
upd = {"state": "idle", "pct": 0, "step": "", "log": [], "error": "", "command": "", "to": "", "note": "", "mine": [], "bad": [], "kept": "",
       "back": False}  # (mine — the user's own changed files, bad — those that don't fit, kept — the folder they are in; back — the way back)


def vkey(v):
    """ "v1.2.3" -> (1, 2, 3); not a version -> ()."""
    parts = str(v).strip().lstrip("vV").split(".")
    return tuple(int(p) for p in parts) if parts and all(p.isdigit() for p in parts) else ()


def current_version():
    return PRETEND or VERSION


def git_head():
    """The repository's commit now (short), or "" — no git, a copy without its history."""
    try:
        r = subprocess.run(["git", "-C", ROOT, "rev-parse", "--short=7", "HEAD"], capture_output=True, text=True, timeout=3)
        return r.stdout.strip() if r.returncode == 0 else ""
    except (OSError, subprocess.SubprocessError):
        return ""


# The commit this studio.py started with (9 Dec 2026): the editor's corner shows it, and "restart" when the repository has
# moved on since — a running studio.py keeps its old code
STARTED_AT = git_head()


def installed_copy():
    """A clone of PopkaStudio's own repository (as install.sh makes it): it checks for updates by itself and updates."""
    if PRETEND or not os.path.isdir(os.path.join(ROOT, ".git")) or not os.path.isfile(os.path.join(ROOT, "install.ps1" if WINDOWS else "install.sh")):
        return False
    r = subprocess.run(["git", "-C", ROOT, "remote", "get-url", "origin"], capture_output=True, text=True)
    return r.returncode == 0 and UPDATE_REPO.lower() in r.stdout.strip().lower()


def releases(now=False):
    """The releases on GitHub, newest first: [{v, name, date, notes}] — from projects/.update.json when asked within a
    day (and not now). Raises when GitHub can't be reached."""
    path = os.path.join(PROJECTS, ".update.json")
    try:
        with open(path, encoding="utf-8") as f:
            cache = json.load(f)
    except (OSError, ValueError):
        cache = {}
    if not now and isinstance(cache.get("releases"), list) and time.time() - cache.get("at", 0) < UPDATE_EVERY \
            and cache.get("url") == RELEASES_URL:
        return cache["releases"]
    req = urllib.request.Request(RELEASES_URL, headers={"User-Agent": "PopkaStudio/" + VERSION,
                                                        "Accept": "application/vnd.github+json"})
    with urllib.request.urlopen(req, timeout=10) as r:
        data = json.loads(r.read().decode())
    rel = [{"v": d["tag_name"].strip().lstrip("vV"), "name": d.get("name") or "", "date": d.get("published_at") or "",  # (ISO, UTC: the page shows its own day)
            "notes": d.get("body") or ""}
           for d in data if isinstance(d, dict) and not d.get("draft") and not d.get("prerelease") and vkey(d.get("tag_name", ""))]
    rel.sort(key=lambda r: vkey(r["v"]), reverse=True)
    try:
        os.makedirs(PROJECTS, exist_ok=True)
        with open(path, "w", encoding="utf-8") as f:
            json.dump({"at": int(time.time()), "url": RELEASES_URL, "releases": rel}, f, indent=1)
    except OSError:
        pass
    return rel


def update_info(now=False):
    """For /api/update: this version, whether this copy updates itself, and the releases newer than it."""
    mine, auto = current_version(), installed_copy() or bool(PRETEND)
    info = {"version": mine, "installed": installed_copy(), "newer": [], "latest": ""}
    if info["installed"]:  # (back — the version before this one; came — the first start brought the user's changes: said once)
        info["back"] = keep.can_go_back(ROOT, VERSION, tools_env())
        with contextlib.suppress(keep.Trouble, OSError):
            old = keep.Folder(ROOT, tools_env())
            if info["back"]:  # (how many projects are not as they were then: Go back asks about them)
                info["back"]["projects"] = projects_since(old.info().get("copy"))
            if old.info().get("came"):
                info["came"] = old.info()["came"]
                old.note(came=None)
    if not (auto or now):  # (the developer's folder: only when asked)
        return info
    try:
        rel = releases(now)
    except Exception as e:  # noqa: BLE001 — no internet, GitHub busy: no update shown
        return {**info, "error": "Can't reach GitHub", "detail": str(e)[:200]}
    info["latest"] = rel[0]["v"] if rel else ""
    info["newer"] = [r for r in rel if vkey(r["v"]) > vkey(mine)]
    return info


def update_command(lock=False):
    """What to paste into Terminal when Update can't (~ for the home folder; lock — a git killed half way left its lock)."""
    if WINDOWS:  # (PowerShell: a ' in the folder's name is written twice)
        where = ROOT.replace("'", "''")
        return f"cd '{where}'; " + ("Remove-Item .git\\index.lock; " if lock else "") + "powershell -ExecutionPolicy Bypass -File .\\install.ps1"
    home = os.path.expanduser("~")
    where = "~" + ROOT[len(home):] if ROOT.startswith(home + os.sep) else ROOT
    where = where if re.fullmatch(r"[~\w./-]+", where) else shlex.quote(ROOT)
    return f"cd {where} && " + ("rm -f .git/index.lock && " if lock else "") + "./install.sh"


def tools_env():
    """The environment for git, install.sh and arduino-cli (the Mac app starts with a short PATH)."""
    extra = [os.path.join(ROOT, ".tools", "bin")] + ([] if WINDOWS else [os.path.expanduser("~/.local/bin"), "/opt/homebrew/bin", "/usr/local/bin"])
    return {**os.environ, "PATH": os.pathsep.join(extra + [os.environ.get("PATH", "/usr/bin:/bin")])}


def upd_say(step, pct=None):
    with upd_lock:
        upd["step"] = step
        if pct is not None:
            upd["pct"] = max(upd["pct"], int(pct))
        upd["log"].append(step)


def upd_fail(error, detail="", lock=False):
    with upd_lock:
        upd.update(state="error", error=error, command=update_command(lock))
        if detail:
            upd["log"].append(detail[-2000:])


def upd_installer(env, frm=62):
    """install.sh of the version in the folder; its "▸" steps (install.ps1's — "> ") move the bar from `frm` on."""
    n = 0

    def line(text):
        nonlocal n
        if text.startswith(("▸", "> ")):
            n += 1
            upd_say(text.lstrip("▸> ").strip(), frm + min(96 - frm, n * 6))
    keep.installer(ROOT, env, line)


def git_locked():
    """(a git that was killed: every update was refused for good)"""
    lock = os.path.join(ROOT, ".git", "index.lock")
    if not (os.path.exists(lock) and time.time() - os.path.getmtime(lock) > 600):
        return False
    upd_fail(f"A git command was cut off here: delete .git/index.lock in PopkaStudio's folder, then try again — or in {TERMINAL}", lock, lock=True)
    return True


def update_job(aside=False):
    """The update itself, in a thread: upd tells the page how it goes (pct, step), then "done" with the new version. "ask" —
    the user's own changes in upd["bad"] don't fit it, and nothing is touched: it goes in without them only when told so
    (aside), and they are kept in own("changes")."""
    env = tools_env()
    git = ["git", "-C", ROOT]
    try:
        if git_locked():
            return
        # 1. the new code: fetch (its percent → 0–60 %)
        upd_say("Downloading", 2)
        p = subprocess.Popen(git + ["fetch", "--progress", "origin", "main"], stdout=subprocess.DEVNULL, stderr=subprocess.PIPE,
                             env=env, text=True, bufsize=1)
        buf, tail = "", []
        while True:
            ch = p.stderr.read(1)
            if not ch:
                break
            if ch in "\r\n":
                m = re.search(r"(Receiving objects|Resolving deltas):\s+(\d+)%", buf)
                if m:
                    upd_say("Downloading", 2 + (0.5 if m.group(1).startswith("Receiving") else 0.1) * int(m.group(2))
                            + (50 if m.group(1).startswith("Resolving") else 0))
                if buf.strip():
                    tail = (tail + [buf.strip()])[-20:]
                buf = ""
            else:
                buf += ch
        if p.wait():
            return upd_fail("Can't download the update", "\n".join(tail))
        free = shutil.disk_usage(ROOT).free
        if free < UPDATE_ROOM:
            return upd_fail("Not enough room on the disk for the update: free up 500 MB", f"{free >> 20} MB free")
        # 2. into the folder, with the user's own changes in it (keep.py); 3. what it needs: its install.sh; does it start?
        upd_say("Installing", 62)

        def check():
            upd_say("Checking", 97)
            return keep.checker(ROOT, env)
        before = git_head()
        r = keep.update(ROOT, env=env, aside=aside, changes=own("changes"), install=lambda: upd_installer(env), check=check)
        note = ("The iPhone app: choose your Team in Xcode again" if r["soft"] else "")
        with upd_lock:
            upd.update(state="done", pct=100, step="Done", to=r["to"], same=(git_head() == before), note=note,
                       mine=r["mine"], bad=r["bad"], kept=nice_path(r["kept"]))
    except keep.Ask as e:
        with upd_lock:
            upd.update(state="ask", bad=e.bad, mine=e.mine, kept=nice_path(own("changes")))
            upd["log"].append(e.why)
    except keep.Trouble as e:
        upd_fail(f"{e}. PopkaStudio stays as it was", e.detail)
    except Exception as e:  # noqa: BLE001 — git missing, a folder gone: tell, never crash the studio
        upd_fail("The update stopped", str(e))


def back_job(projects=False):
    """Back to the version before the last update: its files with the user's changes as they were then (keep.go_back);
    projects — theirs too, as they were copied then (the present ones are copied first)."""
    env = tools_env()
    try:
        if git_locked():
            return
        upd_say("Going back", 10)
        was = keep.Folder(ROOT, env).info()
        r = keep.go_back(ROOT, env, own("changes"), install=lambda: upd_installer(env, 40))
        if projects and was.get("copy"):
            old_projects(was["copy"])
        keep.projects_back(ROOT, own())
        with upd_lock:
            upd.update(state="done", pct=100, step="Done", to=r["to"], note="", mine=[], bad=[], kept=nice_path(r["kept"]))
    except keep.Trouble as e:
        upd_fail(f"{e}. PopkaStudio stays as it was", e.detail)
    except Exception as e:  # noqa: BLE001
        upd_fail("It stopped", str(e))


def nice_path(path):
    """A path as it is said: ~ for the home folder."""
    home = os.path.expanduser("~")
    return "~" + path[len(home):] if path.startswith(home + os.sep) else path


# ---------- The projects' copies (20 Dec 2026): made at the first start of another version ----------
# However it came — Update, git pull, the installer again — before a page opens a project: a newer studio may write an
# older project its own way. projects/.copies/<the version before> <day and time>/, the last COPIES_KEPT of them.
COPIES_KEPT = 10


def copy_projects(name):
    """The projects as they are now into projects/.copies/<name>/ → the folder ("" — there are none)."""
    with project_lock:
        names = [n for n in (os.listdir(PROJECTS) if os.path.isdir(PROJECTS) else []) if n.endswith(".json") and n != ".update.json"]
        if not any(not n.startswith(".") for n in names):
            return ""
        copies = os.path.join(PROJECTS, ".copies")
        to = keep.unique(os.path.join(copies, name))
        os.makedirs(to)
        for n in names:
            shutil.copy2(os.path.join(PROJECTS, n), os.path.join(to, n))
        old = sorted((os.path.join(copies, d) for d in os.listdir(copies)), key=os.path.getmtime)[:-COPIES_KEPT]
        for d in old:
            shutil.rmtree(d, ignore_errors=True)
        return to


def in_copy(copy):
    """The projects and the shades' presets of a copy (not the boards' memory: it is about the boards, not about a version)."""
    return [n for n in os.listdir(copy) if n.endswith(".json") and (not n.startswith(".") or n == ".shades.json")]


def projects_since(copy):
    """How many projects are not as they were in this copy."""
    def text(*path):
        try:
            with open(os.path.join(*path), "rb") as f:
                return f.read()
        except OSError:
            return None
    return sum(text(copy, n) != text(PROJECTS, n) for n in in_copy(copy)) if copy and os.path.isdir(copy) else 0


def old_projects(copy):
    """The projects of a copy in place of the present ones (copied first: nothing is lost)."""
    copy_projects(f"{VERSION} {time.strftime('%Y-%m-%d %H.%M')}")
    with project_lock:
        for n in in_copy(copy):
            shutil.copy2(os.path.join(copy, n), os.path.join(PROJECTS, n))


def first_start():
    """Has another version run here before this one: the projects copied, the way back to it found, and the changes of the
    user's own that 3.10 and older sent to git's stash brought back (keep.stashed)."""
    path = os.path.join(PROJECTS, ".version")
    try:
        with open(path, encoding="utf-8") as f:
            was = f.read().strip()
    except OSError:
        was = ""
    if was == VERSION:
        return
    env, ours, came = tools_env(), installed_copy(), None
    if ours:
        with contextlib.suppress(keep.Trouble, OSError):
            was = keep.look_back(ROOT, VERSION, env) or was
    copy = copy_projects(f"{was or 'before ' + VERSION} {time.strftime('%Y-%m-%d %H.%M')}")
    os.makedirs(PROJECTS, exist_ok=True)
    with open(path, "w", encoding="utf-8") as f:
        f.write(VERSION + "\n")
    if not ours:
        return
    with contextlib.suppress(keep.Trouble, OSError):
        keep.Folder(ROOT, env).note(copy=copy)
        came = keep.stashed(ROOT, env, own("changes"), check=lambda: keep.checker(ROOT, env))
        if came:
            keep.Folder(ROOT, env).note(came={"n": len(came["mine"]), "kept": nice_path(came["kept"])})
    if came and not came["kept"]:  # (their code is in the files now: run it, not what was read before)
        restart_now()


def selfcheck():
    """Does this copy work (the update asks the version it has just put in place, the user's changes in it): every board, a
    sketch of each way up, every kind of layer, and the page's files that name each other. Raises or returns "" / why not."""
    with tempfile.TemporaryDirectory(prefix="popkastudio-") as d:
        for b in BOARDS:
            for way, _ in variants(b):
                write_sketch(default_project(b["id"], way), os.path.join(d, b["id"]))
    for kind in KINDS:
        if kind != "piece" and not clean_layer(new_layer(kind)):
            return f"the layer {kind} is not whole"
    for p in all_pieces().values():  # (the ones that came with it; one's own, broken, stops nothing)
        if p["error"] and not p["mine"]:
            return f"development/{p['id']}: {p['error']}"
    return keep.page_links(WEB)


def restart_now():
    """This program again, in its own place (the same PID: the Mac app keeps it; the same port)."""
    sys.stdout.flush()
    if WINDOWS:  # (no exec in place on Windows: a new process in this console, this one goes; main() waits for the port)
        subprocess.Popen([sys.executable] + sys.argv)
        os._exit(0)
    os.execv(sys.executable, [sys.executable] + sys.argv)


def restart_soon():
    """… after the answer to the page."""
    threading.Thread(target=lambda: (time.sleep(0.4), restart_now()), daemon=True).start()


# ---------- Boards ----------
# Each board's passport: boards/<id>/board.json — its screen (w, h, shape), how the page's engine is built (engine), its
# picture in the start window (photo, drawn, art), how it is recognised (usb, chip, psram, flash), what it offers (layers,
# screens, functions: no list — everything), load: false — not loadable yet. docs/multi-board.md
def board_rank(b):
    """Where a board stands in the start window — worked out, never numbered by hand (13 Dec 2026, the user: round
    ones first, then square, then rectangles, then any other form): its screen's form, then its size (the inches its
    "spec" starts with, smallest first), then its short name. A new board falls into its place by its passport alone."""
    shape, w, h = b.get("shape"), b.get("w"), b.get("h")
    form = 0 if shape == "round" else 1 if shape == "rect" and w == h else 2 if shape == "rect" else 3
    inch = re.match(r"\s*(\d+(?:\.\d+)?)\s*″", b.get("spec", ""))
    return form, float(inch.group(1)) if inch else 99.0, b.get("short", b["id"])


BOARDS = sorted((json.load(open(p, encoding="utf8")) for p in glob.glob(os.path.join(ROOT, "boards/*/board.json"))),
                key=board_rank)
HOME_BOARD = "amoled175"  # (a project whose board is unknown opens on it — not on whichever board sorts first)


def passport(board):
    return next((b for b in BOARDS if b["id"] == board), None) or next(b for b in BOARDS if b["id"] == HOME_BOARD)


def known_board(board):
    return any(b["id"] == board for b in BOARDS)


def fits_of(check):
    """Which of our boards a board check's chip, PSRAM and flash fit — counted now, so a board added since counts too."""
    return [b["id"] for b in BOARDS if check.get("chip") and b.get("chip") == check["chip"]
            and b.get("psram") == check.get("psram") and b.get("flash") == check.get("flash")]


# A board whose screen is used either way up (its passport's "orientations": each one — what it changes in the passport:
# w, h, engine, defines, looks…) is, for everything that builds, one board per way: a project picks the way when it is
# made ("orientation"), and each way has its own firmware build and its own engine of the page.
def orientation_of(project):
    """The way up a project's screen is: its own, if its board has it; else the board's first (None — one way only)."""
    p = passport((project or {}).get("board"))
    ways = p.get("orientations") or {}
    way = (project or {}).get("orientation")
    return way if way in ways else p.get("orientation") if p.get("orientation") in ways else next(iter(ways), None)


def variant(board, way=None):
    """A board's passport for one way up: the passport with that way's changes over it ("looks", "places", "moves" —
    key by key). A board with one way — the passport itself."""
    p = passport(board)
    over = (p.get("orientations") or {}).get(way)
    if not over:
        return p
    out = {**p, **over}
    for k in ("looks", "places", "moves"):
        if k in p and k in over:
            out[k] = {**p[k], **over[k]}
    out["way"] = way
    return out


def variants(board):
    """Every way up a board is built for: [(way or None, its passport)]."""
    ways = board.get("orientations") or {}
    return [(w, variant(board["id"], w)) for w in ways] or [(None, board)]


def usb_ports():
    """The boards on USB: an ESP32-S3's own USB has Espressif's vendor id (Mac: /dev/cu.usbmodem…, Linux: /dev/ttyACM…);
    its serial number is the chip's MAC — each board's own (BoardWatch remembers boards by it). A board whose USB is a
    bridge chip instead (the GUITION 4″ panel's CH340: /dev/cu.wchusbserial…, 1A86:7523) is found by the ids its passport
    names, and has no serial number to remember it by."""
    ports = []
    try:
        from serial.tools import list_ports
        ids = {u.upper() for b in BOARDS for u in b.get("usb", [])}  # (each passport's "usb": 303A:1001, 1A86:7523…)
        ports = sorted(({"port": p.device, "name": os.path.basename(p.device), "usb": f"{p.vid:04X}:{p.pid:04X}",
                         "mac": p.serial_number or ""} for p in list_ports.comports()
                        if p.vid and (p.vid == 0x303A or f"{p.vid:04X}:{p.pid:04X}" in ids)
                        and not p.device.startswith("/dev/tty.")),
                       key=lambda q: q["port"])
    except Exception:  # noqa: BLE001 — no pyserial or no USB info: the usual names
        pass
    if not ports:
        ports = [{"port": p, "name": os.path.basename(p), "usb": "", "mac": ""}
                 for p in sorted(glob.glob("/dev/cu.usbmodem*") + glob.glob("/dev/ttyACM*") + glob.glob("/dev/cu.wchusbserial*")
                                 + glob.glob("/dev/cu.usbserial*"))]
    return ports


# ---------- Who is on USB (docs/board-detect.md, step 1): each board that appears is asked "hello" once ----------
class BoardWatch:
    """Each USB port that appears is asked once who it is, with one opening of the port (no reset: DTR=1, RTS=0; not
    again and again — that can hang the chip): our firmware answers "POPKA 1 board=… fw=… project=… rev=… loaded=…"
    (hello.h) — "ours"; "unknown command: hello" — ours, made before hello — "old"; silence — "other" firmware (or none).
    Asked again after a Load; a port another program holds — "busy", tried again in a while. While Live holds the port,
    LiveLink asks (and tells this). Boards are remembered by their MAC in projects/.boards.json: the model and what was
    on it — a board seen once is known at once the next time."""

    def __init__(self):
        self.lock = threading.Lock()
        self.ports, self.again, self.retry = {}, set(), {}  # port -> its check; ports to ask again; port -> when (busy)
        self.quiet = {}  # port -> how many times a board known as ours said nothing (asked again before "other")
        self.memory, self.thread = None, None
        self.store_lock = threading.Lock()

    def path(self):
        return os.path.join(PROJECTS, ".boards.json")

    def remembered(self):
        with self.store_lock:  # (read once: two threads at the start would each keep a memory of their own)
            if self.memory is None:
                try:
                    with open(self.path(), encoding="utf-8") as f:
                        self.memory = json.load(f)
                except (OSError, ValueError):
                    self.memory = {}
            return self.memory

    def store(self):
        """The memory into its file — whole, by renaming: several threads tell it things, and the program may be closed
        half way (a broken file reads as no boards at all)."""
        with self.store_lock, contextlib.suppress(OSError):
            os.makedirs(PROJECTS, exist_ok=True)
            tmp = self.path() + ".tmp"
            with open(tmp, "w", encoding="utf-8") as f:
                f.write(json.dumps({m: dict(v) for m, v in list(self.memory.items())}, indent=1))
            os.replace(tmp, self.path())

    def remember(self, mac, check):
        if not mac:
            return
        mem = self.remembered()
        was = mem.get(mac, {})
        since = was.get("since", 0) if was.get("state") == check["state"] else int(time.time())  # (when it became so)
        if check["state"] == "ours":  # (it said all of itself: the project before a whole screen is not on it any more)
            was = {k: v for k, v in was.items() if k not in ("project", "piece", "rev", "loaded")}
        mem[mac] = {**was, "state": check["state"], "seen": int(time.time()), "since": since,
                    **{k: check[k] for k in ("board", "fw", "project", "piece", "rev", "loaded") if check.get(k) not in (None, "")}}
        self.store()

    @staticmethod
    def parse(line):
        """ "POPKA 1 board=amoled175 fw=1.1.1 project=project-1 rev=57 loaded=… live=1" -> the check, None — not it."""
        parts = line.split()
        if len(parts) < 2 or parts[0] != "POPKA" or parts[1] != "1":
            return None
        kv = dict(x.split("=", 1) for x in parts[2:] if "=" in x)
        rev = kv.get("rev", "0")
        return {"state": "ours", "board": kv.get("board", ""), "fw": kv.get("fw", ""),
                "project": "" if kv.get("project", "-") == "-" else kv["project"],
                "piece": kv.get("piece", ""),  # (a whole screen of development/: screens.py)
                "rev": int(rev) if rev.isdigit() else 0, "loaded": "" if kv.get("loaded", "-") == "-" else kv["loaded"],
                "live": kv.get("live") == "1", "qsedit": kv.get("qsedit") == "1"}

    def heard(self, port, check):
        """What the board said (here or through LiveLink): a check, or the state alone ("old", "other", "busy")."""
        check = check if isinstance(check, dict) else {"state": check}
        mac = next((p["mac"] for p in usb_ports() if p["port"] == port), "")
        with self.lock:
            self.ports[port] = check
            self.again.discard(port)
            if check["state"] == "busy":
                self.retry[port] = time.time() + 5
        if check["state"] != "busy":
            self.remember(mac, check)

    def remember_check(self, mac, info):
        """The check's findings (board_check) next to what the board said: the next time — known without asking."""
        if not mac:
            return
        mem = self.remembered()
        mem.setdefault(mac, {})["check"] = {k: info[k] for k in ("chip", "rev", "psram", "flash", "firmware", "empty", "fits", "copy", "at")}
        self.store()

    def ask_again(self, port):
        with self.lock:
            self.again.add(port)

    def ask(self, port):
        with self.lock:
            self.ports[port] = {"state": "checking"}
        try:
            ser = board_open(port)
        except Exception:  # noqa: BLE001 — another program has it (a monitor, an upload): later
            return self.heard(port, "busy")
        try:
            ser.timeout = 0
            board_read(ser, 0.15)  # (what it was saying before: its log)
            buf, tries, said = "", 0, None
            while tries < 3 and said is None:
                try:
                    ser.write(b"hello\n")
                except Exception:  # noqa: BLE001 — a write that timed out (a board that never reads USB): not ours,
                    return self.heard(port, "other")  # and the port goes back at once — a Load needs it
                tries += 1
                end = time.time() + 1.2
                while time.time() < end and said is None:
                    buf += ser.read(4096).decode("utf-8", "replace")
                    *lines, buf = buf.split("\n")
                    for line in (x.strip() for x in lines):
                        if line.startswith("POPKA "):
                            said = self.parse(line) or said
                        elif "unknown command: hello" in line:
                            said = "old"
                        elif line == "setup done" or line.endswith(" start"):
                            tries = min(tries, 2)  # (it just started: one more question)
                    time.sleep(0.02)
            if said is None:  # (a board ours last time, silent now: something else read its answer, or it was busy —
                mac = next((p["mac"] for p in usb_ports() if p["port"] == port), "")  # asked twice more, 5 s apart)
                if self.remembered().get(mac, {}).get("state") in ("ours", "old") and self.quiet.get(port, 0) < 2:
                    self.quiet[port] = self.quiet.get(port, 0) + 1
                    return self.heard(port, "busy")
            self.quiet.pop(port, None)
            self.heard(port, said or "other")
        finally:
            ser.close()

    def run(self):
        while True:
            try:
                ports = {p["port"] for p in usb_ports()}
                now = time.time()
                with self.lock:
                    for gone in set(self.ports) - ports:
                        self.ports.pop(gone, None), self.again.discard(gone), self.retry.pop(gone, None)
                    todo = [port for port in sorted(ports) if port in self.again or port not in self.ports
                            or (self.ports[port]["state"] == "busy" and now > self.retry.get(port, 0))]
                for port in todo:
                    with job_lock:
                        flashing = job["state"] == "running"
                    if flashing or live.holds_usb() or port_user["what"]:  # (a Load, the check or a copy holds the
                        continue                                    # port; Live over USB asks the board itself)
                    self.ask(port)
            except Exception:  # noqa: BLE001 — never let it die: a port gone in the middle of a question
                pass
            time.sleep(1.5)

    def status(self):
        """For /api/boards: each port — its MAC, its check and the model to pick: what the board said, else what it was
        last time, else the one board its USB ids fit (if only one)."""
        if self.thread is None:
            self.thread = threading.Thread(target=self.run, daemon=True)
            self.thread.start()
        out, mem = [], self.remembered()
        for p in usb_ports():
            with self.lock:
                check = dict(self.ports.get(p["port"]) or {"state": "checking"})
            was = mem.get(p["mac"], {}) if p["mac"] else {}
            fits = [b["id"] for b in BOARDS if p["usb"] in b.get("usb", [])]
            model = check.get("board") or was.get("board") or (fits[0] if len(fits) == 1 else "")
            out.append({**p, **check, "model": model, "known": bool(was), "check": was.get("check"),
                        "since": was.get("since", 0)})  # (since when it is what it is: the page's offer — once a change)
        return out


boards = BoardWatch()


# ---------- Who is on Wi-Fi (Load over Wi-Fi, ota.h): our watches answer "POPKA?" on UDP 3233 while awake ----------
class WifiWatch:
    """While the page looks (/api/boards) or a Load waits, "POPKA?" goes to the network every 2 s (broadcast); each
    awake watch that listens (ota.h) answers with its hello line and " ota=1 mac=…". A watch is listed by its MAC (its
    port: "wifi:<MAC>" — its address may change); not heard for ASLEEP_S — asleep (Wi-Fi off in Always On), still
    listed: a Load waits for it (web/mockups/ota206.html 3A); not heard for FORGET_S — gone."""
    ASLEEP_S, FORGET_S = 7, 900

    def __init__(self):
        self.lock = threading.Lock()
        self.seen = {}  # MAC -> {"ip", "at", "check"}
        self.wanted, self.thread = 0.0, None

    @staticmethod
    def targets(known):
        """Where "POPKA?" goes: the broadcast, this Mac's /24 (macOS sends 255.255.255.255 on one interface only) and
        the watches' last addresses."""
        out = {"255.255.255.255", *known}
        try:
            with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as probe:
                probe.connect(("10.255.255.255", 1))  # (no packet: only which interface and address the Mac would use)
                out.add(probe.getsockname()[0].rsplit(".", 1)[0] + ".255")
        except OSError:
            pass
        return out

    def run(self):
        sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        sock.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)
        sock.bind(("", 0))
        sock.settimeout(0.3)
        last = 0.0
        while True:
            try:
                now = time.time()
                if now - self.wanted < 30 and now - last > 2:  # (nobody looks: quiet)
                    with self.lock:
                        known = [w["ip"] for w in self.seen.values()]
                    for addr in self.targets(known):
                        with contextlib.suppress(OSError):
                            sock.sendto(b"POPKA?\n", (addr, OTA_HELLO))
                    last = now
                try:
                    data, (ip, _) = sock.recvfrom(1024)
                except socket.timeout:
                    continue
                line = data.decode("utf-8", "replace").strip()
                check = BoardWatch.parse(line)
                kv = dict(x.split("=", 1) for x in line.split()[2:] if "=" in x)
                mac = kv.get("mac", "").upper()
                if check and mac and kv.get("ota") == "1":
                    with self.lock:  # (mode=update: the updater — docs/updater.md; watch: what its app0 is)
                        self.seen[mac] = {"ip": ip, "at": time.time(), "check": check, "mode": kv.get("mode", ""), "watch": kv.get("watch", "")}
            except Exception:  # noqa: BLE001 — never let it die (no network for a moment)
                time.sleep(1)

    def look(self):
        self.wanted = time.time()
        if self.thread is None:
            self.thread = threading.Thread(target=self.run, daemon=True)
            self.thread.start()

    def status(self):
        """For /api/boards, after the USB ones: each watch heard — awake (answering now) or asleep."""
        self.look()
        now, out = time.time(), []
        with self.lock:
            seen = sorted(self.seen.items())
        for mac, w in seen:
            age = now - w["at"]
            if age > self.FORGET_S:
                continue
            board = w["check"].get("board", "")
            short = passport(board)["short"] if known_board(board) else "Watch"
            out.append({"port": "wifi:" + mac, "name": f"{short} · " + ("Update mode" if w.get("mode") == "update" else "Wi-Fi"),
                        "usb": "", "mac": mac, **w["check"], "mode": w.get("mode", ""), "watch": w.get("watch", ""),
                        "model": board if known_board(board) else "", "known": True, "check": None, "since": 0,
                        "wifi": True, "ip": w["ip"], "awake": age < self.ASLEEP_S})
        return out

    def find(self, port, seconds=0.0, stop=lambda: False):
        """The watch on port ("wifi:<MAC>") once it answers — {"ip", "check"}; waits up to seconds (stop() — give up)."""
        mac, end = port[5:].upper(), time.time() + seconds
        while True:
            self.look()
            with self.lock:
                w = dict(self.seen.get(mac) or {})
            if w and time.time() - w["at"] < self.ASLEEP_S:
                return w
            if time.time() >= end or stop():
                return None
            time.sleep(0.5)


wifiwatch = WifiWatch()


def port_info(port):
    """What is known of the board on a port: USB (BoardWatch) or Wi-Fi (WifiWatch)."""
    return next((p for p in (wifiwatch.status() if port.startswith("wifi:") else boards.status()) if p["port"] == port), {})


def ota_send(ip, path, progress):
    """A firmware to the watch at ip over Wi-Fi (ota.h): the key's proof, the bytes; progress(0..1) as they go."""
    import hashlib
    data = open(path, "rb").read()
    with socket.create_connection((ip, OTA_PORT), timeout=10) as c:
        f = c.makefile("rb")
        hello = f.readline().decode("utf-8", "replace").split()
        if len(hello) != 3 or hello[0] != "POPKA-OTA":
            raise RuntimeError("The watch didn't answer as PopkaStudio's")
        proof = hashlib.sha256(f"{ota_key()}:{hello[2]}".encode()).hexdigest()
        c.sendall(f"LOAD {len(data)} {hashlib.md5(data).hexdigest()} {proof}\n".encode())
        said = f.readline().decode("utf-8", "replace").strip()
        if said != "GO":
            raise RuntimeError("The watch has another studio's key: Load it once by USB" if said == "NO key"
                               else f"The watch said: {said or 'nothing'}")
        step, told = 16384, 0
        c.settimeout(30)  # (a chunk the watch takes slowly — a flash erase, the radio — is not the end)
        for k in range(0, len(data), step):
            try:
                c.sendall(data[k:k + step])
            except OSError as e:
                raise RuntimeError(f"The watch stopped taking it at {k * 100 // len(data)}% ({e})") from e
            progress((k + step) / len(data))
            if (k + step) * 4 // len(data) > told:
                told = (k + step) * 4 // len(data)
                job_log(f"  {min(100, told * 25)}% sent")
        c.settimeout(60)  # (the last chunk written and checked)
        said = f.readline().decode("utf-8", "replace").strip()
        if said != "OK":
            raise RuntimeError(f"The watch didn't take it: {said[5:] if said.startswith('FAIL ') else said or 'no answer'}")


# ---------- Update mode (docs/updater.md): the updater in the watch's other app slot loads PopkaWatch over Wi-Fi ----------
UPDATER = os.path.join(ROOT, "firmware/Updater")
UPDATER_FAIL_S = 45  # (after a Load to the updater: it is back in this time saying watch=failed — the new one didn't start)


def updater_version():
    """firmware/Updater's version (updater_version.h): a watch with an older one (or none) gets it at a USB Load."""
    with open(os.path.join(UPDATER, "updater_version.h"), encoding="utf-8") as f:
        return int(re.search(r"#define\s+UPDATER_VERSION\s+(\d+)", f.read()).group(1))


def updater_build(board, way, log):
    """The updater for this board and way up, with this studio's key and network (upd_config.h — only in the build
    copy, never in git) -> its .bin. Compiled again only when its sources or settings changed (arduino-cli's cache)."""
    folder = os.path.join(BUILD, "Updater")
    shutil.rmtree(folder, ignore_errors=True)
    shutil.copytree(UPDATER, folder)
    pick = wifi_pick()
    lines = ["// Generated by PopkaStudio (studio.py) for the updater: this studio's key, its network, the way up.",
             "#pragma once", f"#define UPD_KEY {c_string(ota_key())}", f"#define UPD_WAY {c_string(way or '-')}"]
    if pick:
        lines += [f"#define UPD_SSID {c_string(pick[0])}", f"#define UPD_PASS {c_string(pick[1])}"]
    with open(os.open(os.path.join(folder, "upd_config.h"), os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600), "w", encoding="utf-8") as f:
        f.write("\n".join(lines) + "\n")
    fqbn, _ = chip_fqbn("/dev/null", board)
    out = os.path.join(ROOT, "build", f"Updater-{board}" + (f"-{way}" if way else ""))
    os.makedirs(out, exist_ok=True)
    cmd = [arduino_cli(), "compile", "--fqbn", fqbn, *build_defines(board, way), *own_partitions(board), "--libraries",
           no_spaces(os.path.join(ROOT, "lib")), "--build-path", no_spaces(out), no_spaces(folder)]
    r = subprocess.run(cmd, cwd=ROOT, env=cli_env(), capture_output=True, text=True, errors="replace")
    if r.returncode:
        for line in (r.stdout + r.stderr).strip().splitlines()[-15:]:
            log(line)
        raise RuntimeError("The updater didn't compile (the log above)")
    return os.path.join(out, "Updater.ino.bin"), os.path.join(out, "partitions.csv")


def updater_install(port, project, log):
    """After a USB Load of a project with Update mode: the updater into the other app slot (app1) — only when the
    watch has none, an older one or one made for another way up (the firmware's command upd says)."""
    board, way = project.get("board"), orientation_of(project)
    said = board_ask(port, "upd", "starts")
    m = re.search(r"updater v=(\d+)(?: way=(\S+?))?;", said or "")
    if m and int(m.group(1)) == updater_version() and (m.group(2) or "-") == (way or "-"):
        return log(f"Update mode: the updater v{m.group(1)} is on the watch")
    log("Update mode: putting the updater on the watch (once, ~1.2 MB) …")
    path, parts = updater_build(board, way, log)
    with open(parts, encoding="utf-8") as f:
        row = next((r for r in (x.split(",") for x in f.read().splitlines()) if len(r) > 4 and r[2].strip() == "ota_1"), None)
    if not row:
        raise RuntimeError("This board's partitions have no second app slot")
    chip = passport(board)["chip"].lower().replace("-", "")
    r = subprocess.run(esptool_cmd() + ["--chip", chip, "--port", port, "--baud", "921600", "write_flash", row[3].strip(), path],
                       capture_output=True, text=True)
    if r.returncode:
        raise RuntimeError((r.stdout + r.stderr).strip().splitlines()[-1] if (r.stdout + r.stderr).strip() else "esptool failed")
    log(f"Update mode: the updater v{updater_version()} is on the watch")


# ---------- The board's check (docs/board-detect.md, step 2): esptool reads, writes nothing ----------
# The board restarts into its loader for a few seconds (esptool does it over USB), what is read: the chip, its memory
# and flash (flash-id), the partition table, which app boots (otadata) and its description (esp_app_desc_t) — then a
# restart, and its own firmware runs again. The reads go one after another in the loader (--before / --after no-reset),
# the last one always --before default-reset: after "no-reset" the S3's USB keeps DTR held, and its hard reset (RTS)
# starts the chip in its loader again — it stayed there, dark (found on the board, 6 Nov 2026).
# What it tells: the chip, PSRAM, flash, which of our boards it fits, what kind of firmware (an
# Arduino sketch says "arduino-lib-builder": the core's, not the sketch's — ours is told by its hello), or none.
# The read isn't fast over the S3's own USB (at 460800 ~40 KB/s; at the default 115200 ~11 KB/s — measured 6 Nov 2026):
# a copy of a firmware takes only what it needs — the loader, the partition table, its data partitions (settings, its
# pictures and files: without them it wouldn't come back whole — Waveshare's factory firmware keeps its pictures in a
# 9 MB "assets") and the app that boots, by its own size — not the empty rest of the flash.
COPY_RATE = 40_000  # bytes a second a copy reads (for its estimate)


def copy_regions(parts, app, size):
    """What a copy of the firmware reads: [(file, offset, bytes)] — the loader, the partition table, each data partition
    but the core dump (nvs, otadata, phy, its file systems), the app that boots (its own size)."""
    out = [("bootloader.bin", 0, 0x8000), ("partitions.bin", 0x8000, 0xC00)]
    out += [(f"{p['name']}.bin", p["offset"], p["size"]) for p in parts if p["type"] == 1 and p["sub"] != 3]
    out += [("app.bin", app["offset"], size)] if app and size else []
    return out
port_user = {"what": ""}  # (the check or a copy has the port: BoardWatch waits)
BACKUPS = os.path.join(HERE, "backups")
BOOT_TROUBLE = ("Failed to connect", "No serial data received", "Wrong boot mode", "Could not connect to an Espressif",
                "Invalid head of packet", "Timed out waiting for packet", "Download mode")


def boot_trouble(text):
    """The board didn't go into its loader (other firmware took the USB, a boot loop, asleep): hold BOOT, plug it in."""
    return any(k in text for k in BOOT_TROUBLE)


def esptool_run(port, args, progress=None):
    """One esptool run on the board's port -> its output; progress(percent) for a read; failed — RuntimeError."""
    proc = subprocess.Popen(esptool_cmd() + ["-p", port, "-b", "460800"] + args, stdout=subprocess.PIPE,
                            stderr=subprocess.STDOUT, text=True, bufsize=1)  # (460800: reads ~40 KB/s, the default
                                                                             # 115200 ~11; 921600 broke off)
    lines = []
    for line in proc.stdout:  # (its progress comes with \r: a line each, in text mode)
        lines.append(line.rstrip())
        m = re.search(r"([\d.]+)%", line)
        if progress and m and line.lstrip().startswith("Reading"):
            progress(float(m.group(1)))
    text = "\n".join(lines)
    if proc.wait():
        err = next((x for x in reversed(lines) if x.strip()), "esptool failed")
        raise RuntimeError(("BOOT: " if boot_trouble(text) else "") + err.replace("A fatal error occurred: ", ""))
    return text


def parse_parts(buf):
    """The partition table (32-byte entries, magic AA 50) -> [{name, type, sub, offset, size}]."""
    out = []
    for i in range(0, min(len(buf), 0xC00), 32):
        e = buf[i:i + 32]
        if e[:2] != b"\xaa\x50":
            break
        off, size = struct.unpack("<II", e[4:12])
        out.append({"name": e[12:28].split(b"\0")[0].decode("latin1"), "type": e[2], "sub": e[3], "offset": off, "size": size})
    return out


def boot_app(parts, otadata):
    """The app partition that boots: by otadata (the newest valid sequence), else factory, else the first one."""
    apps = [p for p in parts if p["type"] == 0]
    otas = [p for p in apps if 0x10 <= p["sub"] < 0x20]
    seqs = [struct.unpack("<I", otadata[k:k + 4])[0] for k in (0, 0x1000) if len(otadata) >= k + 4]
    seqs = [q for q in seqs if q not in (0, 0xFFFFFFFF)]
    if otas and seqs:
        return otas[(max(seqs) - 1) % len(otas)]
    return next((p for p in apps if p["sub"] == 0), apps[0] if apps else None)


def app_desc(head):
    """The app image's head (0x100 bytes): magic E9, then esp_app_desc_t at 0x20 -> its words, or None — no app."""
    if len(head) < 0x100 or head[0] != 0xE9:
        return None
    d = head[0x20:0x20 + 0xB0]
    text = lambda b: b.split(b"\0")[0].decode("latin1").strip()
    if struct.unpack("<I", d[:4])[0] != 0xABCD5432:
        return {"project": "", "version": "", "date": "", "idf": ""}
    return {"version": text(d[16:48]), "project": text(d[48:80]), "date": f"{text(d[96:112])} {text(d[80:96])}".strip(),
            "idf": text(d[112:144])}


def board_check(port):
    """What the board is — board_check_once, once more if it broke off between its reads (another program opened the
    port in a gap between two esptool runs and spoke into the loader: "the chip stopped responding" — seen with a
    second studio running, 6 Nov 2026); not again when the board can't reach its loader (BOOT: that won't change)."""
    for attempt in (1, 2):
        try:
            return board_check_once(port)
        except RuntimeError as e:
            if attempt == 2 or str(e).startswith("BOOT: "):
                raise
            time.sleep(1)


def board_check_once(port):
    """What the board is (esptool, nothing written; it restarts): the chip, PSRAM, flash, MAC, the partitions, the
    firmware that boots and which of our boards it fits."""
    tmp = tempfile.mkdtemp(prefix="popka-check-")
    port_user["what"] = "check"
    loader = False  # (the board is in its loader now: a restart is owed)
    try:
        with live.pause():
            text = esptool_run(port, ["--before", "default-reset", "--after", "no-reset", "flash-id"])
            loader = True
            grab = lambda rx: (re.search(rx, text) or [None, ""])[1].strip()
            chip = grab(r"Chip type:\s*(.+)")
            # (a chip with its flash inside names that too — the C6 1.47″'s "ESP32-C6FH4": the chip is ESP32-C6; so does a
            # chip in a package with its flash and PSRAM — the round 1.43C's "ESP32-S3-PICO-1": ESP32-S3)
            info = {"chip": re.sub(r"^(ESP32-[A-Z]\d+)(?:F[HN]\d+|-PICO-\d+)$", r"\1", re.sub(r"\s*\(.*", "", chip)),
                    "package": grab(r"Chip type:.*?\((\w+)\)"),
                    "rev": grab(r"revision (v[\d.]+)"), "features": grab(r"Features:\s*(.+)"),
                    "psram": int(grab(r"PSRAM (\d+)MB") or 0), "flash": int(grab(r"Detected flash size:\s*(\d+)MB") or 0),
                    "usb": grab(r"USB mode:\s*(.+)"), "mac": grab(r"MAC:\s*([0-9a-f:]+)").upper()}
            head = os.path.join(tmp, "head.bin")  # the partition table, otadata (0xe000) and app0's head (0x10000)
            esptool_run(port, ["--before", "no-reset", "--after", "no-reset", "read-flash", "0x8000", "0x8100", head])
            buf = open(head, "rb").read()
            parts = parse_parts(buf)
            ota = next((p for p in parts if p["type"] == 1 and p["sub"] == 0), None)
            otadata = b""
            if ota and ota["offset"] + 0x1004 <= 0x10100:
                otadata = buf[ota["offset"] - 0x8000:ota["offset"] - 0x8000 + 0x1004]
            elif ota:  # (further on: read it — which app boots)
                more = os.path.join(tmp, "ota.bin")
                esptool_run(port, ["--before", "no-reset", "--after", "no-reset", "read-flash", hex(ota["offset"]), "0x1004", more])
                otadata = open(more, "rb").read()
            app = boot_app(parts, otadata)
            desc, size = None, 0
            if app and 0x8000 <= app["offset"] <= 0x10000:
                desc = app_desc(buf[app["offset"] - 0x8000:app["offset"] - 0x8000 + 0x100])
            elif app:  # (it boots from further on: its head read too)
                more = os.path.join(tmp, "app.bin")
                esptool_run(port, ["--before", "no-reset", "--after", "no-reset", "read-flash", hex(app["offset"]), "0x100", more])
                desc = app_desc(open(more, "rb").read())
            if desc is not None:
                size = image_size(port, app["offset"])  # (for a copy's estimate)
            esptool_run(port, ["--before", "default-reset", "--after", "hard-reset", "read-mac"])  # (its firmware again)
            loader = False
    except RuntimeError:
        if loader:  # (left in its loader: back to its firmware)
            try:
                esptool_run(port, ["--before", "default-reset", "--after", "hard-reset", "read-mac"])
            except RuntimeError:
                pass
        raise
    finally:
        port_user["what"] = ""
        boards.ask_again(port)  # (it restarted: its hello again)
        shutil.rmtree(tmp, ignore_errors=True)
    family = ("" if desc is None else "Arduino" if desc["project"] == "arduino-lib-builder" else "ESP-IDF" if desc["idf"] else "")
    info.update({"parts": [{**p, "offset": hex(p["offset"]), "size": p["size"]} for p in parts],
                 "app": None if app is None else {"name": app["name"], "offset": hex(app["offset"]), "size": app["size"]},
                 "firmware": None if desc is None else {**desc, "family": family},
                 "empty": not parts or desc is None,
                 "copy": None if desc is None else (lambda n: {"bytes": n, "seconds": round(n / COPY_RATE)})(
                     sum(r[2] for r in copy_regions(parts, app, size))),
                 "fits": fits_of(info),
                 "at": int(time.time())})
    boards.remember_check(info["mac"], info)
    return info


def image_size(port, offset):
    """An app image's own size (the loader is open, --before/--after no-reset): its head, then each segment's head —
    a small read each — then the checksum's 16-byte padding and the SHA-256 if appended."""
    tmp = tempfile.mkdtemp(prefix="popka-size-")
    try:
        f = os.path.join(tmp, "h.bin")
        esptool_run(port, ["--before", "no-reset", "--after", "no-reset", "read-flash", hex(offset), "0x20", f])
        h = open(f, "rb").read()
        if h[0] != 0xE9:
            return 0
        n, hashed, at = h[1], h[23] == 1, 24
        for _ in range(n):
            esptool_run(port, ["--before", "no-reset", "--after", "no-reset", "read-flash", hex(offset + at), "0x8", f])
            at += 8 + struct.unpack("<II", open(f, "rb").read()[:8])[1]
        return (at + 16) // 16 * 16 + (32 if hashed else 0)
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


def backup_job(port):
    """A copy of the firmware on the board (before ours replaces it): into backups/<MAC>-<time>/ — what makes it run
    again: the loader, the partition table, otadata, nvs, the app that boots (its own size); restore.txt — the command
    that writes it back. Progress: by the bytes read."""
    port_user["what"] = "backup"
    loader = False
    try:
        with live.pause():
            job_set(step="Reading the partitions", progress=1)
            text = esptool_run(port, ["--before", "default-reset", "--after", "no-reset", "read-mac"])
            loader = True
            mac = (re.search(r"MAC:\s*([0-9a-f:]+)", text) or [None, "board"])[1].replace(":", "").upper()
            out = os.path.join(BACKUPS, f"{mac}-{time.strftime('%Y%m%d-%H%M%S')}")
            os.makedirs(out, exist_ok=True)
            pt = os.path.join(out, "partitions.bin")
            esptool_run(port, ["--before", "no-reset", "--after", "no-reset", "read-flash", "0x8000", "0xC00", pt])
            parts = parse_parts(open(pt, "rb").read())
            if not parts:
                raise RuntimeError("Nothing to save: the flash has no partition table")
            ota = next((p for p in parts if p["type"] == 1 and p["sub"] == 0), None)
            otadata = b""
            if ota:
                f = os.path.join(tmp_ota := tempfile.mkdtemp(prefix="popka-ota-"), "otadata.bin")
                esptool_run(port, ["--before", "no-reset", "--after", "no-reset", "read-flash", hex(ota["offset"]), "0x1004", f])
                otadata = open(f, "rb").read()
                shutil.rmtree(tmp_ota, ignore_errors=True)
            app = boot_app(parts, otadata)
            job_set(step="Measuring the app", progress=3)
            size = image_size(port, app["offset"]) if app else 0
            if not size:
                raise RuntimeError("Nothing to save: no app in the flash")
            reads = [r for r in copy_regions(parts, app, size) if r[0] != "partitions.bin"]  # (read already)
            total, done = sum(r[2] for r in reads), 0
            for k, (name, off, n) in enumerate(reads):
                last = k == len(reads) - 1
                job_set(step=f"Saving {name[:-4]}")
                esptool_run(port, ["--before", "default-reset" if last else "no-reset", "--after", "hard-reset" if last else "no-reset", "read-flash",
                                   hex(off), hex(n), os.path.join(out, name)],
                            progress=lambda pc, d=done, n=n: job_set(progress=5 + 94 * (d + n * pc / 100) / total))
                done += n
            loader = False
            files = [(hex(off), name) for name, off, _ in copy_regions(parts, app, size)]
            with open(os.path.join(out, "restore.txt"), "w", encoding="utf-8") as f:
                f.write("The firmware that was on this board before PopkaStudio's (saved by PopkaStudio). To put it back:\n"
                        "  esptool -p <port> write-flash " + " ".join(f"{a} {b}" for a, b in files) + "\n")
            rel = os.path.relpath(out, ROOT)
            job_set(state="done", step=f"Saved in {rel}", progress=100, result=rel)
    except Exception as e:  # noqa: BLE001 — anything goes to the page
        if loader:
            try:
                esptool_run(port, ["--before", "default-reset", "--after", "hard-reset", "read-mac"])
            except RuntimeError:
                pass
        msg = str(e)
        job_set(state="error", step="Failed: " + msg.replace("BOOT: ", "").splitlines()[0][:200],
                hint="boot" if msg.startswith("BOOT: ") else "")
    finally:
        port_user["what"] = ""
        boards.ask_again(port)


# ---------- Load: arduino-cli compiles the sketch and uploads it ----------
# The board's settings (as Waveshare builds its examples): 32 MB flash, PSRAM, the partitions with the music's "ffat"


def cli_env():
    """Environment for arduino-cli: use local .tools/arduino15 next to PopkaStudio when present."""
    data = os.path.join(ROOT, ".tools", "arduino15")
    return {**os.environ, "ARDUINO_DIRECTORIES_DATA": data} if os.path.isdir(data) else dict(os.environ)


def arduino_cli():
    """arduino-cli: the one install.sh put next to PopkaStudio, or one on the PATH."""
    for path in (os.path.join(ROOT, ".tools", "bin", "arduino-cli.exe" if WINDOWS else "arduino-cli"), shutil.which("arduino-cli"),
                 os.path.expanduser("~/.local/bin/arduino-cli"), "/opt/homebrew/bin/arduino-cli", "/usr/local/bin/arduino-cli"):
        if path and os.path.exists(path):
            return path
    raise RuntimeError("arduino-cli not found: run " + ("install.ps1" if WINDOWS else "./install.sh"))


def chip_fqbn(port, board):
    """chip_fqbn_of with what the core offers on this system: UploadSpeed=460800 is in the ESP32-S3's menu on macOS and
    Linux only (boards.txt: 460800.linux/.macosx) - on Windows arduino-cli refuses the fqbn; 512000 is Windows' own."""
    fqbn, tail = chip_fqbn_of(port, board)
    if WINDOWS:
        fqbn = fqbn.replace("UploadSpeed=460800", "UploadSpeed=512000")
    return fqbn, tail


def chip_fqbn_of(port, board):
    """The board's fqbn and its build folder's ending. A chip whose libraries depend on its revision (the passport's chip_v3:
    what changes in the fqbn from revision 3 on) is asked first: the board restarts, a few seconds; no answer — the passport's."""
    p = passport(board)
    swap = p.get("chip_v3")
    if not swap:
        return p["fqbn"], ""
    try:
        m = re.search(r"revision v(\d+)\.", esptool_run(port, ["--before", "default-reset", "--after", "hard-reset", "flash-id"]))
    except (RuntimeError, OSError):
        m = None
    if not m:
        job_log("The chip's revision is not known: building for the older one")
        return p["fqbn"], ""
    return (p["fqbn"].replace(*swap), "-v3") if int(m.group(1)) >= 3 else (p["fqbn"], "")


def build_defines(board, way=None):
    """What names a board to the compiler (its passport's "defines"): a chip family with more than one board is not told
    by the chip (lib/Halo/src/halo_board.h). Both of the core's lists are empty by default — nothing of its own is lost."""
    flags = " ".join(f"-D{d}" for d in variant(board, way).get("defines", []))
    return ["--build-property", f"compiler.cpp.extra_flags={flags}", "--build-property", f"compiler.c.extra_flags={flags}"] if flags else []


def own_partitions(board):
    """A board's own partition table (its passport's "partitions": a CSV in its folder, "app_max" — the program's room in
    it): the core's hooks copy the fqbn scheme's table into the build folder before the build, this one runs after them
    and puts the board's in its place (the hooks go by number). No such key — the fqbn's scheme, as it is."""
    p = passport(board)
    if not p.get("partitions"):
        return []
    csv = no_spaces(os.path.join(ROOT, "boards", p["id"], p["partitions"]))
    if WINDOWS:  # (no /bin/cp there; .windows too, in case the core has a hook of that number for Windows)
        copy = f'cmd /c copy /y "{csv}" "{{build.path}}\\partitions.csv"'
        return ["--build-property", f"recipe.hooks.prebuild.9.pattern={copy}",
                "--build-property", f"recipe.hooks.prebuild.9.pattern.windows={copy}",
                "--build-property", f"upload.maximum_size={p['app_max']}"]
    return ["--build-property", f'recipe.hooks.prebuild.9.pattern=/bin/cp -f "{csv}" "{{build.path}}/partitions.csv"',
            "--build-property", f"upload.maximum_size={p['app_max']}"]


def no_spaces(path):
    """Windows, a user name with a space (C:\\Users\\AI LAB\\...): the ESP32 build's tools don't all quote their paths, so
    PopkaStudio's folder goes to the compiler by its short 8.3 name (C:\\Users\\AILAB~1\\...). Only ROOT is shortened: the
    sketch's folder keeps its name (it must match the .ino). Elsewhere, or no short names on that disk — as it is."""
    if not WINDOWS or " " not in ROOT or not path.startswith(ROOT):
        return path
    import ctypes
    buf = ctypes.create_unicode_buffer(32768)
    n = ctypes.windll.kernel32.GetShortPathNameW(ROOT, buf, len(buf))
    return buf.value + path[len(ROOT):] if 0 < n < len(buf) and " " not in buf.value else path


def load_commands(port, board="amoled175", way=None, sketch=None, out=None):
    """How a board's firmware is built and written: its passport's fqbn; each board (and each way up) its own build folder.
    sketch, out — another sketch and its build folder (a whole screen of development/)."""
    if not known_board(board):  # (the name goes into a folder's path)
        raise RuntimeError("No such board")
    fqbn, tail = chip_fqbn(port, board)
    # (the board's first way up keeps the folder it always had: a wide 7-inch project builds where it did before Tall came)
    first = way == passport(board).get("orientation")
    name = "PopkaWatch" if board == "amoled175" else f"PopkaWatch-{board}" + (f"-{way}" if way and not first else "")
    cli, out = arduino_cli(), out or os.path.join(ROOT, "build", name + tail)
    os.makedirs(out, exist_ok=True)  # (a short name exists only for a folder that exists)
    out, sketch, lib = no_spaces(out), no_spaces(sketch or SKETCH), no_spaces(os.path.join(ROOT, "lib"))
    return [[cli, "compile", "--fqbn", fqbn, *build_defines(board, way), *own_partitions(board), "--libraries", lib, "--build-path", out, sketch],
            [cli, "upload", "--fqbn", fqbn, "-p", port, "--input-dir", out, sketch]]


# ---------- Flash: one job at a time, the page polls it ----------
job = {"id": 0, "state": "idle", "step": "", "progress": 0, "log": [], "kind": "", "hint": "", "result": "", "cancel": False}
job_lock = threading.Lock()


def job_log(line):
    if not line.strip():
        return
    with job_lock:
        job["log"].append(line.rstrip())
        if len(job["log"]) > 2000:
            del job["log"][:500]


def job_set(**kw):
    with job_lock:
        job.update(kw)


# ---------- The Video app's clips: made here (p4v.py), kept in videos/ (never in git), written to the card ----------
VIDEOS = os.path.join(HERE, "videos")
PUT_CHUNK = 8192  # (as the board's VH_PUT_CHUNK, video_hw.h)


def clip_info(path):
    with open(path, "rb") as f:
        head = f.read(64)
    if head[:4] != b"P4V2":
        return None
    h = struct.unpack("<11I", head[4:48])
    return {"name": os.path.basename(path), "title": os.path.basename(path)[:-4].replace("_", " "), "size": os.path.getsize(path),
            "seconds": h[5] * h[4] / h[3] if h[3] else 0, "poster": h[8], "poster_size": h[9]}


def clips():
    os.makedirs(VIDEOS, exist_ok=True)
    return [c for c in map(clip_info, sorted(glob.glob(os.path.join(VIDEOS, "*.p4v")), key=str.lower)) if c]


def clip_path(name, folder=VIDEOS):
    if os.path.basename(name or "") != name or not name.endswith(".p4v") or not os.path.exists(os.path.join(folder, name)):
        raise ValueError("no such clip")
    return os.path.join(folder, name)


# The Stream switch: the clips of videos/stream go to the board over Wi-Fi (stream.py, docs/p4-stream.md). They are made
# lighter than the card's — q 18, ~0.7 MB/s: what the board's Wi-Fi carries steadily is ~1.0
STREAM = os.path.join(VIDEOS, "stream")
STREAM_Q = 18
streamer = stream.Stream(STREAM)


def clip_name(original, folder=VIDEOS):
    """A file name the card and the screen's letters can take: latin letters and digits, its own among the clips."""
    base = unicodedata.normalize("NFKD", os.path.splitext(os.path.basename(original))[0]).encode("ascii", "ignore").decode()
    base = re.sub(r"[^A-Za-z0-9-]+", "_", base).strip("_")[:40] or "Video"
    name, k = base, 2
    while os.path.exists(os.path.join(folder, name + ".p4v")):
        name, k = f"{base}_{k}", k + 1
    return name + ".p4v"


def video_add_job(tmp, name, for_stream=False):
    try:
        job_set(step="Converting", progress=0)
        job_log(f"Video: {name}")
        if for_stream:
            p4v.convert(tmp, os.path.join(STREAM, name), quality=STREAM_Q, progress=lambda f: job_set(progress=f * 100))
        else:
            p4v.convert(tmp, os.path.join(VIDEOS, name), progress=lambda f: job_set(progress=f * 100))
        job_set(state="done", step="Converted", progress=100, result=name)
    except Exception as e:  # noqa: BLE001 — anything goes to the page
        job_log(str(e))
        job_set(state="error", step="Failed: " + str(e).splitlines()[0][:200])
    finally:
        with contextlib.suppress(OSError):
            os.remove(tmp)


def card_in_computer():
    """A card made by the board, in this computer's reader: its video folder."""
    hits = [d for d in glob.glob("/Volumes/*/video") + glob.glob("/media/*/*/video") if os.path.isdir(d)]
    return hits[0] if hits else None


def board_line(s, want, seconds):
    """The next line starting with one of want; the board's own log in between is passed over. None — it didn't come."""
    end, buf = time.time() + seconds, b""
    while time.time() < end:
        buf += s.read(1)
        if buf.endswith(b"\n"):
            text = buf.decode("utf-8", "replace").strip()
            if text.startswith(want):
                return text
            buf = b""
    return None


def card_list(port):
    """What is on the board's card: the names, or None — the firmware on it has no Video app."""
    with live.pause(), board_lock:
        s = board_open(port)
        try:
            time.sleep(0.3)
            s.reset_input_buffer()
            s.write(b"vlist\n")
            head = board_line(s, ("VLIST",), 15)
            if not head or "nocard" in head:
                return None
            names = []
            while (line := board_line(s, ("V ", "VEND"), 5)) and line != "VEND":
                names.append(line.split(" ", 3)[3])
            return names
        finally:
            s.close()


def video_send_job(name, port):
    path = clip_path(name)
    size = os.path.getsize(path)
    try:
        folder = card_in_computer()
        if folder:  # (fast: the card is in this computer)
            job_set(step="Copying", progress=0)
            with open(path, "rb") as a, open(os.path.join(folder, name), "wb") as b:
                done = 0
                while chunk := a.read(1 << 20):
                    b.write(chunk)
                    done += len(chunk)
                    job_set(progress=done * 100 / size)
            return job_set(state="done", step="On the card", progress=100, result=name)
        with live.pause(), board_lock:
            s = board_open(port)
            try:
                time.sleep(0.3)
                s.reset_input_buffer()
                s.write(f"vput {name} {size}\n".encode())
                answer = board_line(s, ("PUT READY", "PUT FAIL"), 20)
                if answer != "PUT READY":
                    raise RuntimeError("The board has no card, or no Video app: press Load first" if not answer or "no card" in answer else answer)
                crc, sent = 0, 0
                with open(path, "rb") as f:
                    while chunk := f.read(PUT_CHUNK):
                        s.write(chunk)
                        crc = zlib.crc32(chunk, crc)
                        sent += len(chunk)
                        if not (ok := board_line(s, ("OK", "PUT FAIL"), 15)) or ok != "OK":
                            raise RuntimeError(ok or "The board stopped answering")
                        job_set(progress=sent * 100 / size)
                done = board_line(s, ("PUT DONE", "PUT FAIL"), 30)
                if not done or not done.startswith("PUT DONE") or done.split()[2] != f"{crc:08x}":
                    raise RuntimeError(done or "The board did not confirm the file")
            finally:
                s.close()
        job_set(state="done", step="On the card", progress=100, result=name)
    except Exception as e:  # noqa: BLE001 — anything goes to the page
        job_log(str(e))
        job_set(state="error", step="Failed: " + str(e).splitlines()[0][:200])


def flash_job(project, port, meta=None):
    if port.startswith("wifi:"):  # (Live holds the USB port, not this one)
        return flash_steps(project, port, meta)
    with live.pause():  # (Live gives the port back to the upload and the time; takes it again after)
        flash_steps(project, port, meta)
    boards.ask_again(port)  # (who it is now: this project)


def ota_steps(port, compile_cmd, t0):
    """The firmware just compiled to the watch on port over Wi-Fi (ota.h): asleep — the page asks to tap it and this
    waits (web/mockups/ota206.html 3A; Cancel — /api/flash/cancel); then the bytes, "Restarting", and the watch back."""
    out = compile_cmd[compile_cmd.index("--build-path") + 1]
    path = os.path.join(out, os.path.basename(SKETCH) + ".ino.bin")
    if not os.path.exists(path):
        raise RuntimeError("The firmware file is missing after the build")
    w = wifiwatch.find(port)
    if not w:
        job_set(step="Waiting for the watch", progress=40, hint="asleep")
        w = wifiwatch.find(port, 180, stop=lambda: job.get("cancel"))
        if job.get("cancel"):
            raise RuntimeError("Cancelled")
        if not w:
            raise RuntimeError("The watch didn't wake up: tap its screen and Load again")
    job_set(step="Sending to the watch", progress=42, hint="")
    # (the watch's idle timer could put it to sleep, Wi-Fi off, just as the bytes start: "a Load is coming" — it stays
    # awake 15 s; then the connection itself holds it)
    with contextlib.suppress(OSError), socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as u:
        u.sendto(b"POPKA? load\n", (w["ip"], OTA_HELLO))
    job_log(f"Over Wi-Fi to {w['ip']} ({os.path.getsize(path) // 1024} KB)")
    ota_send(w["ip"], path, lambda k: job_set(step="Sending to the watch", progress=42 + 53 * min(1.0, k)))
    job_set(step="Restarting", progress=96)
    rev = w["check"].get("rev")
    with wifiwatch.lock:
        wifiwatch.seen.pop(port[5:].upper(), None)  # (heard again only once the new firmware answers)
    if w.get("mode") == "update":  # (the updater: the new firmware has no Wi-Fi — silence is success; the updater back
        back = wifiwatch.find(port, UPDATER_FAIL_S)  # with watch=failed — it didn't start, the bootloader went back)
        if back and back.get("watch") == "failed":
            raise RuntimeError("The new firmware didn't start: the watch went back to Update mode — nothing is lost, fix it and Load again")
        if back:
            raise RuntimeError("The watch came back to Update mode (the new firmware restarted it)")
        job_log("The watch is on its new firmware (the updater is silent). It is kept once it has run a minute and been touched")
        return job_set(state="done", step=f"On the watch in {time.time() - t0:.0f} s (Update mode)", progress=100)
    back = wifiwatch.find(port, 40)
    job_log(f"The watch is back: project rev {back['check'].get('rev')} (was {rev})" if back else
            "The watch took the firmware; it hasn't answered since (asleep?)")
    job_set(state="done", step=f"On the watch in {time.time() - t0:.0f} s (over Wi-Fi)", progress=100)


def board_there(port, board, what="This project"):
    """The board on the port, checked to be the one this firmware is for → what is known of it (port_info)."""
    if not port:
        raise RuntimeError("No board: connect it over USB")
    on = port_info(port)
    there = on.get("model", "")
    fw = on.get("fw") or boards.remembered().get(on.get("mac"), {}).get("fw")
    if fw == "dev":  # (a firmware not made by a Load — a tool's, an experiment's: until 18 Nov 2026 its hello said
        fits = fits_of(on.get("check") or {})  # "amoled175" on every board, hello.h; only the board's
        there = "" if not fits or board in fits else fits[0]  # check, if one was made, knows it then)
    if there and not known_board(there):  # (a board this PopkaStudio has not got — an earlier build's name, as the
        job_log(f"The board calls itself {there}, a board this PopkaStudio doesn't know: not checked against it")
        there = ""                           # 1.75's amoled175n before 2.5: it says nothing, it must not stop a Load)
    if there and there != board and known_board(there) and passport(there).get("chip") == passport(board).get("chip"):
        # (a hello names the firmware, not the board: a 1.75 (-B, -G) once Loaded as a 1.75C says amoled175. The
        # board check's flash and PSRAM tell: the project's board fits and the hello's does not — the project wins)
        check = on.get("check") or {}
        if not check.get("flash"):
            job_set(step="Checking the board", progress=8)
            try:
                check = board_check(port)
            except RuntimeError:
                check = {}
        if board in fits_of(check) and there not in fits_of(check):
            there = board
    if there and there != board:  # (known by its hello or from last time: a minute of compiling saved, the chip stays safe)
        raise RuntimeError(f"{what} is for {passport(board)['short']}, the connected board is {passport(there)['short']}")
    return on


def run_loads(commands, port, on, wrong, too_big):
    """arduino-cli's compile and upload, their progress in the job. wrong(the compiler's errors) — what to say of them, a
    line ("" — nothing better than the log); too_big — what to say when it doesn't fit the board."""
    for cmd in commands:
        if cmd[1] == "upload" and on.get("mac"):  # (the cable moved to another board while this compiled: the port's
            now = next((p["mac"] for p in usb_ports() if p["port"] == port), "")  # name may be the same — its MAC is not)
            if now and now.upper() != on["mac"].upper():
                raise RuntimeError("Another board is on this port now: nothing was written — Load again")
        proc = subprocess.Popen(cmd, cwd=ROOT, env=cli_env(), stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors="replace",
                                bufsize=1)
        big, errors = False, []
        for line in proc.stdout:
            m = re.search(r"Writing at 0x[0-9a-f]+ (?:\[[^\]]*\]\s+|\.*\s*\()([\d.]+)\s*%", line)
            if m:
                job_set(step="Uploading", progress=40 + 0.6 * float(m.group(1)))
                continue  # 50 progress lines are no news
            if line.startswith("Sketch uses") or "Connecting" in line:
                job_set(step="Uploading", progress=40)
            big = big or "Sketch too big" in line  # (the small boards' 3 MB for the program)
            if "error:" in line or "undefined reference" in line:
                errors.append(line)
            job_log(line)
        if proc.wait():
            raise RuntimeError(wrong("".join(errors)) or (too_big if big else f"arduino-cli {cmd[1]} failed (the log above)"))


def pieces_wrong(log):
    """A piece of development/ that doesn't compile: its name and its line, not "the log above"."""
    have = all_pieces()
    return next((f"{have[pid]['name']}: {error}" for pid, error in pieces.blame(log, set(have)).items()), "")


def time_step(port):
    job_set(step="Setting the time", progress=99)
    try:
        set_board_time(port, job_log)
    except Exception as e:  # noqa: BLE001 — the firmware is on the board; only the time is late
        job_log(f"Time: not set ({e})")


def load_failed(e):
    """Anything a Load stumbled over — to the page, in a line."""
    job_log(str(e))
    with job_lock:
        stuck = boot_trouble("\n".join(job["log"][-60:]))  # (the upload couldn't reach the board's loader)
    job_set(state="error", step="Failed: " + ("the board didn't switch to flashing" if stuck else str(e).splitlines()[0][:200]),
            hint="boot" if stuck else "")


def flash_steps(project, port, meta=None):
    t0 = time.time()
    try:
        job_set(step="Preparing the firmware", progress=2)
        if wrong := broken_pieces(project):  # (development/: said before a minute of compiling, not left out in silence)
            raise RuntimeError(wrong)
        job_log(write_sketch(project, SKETCH, meta or {}).strip())
        job_set(step="Compiling", progress=8)
        board = project.get("board") or "amoled175"
        on = board_there(port, board)
        air = port.startswith("wifi:")  # (Load over Wi-Fi: compile here, then the firmware goes to the watch — ota.h)
        upd = air and on.get("mode") == "update"  # (the watch in Update mode: its updater takes it — docs/updater.md)
        if air and not passport(board).get("ota"):
            raise RuntimeError(f"{passport(board)['short']} loads only by USB")
        if upd and not updater_in(project):
            raise RuntimeError("Over Wi-Fi in Update mode only a PopkaWatch project goes: Load this one by USB")
        if air and not upd and updater_in(project):
            raise RuntimeError("Put the watch in Update mode first (the panel's Studio, or hold BOOT 8 s)")
        radio = any(layer["type"] == "radio" or layer["type"] in RADIO_PARTS or layer["type"] in dict(RADIO_SCREENS)
                    for scr in clean_screens(project) for layer in scr["layers"])
        # (the App — the weather from the phone — takes Wi-Fi's place even with its switch on: write_sketch, wx_roles)
        if air and not upd and (wx_roles(project, radio=radio)[0] or not (clean_functions(project)["wifi"]["on"] or radio)):
            raise RuntimeError("This project has Wi-Fi off: the watch would stop listening — Load it by USB")
        run_loads(load_commands("/dev/null" if air else port, board, orientation_of(project))[:1 if air else 2], port, on, pieces_wrong,
                  "Too much for this board's memory: take out some clock styles, weather widgets or apps")
        if air:
            with live.pause():  # (Live over Wi-Fi lets go of the watch while its firmware comes; after — the new map)
                ota_steps(port, load_commands("/dev/null", board, orientation_of(project))[0], t0)
            return
        if updater_in(project):  # (Update mode: the updater into the other slot, when it isn't there yet)
            job_set(step="Update mode", progress=96)
            try:
                updater_install(port, project, job_log)
            except Exception as e:  # noqa: BLE001 — the firmware is on the board; only Update mode is missing
                job_log(f"Update mode: the updater not written ({e})")
        if any(layer["type"] == "music" for scr in clean_screens(project) for layer in scr["layers"] if not layer["hidden"]):
            job_set(step="Music", progress=97)
            try:
                board_music(port, job_log, passport(project.get("board")))
            except Exception as e:  # noqa: BLE001 — the firmware is on the board; only the music is missing
                job_log(f"Music: not written ({e})")
        time_step(port)
        job_set(state="done", step=f"On the board in {time.time() - t0:.0f} s", progress=100)
    except Exception as e:  # noqa: BLE001 — anything goes to the page
        load_failed(e)


# ---------- Whole screens: a piece of development/ that is a firmware of its own (screens.py) ----------
def screen_piece(pid):
    p = all_pieces().get(str(pid))
    if not p or p["form"] != "screen":
        raise LookupError("no such screen")
    return p


def screen_ways(p, board):
    """The ways up its board may stand, as variants(): all of them — or, when its passport names one, that one and the same
    upside down."""
    ways = variants(passport(board))
    own_way = next((v["engine"] for w, v in ways if w and w == p["way"]), None)
    return [(w, v) for w, v in ways if own_way in (None, v["engine"])]


def screen_way(p, board, way=None):
    """Which way up its board stands: asked for, its passport's "way", the board's own (None — one way only)."""
    ways = [w for w, _ in screen_ways(p, board)]
    return next((w for w in (way, p["way"], orientation_of({"board": board})) if w in ways), ways[0])


def page_way(board, way):
    """The way whose picture on the page is this one's too: upside down looks the same there, so one engine serves both."""
    return next(w for w, v in variants(passport(board)) if v["engine"] == variant(board, way)["engine"])


def screen_place(board, way):
    return board + (f"-{way}" if way else "")


def screen_page(p, board, way):
    """The page's engine of a whole screen, as it is now → {"js": its address ("" — there is none), "error", "can"}: the one
    the release brought while it is this piece's, else built here — a few seconds."""
    way = page_way(board, way)
    place, env = screen_place(board, way), empp_env()
    came, home = os.path.join(WEB, "build/screens", p["id"], place), os.path.join(BUILD, "screens", p["id"], place)
    if screens.fresh(came, p):
        return {"js": f"/build/screens/{p['id']}/{place}/{screens.told(came)['js']}", "error": "", "can": bool(env)}
    if env and not p["error"]:
        made = screens.page(p, variant(board, way), home, ROOT, PY, env)
    else:  # (no Emscripten: the picture and the board itself; its passport can't be read now: what it was before that)
        was, made = screens.told(home), {"js": "", "error": p["error"]}
        if screens.fresh(home, p):
            made = was
        elif p["error"] and os.path.exists(os.path.join(home, was.get("js") or "-")):
            made["js"] = was["js"]
    return {"js": f"/screens/{p['id']}/{place}/{made['js']}" if made.get("js") else "", "error": made["error"], "can": bool(env)}


def ship_screens(only=()):
    """The page's engines of the whole screens that go with PopkaStudio — for each board they are for, every way up — into
    web/build/screens (--build, in the public copy): who has no Emscripten sees them alive too."""
    at = os.path.join(WEB, "build/screens")
    shutil.rmtree(at, ignore_errors=True)
    for p in all_pieces().values():
        if p["form"] != "screen" or p["folder"] != os.path.join(ROOT, "development", p["id"]):
            continue
        for b in BOARDS:
            for way in dict.fromkeys(page_way(b["id"], w) for w, _ in screen_ways(p, b["id"])) if pieces.fits(p, b["id"]) and (not only or b["id"] in only) else []:
                place = screen_place(b["id"], way)
                made = screen_page(p, b["id"], way)
                if made["error"]:
                    raise RuntimeError(f"development/{p['id']}: {made['error']}")
                home, to = os.path.join(BUILD, "screens", p["id"], place), os.path.join(at, p["id"], place)
                os.makedirs(to)
                told = screens.told(home)
                for n in (told["js"], told["js"][:-3] + ".wasm"):
                    shutil.copyfile(os.path.join(home, n), os.path.join(to, n))
                with open(os.path.join(to, "screen.json"), "w", encoding="utf-8") as f:
                    json.dump({k: told[k] for k in ("stamp", "js", "error")}, f)
                print(f"  {p['name']} for {b['short']}{f' ({way})' if way else ''}: built", flush=True)


def screen_files(p):
    """Its files as its page lists them: the main one, the rest of its code, its passport, what else there is → [{"name",
    "at": when it was changed}]. Not its picture: the page makes that."""
    def order(n):
        return n != p["main"], not n.endswith((".cpp", ".c", ".cc", *pieces.HEADERS)), n != pieces.PASSPORT, n.lower()
    out = []
    for n in sorted((n for n in pieces.files_of(p["folder"]) if n not in pieces.PICTURES), key=order)[:200]:
        with contextlib.suppress(OSError):
            out.append({"name": n, "at": os.path.getmtime(os.path.join(p["folder"], *n.split("/")))})
    return out


def screen_size(p, board, way, log=None):
    """How big its firmware is: {"bytes", "share": % of the room a program has on this board} ({} — never built here). Kept
    beside what was built; log — the compiler's words of a build just made."""
    path = os.path.join(BUILD, "screens", p["id"], screen_place(board, way), "size.json")
    m = log and re.search(r"Sketch uses (\d+) bytes \((\d+)%\)", log)
    try:
        if m:
            os.makedirs(os.path.dirname(path), exist_ok=True)
            with open(path, "w", encoding="utf-8") as f:
                json.dump({"bytes": int(m.group(1)), "share": int(m.group(2))}, f)
        with open(path, encoding="utf-8") as f:
            return json.load(f)
    except (OSError, ValueError):
        return {}


def screen_info(p, board, way, engine=True):
    """A whole screen for its page (js/whole.js): which board and way up, its files, its engine as it is now (engine — built
    first if it changed; without — at once, only what is there)."""
    v = variant(board, way)
    return {"id": p["id"], "stamp": p["stamp"], "board": board, "way": way or "", "page_way": page_way(board, way) or "",
            "opens": page_way(board, screen_way(p, board)) or "",  # (the way up it opens in, not asked for another)
            "ways": {k: "Wide" if w["w"] > w["h"] else "Tall" for k, w in screen_ways(p, board) if k and k == page_way(board, k)},
            "w": v["w"], "h": v["h"], "files": screen_files(p), "size": screen_size(p, board, way), "can": bool(empp_env()),
            **(screen_page(p, board, way) if engine else {"error": p["error"]})}


def screen_commands(p, board, way, port, at=None):
    """Its sketch for this board written down → arduino-cli's compile and upload of it. at — another folder to build in."""
    v, at = variant(board, way), at or os.path.join(BUILD, "screens", p["id"], screen_place(board, way))
    sk = screens.sketch(p, os.path.join(at, "board"), pieces.fit(p, min(v["w"], v["h"])), v.get("px") == "le", ROOT, PY,
                        {"board": board, "fw": VERSION, "loaded": time.strftime("%Y-%m-%dT%H:%M"), "tz": resolve_tz("Auto")})
    return load_commands(port, board, way, sk, os.path.join(at, "arduino"))


def screen_job(p, board, way, port):
    """Load of a whole screen: in place of what the board had; a Load of any project brings that back."""
    t0 = time.time()
    with live.pause():
        try:
            job_set(step="Preparing the firmware", progress=2)
            if p["error"]:
                raise RuntimeError(p["error"])
            if port.startswith("wifi:"):
                raise RuntimeError("A whole screen loads only by USB")
            commands = screen_commands(p, board, way, port)
            job_set(step="Compiling", progress=8)
            run_loads(commands, port, board_there(port, board, p["name"]), screens.blame, "Too much for this board's memory")
            with job_lock:
                screen_size(p, board, way, "\n".join(job["log"]))
            time_step(port)
            job_set(state="done", step=f"On the board in {time.time() - t0:.0f} s", progress=100)
        except Exception as e:  # noqa: BLE001 — anything goes to the page
            load_failed(e)
    boards.ask_again(port)  # (who it is now)


def check_piece(pid, only=()):
    """studio.py --piece NAME [BOARD… | all]: a piece of development/ checked without the window, as the page and a Load do it —
    for who writes it in another editor or with an AI assistant, for one sent to GitHub: its passport, the page's build, its
    firmware. Without boards named — the first one it is for. → 0 — all is well, 1 — not."""
    p = all_pieces().get(pid)
    if not p:
        print(f"No {pid} among the pieces: {', '.join(all_pieces()) or 'there are none'}")
        return 1
    print(f"{p['name']} — {os.path.relpath(p['folder'], ROOT) if p['folder'].startswith(ROOT + os.sep) else p['folder']}, {p['form']}, {p['stage']}", flush=True)
    if p["error"]:
        print(f"  {p['error']}")
        return 1
    project = None
    if p["form"] == "project":
        try:
            project = read_project(p["of"]) if p["of"] else json.load(open(os.path.join(p["folder"], pieces.PROJECT), encoding="utf-8"))
            on = [project.get("board") or "amoled175"]
        except (OSError, ValueError, AttributeError, TypeError):
            print(f"  there is no project {p['of'] or pieces.PROJECT}")
            return 1
    else:
        on = [b["id"] for b in BOARDS if pieces.fits(p, b["id"])]
        on = [b for b in only if b in on] if only and "all" not in only else on if only else on[:1]
    if not on or not all(known_board(b) for b in on):
        print(f"  it is for none of these boards: {', '.join(only or on)}")
        return 1
    bad = 0

    def told(what, t, error, more=""):
        nonlocal bad
        bad += bool(error)
        print(f"  {what}: {error or 'ok'}{more and not error and ' — ' + more or ''} ({time.time() - t:.0f} s)", flush=True)

    for board in on:
        name, ways = passport(board)["short"], list(dict.fromkeys(page_way(board, w) for w, _ in (screen_ways(p, board) if p["form"] == "screen" else variants(passport(board)))))
        one = screen_way(p, board) if p["form"] == "screen" else orientation_of(project or {"board": board})
        for way in (ways if "all" in only else [one]) if empp_env() and p["form"] != "project" else []:
            t, v = time.time(), variant(board, way)
            if p["form"] == "screen":
                error = screen_page(p, board, way)["error"]
            else:
                ENGINES.setdefault(v["engine"], v)
                with contextlib.redirect_stdout(io.StringIO()):
                    ensure_engine(v["engine"])
                made = engine_made(engine_served(v["engine"]))
                error = made.get("bad", {}).get(pid, {}).get("error", "") or ("" if made.get("pieces", {}).get(pid) == p["stamp"] else "the page did not build")
            told(f"the page, {name}{f' {way}' if way else ''}", t, error)
        t, log = time.time(), ""
        # (in a folder of its own: a Load may be building beside, from the window)
        at = os.path.join(BUILD, "check", (pid + "-" if p["form"] == "screen" else "") + screen_place(board, one))
        try:
            with pieces.alone(at):
                if p["form"] == "screen":
                    cmd, blame = screen_commands(p, board, one, "/dev/null", at)[0], screens.blame
                else:
                    q = project or default_project(board, one)
                    if not project:
                        q["screens"][0]["layers"] = [{**new_layer("piece", 1), "piece": pid}]
                    with contextlib.redirect_stdout(io.StringIO()):
                        write_sketch(q, os.path.join(at, "PopkaWatch"))
                    cmd, blame = load_commands("/dev/null", board, one, os.path.join(at, "PopkaWatch"), os.path.join(at, "arduino"))[0], pieces_wrong
                r = subprocess.run(cmd, cwd=ROOT, env=cli_env(), stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors="replace")
            log, error = r.stdout, "" if not r.returncode else blame(r.stdout) or r.stdout.strip()[-1500:]
        except (OSError, RuntimeError) as e:
            error = str(e)
        size = re.search(r"Sketch uses (\d+) bytes \((\d+)%\)", log)
        if p["form"] == "screen":
            screen_size(p, board, one, log)
        told(f"the firmware, {name}", t, error, size and f"{int(size.group(1)) / 1e6:.1f} MB, {size.group(2)} % of the room for it" or "")
    return int(bad > 0)


# ---------- The projects: a file each in projects/, its id — the file's name; every save gets the next revision ----------
# Two windows on the same project (the app's browser and Chrome, say) would overwrite each other. A save says which
# revision it was made from; an older one is refused with the current project, and every window checks the revision
# every couple of seconds and takes the newer project — so the last change wins and nothing is lost silently.
# Next to a project — its picture (id.png: the watch face, made by the page) for the start window; a deleted project
# goes to projects/.trash.
PROJECT_ID = re.compile(r"[a-z0-9][a-z0-9-]{0,47}")
project_lock = threading.Lock()


def project_path(pid, ext=".json"):
    if not PROJECT_ID.fullmatch(pid or ""):
        raise ValueError("no such project")
    return os.path.join(PROJECTS, pid + ext)


def read_project(pid="main"):
    """The project (None — there is none)."""
    path = project_path(pid)
    if not os.path.exists(path):
        return None
    with open(path, encoding="utf-8") as f:
        data = json.load(f)
    data.setdefault("rev", 0)
    return migrate(data)


def write_project(pid, data):
    os.makedirs(PROJECTS, exist_ok=True)
    tmp = os.path.join(PROJECTS, f".{pid}.json")
    with open(tmp, "w", encoding="utf-8") as f:
        json.dump(data, f, indent=1, ensure_ascii=False)
    os.replace(tmp, project_path(pid))


def save_project(data, pid="main"):
    """data["rev"] — the revision the window had; -> (True, new rev) or (False, the current project)."""
    with project_lock:
        cur = read_project(pid)
        if cur is None:
            raise ValueError("no such project")
        if "rev" in data and data["rev"] != cur["rev"]:  # (a page from before revisions has none: it just saves)
            return False, cur
        for k in ("fixed", "name"):  # (a fixed project's own: the page can't change or drop them)
            if cur.get("fixed") and k in cur:
                data[k] = cur[k]
        data["rev"] = cur["rev"] + 1
        write_project(pid, data)
        return True, data["rev"]


def project_name(pid, data):
    return str(data.get("name") or pid.replace("-", " ").capitalize())


def list_projects():
    """All projects, the last edited first: id, name, board, when edited and when its picture was made (0 — none)."""
    out = []
    for path in glob.glob(os.path.join(PROJECTS, "*.json")):
        pid = os.path.basename(path)[:-5]
        if not PROJECT_ID.fullmatch(pid):
            continue
        try:
            with open(path, encoding="utf-8") as f:
                data = json.load(f)
        except (OSError, ValueError):
            continue
        thumb = project_path(pid, ".png")
        out.append({"id": pid, "name": project_name(pid, data), "board": data.get("board", "amoled175"),
                    "orientation": orientation_of(data), **({"kind": "popkawatch"} if popkawatch(data) else {}),
                    # a copy from the YouTube tab (youtube_use): opened from its card there, not listed under Boards
                    **({"yt": True} if str(data.get("from") or "").startswith("youtube/") else {}),
                    **({"fixed": True} if data.get("fixed") else {}),  # (kept for good: no rename, no delete — PopkaMaps)
                    "edited": os.path.getmtime(path), "thumb": os.path.getmtime(thumb) if os.path.exists(thumb) else 0})
    return sorted(out, key=lambda p: -p["edited"])


def popkawatch(project):
    """A PopkaWatch project (2 Dec 2026): the watch worn on the wrist, on its battery — a kind of project of its own, made
    on a board whose passport has "popkawatch" (the 2.06). Its way up is one of the passport's "popkawatch" ways or the
    one each of them turns to ("turned": the same way, 180°)."""
    return (project or {}).get("kind") == "popkawatch" and bool(passport(project.get("board")).get("popkawatch"))


def updater_in(project):
    """Does this project's firmware go into Update mode (updmode.h; docs/updater.md): a PopkaWatch project (no Wi-Fi of
    its own) on a board whose passport says "updater" — the updater in the other app slot loads it over Wi-Fi."""
    return popkawatch(project) and bool(passport(project.get("board")).get("updater"))


def popkawatch_ways(board):
    """The ways up a PopkaWatch project of this board can be: the ones it is made in and the ones they turn to."""
    ways = (passport(board).get("popkawatch") or {}).get("ways") or {}
    return [w for k, v in ways.items() for w in (k, v.get("turned")) if w]


def new_project(board, name="", way=None, kind=None):
    """A new project for the board: HaloWatch's watch face, under the name given (none — Project 1, 2, …) -> its id:
    the name in small Latin letters and dashes (none of them — project-N), made unique."""
    with project_lock:
        have = list_projects()
        names, ids = {p["name"] for p in have}, {p["id"] for p in have}
        name = " ".join(str(name).split())[:40]
        if not name:
            n = 1
            while f"Project {n}" in names:
                n += 1
            name = f"Project {n}"
        base = re.sub(r"[^a-z0-9]+", "-", name.lower()).strip("-")[:40].strip("-") or "project"
        pid, n = base, 2
        while pid in ids or os.path.exists(project_path(pid)):
            pid, n = f"{base}-{n}", n + 1
        watch = kind == "popkawatch" and bool(popkawatch_ways(board))
        if watch and way not in popkawatch_ways(board):  # (made Vertical or Horizontal: none given — the first)
            way = popkawatch_ways(board)[0]
        write_project(pid, {**default_project(board, way), **({"kind": "popkawatch"} if watch else {}), "name": name, "rev": 0})
        return pid


def rename_project(pid, name):
    with project_lock:
        data = read_project(pid)
        if data is None:
            raise ValueError("no such project")
        if data.get("fixed"):
            raise PermissionError("This project can't be renamed")
        data["name"] = " ".join(str(name).split())[:40] or project_name(pid, {})
        data["rev"] += 1
        write_project(pid, data)


def delete_project(pid):
    """Not gone: to projects/.trash (with its picture), under the time it went there. A fixed one stays (PermissionError)."""
    with project_lock:
        if (read_project(pid) or {}).get("fixed"):
            raise PermissionError("This project can't be deleted")
        trash = os.path.join(PROJECTS, ".trash")
        os.makedirs(trash, exist_ok=True)
        stamp = time.strftime("%Y%m%d-%H%M%S")
        for ext in (".json", ".png"):
            if os.path.exists(project_path(pid, ext)):
                os.replace(project_path(pid, ext), os.path.join(trash, f"{pid}-{stamp}{ext}"))


# ---------- YouTube projects ----------
# PopaSpinka's ready projects from the videos (the start window's YouTube tab; web/mockups/start-youtube.html variant 1,
# 4 Dec 2026): studio/youtube/<id>/ — project.json (the project as the studio saved it), info.json (what the card says)
# and screen.png (its watch face, the project's own picture); cover.jpg / .png / .webp — the video's own cover, if any.
# They go to the public copy with the studio (demo-* stay here: release_popkastudio.py). A click makes the user's own
# copy in projects/ ("from": "youtube/<id>") and opens it — the copy made before, if it is still there. How to add one —
# docs/youtube-projects.md, tools/youtube_project.py.
YOUTUBE = os.path.join(HERE, "youtube")
YT_COVERS = (".jpg", ".png", ".webp")


def youtube_file(yid, name):
    if not PROJECT_ID.fullmatch(yid or ""):
        raise ValueError("no such project")
    return os.path.join(YOUTUBE, yid, name)


def youtube_cover(yid):
    return next((youtube_file(yid, "cover" + e) for e in YT_COVERS if os.path.exists(youtube_file(yid, "cover" + e))), None)


def youtube_list():
    """The ready projects, the newest video first; one whose board this copy does not have is left out."""
    def link(u):  # (only a web link goes to the page)
        return u if isinstance(u, str) and re.match(r"https?://", u) else ""
    out = []
    for path in glob.glob(os.path.join(YOUTUBE, "*", "info.json")):
        yid = os.path.basename(os.path.dirname(path))
        try:
            with open(path, encoding="utf-8") as f:
                info = json.load(f)
            with open(youtube_file(yid, "project.json"), encoding="utf-8") as f:
                project = json.load(f)
        except (OSError, ValueError):
            continue
        board = project.get("board", "amoled175")
        if not any(b["id"] == board and not b.get("soon") for b in BOARDS):
            continue
        screen, cover = youtube_file(yid, "screen.png"), youtube_cover(yid)
        out.append({"id": yid, "title": str(info.get("title") or yid), "tagline": str(info.get("tagline") or ""),
                    "board": board, "orientation": orientation_of(project),
                    # (one project built for several boards: the same "group" — one card, the board picked on its page)
                    "group": str(info.get("group") or ""),
                    "video": str(info.get("video") or ""), "length": str(info.get("length") or ""),
                    "date": str(info.get("date") or ""), "color": str(info.get("color") or ""),
                    "has": [str(h) for h in info.get("has") or []], "demo": bool(info.get("demo")),
                    # the project page's steps: the board's shop, the 3D models (no link yet — "soon"), the iPhone app
                    "buy": link(info.get("buy")), "app": bool(info.get("app")),
                    "models": [{"name": str(m.get("name") or "3D model"), "url": link(m.get("url")), "note": str(m.get("note") or "")}
                               for m in info.get("models") or [] if isinstance(m, dict)],
                    # what else to buy with the board (step 1): a name, the shop's link, which one to pick
                    "more": [{"name": str(m.get("name") or "Part"), "url": link(m.get("url")), "note": str(m.get("note") or "")}
                             for m in info.get("more") or [] if isinstance(m, dict) and link(m.get("url"))],
                    "screen": os.path.getmtime(screen) if os.path.exists(screen) else 0,
                    "cover": os.path.getmtime(cover) if cover else 0})
    return sorted(out, key=lambda p: (p["date"], p["id"]), reverse=True)


def youtube_catch_up(pid):
    """A copy made before its ready project grew (12 Dec 2026, the user's word: a copy has everything its firmware
    offers — a copy made with 3.2 had no Timer): the ready project's screens the copy has never seen are added, with the
    cards and buttons that open them on the copy's own screens. "ytseen" — the ready screens the copy has had, so one
    the user removed is not brought back (an older copy without it: what it has now). The caller holds project_lock;
    -> True if the copy changed."""
    copy = read_project(pid)
    src = (copy or {}).get("from") or ""
    if not src.startswith("youtube/"):
        return False
    try:
        with open(youtube_file(src[8:], "project.json"), encoding="utf-8") as f:
            ready = json.load(f)
    except (OSError, ValueError):
        return False
    have = {s["id"]: s for s in copy["screens"]}
    seen = set(copy.get("ytseen") or have)
    new = [s for s in ready["screens"] if s["id"] not in seen and s["id"] not in have]
    for s in new:  # (the screen as the ready project has it)
        copy["screens"].append(json.loads(json.dumps(s)))
        have[s["id"]] = copy["screens"][-1]
    added = {s["id"] for s in new}
    for rs in ready["screens"]:  # (what opens a new screen, on a screen the copy had: its card, after the one before it)
        cs = have.get(rs["id"])
        if not cs or rs["id"] in added:
            continue
        for i, l in enumerate(rs["layers"]):
            to = (l.get("tap") or {}).get("to")
            if to not in added or any((q.get("tap") or {}).get("to") == to for q in cs["layers"]):
                continue
            layer = json.loads(json.dumps(l))
            ids = {q["id"] for q in cs["layers"]}
            if layer["id"] in ids:
                n = 2
                while f"{layer['type']}{n}" in ids:
                    n += 1
                layer["id"] = f"{layer['type']}{n}"
            prev = [q["id"] for q in rs["layers"][:i]]
            at = max((k + 1 for k, q in enumerate(cs["layers"]) if q["id"] in prev), default=None)
            if at is None:  # (after its kind's last one — a card after the cards — else where the ready one has it)
                at = max((k + 1 for k, q in enumerate(cs["layers"]) if q["type"] == layer["type"]), default=min(i, len(cs["layers"])))
            cs["layers"].insert(at, layer)
    grown = youtube_catch_up_shade(copy, ready)
    known = [s["id"] for s in ready["screens"]]
    if not new and not grown and set(known) <= set(copy.get("ytseen") or []):
        return False
    copy["ytseen"] = sorted(seen | set(known))
    if new or grown:
        copy["rev"] = copy.get("rev", 0) + 1
    write_project(pid, copy)
    return bool(new or grown)


def youtube_catch_up_shade(copy, ready):
    """The Quick settings of a copy made before its ready project's grew (13 Dec 2026: a 3.2 copy had only the
    brightness slider, the ready one also Vacuum and the Lock · Theme · Studio buttons): the ready shade's items the copy
    has never had are added. "ytqs" — the items the copy has had (a button by what it does), so one the user removed is
    not brought back; a copy without it has had none. A shade with nothing of the user's own takes the ready layout
    whole (its places fit together), else the new items go in at the ready places. -> True if the copy changed."""
    key = lambda q: q.get("k", "") + (":" + str(q.get("tap") or "") if q.get("k") == "b" else "")
    shade = lambda project: next((l for s in project["screens"] for l in s["layers"] if l.get("type") == "shade"), None)
    mine, theirs = shade(copy), shade(ready)
    if not mine or not theirs:
        return False
    have = [key(q) for q in mine.get("items") or []]
    want = [key(q) for q in theirs.get("items") or []]
    seen = set(copy.get("ytqs") or [])
    add = [q for q in theirs.get("items") or [] if key(q) not in seen and key(q) not in have]
    copy["ytqs"] = sorted(seen | set(have) | set(want))
    if not add:
        return False
    if set(have) <= set(want):
        mine["items"] = [json.loads(json.dumps(q)) for q in theirs["items"] if key(q) in have or q in add]
    else:
        mine["items"] = (mine.get("items") or []) + [json.loads(json.dumps(q)) for q in add]
    return True


def free_name(title, have):
    """A name and an id no project of these has: "Tea", "Tea 2" — tea, tea-2 (inside project_lock)."""
    names, ids = {p["name"] for p in have}, {p["id"] for p in have}
    name, n = title, 2
    while name in names:
        name, n = f"{title} {n}", n + 1
    base = re.sub(r"[^a-z0-9]+", "-", name.lower()).strip("-")[:40].strip("-") or "project"
    pid, n = base, 2
    while pid in ids or os.path.exists(project_path(pid)):
        pid, n = f"{base}-{n}", n + 1
    return name, pid


def piece_use(p):
    """A ready project of development/<name>/ opened -> (the project's id, made now): its author's — the project itself
    (piece.json "project": its id here); project.json — one's own copy, as a YouTube one's: the original is nobody's to change."""
    if p["error"]:
        raise ValueError(f"{p['name']}: {p['error']}")
    if p["of"]:
        if read_project(p["of"]) is None:
            raise LookupError(f"no project {p['of']} here")
        return p["of"], False
    with open(os.path.join(p["folder"], pieces.PROJECT), encoding="utf-8") as f:
        project = json.load(f)
    if not isinstance(project, dict) or not isinstance(project.get("screens"), list) or not known_board(project.get("board") or "amoled175"):
        raise ValueError(f"{p['name']}: {pieces.PROJECT} is not a project of PopkaStudio")
    src = "development/" + p["id"]
    with project_lock:
        have = list_projects()
        for q in have:  # (the last edited first)
            if (read_project(q["id"]) or {}).get("from") == src:
                return q["id"], False
        name, pid = free_name(p["name"], have)
        write_project(pid, {**{k: v for k, v in project.items() if k not in ("fixed", "target")}, "name": name, "rev": 0, "from": src})
        if p["picture"].endswith(".png"):
            shutil.copyfile(os.path.join(p["folder"], p["picture"]), project_path(pid, ".png"))
        return pid, True


def youtube_use(yid):
    """The user's own copy of a ready project -> (its id, made now): the copy made before if there is one (the last
    edited), else a new project under the card's title, with the card's picture until the page makes its own."""
    src = "youtube/" + yid
    with open(youtube_file(yid, "project.json"), encoding="utf-8") as f:
        project = json.load(f)
    with open(youtube_file(yid, "info.json"), encoding="utf-8") as f:
        title = " ".join(str(json.load(f).get("title") or yid).split())[:40]
    with project_lock:
        have = list_projects()
        for p in have:  # (the last edited first)
            if (read_project(p["id"]) or {}).get("from") == src:
                youtube_catch_up(p["id"])
                return p["id"], False
        name, pid = free_name(title, have)
        write_project(pid, {**project, "name": name, "rev": 0, "from": src, "ytseen": [s["id"] for s in project["screens"]],
                               "ytqs": sorted(q.get("k", "") + (":" + str(q.get("tap") or "") if q.get("k") == "b" else "") for s in project["screens"] for l in s["layers"] if l.get("type") == "shade" for q in l.get("items") or [])})
        if os.path.exists(youtube_file(yid, "screen.png")):
            shutil.copyfile(youtube_file(yid, "screen.png"), project_path(pid, ".png"))
        return pid, True


# ---------- HTTP ----------
TYPES = {".html": "text/html; charset=utf-8", ".js": "text/javascript; charset=utf-8", ".css": "text/css",
         ".wasm": "application/wasm", ".json": "application/json", ".svg": "image/svg+xml", ".png": "image/png",
         ".ttf": "font/ttf", ".woff2": "font/woff2", ".webp": "image/webp"}


class Handler(http.server.BaseHTTPRequestHandler):
    def log_message(self, fmt, *args):
        if self.path.startswith("/api/") and not self.path.startswith(("/api/job", "/api/pieces", "/api/screen")):  # (asked every moment)
            sys.stderr.write("  " + fmt % args + "\n")

    def send(self, code, body, ctype="application/json"):
        if isinstance(body, (dict, list)):
            body = json.dumps(body).encode()
        elif isinstance(body, str):
            body = body.encode()
        self.send_response(code)
        self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        self.wfile.write(body)

    def body(self):
        n = int(self.headers.get("Content-Length") or 0)
        return json.loads(self.rfile.read(n) or b"{}")

    def allowed(self):
        """Only this computer's own page: the Host must be ours (a site renamed to 127.0.0.1 — DNS rebinding — is not),
        and a request a page sends must come from our page (any site open in the browser could send one: CSRF)."""
        ours = {f"localhost:{PORT}", f"127.0.0.1:{PORT}"}
        if self.headers.get("Host", "") not in ours:
            return False
        origin = self.headers.get("Origin")
        if origin is not None and origin not in {"http://" + h for h in ours}:
            return False
        return self.headers.get("Sec-Fetch-Site", "same-origin") in ("same-origin", "none")

    def do_GET(self):
        if not self.allowed():
            return self.send(403, {"error": "forbidden"})
        url = urllib.parse.urlparse(self.path)
        q = urllib.parse.parse_qs(url.query)
        pid = q.get("p", ["main"])[0]
        if url.path in ("/api/project", "/api/project/rev", "/api/thumb"):
            try:
                if url.path == "/api/thumb":
                    if not os.path.exists(project_path(pid, ".png")):
                        return self.send(404, {"error": "no picture"})
                    with open(project_path(pid, ".png"), "rb") as f:
                        return self.send(200, f.read(), "image/png")
                if url.path == "/api/project":  # (a YouTube copy: what its ready project has grown since — youtube_catch_up)
                    with project_lock:
                        youtube_catch_up(pid)
                data = read_project(pid)
            except (OSError, json.JSONDecodeError) as e:  # (there, but unreadable: not "deleted")
                return self.send(500, {"error": f"The project can't be read: {e}"})
            except ValueError:
                data = None
            if data is None:
                return self.send(404, {"error": "no such project"})
            return self.send(200, data if url.path == "/api/project" else {"rev": data["rev"]})
        if url.path == "/api/projects":
            return self.send(200, {"projects": list_projects()})
        if url.path == "/api/youtube":
            return self.send(200, {"projects": youtube_list()})
        if url.path == "/api/youtube/project":  # ?p= the ready project as it is in studio/youtube/ (a copy's palette offers its kit)
            try:
                with open(youtube_file(pid, "project.json"), encoding="utf-8") as f:
                    return self.send(200, json.load(f))
            except (ValueError, OSError):
                return self.send(404, {"error": "no such project"})
        if url.path == "/api/youtube/pic":  # ?p= the ready project, ?f=screen (its watch face) or cover (the video's)
            try:
                path = youtube_cover(pid) if q.get("f") == ["cover"] else youtube_file(pid, "screen.png")
            except ValueError:
                path = None
            if not path or not os.path.exists(path):
                return self.send(404, {"error": "no picture"})
            with open(path, "rb") as f:
                return self.send(200, f.read(), TYPES.get(os.path.splitext(path)[1], "image/jpeg"))
        if url.path == "/api/default":
            board = (q.get("board") or ["amoled175"])[0]
            if not known_board(board):
                return self.send(400, {"error": "no such board"})
            return self.send(200, default_project(board, (q.get("orientation") or [None])[0]))
        if url.path == "/api/pieces":  # what is in development/, the person's own and the ones that came (js/pieces.js)
            return self.send(200, pieces_info())
        if url.path == "/api/pieces/pic":  # ?id= — its picture
            p = all_pieces().get((q.get("id") or [""])[0])
            if not p or not p["picture"]:
                return self.send(404, {"error": "no picture"})
            with open(os.path.join(p["folder"], p["picture"]), "rb") as f:
                return self.send(200, f.read(), TYPES.get(os.path.splitext(p["picture"])[1], "image/jpeg"))
        if url.path == "/api/screen":  # ?id=&board=&way= — a whole screen for its page: its engine is built first if it changed
            # (look=1 — at once: what it is now, no engine)
            try:
                p, board = screen_piece((q.get("id") or [""])[0]), (q.get("board") or [""])[0]
                if not known_board(board) or not pieces.fits(p, board):
                    return self.send(404, {"error": "not for this board"})
                return self.send(200, screen_info(p, board, screen_way(p, board, (q.get("way") or [None])[0]), not q.get("look")))
            except LookupError as e:
                return self.send(404, {"error": str(e)})
            except (OSError, RuntimeError) as e:  # (a full disk, Halo itself does not build)
                return self.send(500, {"error": str(e)})
        if url.path == "/api/wifi":
            return self.send(200, wifi_info())
        if url.path == "/api/geo":  # ?q= a city or a US ZIP
            try:
                return self.send(200, {"results": geo_search(q.get("q", [""])[0])})
            except Exception as e:  # noqa: BLE001 — no internet
                return self.send(502, {"error": "No internet", "detail": str(e)[:200]})
        if url.path == "/api/about":
            return self.send(200, {"version": current_version(), "build": STARTED_AT, "head": git_head()})
        if url.path == "/api/update":  # what's newer on GitHub (?now=1 — ask it now); ?status=1 — how the update goes
            if q.get("status"):
                with upd_lock:
                    return self.send(200, {k: v for k, v in upd.items() if k != "log"} | {"log": upd["log"][-12:]})
            return self.send(200, update_info(bool(q.get("now"))))
        if url.path == "/api/boards":
            return self.send(200, {"boards": BOARDS, "ports": boards.status() + wifiwatch.status()})
        if url.path == "/api/live":
            return self.send(200, live.status())
        if url.path == "/api/shades":  # ?board= — its saved presets and the repository's built-in ones
            board = (q.get("board") or [""])[0]
            return self.send(200, {"mine": [p for p in shades_load() if p.get("board") == board],
                                   "builtin": [p for p in shades_load(True) if p.get("board") == board]})
        if url.path == "/api/videos":
            # (card: what is on a board's card in this computer's reader — the clips can be written there with no board
            # at all; None — no such card here)
            folder = card_in_computer()
            card = sorted(n for n in os.listdir(folder) if n.lower().endswith(".p4v") and not n.startswith(".")) if folder else None
            return self.send(200, {"clips": [{k: c[k] for k in ("name", "title", "size", "seconds")} for c in clips()], "ffmpeg": bool(shutil.which("ffmpeg")),
                                   "card": card})
        if url.path == "/api/stream":
            return self.send(200, {**streamer.state(), "ffmpeg": bool(shutil.which("ffmpeg"))})
        if url.path == "/api/video/poster":
            try:
                folder = STREAM if q.get("stream") else VIDEOS
                c = clip_info(clip_path(q.get("name", [""])[0], folder))
                with open(os.path.join(folder, c["name"]), "rb") as f:
                    f.seek(c["poster"])
                    return self.send(200, f.read(c["poster_size"]), "image/jpeg")
            except (ValueError, OSError):
                return self.send(404, {"error": "no picture"})
        if url.path == "/api/job":
            start = int(q.get("from", ["0"])[0])
            with job_lock:
                return self.send(200, {**{k: v for k, v in job.items() if k != "log"},
                                       "log": job["log"][start:], "lines": len(job["log"])})
        # Files: the page, and the font for its own interface (tools/fonts — not in git)
        rel = url.path.lstrip("/") or "index.html"
        base = os.path.join(ROOT, "tools/fonts") if rel.startswith("fonts/") else WEB
        folder, _, name = rel.rpartition("/")
        if folder in ENGINES and name in ENGINE_FILES:  # (a board's engine: built first if it is old — engine_file)
            data = engine_file(folder, name, q.get("v", [""])[0], "start" in q)
            return self.send(200, data, TYPES.get(os.path.splitext(name)[1])) if data else self.send(404, {"error": "not found"})
        if rel.startswith("fonts/"):
            rel = rel[len("fonts/"):]
        if re.fullmatch(r"screens/[a-z0-9-]+/[a-z0-9-]+/screen-\d+\.(js|wasm)", rel):  # (a whole screen's, built here: screen_page)
            base = BUILD
        path = os.path.realpath(os.path.join(base, rel))
        if not path.startswith(os.path.realpath(base) + os.sep) or not os.path.isfile(path):
            return self.send(404, {"error": "not found"})
        with open(path, "rb") as f:
            self.send(200, f.read(), TYPES.get(os.path.splitext(path)[1], "application/octet-stream"))

    def do_POST(self):
        if not self.allowed():
            return self.send(403, {"error": "forbidden"})
        url = urllib.parse.urlparse(self.path)
        try:
            if url.path == "/api/video/add":  # the file itself is the body; ?name= its name on the computer
                n = int(self.headers.get("Content-Length") or 0)
                if not shutil.which("ffmpeg"):
                    self.rfile.read(n)
                    return self.send(409, {"error": "Needs ffmpeg: " + ("winget install ffmpeg" if WINDOWS else "brew install ffmpeg")})
                qa = urllib.parse.parse_qs(url.query)
                for_stream = qa.get("stream", [""])[0] == "1"  # (lighter, into videos/stream: the Stream switch)
                os.makedirs(STREAM if for_stream else VIDEOS, exist_ok=True)
                name = clip_name(qa.get("name", ["Video"])[0], STREAM if for_stream else VIDEOS)
                fd, tmp = tempfile.mkstemp(prefix="incoming-", dir=VIDEOS)
                left = n
                try:
                    with os.fdopen(fd, "wb") as f:
                        while left:
                            chunk = self.rfile.read(min(left, 1 << 20))
                            if not chunk:
                                break
                            f.write(chunk)
                            left -= len(chunk)
                finally:
                    if left:  # (the window was closed half way, the disk is full: no half a clip)
                        os.remove(tmp)
                if left:
                    return self.send(400, {"error": "The video didn't arrive whole"})
                with job_lock:
                    if job["state"] == "running":
                        os.remove(tmp)
                        return self.send(409, {"error": "Busy"})
                    job.update(id=job["id"] + 1, state="running", step="Starting", progress=0, log=[], kind="video", hint="", result="")
                threading.Thread(target=video_add_job, args=(tmp, name, for_stream), daemon=True).start()
                return self.send(200, {"name": name})
            data = self.body()
            if url.path == "/api/stream":  # {"on"} — the Stream switch; {"delete": name} — a clip out of videos/stream
                if data.get("delete"):
                    os.remove(clip_path(data["delete"], STREAM))
                elif data.get("on"):
                    try:
                        streamer.start()
                    except OSError as e:
                        return self.send(409, {"error": f"Port {streamer.port} is taken: {e.strerror}"})
                else:
                    streamer.stop()
                return self.send(200, streamer.state())
            if url.path == "/api/video/card":  # {"port"} — the names on the board's card
                names = card_list(data.get("port") or "") if data.get("port") else None
                return self.send(200, {"names": names})
            if url.path == "/api/video/send":  # {"name", "port"} — a clip onto the card (a job: /api/job)
                clip_path(data.get("name"))
                with job_lock:
                    if job["state"] == "running":
                        return self.send(409, {"error": "Busy"})
                    job.update(id=job["id"] + 1, state="running", step="Starting", progress=0, log=[], kind="video", hint="", result="")
                threading.Thread(target=video_send_job, args=(data["name"], data.get("port") or ""), daemon=True).start()
                return self.send(200, {"id": job["id"]})
            if url.path == "/api/video/delete":  # {"name", "port"} — forgets it here and, if it is there, on the card
                os.remove(clip_path(data.get("name")))
                if data.get("port"):
                    with contextlib.suppress(Exception), live.pause(), board_lock:
                        s = board_open(data["port"])
                        try:
                            time.sleep(0.3)
                            s.reset_input_buffer()
                            s.write(f"vdel {data['name']}\n".encode())
                            board_line(s, ("VDEL",), 15)
                        finally:
                            s.close()
                return self.send(200, {})
            if url.path == "/api/update":  # {"go": true} — update this copy (update_job; "aside" — without the user's own
                # changes that don't fit, they are kept); {"back": true, "projects"} — the version before; an installed one
                if not installed_copy():
                    return self.send(403, {"error": "This copy doesn't update itself", "command": update_command()})
                with job_lock:
                    if job["state"] == "running":
                        return self.send(409, {"error": "Busy"})
                with upd_lock:
                    if upd["state"] == "running":
                        return self.send(409, {"error": "Already updating"})
                    upd.update(state="running", pct=0, step="", log=[], error="", command="", to="", note="", mine=[], bad=[], kept="", back=bool(data.get("back")))
                threading.Thread(target=back_job if data.get("back") else update_job, daemon=True,
                                 args=(bool(data.get("projects") if data.get("back") else data.get("aside")),)).start()
                return self.send(200, {"ok": True})
            if url.path == "/api/restart":  # after an update: this program again (restart_soon)
                if not installed_copy():
                    return self.send(403, {"error": "This copy doesn't restart itself"})
                with job_lock:
                    if job["state"] == "running":
                        return self.send(409, {"error": "Busy"})
                self.send(200, {"ok": True})
                return restart_soon()
            if url.path == "/api/font":  # {"type", sizes…; "part": "icon" — its second font}
                rect = is_rect(data.get("board"), data.get("way"))  # (its side: a board's sides may differ)
                if data.get("type") == "mpart":  # (a part of the GPS map: its look, its size, which of its fonts)
                    try:
                        spec = map_part_font(data.get("part"), data.get("look"), min(max(float(data.get("scale", 1)), 0.2), 3), int(data.get("n", 0)), rect)
                    except (TypeError, ValueError):
                        spec = None
                    if not spec:
                        return self.send(400, {"error": "no font"})
                    return self.send(200, cached(("font", spec), lambda: font_blob(spec)), "application/octet-stream")
                layer, part = clean_layer(data | ({"part": data["vpart"]} if data.get("type") in ("vpart", "tpart", "wface") and data.get("vpart") else {})), data.get("part")
                if layer and layer["type"] in ("vpart", "tpart", "wface") and part not in ("icon", "font3", "font4"):
                    part = None  # (its "part" is which part of Vacuum, Timer or a watch face it is, not which of its fonts)
                if layer and layer["type"] in ("vpart", "tpart") and isinstance(data.get("fscale"), (int, float)):
                    layer["fscale"] = min(max(float(data["fscale"]), 0.1), 9)  # (its size × its block's)
                spec = (talk_font(part, layer["tk_qsize"], layer["tk_asize"]) if layer and layer["type"] == "talk" and part in TALK_PARTS
                        else font2_spec(layer, rect) if part == "icon" else more_fonts(layer, rect)[int(part[4]) - 3]
                        if part in ("font3", "font4") else font_spec(layer, rect))
                if not spec:
                    return self.send(400, {"error": "no font"})
                return self.send(200, cached(("font", spec), lambda: font_blob(spec)), "application/octet-stream")
            if url.path == "/api/icons":  # {"type": the layer's kind, "scale"; the info line: "size", "format"}
                iset = icon_set(clean_layer({k: data[k] for k in ("type", "scale", "size", "format", "look") if k in data}
                                            | {"type": data.get("type", "weather")}) or {"type": ""}, is_rect(data.get("board"), data.get("way")))
                if not iset:
                    return self.send(400, {"error": "no icons"})
                native = passport(data.get("board")).get("px") == "le"
                return self.send(200, cached(("icons", native) + iset, lambda: icons_blob(*iset, native)), "application/octet-stream")
            if url.path == "/api/pieces":  # {"new": its name, "form", "board", "way"} — from the starter; {"copy": id, "name"};
                # {"open": id} — its folder in Finder / Explorer, with "file", "line" — that file in an editor; {"use": id} — its
                # project opened (piece_use); one's own: {"rename": id, "name", "ru"}, {"delete": id}
                have = all_pieces()
                if data.get("open"):
                    p, name = have.get(data["open"]), data.get("file")
                    if not p or name and name not in pieces.files_of(p["folder"]):
                        return self.send(404, {"error": "no such file" if p else "no such piece"})
                    return self.send(200, {"ok": open_file(os.path.join(p["folder"], *name.split("/")), data.get("line")) if name else open_folder(p["folder"])})
                if data.get("rename") or data.get("delete"):
                    p = have.get(data.get("rename") or data.get("delete"))
                    if not p or not p["mine"]:
                        return self.send(404, {"error": "no such piece of one's own"})
                    try:
                        pieces.rename(p, data.get("name", ""), bool(data.get("ru"))) if data.get("rename") else pieces.away(p)
                    except (OSError, ValueError) as e:
                        return self.send(500, {"error": f"{p['id']}: {getattr(e, 'strerror', None) or e}"})
                    return self.send(200, pieces_info())
                if data.get("use"):
                    try:
                        if have.get(data["use"], {}).get("form") != "project":
                            raise LookupError("no such piece")
                        pid, fresh = piece_use(have[data["use"]])
                    except (OSError, ValueError, LookupError) as e:
                        return self.send(404, {"error": str(e)})
                    return self.send(200, {"id": pid, "fresh": fresh, "projects": list_projects()})
                more = {}
                if data.get("new"):
                    p = pieces.read(os.path.join(ROOT, "development", "_screen" if data.get("form") == "screen" else "_starter"), BOARDS)
                    if data.get("form") == "screen" and known_board(data.get("board")):  # (a screen is made for a board: the one it is begun on)
                        more["boards"] = [data["board"]]
                        if data.get("way") in (passport(data["board"]).get("orientations") or {}):
                            more["way"] = data["way"]
                else:
                    p = have.get(str(data.get("copy")))
                if not p or p["error"] and data.get("new"):
                    return self.send(404, {"error": "no such piece"})
                try:
                    return self.send(200, {"id": pieces.copy(p, piece_home(), set(have), str(data.get("new") or data.get("name") or ""), more)})
                except OSError as e:
                    return self.send(500, {"error": f"{nice_path(str(e.filename or piece_home()))}: {e.strerror}"})
            if url.path == "/api/youtube":  # {"use": id} — the user's own copy of a ready project (youtube_use)
                try:
                    pid, fresh = youtube_use(data.get("use"))
                except (OSError, ValueError):
                    return self.send(404, {"error": "no such project"})
                return self.send(200, {"id": pid, "fresh": fresh, "projects": list_projects()})
            if url.path == "/api/projects":  # {"board", "name"} — a new one; {"rename": id, "name"}; {"delete": id}
                try:
                    if data.get("rename"):
                        rename_project(data["rename"], data.get("name", ""))
                    elif data.get("delete"):
                        delete_project(data["delete"])
                except PermissionError as e:
                    return self.send(409, {"error": str(e), "projects": list_projects()})
                if not (data.get("rename") or data.get("delete")):
                    board = data.get("board")
                    if not any(b["id"] == board and not b.get("soon") for b in BOARDS):
                        return self.send(400, {"error": "no such board"})
                    return self.send(200, {"id": new_project(board, data.get("name", ""), data.get("orientation"), data.get("kind")),
                                           "projects": list_projects()})
                return self.send(200, {"projects": list_projects()})
            if url.path == "/api/weather":  # {"cities": [{lat, lon, name}], "units"} — what the page's copies show
                wx = clean_weather({"weather": data})
                try:
                    return self.send(200, {"data": weather_for(wx["cities"], wx["units"])})
                except Exception as e:  # noqa: BLE001
                    return self.send(502, {"error": "No internet", "detail": str(e)[:200]})
            if url.path == "/api/wifi":  # {"scan": true} — ask the board; {"ssid", "password"} — the board's network
                if data.get("scan"):
                    with job_lock:
                        if job["state"] == "running":
                            return self.send(409, {"error": "Flashing"})
                    try:
                        return self.send(200, wifi_scan(str(data.get("port") or "")))
                    except LookupError as e:
                        return self.send(409, {"error": str(e), **wifi_info()})
                ssid, password = str(data.get("ssid") or "")[:32], data.get("password")
                if not ssid:
                    return self.send(400, {"error": "no network"})
                saved = wifi_read()
                if password is not None:
                    saved["nets"][ssid] = str(password)[:63]
                elif ssid not in saved["nets"] and ssid != shared_ssid():
                    return self.send(400, {"error": "no password"})
                saved["current"] = ssid if ssid in saved["nets"] else ""  # (the shared one: HaloClock.h)
                wifi_write(saved)
                return self.send(200, wifi_info())
            if url.path == "/api/live":  # {"on", "port", "project"} — Live on or off; the project as it is now
                project = data.get("project") if isinstance(data.get("project"), dict) else None
                port = str(data.get("port") or "")  # (a watch on Wi-Fi — "wifi:<MAC>": Live over Wi-Fi, as a Load)
                return self.send(200, live.set(bool(data.get("on")), port, project))
            if url.path == "/api/check":  # {"port"} — what the board is (it restarts; nothing written)
                port = data.get("port") or next((p["port"] for p in usb_ports()), "")
                if port.startswith("wifi:"):
                    return self.send(409, {"error": "The check needs the board on USB"})
                with job_lock:
                    busy = job["state"] == "running"
                if not port or busy or port_user["what"]:
                    return self.send(409, {"error": "No board" if not port else "The board is busy"})
                try:
                    return self.send(200, board_check(port))
                except RuntimeError as e:
                    msg = str(e)
                    return self.send(500, {"error": msg.replace("BOOT: ", ""), "hint": "boot" if msg.startswith("BOOT: ") else ""})
            if url.path == "/api/backup":  # {"port"} — a copy of the firmware on it (a job: /api/job)
                port = data.get("port") or next((p["port"] for p in usb_ports()), "")
                if port.startswith("wifi:"):
                    return self.send(409, {"error": "A copy needs the board on USB"})
                if not port or port_user["what"]:
                    return self.send(409, {"error": "No board" if not port else "The board is busy"})
                with job_lock:
                    if job["state"] == "running":
                        return self.send(409, {"error": "Busy"})
                    job.update(id=job["id"] + 1, state="running", step="Starting", progress=0, log=[], kind="backup", hint="",
                               result="")
                threading.Thread(target=backup_job, args=(port,), daemon=True).start()
                return self.send(200, {"id": job["id"]})
            if url.path == "/api/flash/cancel":  # (a Load over Wi-Fi waiting for a sleeping watch: give up)
                job_set(cancel=True)
                return self.send(200, {"ok": True})
            if url.path == "/api/shade/pull":  # {"act": "take" | "forget"} — the panel edited on the watch (USB): its lines
                act, port = (data or {}).get("act"), str((data or {}).get("port") or "")
                try:
                    if act == "take":
                        text = board_command("qs dump", b"QS END", 4, port)
                        lines = [ln[3:].strip() for ln in text.splitlines() if ln.startswith("QS ") and ln.strip() != "QS END"]
                        if not lines:
                            return self.send(409, {"error": "The watch said nothing"})
                    board_command("qs taken" if act == "take" else "qs forget", b"\n", 0.4, port)
                except LookupError as e:
                    return self.send(409, {"error": str(e)})
                with boards.lock:
                    for at, c in boards.ports.items():
                        if isinstance(c, dict) and port in ("", at):
                            c["qsedit"] = False
                return self.send(200, {"lines": lines if act == "take" else []})
            if url.path == "/api/flash":  # {"project", "port", "pid", "rev"}; {"piece": id, "board", "way", "port"} — a whole screen
                screen = all_pieces().get(str(data["piece"])) if data.get("piece") else None
                if data.get("piece") and (not screen or screen["form"] != "screen"):
                    return self.send(404, {"error": "no such screen"})
                board = data.get("board") if screen else (data["project"].get("board") or "amoled175") if isinstance(data.get("project"), dict) else None
                if not known_board(board) or screen and not pieces.fits(screen, board):
                    return self.send(400, {"error": "no such board"})
                if passport(board).get("load") is False:
                    return self.send(409, {"error": "This board can't be loaded yet"})
                port = data.get("port") or next((p["port"] for p in usb_ports()), "")
                if not port:
                    return self.send(409, {"error": "No board: connect it by USB"})
                meta = {"pid": str(data.get("pid") or ""), "rev": int(data.get("rev") or 0)}
                work = (screen_job, (screen, board, screen_way(screen, board, data.get("way")), port)) if screen else \
                    (flash_job, (data.get("project", {}), port, meta))
                with job_lock:
                    if job["state"] == "running":
                        return self.send(409, {"error": "Already flashing"})
                    job.update(id=job["id"] + 1, state="running", step="Starting", progress=0, log=[], kind="load", hint="",
                               result="", cancel=False)
                threading.Thread(target=work[0], args=work[1], daemon=True).start()
                return self.send(200, {"id": job["id"]})
            return self.send(404, {"error": "not found"})
        except Exception as e:  # noqa: BLE001
            return self.send(500, {"error": str(e)})

    def do_PUT(self):
        if not self.allowed():
            return self.send(403, {"error": "forbidden"})
        url = urllib.parse.urlparse(self.path)
        pid = urllib.parse.parse_qs(url.query).get("p", ["main"])[0]
        try:
            if url.path == "/api/thumb":  # the watch face's picture, PNG (the page makes it after a save)
                n = int(self.headers.get("Content-Length") or 0)
                png = self.rfile.read(n) if n <= 1 << 20 else b""
                piece = urllib.parse.parse_qs(url.query).get("piece")  # (a whole screen's: into its folder, if it is one's own)
                if piece:
                    p = all_pieces().get(piece[0])
                    if not png.startswith(b"\x89PNG") or not p or not p["mine"]:
                        return self.send(400, {"error": "not a picture of one's own piece"})
                    if p["picture"] not in ("", pieces.PICTURES[0]):  # (picture.webp, .jpg: its author's own — it stays)
                        return self.send(200, {"ok": False})
                    with open(os.path.join(p["folder"], pieces.PICTURES[0]), "wb") as f:
                        f.write(png)
                    return self.send(200, {"ok": True})
                if not png.startswith(b"\x89PNG") or read_project(pid) is None:
                    return self.send(400, {"error": "not a picture of a project"})
                with open(project_path(pid, ".png"), "wb") as f:
                    f.write(png)
                return self.send(200, {"ok": True})
            if url.path == "/api/shades":  # {"board", "add" | "del"} — one of this board's saved presets
                body = self.body()
                board = str(body.get("board", ""))
                if not known_board(board):
                    return self.send(400, {"error": "no such board"})
                # {"add": preset} or {"del": id} — one at a time (the whole list came from a page that might not have read it
                # yet, or another window's: an import deleted every saved preset)
                with shades_lock:
                    all_ = shades_load()
                    if "add" in body:
                        p = shade_clean(body["add"], board)
                        all_ = [q for q in all_ if q.get("id") != p["id"]] + [p]
                    elif "del" in body:
                        all_ = [q for q in all_ if q.get("board") != board or q.get("id") != body["del"]]
                    else:
                        return self.send(400, {"error": "Reload the page: it is older than the studio"})
                    shades_store(all_)
                    mine = [q for q in all_ if q.get("board") == board]
                return self.send(200, {"ok": True, "mine": mine})
            if url.path == "/api/shades/release":  # {"board", "preset"} — a saved one into the repository's built-in ones
                body = self.body()
                board = str(body.get("board", ""))
                if not known_board(board):
                    return self.send(400, {"error": "no such board"})
                p = shade_clean(body.get("preset"), board)
                with shades_lock:
                    shades_store([q for q in shades_load(True) if q.get("id") != p["id"]] + [p], True)
                    shades_store([q for q in shades_load() if q.get("id") != p["id"]])
                return self.send(200, {"ok": True})
            if url.path != "/api/project":
                return self.send(404, {"error": "not found"})
            data = self.body()
            if not isinstance(data, dict) or not isinstance(data.get("screens"), list):
                return self.send(400, {"error": "not a project"})
            ok, result = save_project(data, pid)
        except (OSError, json.JSONDecodeError, UnicodeDecodeError) as e:  # (a full disk, a damaged file)
            return self.send(500, {"error": str(e)})
        except ValueError:
            return self.send(404, {"error": "no such project"})
        return self.send(200, {"rev": result}) if ok else self.send(409, {"project": result})


class Server(socketserver.ThreadingMixIn, http.server.HTTPServer):
    daemon_threads = True
    allow_reuse_address = not WINDOWS  # (on Windows it would let a second copy take the same port)
    request_queue_size = 64  # (the page asks for every screen's fonts at once: with 5, some were refused — "Failed to fetch")


def load_screen(pid, only=()):
    """studio.py --load NAME [BOARD]: a whole screen of development/ onto the board on the cable, without the window. The studio
    that is open does it — it holds the port; none is — this one itself. → 0 — it is on the board, 1 — not."""
    p = all_pieces().get(pid)
    if not p or p["form"] != "screen":
        print(f"{pid}: " + ("not a whole screen - it goes to the board with a project: put it there and press Load" if p else "no such folder in development/"))
        return 1

    def ask(path, data=None):
        req = urllib.request.Request(f"http://127.0.0.1:{PORT}{path}", data=json.dumps(data).encode() if data else None)
        try:
            with urllib.request.urlopen(req, timeout=20) as r:
                return json.load(r)
        except urllib.error.HTTPError as e:
            raise RuntimeError(json.load(e).get("error") or str(e)) from None

    try:
        ask("/api/about")
        look, load, job_now = lambda: ask("/api/boards")["ports"], lambda **kw: ask("/api/flash", {"piece": pid, **kw}), lambda n: ask(f"/api/job?from={n}")
    except OSError:
        def load(board, port):
            job.update(state="running")
            threading.Thread(target=screen_job, args=(p, board, screen_way(p, board), port), daemon=True).start()
        look, job_now = boards.status, lambda n: {**job, "log": job["log"][n:], "lines": len(job["log"])}
    for _ in range(24):  # (each board is asked who it is once: a few seconds)
        ports = [q for q in look() if not q["port"].startswith("wifi:")]
        if ports and not any(q.get("state") == "checking" for q in ports):
            break
        time.sleep(0.5)
    good = [b["id"] for b in BOARDS if pieces.fits(p, b["id"]) and (not only or b["id"] in only)]
    here = [(q.get("model") or (good[0] if len(good) == 1 else ""), q["port"]) for q in ports]
    here = [(board, port) for board, port in here if board in good]
    if len(here) != 1:
        there = ", ".join(q.get("model") or "an unknown board" for q in ports) or "no board"
        print(f"{p['name']} is for {', '.join(good) or 'none of these boards'}; on the cable: {there}" + (". Name one: … load NAME BOARD" if here else ""))
        return 1
    print(f"{p['name']} -> {passport(here[0][0])['short']} ({here[0][1]})", flush=True)
    try:
        load(board=here[0][0], port=here[0][1])
        step, log = "", []
        while True:
            now = job_now(len(log))
            log += now["log"]
            if now["step"] != step:
                step = now["step"]
                print("  " + step, flush=True)
            if now["state"] != "running":
                break
            time.sleep(0.3)
    except (OSError, RuntimeError) as e:
        print(f"  {e}")
        return 1
    if now["state"] != "done":
        print("\n".join("    " + line for line in log[-12:]))
    return now["state"] != "done"


def main():
    global PORT, PROJECTS, MINE
    if "--mine" in sys.argv:  # (another own folder — its pieces, development/: a test)
        MINE = os.path.abspath(sys.argv[sys.argv.index("--mine") + 1])
    for word, do in (("--piece", check_piece), ("--load", load_screen)):  # (development/ without the window: popkastudio check, load)
        if word in sys.argv:
            rest = sys.argv[sys.argv.index(word) + 1:]
            sys.exit(do(rest[0], rest[1:]) if rest else f"{word} NAME [BOARD]")
    if "--selfcheck" in sys.argv:  # (the update asks the version it has just put in place: selfcheck)
        wrong = selfcheck()
        sys.exit(wrong or 0)
    if "--rect-conf" in sys.argv:  # (engine/build.sh: the fonts a rectangle's page needs beyond the template's)
        with open(sys.argv[sys.argv.index("--rect-conf") + 1], "w", encoding="utf-8") as f:
            f.write(cyj(RECT_FONTS + [line for lines in RECT_APP_FONTS.values() for line in lines]) + "\n")
        return
    small = (compact_fonts(RECT_FONTS + [line for key, lines in RECT_APP_FONTS.items() if key not in COMPACT_APP_FONTS and key not in ("gpsmap", "mappick") for line in lines])
             + COMPACT_FONTS + [line for lines in COMPACT_APP_FONTS.values() for line in lines])
    if "--compact-conf" in sys.argv:  # (engine/build.sh: a small rectangle's — the same, at its sizes, and its own)
        with open(sys.argv[sys.argv.index("--compact-conf") + 1], "w", encoding="utf-8") as f:
            f.write(cyj(small) + "\n")
        return
    if "--square-conf" in sys.argv:  # (engine/build.sh: a square's — the small rectangle's and its own)
        with open(sys.argv[sys.argv.index("--square-conf") + 1], "w", encoding="utf-8") as f:
            f.write(cyj(small + SQUARE_FONTS + [line for lines in SQUARE_APP_FONTS.values() for line in lines]) + "\n")
        return
    if "--watch-conf" in sys.argv:  # (engine/build.sh: a rectangular watch's — the small rectangle's and its own; held
        # wide its gallery is the square's launcher: the square's too. A small watch's — at its share: K, its fonts_k)
        at = sys.argv.index("--watch-conf")
        lines = (small + WATCH_FONTS + SQUARE_FONTS + WATCH_WIDE_FONTS + WATCH_SHADE_FONTS + ROUND_APP_FONTS["radio"]
                 + [line for lines in WATCH_APP_FONTS.values() for line in lines])
        k = float(sys.argv[at + 2]) if len(sys.argv) > at + 2 else 0
        with open(sys.argv[at + 1], "w", encoding="utf-8") as f:
            f.write(cyj(compact_fonts(lines, k) if k else lines) + "\n")
        return
    if "--template-conf" in sys.argv:  # (engine/build.sh, a small watch's engine: the template's fonts — the gallery's —
        # at its share K, in place of firmware/PopkaWatch's own; its pictures from there)
        at = sys.argv.index("--template-conf")
        k = float(sys.argv[at + 2])
        with open(os.path.join(FIRMWARE, "assets", "halo.conf"), encoding="utf-8") as f:
            lines = f.read().splitlines()
        # (quoted: halo_assets.py reads its lines with shlex — a folder with a space; Windows' backslashes as slashes)
        at_fw = lambda m: m.group(1) + shlex.quote(os.path.join(FIRMWARE, m.group(2)).replace("\\", "/"))
        lines = [re.sub(r"^((?:image|mask)\s+\S+\s+)(\S+)", at_fw, line) for line in compact_fonts(lines, k)]
        with open(sys.argv[at + 1], "w", encoding="utf-8") as f:
            f.write("\n".join(lines) + "\n")
        return
    if "--round-conf" in sys.argv:  # (engine/build.sh: the round board's own, beyond the template's)
        with open(sys.argv[sys.argv.index("--round-conf") + 1], "w", encoding="utf-8") as f:
            f.write(cyj(line for lines in ROUND_APP_FONTS.values() for line in lines) + "\n")
        return
    if "--template" in sys.argv:
        print(write_sketch(halowatch_project(), FIRMWARE))
        return
    only = sys.argv[sys.argv.index("--build") + 1:] if "--build" in sys.argv else []  # (--build [ID…]: these boards only)
    if "--build" in sys.argv:  # (all of them now, one build per core)
        build_engines([v for b in BOARDS if not only or b["id"] in only for _, v in variants(b)], force=True, ship=True)
        if is_installed():  # (the public copy: tools/release_popkastudio.py)
            ship_screens(only)
        return
    for b in BOARDS:
        for _, v in variants(b):
            ENGINES.setdefault(v["engine"], v)
    state = {e: engine_needed(v) for e, v in ENGINES.items()}
    for b in BOARDS:
        if any(state[v["engine"]] == "off" for _, v in variants(b)):
            b["soon"] = True  # (no engine for its page and nothing to build it with: the start window shows it)
    stale = [e for e, s in state.items() if s == "build"]
    if stale:
        print(f"{len(stale)} of the pages' engines are older than the firmware or the pieces: each is built when its board is opened",
              flush=True)
    if "--port" in sys.argv:  # (another port: a second copy, a test)
        PORT = int(sys.argv[sys.argv.index("--port") + 1])
    if "--projects" in sys.argv:  # (another folder of projects: a test)
        PROJECTS = os.path.abspath(sys.argv[sys.argv.index("--projects") + 1])
    else:
        bring_old_data()
        if is_installed():
            try:
                settle_in()
            except OSError as e:  # (a file of theirs is open in another program, the disk is full: as it was)
                print(f"The projects stay in {PROJECTS}: {e}", flush=True)
        with contextlib.suppress(OSError):
            leave_words()
    try:
        first_start()
    except OSError as e:  # (a full disk: the studio starts all the same)
        print(f"The projects could not be copied: {e}", flush=True)
    try:  # (the board most likely opened next: the last edited project's — its engine built now, in the background)
        last = next(iter(list_projects()), None)
        if last:
            folder = variant(last["board"], last["orientation"])["engine"]
            if folder in ENGINES:
                threading.Thread(target=ensure_engine, args=(folder,), daemon=True).start()
    except Exception:
        pass
    for attempt in range(20):  # (a restart on Windows: the old process may still hold the port for a moment)
        try:
            server = Server(("127.0.0.1", PORT), Handler)
            break
        except OSError:
            if not WINDOWS or attempt == 19:
                raise
            time.sleep(0.25)
    if WINDOWS and socket.has_ipv6:  # (the browser tries localhost as ::1 first: nothing there costs Windows ~0.3 s a request)
        class Server6(Server):
            address_family = socket.AF_INET6
        with contextlib.suppress(OSError):
            threading.Thread(target=Server6(("::1", PORT), Handler).serve_forever, daemon=True).start()
    print(f"PopkaStudio: http://localhost:{PORT}  (Ctrl+C — stop)", flush=True)
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    main()
