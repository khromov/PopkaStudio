"""rave_sim.py — see a PharmacyRave scene without the board: builds tools/rave_sim.cpp (the board's own show code,
compiled for this computer), runs it on a WAV, and lays the chosen frames out on a contact sheet you can look at.

  .venv/bin/python tools/rave_sim.py --make-track build/rave/track.wav       # a 32 s test track (see below)
  .venv/bin/python tools/rave_sim.py --scene dna --sheet build/rave/dna.png   # 12 frames over the whole track
  .venv/bin/python tools/rave_sim.py --scene dna --from 18 --to 18.5 --count 8 --sheet build/rave/dna_drop.png
  .venv/bin/python tools/rave_sim.py --solo dna ...                             # build only that scene (others broken?)

Each tile: the panel as the board draws it (scaled to half), its time, the background pattern, the music's levels and
BEAT / DROP when one fell on that frame. The test track (128 BPM): 0–6 s intro (hats, a pad), 6–14 s groove (kick,
bass, hats, chords), 14–18 s breakdown (pad and a riser, no kick), 18 s the drop (harder), 30–32 s out. --wav: any
16-bit WAV (stereo is mixed down; --gain-db sets the level the microphone hears, -30 by default).
"""
import argparse
import os
import subprocess
import sys

import numpy as np
from PIL import Image, ImageDraw

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FW = os.path.join(ROOT, "firmware", "PharmacyRave")
IDS = {"cross": 1, "caduceus": 2, "ecg": 3, "dna": 4, "pills": 5, "heart": 6, "molecules": 7, "marquee": 8, "vitals": 9,
       "kaleido": 10, "xray": 11}


def make_track(path, sr=44100):
    rng = np.random.default_rng(7)
    T = 32.0
    t = np.arange(int(sr * T)) / sr
    y = np.zeros_like(t)
    bpm = 128.0
    beat = 60 / bpm
    ph = t % beat                                     # time since the last quarter note
    n = (t // beat).astype(int)
    groove = ((t >= 6) & (t < 14)) | ((t >= 18) & (t < 30))
    drop = (t >= 18) & (t < 30)
    kick = np.sin(2 * np.pi * (45 * ph + 90 / 25 * (1 - np.exp(-25 * ph)))) * np.exp(-ph * 7)
    y += np.where(groove, kick * np.where(drop, 1.0, 0.8), 0)
    notes = np.array([55, 55, 65.4, 49])[(n // 4) % 4]  # the bass: off-beat eighths
    off = (t + beat / 2) % beat
    bass = np.sign(np.sin(2 * np.pi * notes * t)) * np.exp(-off * 8) * 0.35
    y += np.where(groove, bass, 0)
    hat_ph = t % (beat / 2)
    hats = rng.uniform(-1, 1, len(t)) * np.exp(-hat_ph * 60) * 0.18
    hats = hats - np.convolve(hats, np.ones(4) / 4, mode="same")  # (brighter)
    y += np.where(t < 30, hats * np.where(t < 6, 0.6, 1), 0)
    chord = sum(np.sin(2 * np.pi * f * t) for f in (220, 261.6, 329.6, 392)) * 0.05
    stab = np.exp(-((t % (beat * 2)) * 3))
    y += np.where(drop, chord * stab * 2, chord * 0.8)
    brk = (t >= 14) & (t < 18)
    riser = np.sin(2 * np.pi * (200 + 1500 * ((t - 14) / 4) ** 2) * t) * ((t - 14) / 4) * 0.15
    y += np.where(brk, riser + rng.uniform(-1, 1, len(t)) * ((t - 14) / 4) * 0.08, 0)
    y *= np.clip(np.minimum(t / 0.05, (T - t) / 2), 0, 1)
    y = np.clip(y / np.max(np.abs(y)) * 0.9, -1, 1)
    import wave
    os.makedirs(os.path.dirname(os.path.abspath(path)), exist_ok=True)
    with wave.open(path, "wb") as w:
        w.setnchannels(1), w.setsampwidth(2), w.setframerate(sr)
        w.writeframes((y * 32767).astype(np.int16).tobytes())
    print("written", path, "(32 s, 128 BPM: intro 0-6, groove 6-14, breakdown 14-18, drop 18-30)")


def build(solo):
    exe = os.path.join(ROOT, "build", "rave", f"rave_sim_{solo}" if solo else "rave_sim")
    os.makedirs(os.path.dirname(exe), exist_ok=True)
    cmd = ["clang++", "-std=c++17", "-O2", "-ffast-math", "-w", "-I", FW, os.path.join(ROOT, "tools", "rave_sim.cpp"), "-o", exe]
    if solo:
        cmd.insert(1, f"-DRAVE_SOLO={IDS[solo]}")
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode:
        sys.stderr.write(r.stderr[-6000:])
        sys.exit("the simulator didn't compile (above)")
    return exe


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--make-track", metavar="WAV")
    ap.add_argument("--wav", default=os.path.join(ROOT, "build", "rave", "track.wav"))
    ap.add_argument("--scene", help="that scene alone, held; without it — the whole show switching")
    ap.add_argument("--solo", help="build only this scene (implies --scene)")
    ap.add_argument("--from", dest="t0", type=float, default=0.5)
    ap.add_argument("--to", dest="t1", type=float, default=-1)
    ap.add_argument("--count", type=int, default=12)
    ap.add_argument("--cols", type=int, default=6)
    ap.add_argument("--gain-db", type=float, default=-30)
    ap.add_argument("--sheet", default=os.path.join(ROOT, "build", "rave", "sheet.png"))
    ap.add_argument("--full", action="store_true", help="tiles at full size (466 px), not half")
    a = ap.parse_args()
    if a.make_track:
        return make_track(a.make_track)
    if not os.path.exists(a.wav):
        make_track(a.wav)
    scene = a.solo or a.scene
    exe = build(a.solo)
    out = os.path.splitext(a.sheet)[0] + "_frames"
    os.makedirs(out, exist_ok=True)
    for f in os.listdir(out):
        os.remove(os.path.join(out, f))
    cmd = [exe, a.wav, out, "--from", str(a.t0), "--to", str(a.t1), "--count", str(a.count), "--gain-db", str(a.gain_db)]
    if scene:
        cmd += ["--scene", scene]
    r = subprocess.run(cmd, capture_output=True, text=True)
    sys.stdout.write(r.stdout)
    if r.returncode:
        sys.stderr.write(r.stderr)
        sys.exit(1)
    rows = [l.split(" ", 3) for l in open(os.path.join(out, "index.txt")).read().splitlines()]
    size = 466 if a.full else 233
    cap = 30
    cols = min(a.cols, len(rows))
    sheet = Image.new("RGB", (cols * size, ((len(rows) + cols - 1) // cols) * (size + cap)), (20, 20, 20))
    d = ImageDraw.Draw(sheet)
    for n, (fname, t, sc, rest) in enumerate(rows):
        px = np.fromfile(os.path.join(out, fname), np.uint8).reshape(466, 466, 3)
        im = Image.fromarray(px)
        if size != 466:
            im = im.resize((size, size), Image.LANCZOS)
        x, y = (n % cols) * size, (n // cols) * (size + cap)
        sheet.paste(im, (x, y + cap))
        d.text((x + 4, y + 2), f"{float(t):.2f}s {sc} {rest.split(' ')[0]}", fill=(230, 230, 230))
        d.text((x + 4, y + 15), " ".join(rest.split(" ")[1:]), fill=(150, 200, 150))
    sheet.save(a.sheet)
    print("sheet:", a.sheet)


if __name__ == "__main__":
    main()
