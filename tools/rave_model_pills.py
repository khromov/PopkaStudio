"""rave_model_pills.py — the keyframes of PharmacyRave's "pills" scene (firmware/PharmacyRave/scene_pills.h): a two-tone
gelatin capsule (a cap over a body, a dark seam where the cap's lip sits) and one cracked-open half (a hollow cup, its
inside a third tone), each tumbling end over end (about the sprite's x axis) through a full turn. The scene turns them
in the panel's plane itself (a cheap 2D rotation), so the two together give any orientation of the capsule's axis.

Each comes at two sizes — the scene samples the small one for pills under ~20 LEDs long (no aliasing), the large one
for the rest (up to the drop's hero, ~55 LEDs). Both sets share one scale (LEDs per model unit) per size, so a cracked
capsule's halves line up with the whole one. Tags (not hues — the scene maps them per pill): 0 the cap, 1 the body,
2 the seam (the cap's lip), 3 a half's inside.

  .venv/bin/python tools/rave_model_pills.py [--sheet build/rave/pills]

Writes firmware/PharmacyRave/models_pills.h: PILLS_CAP_L, PILLS_CAP_S, PILLS_HALF_L, PILLS_HALF_S (Keyframes, rave.h),
their scales (PILLS_PPU_*), the half's offset from the capsule's middle (PILLS_HALF_D) and, per frame, the box where it
is lit (PILLS_BOX_*: x0, y0, x1, y1 — the scene's quick reject).
"""
import argparse
import os
import sys

import numpy as np
from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import rave_models as rm  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

# ---------- The capsule (model units; its axis along y, the cap at +y) ----------
R_BODY = 0.315         # the body's radius
R_CAP = 0.34          # the cap's: a little wider, it slides over the body
Y_TIP = 1.0            # the tips: ±Y_TIP
Y_SEAM = 0.06          # the cap's lip (the visible seam)
SEAM_W = 0.075         # the lip's band (tag 2)
T_SHELL = 0.055        # a half's wall
HALF_LEN = 1.04        # a cracked half: from its open end to its tip
HALF_D = 0.47          # its middle from the whole capsule's middle (along the axis)

TAG_CAP, TAG_BODY, TAG_SEAM, TAG_IN = 0, 1, 2, 3


def sd_seg_y(p, y0, y1, r):
    """A capsule along y from y0 to y1 (the hemispheres' middles), radius r."""
    y = np.clip(p[..., 1], y0, y1)
    q = p.copy()
    q[..., 1] = p[..., 1] - y
    return rm.length(q) - r


def capsule_parts(p):
    body = sd_seg_y(p, -Y_TIP + R_BODY, 0.30, R_BODY)
    # the cap: from its lip (Y_SEAM, flat) up to its rounded tip; a capped cylinder ∪ a hemisphere, with a rounded lip
    cap = np.maximum(sd_seg_y(p, Y_SEAM - 1.0, Y_TIP - R_CAP, R_CAP), Y_SEAM - p[..., 1])
    return [cap, body]


def capsule_tags(p, part, n):
    y = p[..., 1]
    t = np.where(y > Y_SEAM, TAG_CAP, TAG_BODY)
    t = np.where((part == 0) & (y < Y_SEAM + SEAM_W), TAG_SEAM, t)
    return t


def half_parts(p):
    """One cracked-open half, its middle at the origin: a hollow cup, the rounded tip at +y, open at the bottom."""
    y_open = -HALF_LEN / 2
    y_hemi = HALF_LEN / 2 - R_CAP  # the tip hemisphere's middle
    q = p
    outer = sd_seg_y(q, y_open - 1.0, y_hemi, R_CAP)
    shell = np.abs(outer + T_SHELL / 2) - T_SHELL / 2
    cup = np.maximum(shell, y_open - q[..., 1])
    return [cup]


def half_tags(p, part, n):
    y = p[..., 1]
    y_open = -HALF_LEN / 2
    y_hemi = HALF_LEN / 2 - R_CAP
    # the inside: the normal points toward the axis (or the hemisphere's middle), or the cut lip
    rad = p.copy()
    rad[..., 1] = np.where(y > y_hemi, y - y_hemi, 0)
    inward = np.sum(rad * n, -1) < 0
    lip = y < y_open + 0.02
    return np.where(inward | lip, TAG_IN, TAG_CAP)


def dilate(m, r):
    """The mask m grown by a disk of radius r (pixels)."""
    R = int(np.ceil(r))
    p = np.pad(m, R)
    out = np.zeros_like(p)
    for dy in range(-R, R + 1):
        for dx in range(-R, R + 1):
            if dx * dx + dy * dy <= r * r + 1e-6:
                out |= np.roll(np.roll(p, dy, 0), dx, 1)
    return out[R:-R, R:-R]


def finish(v, halo):
    """Brightness for the LEDs: the shading lifted (the dark side stays visible over a busy background), and a dark
    outline baked in — values 1..7 mean "a capsule's edge here": the scene darkens whatever lies behind it."""
    f = v.astype(np.float32) / 255
    out = np.where(f > 0.01, f ** 0.6, 0)
    out = np.clip(out * 255 + 0.5, 0, 255).astype(np.uint8)
    lit = out >= 8
    ring = dilate(lit, halo) & ~lit
    out[~lit] = 0
    out[ring] = 4
    return out


def frames(parts_fn, tag_fn, n, size, ppu, crop_w, halo):
    """n frames of a full end-over-end turn (about x), size × size rendered, cropped to crop_w columns."""
    he = size / (2 * ppu)
    c0 = (size - crop_w) // 2
    out = []
    for k in range(n):
        th = 2 * np.pi * k / n
        v, t = rm.render(parts_fn, [0, 0], size=size, half_extent=he, M=rm.rot_x(th), tag_fn=tag_fn)
        assert not v[:, :c0].any() and not v[:, c0 + crop_w:].any(), "cropped a lit column"
        vc, tc = v[:, c0:c0 + crop_w], t[:, c0:c0 + crop_w]
        assert not vc[:, :int(halo)].any() and not vc[:, -int(halo):].any(), "no room for the outline"
        assert not vc[:int(halo)].any() and not vc[-int(halo):].any(), "no room for the outline"
        out.append((np.ascontiguousarray(finish(vc, halo)), np.ascontiguousarray(tc)))
    return out


def boxes(fr):
    b = []
    for v, _ in fr:
        ys, xs = np.nonzero(v)
        b.append((xs.min(), ys.min(), xs.max(), ys.max()) if len(xs) else (0, 0, -1, -1))
    return b


def preview(fr, path, cols=8, pick=16):
    """A contact sheet with the tags shown as distinct hues (cap red, body blue, seam yellow, inside green)."""
    hues = np.array([0, 160, 40, 90], np.float32)
    idx = np.linspace(0, len(fr) - 1, pick).round().astype(int)
    ims = []
    for i in idx:
        v, t = fr[i]
        vv = np.where(v < 8, np.where(v > 0, 9, 0), v).astype(np.uint8)  # (the outline: faint)
        tt = np.where((v > 0) & (v < 8), 200, hues[t]).astype(np.uint8)
        ims.append(rm.led_image(vv, tt, pitch=9))
    w = max(im.size[0] for im in ims)
    h = max(im.size[1] for im in ims)
    rows = (len(ims) + cols - 1) // cols
    out = Image.new("RGB", (cols * (w + 6), rows * (h + 6)), (25, 25, 25))
    for k, im in enumerate(ims):
        out.paste(im, ((k % cols) * (w + 6), (k // cols) * (h + 6)))
    out.save(path)


def c_boxes(name, b):
    return (f"static const uint8_t {name}[{len(b)}][4] = {{" +
            ",".join("{%d,%d,%d,%d}" % tuple(max(0, int(x)) for x in bb) for bb in b) + "};\n")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default=os.path.join(ROOT, "firmware", "PharmacyRave", "models_pills.h"))
    ap.add_argument("--sheet", metavar="DIR", help="also contact sheets of the four sets there")
    ap.add_argument("--n-cap", type=int, default=64)
    ap.add_argument("--n-half", type=int, default=48)
    a = ap.parse_args()
    # (size rendered, LEDs per unit, width kept): the large set — a capsule ~36 LEDs long; the small — ~16
    PPU_L, PPU_S = 17.5, 7.8
    sets = {
        "CAP_L": frames(capsule_parts, capsule_tags, a.n_cap, 44, PPU_L, 20, 2.6),
        "CAP_S": frames(capsule_parts, capsule_tags, a.n_cap, 20, PPU_S, 10, 1.5),
        "HALF_L": frames(half_parts, half_tags, a.n_half, 30, PPU_L, 20, 2.6),
        "HALF_S": frames(half_parts, half_tags, a.n_half, 14, PPU_S, 10, 1.5),
    }
    tmp = a.out + ".tmp"
    total = 0
    with open(tmp, "w") as f:
        f.write("// Generated by tools/rave_model_pills.py: the pills scene's capsule and cracked half, tumbling end over end\n"
                "// (a full turn each), at two sizes. Tags: 0 cap, 1 body, 2 seam, 3 a half's inside.\n#pragma once\n")
        f.write(f"#define PILLS_PPU_L {PPU_L}f  // LEDs per model unit, the large sets\n")
        f.write(f"#define PILLS_PPU_S {PPU_S}f\n")
        f.write(f"#define PILLS_LEN 2.0f      // the capsule's length, model units\n")
        f.write(f"#define PILLS_HALF_D {HALF_D}f  // a half's middle from the capsule's middle, model units\n")
        for name, fr in sets.items():
            body = os.path.join(os.path.dirname(a.out), "_pills_kf.tmp")
            rm.write_keyframes(body, "PILLS_" + name, fr, "tools/rave_model_pills.py")
            txt = open(body).read()
            os.remove(body)
            f.write(txt.split("#pragma once\n", 1)[1])
            f.write(c_boxes("PILLS_BOX_" + name, boxes(fr)))
            h, w = fr[0][0].shape
            total += len(fr) * w * h * 2
            print(f"{name}: {len(fr)} frames of {w} x {h} = {len(fr) * w * h * 2} bytes")
    os.replace(tmp, a.out)
    print(f"total {total} bytes; written {a.out}")
    if a.sheet:
        os.makedirs(a.sheet, exist_ok=True)
        for name, fr in sets.items():
            preview(fr, os.path.join(a.sheet, f"model_{name.lower()}.png"))


if __name__ == "__main__":
    main()
