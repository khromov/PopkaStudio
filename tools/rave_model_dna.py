"""rave_model_dna.py — the DNA scene's keyframes (firmware/PharmacyRave/scene_dna.h): a B-DNA-like double helix — two
sugar-phosphate backbones (helical tubes with a bead at every base), base-pair rungs between them, a major and a minor
groove — ray-marched with tools/rave_models.py (numpy SDFs) and written to firmware/PharmacyRave/models_dna.h.

The helix is endless and seen side-on through an (almost) orthographic camera, so one pitch (44 LED rows, 11 base
pairs, a rung every 4 rows) is all there is: the frames turn it through ONE rung step (32.7°), and turning it one step
further is the same picture moved 4 rows down — the board turns it forever with K + 1 frames of 38 x 45 LEDs, sampling
rows modulo the pitch (row 44 repeats row 0). The rungs sit on row boundaries, so they come out as crisp two-row bars
at fixed heights on the panel: each one is a pair of spectrum bands there.

Three sets: the whole helix (KF_DNA), and each strand alone with its half of every rung (KF_DNA_S0, KF_DNA_S1: where
it has unzipped, the board pulls them apart).

Tags (the board reads them per LED):
  0x40 | strand << 5 | depth   — a backbone tube (strand 0 or 1; depth 0..31: 0 at the back, 31 at the front)
  0x80 | half << 5 | q         — a rung (half: the strand-0 or strand-1 half; q 0..31: 0 at its middle, 31 at a strand)
  0xC0 | strand << 5 | depth   — a backbone bead (the sugar a base hangs from)

  .venv/bin/python tools/rave_model_dna.py [--frames 16] [--sheet build/rave/dna/model.png]
"""
import argparse
import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import rave_models as rm  # noqa: E402

LED = 0.1                  # world units per LED
NBP = 11                   # base pairs a turn, a rung every 4 rows
P_LED = 4 * NBP            # the pitch in LED rows (44)
P = P_LED * LED
OMEGA = 2 * np.pi / P
STEP = P / NBP             # a rung every 0.4 (4 rows)
R = 14.0 * LED             # the backbones' radius
GROOVE = np.radians(144)   # strand 1 trails strand 0 by this much: a minor and a major groove
R_TUBE = 1.5 * LED
R_RUNG = 0.85 * LED        # (1.7 LEDs: two rows)
R_BEAD = 2.1 * LED
SIZE = P_LED + 2           # rendered square, even (the axis on a column boundary); kept: P_LED + 1 rows (the last
WIDTH = 38                 # repeats the first) and the middle WIDTH columns


def strand(p, phase):
    """A helical tube: at height y its middle is at angle OMEGA·y + phase, (R sin a, y, R cos a)."""
    x, y, z = p[..., 0], p[..., 1], p[..., 2]
    rho = np.sqrt(x * x + z * z)
    phi = np.arctan2(x, z)
    k = np.round((OMEGA * y + phase - phi) / (2 * np.pi))
    yh = (phi - phase + 2 * np.pi * k) / OMEGA       # the nearest height at which the strand is at this angle
    pf = R * OMEGA / np.sqrt(1 + (R * OMEGA) ** 2)   # (a step in y, across the tube)
    return (np.sqrt((rho - R) ** 2 + ((y - yh) * pf) ** 2) - R_TUBE) * 0.85


def ends(n):
    """Rung n's two ends (n: array of rung numbers): on strand 0 and strand 1 at height n·STEP."""
    y = n * STEP
    a0 = OMEGA * y
    a1 = a0 - GROOVE
    e0 = np.stack([R * np.sin(a0), y, R * np.cos(a0)], -1)
    e1 = np.stack([R * np.sin(a1), y, R * np.cos(a1)], -1)
    return e0, e1


def seg(p, a, b):
    """Distance to segment a-b and the parameter along it (0 at a, 1 at b)."""
    pa, ba = p - a, b - a
    h = np.clip(np.sum(pa * ba, -1) / np.sum(ba * ba, -1), 0, 1)
    return rm.length(pa - ba * h[..., None]), h


def rungs(p, which=None):
    """The base-pair rungs; which = 0 or 1: only that strand's half of each (the base it carries)."""
    n0 = np.round(p[..., 1] / STEP)
    d = np.full(p.shape[:-1], 1e3, np.float32)
    for dn in (-1, 0, 1):
        e0, e1 = ends(n0 + dn)
        if which is not None:
            e0, e1 = (e0, (e0 + e1) / 2) if which == 0 else ((e0 + e1) / 2, e1)
        dd, _ = seg(p, e0, e1)
        d = np.minimum(d, dd - R_RUNG)
    return d


def beads(p, which):
    n0 = np.round(p[..., 1] / STEP)
    d = np.full(p.shape[:-1], 1e3, np.float32)
    for dn in (-1, 0, 1):
        e = ends(n0 + dn)[which]
        d = np.minimum(d, rm.length(p - e) - R_BEAD)
    return d


# The pictures: the whole helix, and each strand alone with its bases (what the board shows where it has unzipped).
# Each part: its SDF and its (class, strand) for the tag — class 1 backbone, 2 rung, 3 bead
MODELS = {
    "KF_DNA": (lambda p: [strand(p, 0.0), strand(p, -GROOVE), rungs(p), beads(p, 0), beads(p, 1)],
               [(1, 0), (1, 1), (2, None), (3, 0), (3, 1)]),
    "KF_DNA_S0": (lambda p: [strand(p, 0.0), rungs(p, 0), beads(p, 0)], [(1, 0), (2, None), (3, 0)]),
    "KF_DNA_S1": (lambda p: [strand(p, -GROOVE), rungs(p, 1), beads(p, 1)], [(1, 1), (2, None), (3, 1)]),
}


def make_tag_fn(theta, kinds):
    st, ct = np.sin(theta), np.cos(theta)
    cls = np.array([c for c, _ in kinds], np.int32)
    sub = np.array([s or 0 for _, s in kinds], np.int32)

    def tag_fn(po, part, n_obj):
        zw = -st * po[:, 0] + ct * po[:, 2]  # the depth toward the camera (world z)
        depth = np.clip(np.round((zw + R + R_BEAD) / (2 * (R + R_BEAD)) * 31), 0, 31).astype(np.int32)
        c = cls[part]
        tag = (c << 6) | (sub[part] << 5) | depth  # backbones and beads: the strand, the depth
        r = c == 2  # rungs: which half, how far from the middle
        if np.any(r):
            pr = po[r]
            e0, e1 = ends(np.round(pr[:, 1] / STEP))
            _, h = seg(pr, e0, e1)
            half = (h > 0.5).astype(np.int32)
            q = np.clip(np.round(np.abs(h - 0.5) * 2 * 31), 0, 31).astype(np.int32)
            tag[r] = 0x80 | (half << 5) | q
        return tag.astype(np.uint8)

    return tag_fn


def frame(name, theta):
    parts, kinds = MODELS[name]
    v, t = rm.render(parts, [0] * len(kinds), theta=theta, tilt=0.0, half_extent=SIZE / 2 * LED, size=SIZE,
                     tag_fn=make_tag_fn(theta, kinds))
    c0 = (SIZE - WIDTH) // 2
    return v[:P_LED + 1, c0:c0 + WIDTH], t[:P_LED + 1, c0:c0 + WIDTH]  # rows 0..P_LED (the last repeats the first)


def main():
    ap = argparse.ArgumentParser()
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    ap.add_argument("--out", default=os.path.join(root, "firmware", "PharmacyRave", "models_dna.h"))
    ap.add_argument("--frames", type=int, default=16, help="frames per rung step; K + 1 are written")
    ap.add_argument("--sheet", metavar="PNG", help="also a contact sheet (two turns stacked, as the board shows it)")
    a = ap.parse_args()
    rm.D = 1000.0  # (an almost orthographic camera: the picture repeats down the helix exactly)
    K = a.frames
    dth = OMEGA * STEP
    sets = {name: [frame(name, dth * f / K) for f in range(K + 1)] for name in MODELS}
    frames = sets["KF_DNA"]
    # Check: the last frame (one rung step on) is the first moved 4 rows down
    v0, vK = frames[0][0].astype(int), frames[K][0].astype(int)
    err = np.abs(np.roll(v0[:P_LED], 4, axis=0) - vK[:P_LED]).mean()
    print(f"3 x {K + 1} frames of {WIDTH} x {P_LED + 1}; step check (mean |diff|, 0..255): {err:.2f}")
    if a.sheet:
        os.makedirs(os.path.dirname(os.path.abspath(a.sheet)), exist_ok=True)
        tall = []
        for name in MODELS:
            for f in (0, K // 2):
                v, t = sets[name][f]
                tall.append((np.tile(v[:P_LED], (2, 1)), np.tile(t[:P_LED], (2, 1))))
        rm.sheet(tall, a.sheet, cols=len(tall), pick=len(tall))
    text = ""
    for name, fr in sets.items():  # (write_keyframes writes a whole header: one a set, joined)
        tmp = a.out + ".part"
        rm.write_keyframes(tmp, name, fr, comment="tools/rave_model_dna.py")
        part = open(tmp).read()
        os.remove(tmp)
        text += part if not text else part.replace("#pragma once\n", "")
    text += (f"#define DNA_KF_K {K}         // frames per rung step (each set has one more: a full step on)\n"
             f"#define DNA_KF_PITCH {P_LED}    // rows a turn (the last row repeats the first)\n"
             f"#define DNA_KF_NBP {NBP}      // rungs a turn, one every 4 rows\n"
             f"#define DNA_KF_CX {WIDTH // 2}.0f  // the axis (a column boundary)\n"
             f"#define DNA_KF_CY {SIZE // 2}.0f  // a rung's middle (a row boundary), at turn 0\n"
             f"#define DNA_KF_R {R / LED:.2f}f   // the backbones' radius, LEDs\n"
             f"#define DNA_KF_GROOVE {GROOVE:.4f}f  // strand 1 trails strand 0 by this (radians)\n")
    with open(a.out, "w") as f:
        f.write(text)
    print("written", a.out, f"({3 * (K + 1) * WIDTH * (P_LED + 1) * 2} bytes of keyframes)")


if __name__ == "__main__":
    main()
