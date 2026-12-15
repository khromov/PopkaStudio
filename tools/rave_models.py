"""rave_models.py — the keyframes of firmware/PharmacyRave: a stepped 3D pharmacy cross and a caduceus, modelled as
signed distance fields, ray-marched with numpy at 4x supersampling and reduced to the LED grid (66 x 66). Each LED gets
a brightness (0..255) and a tone (0..255: which part it shows — the firmware adds it to the cycling hue, so the parts
differ in color). No Blender: numpy and Pillow (the studio's .venv has both), ~15 s.

  .venv/bin/python tools/rave_models.py [--out firmware/PharmacyRave] [--sheet build/rave] [--frames-cross 48] ...

Writes OUT/models.h (the keyframes); --sheet DIR — contact sheets of both, as the LEDs would show them.
"""
import argparse
import os

import numpy as np
from PIL import Image

G = 66          # LEDs across
SS = 4          # supersampling
RES = G * SS
D = 9.0         # camera distance (perspective)


# ---------- SDF helpers (p: (..., 3) float32) ----------
def length(v):
    return np.sqrt(np.sum(v * v, axis=-1))


def sd_round_box(p, b, r):
    q = np.abs(p) - (np.asarray(b, np.float32) - r)
    return length(np.maximum(q, 0)) + np.minimum(np.max(q, axis=-1), 0) - r


def sd_vcyl(p, r, y0, y1):
    a = np.sqrt(p[..., 0] ** 2 + p[..., 2] ** 2) - r
    b = np.maximum(y0 - p[..., 1], p[..., 1] - y1)
    return np.minimum(np.maximum(a, b), 0) + np.sqrt(np.maximum(a, 0) ** 2 + np.maximum(b, 0) ** 2)


def sd_sphere(p, c, r):
    return length(p - np.asarray(c, np.float32)) - r


def sd_ellipsoid(p, c, r):
    r = np.asarray(r, np.float32)
    q = p - np.asarray(c, np.float32)
    k0 = length(q / r)
    k1 = length(q / (r * r))
    return k0 * (k0 - 1) / np.maximum(k1, 1e-6)


def sd_capsule2(px, py, ax, ay, bx, by, ra, rb):
    """2D capsule from a (radius ra) to b (radius rb)."""
    pax, pay, bax, bay = px - ax, py - ay, bx - ax, by - ay
    h = np.clip((pax * bax + pay * bay) / (bax * bax + bay * bay), 0, 1)
    return np.sqrt((pax - bax * h) ** 2 + (pay - bay * h) ** 2) - (ra + (rb - ra) * h)


# ---------- The cross: an outer cross with a raised inner cross on both faces ----------
CROSS_TONES = [0, 128]  # outer, inner; the sides of the outer — 64 (by the normal)


def cross_parts(p):
    outer = np.minimum(sd_round_box(p, (1.5, 0.5, 0.2), 0.07), sd_round_box(p, (0.5, 1.5, 0.2), 0.07))
    inner = np.minimum(sd_round_box(p, (1.2, 0.25, 0.32), 0.07), sd_round_box(p, (0.25, 1.2, 0.32), 0.07))
    return [outer, inner]


# ---------- The caduceus: rod, ball, two snakes in mirrored helices, wings ----------
Y_T, Y_H = -1.38, 0.6                       # the snakes' tails and heads
OMEGA = 2 * np.pi * 2.0 / (Y_H - Y_T)       # 2 turns
CAD_TONES = [0, 36, 96, 160, 214]           # rod, ball, snake A, snake B, wings
LEAD = [(0.05, 0.98), (0.30, 1.07), (0.55, 1.16), (0.78, 1.26), (0.98, 1.36)]  # a wing's leading edge, rising outward
FEATHERS = [(0.98, 1.36, -30, 0.40), (0.82, 1.28, -48, 0.46), (0.64, 1.20, -62, 0.46), (0.46, 1.13, -74, 0.42),
            (0.28, 1.06, -84, 0.36)]        # hanging from it: x, y, degrees, length


def snake_R(y):
    return 0.33 * np.clip((y - Y_T) / 0.45, 0.3, 1.0)


def snake_r(y):
    return 0.095 * np.clip((y - Y_T) / 0.55, 0.3, 1.0)


def snake(p):
    """Snake A: at height y its body is at angle OMEGA·(y − Y_H) + π/2 around the rod (the head on the right)."""
    x, y, z = p[..., 0], p[..., 1], p[..., 2]
    rho = np.sqrt(x * x + z * z)
    phi = np.arctan2(x, z)
    k = np.round((OMEGA * (y - Y_H) + np.pi / 2 - phi) / (2 * np.pi))
    yh = (phi - np.pi / 2 + 2 * np.pi * k) / OMEGA + Y_H
    yc = np.clip(yh, Y_T, Y_H)
    R, rt = snake_R(yc), snake_r(yc)
    ang = OMEGA * (yc - Y_H) + np.pi / 2
    c = np.stack([R * np.sin(ang), yc, R * np.cos(ang)], -1)
    pf = R * OMEGA / np.sqrt(1 + (R * OMEGA) ** 2)  # (a step in y, across the body)
    d_in = np.sqrt((rho - R) ** 2 + ((y - yh) * pf) ** 2)
    d = np.where(np.abs(yh - yc) < 1e-6, d_in, length(p - c)) - rt
    Rh = float(snake_R(np.float32(Y_H)))
    head = sd_ellipsoid(p, (Rh * 0.8, Y_H + 0.1, 0.0), (0.11, 0.16, 0.11))
    return np.minimum(d * 0.9, head)


def wing(p):
    ax, y, z = np.abs(p[..., 0]), p[..., 1], p[..., 2]
    d2 = np.full(ax.shape, 1e3, np.float32)
    for (x0, y0), (x1, y1) in zip(LEAD[:-1], LEAD[1:]):  # the leading edge
        d2 = np.minimum(d2, sd_capsule2(ax, y, x0, y0, x1, y1, 0.085, 0.07))
    for x0, y0, deg, L in FEATHERS:  # the feathers, hanging outward and down
        a = np.radians(deg)
        d2 = np.minimum(d2, sd_capsule2(ax, y, x0, y0, x0 + L * np.cos(a), y0 + L * np.sin(a), 0.075, 0.04))
    zoff = -0.06 - 0.22 * ax
    dz = np.abs(z - zoff) - 0.04
    return np.minimum(np.maximum(d2, dz), 0) + np.sqrt(np.maximum(d2, 0) ** 2 + np.maximum(dz, 0) ** 2)


def caduceus_parts(p):
    rod = sd_vcyl(p, 0.065, -1.62, 1.3)
    ball = sd_sphere(p, (0, 1.43, 0), 0.16)
    a = snake(p)
    b = snake(p * np.array([-1, 1, 1], np.float32))
    w = wing(p) * 0.85
    return [rod, ball, a, b, w]


# ---------- Rendering ----------
def rot_y(a):
    c, s = np.cos(a), np.sin(a)
    return np.array([[c, 0, s], [0, 1, 0], [-s, 0, c]], np.float32)


def rot_x(a):
    c, s = np.cos(a), np.sin(a)
    return np.array([[1, 0, 0], [0, c, -s], [0, s, c]], np.float32)


def render(parts_fn, tones, theta=0.0, tilt=0.0, half_extent=1.9, side_tone=None, size=G, ss=SS, M=None, tag_fn=None):
    """One keyframe -> (brightness uint8 [size, size], tag uint8 [size, size]).

    parts_fn(p) -> a list of SDFs (one per part) at object-space points p (..., 3); tones[i] — part i's tag.
    The object spins by theta about its own y axis, tilted by tilt toward the camera — or M (3 x 3, object -> world)
    for any rotation. half_extent: the half-width the frame shows at the object's middle (world units); the camera is
    at z = D looking down -z, y up. tag_fn(p_obj, part, n_obj) -> uint8 tags, if the tag should depend on where on
    the surface the LED looks (e.g. which rung of a ladder); side_tone: the tag of part 0's sides (normal across z)."""
    if M is None:
        M = rot_x(tilt) @ rot_y(theta)  # object -> world
    M = np.asarray(M, np.float32)
    Minv = M.T
    RES = size * ss

    def f_parts(pw):
        return parts_fn(pw @ Minv.T)

    def f(pw):
        return np.minimum.reduce(f_parts(pw))

    tanf = half_extent / D
    v, u = np.mgrid[0:RES, 0:RES].astype(np.float32)
    u = ((u + 0.5) / RES * 2 - 1) * tanf
    v = (1 - (v + 0.5) / RES * 2) * tanf
    rd = np.stack([u, v, -np.ones_like(u)], -1).reshape(-1, 3)
    rd /= length(rd)[:, None]
    ro = np.array([0, 0, D], np.float32)
    n = rd.shape[0]
    t = np.full(n, D - 2.6, np.float32)
    hit = np.zeros(n, bool)
    active = np.ones(n, bool)
    for _ in range(160):
        idx = np.nonzero(active)[0]
        if not len(idx):
            break
        p = ro + rd[idx] * t[idx, None]
        d = f(p)
        h = d < 1.5e-3
        hit[idx[h]] = True
        t[idx] += d * 0.8
        done = h | (t[idx] > D + 3)
        active[idx[done]] = False
    val = np.zeros(n, np.float32)
    tone = np.zeros(n, np.uint8)
    hi = np.nonzero(hit)[0]
    if len(hi):
        p = ro + rd[hi] * t[hi, None]
        e = 1e-3
        ks = np.array([[1, -1, -1], [-1, -1, 1], [-1, 1, -1], [1, 1, 1]], np.float32)
        nrm = sum(ks[i][None, :] * f(p + e * ks[i])[:, None] for i in range(4))
        nrm /= np.maximum(length(nrm), 1e-9)[:, None]
        L = np.array([-0.45, 0.55, 0.7], np.float32)
        L /= np.linalg.norm(L)
        V = -rd[hi]
        H = (L + V) / length(L + V)[:, None]
        diff = np.maximum(nrm @ L, 0)
        spec = np.maximum(np.sum(nrm * H, -1), 0) ** 48
        rim = (1 - np.maximum(np.sum(nrm * V, -1), 0)) ** 3
        val[hi] = np.clip(0.12 + 0.72 * diff + 0.45 * spec + 0.4 * rim, 0, 1)
        dp = np.stack(f_parts(p), -1)
        part = np.argmin(dp, -1)
        tone[hi] = np.asarray(tones, np.uint8)[part]
        if side_tone is not None:
            n_obj = nrm @ Minv.T
            side = (np.abs(n_obj[:, 2]) < 0.55) & (part == 0)
            tone[hi[side]] = side_tone
        if tag_fn is not None:
            tone[hi] = np.asarray(tag_fn(p @ Minv.T, part, nrm @ Minv.T)).astype(np.uint8)
    # down to the LEDs: brightness — the mean (misses count as dark), tone — the most common among the hits
    G_, S_ = size, ss
    val = val.reshape(G_, S_, G_, S_).transpose(0, 2, 1, 3).reshape(G_, G_, S_ * S_)
    hitb = hit.reshape(G_, S_, G_, S_).transpose(0, 2, 1, 3).reshape(G_, G_, S_ * S_)
    toneb = tone.reshape(G_, S_, G_, S_).transpose(0, 2, 1, 3).reshape(G_, G_, S_ * S_)
    out_v = val.mean(-1)
    best = np.zeros((G_, G_), np.int32)
    out_t = np.zeros((G_, G_), np.uint8)
    for tv in (np.unique(toneb[hitb]) if tag_fn is not None else
               sorted(set(tones) | ({side_tone} if side_tone is not None else set()))):
        cnt = np.sum((toneb == tv) & hitb, -1)
        m = cnt > best
        best[m] = cnt[m]
        out_t[m] = tv
    return np.clip(out_v * 255 + 0.5, 0, 255).astype(np.uint8), out_t


def hue_rgb(h):  # h 0..255 -> full-saturation RGB 0..1
    h = (h % 256) / 256 * 6
    i = np.floor(h).astype(int) % 6
    f = h - np.floor(h)
    q, t = 1 - f, f
    one, zero = np.ones_like(f), np.zeros_like(f)
    r = np.choose(i, [one, q, zero, zero, t, one])
    g = np.choose(i, [t, one, one, q, zero, zero])
    b = np.choose(i, [zero, zero, t, one, one, q])
    return np.stack([r, g, b], -1)


def led_image(val, tone, hue=0, pitch=7):
    """What the board would show (LED dots), for the contact sheet."""
    H, Wd = val.shape
    img = np.zeros((H * pitch, Wd * pitch, 3), np.float32)
    col = hue_rgb(tone.astype(np.float32) + hue) * (val[..., None] / 255.0)
    yy, xx = np.mgrid[0:pitch, 0:pitch]
    c = (pitch - 1) / 2
    dot = np.clip(2.6 - np.sqrt((xx - c) ** 2 + (yy - c) ** 2), 0, 1)
    for j in range(H):
        for i in range(Wd):
            cc = col[j, i] if val[j, i] > 8 else np.array([0.05, 0.05, 0.05])
            img[j * pitch:(j + 1) * pitch, i * pitch:(i + 1) * pitch] = dot[..., None] * cc
    return Image.fromarray((np.clip(img, 0, 1) * 255).astype(np.uint8))


def sheet(frames, path, cols=6, pick=12, hue=0):
    idx = np.linspace(0, len(frames) - 1, pick).round().astype(int)
    ims = [led_image(*frames[i], hue=hue) for i in idx]
    w, h = ims[0].size
    rows = (len(ims) + cols - 1) // cols
    out = Image.new("RGB", (cols * w, rows * h))
    for k, im in enumerate(ims):
        out.paste(im, ((k % cols) * w, (k // cols) * h))
    out = out.resize((out.width // 2, out.height // 2), Image.LANCZOS)
    out.save(path)


def write_keyframes(path, name, frames, comment=""):
    """frames: [(brightness, tag), ...], each [h, w] uint8 -> a header with NAME_DATA and `static const Keyframes NAME`
    (rave.h) — what a scene includes. Decimal, mostly "0,": git keeps it small."""
    h, w = frames[0][0].shape
    with open(path, "w") as f:
        f.write(f"// Generated by {comment or 'a tools/rave_model_*.py script'}: {len(frames)} keyframes of {w} x {h} LEDs,"
                " (brightness, tag) per LED, row by row\n#pragma once\n")
        f.write(f"static const uint8_t {name}_DATA[] = {{\n")
        for v, t in frames:
            inter = np.stack([v.reshape(-1), t.reshape(-1)], -1).reshape(-1)
            f.write("  " + ",".join(str(b) for b in inter) + ",\n")
        f.write(f"}};\nstatic const Keyframes {name} = {{{name}_DATA, {w}, {h}, {len(frames)}}};\n")
    return path


def c_array(name, frames):
    lines = [f"static const uint8_t {name}[{len(frames)}][KF_G * KF_G * 2] = {{"]
    for v, t in frames:
        inter = np.stack([v.reshape(-1), t.reshape(-1)], -1).reshape(-1)
        lines.append("  {" + ",".join(str(b) for b in inter) + "},")  # (decimal: mostly "0," — half the size of hex)
    lines.append("};")
    return "\n".join(lines)


def main():
    ap = argparse.ArgumentParser()
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    ap.add_argument("--out", default=os.path.join(root, "firmware", "PharmacyRave"))
    ap.add_argument("--frames-cross", type=int, default=48)
    ap.add_argument("--frames-caduceus", type=int, default=72)
    ap.add_argument("--sheet", metavar="DIR", help="also write contact sheets there")
    ap.add_argument("--only", choices=["cross", "caduceus"])
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    sets = {}
    if a.only in (None, "cross"):  # the cross looks the same after half a turn: frames over 180°
        sets["cross"] = [render(cross_parts, CROSS_TONES, np.pi * k / a.frames_cross, np.radians(14), 1.98, side_tone=64)
                         for k in range(a.frames_cross)]
        print("cross:", len(sets["cross"]), "frames")
    if a.only in (None, "caduceus"):
        sets["caduceus"] = [render(caduceus_parts, CAD_TONES, 2 * np.pi * k / a.frames_caduceus, np.radians(8), 1.9)
                            for k in range(a.frames_caduceus)]
        print("caduceus:", len(sets["caduceus"]), "frames")
    if a.sheet:
        os.makedirs(a.sheet, exist_ok=True)
        for name, fr in sets.items():
            sheet(fr, os.path.join(a.sheet, f"sheet_{name}.png"))
    if a.only is None:
        with open(os.path.join(a.out, "models.h"), "w") as f:
            f.write("// Generated by tools/rave_models.py: PharmacyRave's keyframes, (brightness, tone) per LED, row by row\n")
            f.write("#pragma once\n#include <stdint.h>\n")
            f.write(f"#define KF_G {G}\n#define CROSS_N {len(sets['cross'])}\n#define CAD_N {len(sets['caduceus'])}\n")
            f.write(c_array("CROSS_KF", sets["cross"]) + "\n")
            f.write(c_array("CAD_KF", sets["caduceus"]) + "\n")
        print("models.h written to", a.out)


if __name__ == "__main__":
    main()
