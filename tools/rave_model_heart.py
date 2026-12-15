"""rave_model_heart.py — PharmacyRave's HEART scene: its keyframes and its arteries.

The heart: a plump glossy love-heart with an anatomical touch — a groove down its front splitting it into two ventricles,
coronary arteries along the groove and round the side, the aortic arch with three branches on top, the pulmonary trunk
and the vena cava rising behind — modelled as signed distance fields (tools/rave_models.py's helpers) and ray-marched
with rave_models' marcher under the heart's own wet, glossy light. Two keyframe dimensions: a pump phase (swollen ..
relaxed .. contracted) x a sway (a turn about its long axis, -SWAY..+SWAY degrees), so a beat plays a real contraction
(the ventricles squeeze and wring, the apex rises, the great vessels swell with the blood).

The arteries: a branching tree over the whole glass from under the heart to the edge, rasterised to the 66 x 66 LEDs:
per LED its cover (0..255, with a halo the pulse lights up), its path length from the heart (the pulse travels it) and
a tag (the branch's generation and a hue).

  .venv/bin/python tools/rave_model_heart.py [--sheet build/rave/heart] [--quick]

Writes firmware/PharmacyRave/models_heart.h: KF_HEART (HEART_NP pump phases x HEART_NS sways, frame = pump * NS + sway),
HEART_PUMPS and HEART_VES[66 * 66 * 3] (cover, path, tag); --sheet: model_all.png (every keyframe, hued as the scene
does), with --quick: model_quick.png and vessels.png.
"""
import argparse
import os
import sys

import numpy as np
from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import rave_models as rm  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
S = 58               # a keyframe's LEDs across
HE = 1.42            # the half-width it shows (world units) — the heart's origin in the middle
SWAY = 34.0          # degrees either side
NS = 9               # sways
PUMPS = [-1.0, -0.45, 0.0, 0.4, 0.75, 1.0]  # the pump phases: < 0 swollen, 0 relaxed, 1 contracted
TILT = np.radians(12)
ROLL = np.radians(-9)

# Part ids (the tag's low 3 bits); the tag's bits 3..4 — how lit the surface is (0 in shadow .. 3); bit 5 — the gloss
P_RV, P_LV, P_AORTA, P_PULM, P_CAVA, P_CORO = 1, 2, 3, 4, 5, 6
PREVIEW_HUE = {0: 0, P_RV: 251, P_LV: 5, P_AORTA: 24, P_PULM: 156, P_CAVA: 140, P_CORO: 20}  # (as the scene: +the hue)


# ---------- SDF helpers ----------
def smin(a, b, k):
    h = np.maximum(k - np.abs(a - b), 0) / k
    return np.minimum(a, b) - h * h * k * 0.25


def sd_capsule(p, a, b, ra, rb):
    a = np.asarray(a, np.float32)
    b = np.asarray(b, np.float32)
    pa, ba = p - a, b - a
    h = np.clip(np.sum(pa * ba, -1) / np.dot(ba, ba), 0, 1)
    return rm.length(pa - ba * h[..., None]) - (ra + (rb - ra) * h)


def sd_tube(p, pts, radii):
    """A tube along a polyline (capsules end to end), its radius from radii[i] to radii[i + 1] along each segment."""
    d = None
    for i in range(len(pts) - 1):
        e = sd_capsule(p, pts[i], pts[i + 1], radii[i], radii[i + 1])
        d = e if d is None else np.minimum(d, e)
    return d


def arc(c, r, a0, a1, n, z=0.0, dz=0.0):
    """Points on an arc in the x-y plane about c, from angle a0 to a1 (degrees), z drifting by dz."""
    out = []
    for k in range(n + 1):
        a = np.radians(a0 + (a1 - a0) * k / n)
        out.append((c[0] + r * np.cos(a), c[1] + r * np.sin(a), z + dz * k / n))
    return out


def rot_z(a):
    c, s = np.cos(a), np.sin(a)
    return np.array([[c, -s, 0], [s, c, 0], [0, 0, 1]], np.float32)


# ---------- The heart ----------
def body_sdf(p, s):
    """The muscle: two lobes and the ventricles down to the apex. s: the pump (< 0 swollen, 1 contracted)."""
    sq, sw = max(s, 0.0), max(-s, 0.0)
    x, y, z = p[..., 0], p[..., 1], p[..., 2]
    # contracting, the ventricles wring: the lower body twists about the long axis, more toward the apex
    tw = np.radians(16) * sq * np.clip((0.4 - y) / 1.3, 0, 1)
    c, si = np.cos(tw), np.sin(tw)
    q = np.stack([x * c - z * si, y, x * si + z * c], -1)
    lo = 1 + 0.07 * sw - 0.05 * sq
    lr = (0.58 * lo, 0.56 * lo, 0.48 * (1 + 0.1 * sw - 0.08 * sq))
    yl, xl = 0.36 + 0.03 * sq, 0.47 * (1 + 0.03 * sw - 0.03 * sq)
    lobes = np.minimum(rm.sd_ellipsoid(q, (-xl, yl, 0), lr), rm.sd_ellipsoid(q, (xl, yl, 0), lr))
    ax, ay = 0.03, -1.02 + 0.17 * sq - 0.06 * sw   # the apex (a touch to the right, as a real heart's)
    fw = 1 + 0.1 * sw - 0.17 * sq                   # the ventricles' girth
    zf = 0.8 * (1 + 0.08 * sw - 0.1 * sq)           # and depth
    qz = np.stack([q[..., 0], q[..., 1], q[..., 2] / zf], -1)
    vent = None
    for sx in (-1, 1):
        e = sd_capsule(qz, (sx * 0.4 * fw, 0.22, 0), (ax, ay, 0), 0.5 * fw, 0.06)
        vent = e if vent is None else smin(vent, e, 0.16)
    vent = vent * zf
    return smin(lobes, vent, 0.22)


GROOVE = [(-0.01, 0.66), (0.0, 0.3), (0.05, -0.1), (0.08, -0.5), (0.05, -0.88)]  # down the front (x, y)
CIRC = [(0.0, 0.32), (0.3, 0.14), (0.62, 0.04), (0.9, -0.1)]                      # a branch round the right
CENTER = np.array([0.0, 0.2, 0.0], np.float32)  # the object point in the frame's middle (the whole outline's middle)


def groove_x(y):
    ys = [g[1] for g in GROOVE][::-1]
    xs = [g[0] for g in GROOVE][::-1]
    return np.interp(y, ys, xs)


def coronary_sdf(p, body, r):
    """Arteries lying on the front of the muscle along 2D curves: a tube about the surface where (x, y) is on the curve."""
    x, y, z = p[..., 0], p[..., 1], p[..., 2]
    d2 = np.full(x.shape, 1e3, np.float32)
    for line, rr in ((GROOVE, 1.0), (CIRC, 0.8)):
        for (x0, y0), (x1, y1) in zip(line[:-1], line[1:]):
            d2 = np.minimum(d2, rm.sd_capsule2(x, y, x0, y0, x1, y1, 0, 0) / rr)
    d2 = np.where(z > 0.05, d2, 1e3)
    return np.sqrt(d2 * d2 + body * body) - r


def heart_parts(s):
    sq = max(s, 0.0)
    sw = max(-s, 0.0)
    gv = 1 + 0.3 * sq - 0.1 * sw  # the great vessels swell as the blood is pushed out
    zA = -0.18
    aorta_pts = [(0.06, 0.45, zA), (0.06, 0.95, zA)] + arc((0.34, 0.98), 0.28, 180, 0, 8, zA, -0.1) + \
        [(0.62, 0.7, zA - 0.14), (0.64, 0.45, zA - 0.2)]
    branches = []
    for a in (140, 102, 64):
        ar = np.radians(a)
        bx, by = 0.34 + 0.28 * np.cos(ar), 0.98 + 0.28 * np.sin(ar)
        branches.append(((bx, by, zA - 0.05), (bx + 0.07 * np.cos(ar), by + 0.3, zA - 0.05)))
    pulm = [(-0.14, 0.5, -0.32), (-0.2, 0.92, -0.34), (-0.36, 1.06, -0.36), (-0.6, 1.08, -0.38)]
    cava = [(-0.52, 0.5, -0.12), (-0.54, 0.9, -0.12), (-0.55, 1.2, -0.12)]

    def parts(p):
        p = p + CENTER
        body = body_sdf(p, s)
        ra = 0.15 * gv
        aorta = sd_tube(p, aorta_pts, [ra] * len(aorta_pts))
        for b0, b1 in branches:
            aorta = smin(aorta, sd_capsule(p, b0, b1, 0.075 * gv, 0.06 * gv), 0.06)
        pt = sd_tube(p, pulm, [0.13 * gv, 0.12 * gv, 0.1 * gv, 0.085 * gv])
        cv = sd_tube(p, cava, [0.12, 0.12, 0.12])
        coro = coronary_sdf(p, body, 0.05 * (1 + 0.2 * sq))
        return [body, aorta, pt, cv, coro]

    return parts


KEY = np.array([-0.5, 0.62, 0.62], np.float32)
KEY /= np.linalg.norm(KEY)
FILL = np.array([0.65, -0.35, 0.5], np.float32)
FILL /= np.linalg.norm(FILL)
HALF = KEY + np.array([0, 0, 1], np.float32)
HALF /= np.linalg.norm(HALF)


def render_heart(parts_fn, M, size=S, ss=rm.SS, half_extent=HE):
    """rave_models.render's ray-marcher with the heart's own light — wet and glossy: a key light from the upper left
    (wrapped), a dim fill from the lower right, a broad specular, a rim, the creases darkened (ambient occlusion) — and
    its tags: part | how lit (0..3) << 3 | gloss << 5. -> (brightness uint8 [size, size], tag uint8 [size, size])"""
    M = np.asarray(M, np.float32)
    Minv = M.T
    res = size * ss

    def f_parts(pw):
        return parts_fn(pw @ Minv.T)

    def f(pw):
        return np.minimum.reduce(f_parts(pw))

    tanf = half_extent / rm.D
    v, u = np.mgrid[0:res, 0:res].astype(np.float32)
    u = ((u + 0.5) / res * 2 - 1) * tanf
    v = (1 - (v + 0.5) / res * 2) * tanf
    rd = np.stack([u, v, -np.ones_like(u)], -1).reshape(-1, 3)
    rd /= rm.length(rd)[:, None]
    ro = np.array([0, 0, rm.D], np.float32)
    n = rd.shape[0]
    t = np.full(n, rm.D - 2.6, np.float32)
    hit = np.zeros(n, bool)
    active = np.ones(n, bool)
    for _ in range(170):
        idx = np.nonzero(active)[0]
        if not len(idx):
            break
        p = ro + rd[idx] * t[idx, None]
        d = f(p)
        h = d < 1.5e-3
        hit[idx[h]] = True
        t[idx] += d * 0.8
        active[idx[h | (t[idx] > rm.D + 3)]] = False
    val = np.zeros(n, np.float32)
    tag = np.zeros(n, np.uint8)
    hi = np.nonzero(hit)[0]
    if len(hi):
        p = ro + rd[hi] * t[hi, None]
        e = 1e-3
        ks = np.array([[1, -1, -1], [-1, -1, 1], [-1, 1, -1], [1, 1, 1]], np.float32)
        nrm = sum(ks[i][None, :] * f(p + e * ks[i])[:, None] for i in range(4))
        nrm /= np.maximum(rm.length(nrm), 1e-9)[:, None]
        V = -rd[hi]
        nv = np.clip(np.sum(nrm * V, -1), 0, 1)
        key = np.clip((nrm @ KEY + 0.3) / 1.3, 0, 1)
        fill = np.clip(nrm @ FILL, 0, 1)
        spec = np.clip(nrm @ HALF, 0, 1) ** 28
        rim = (1 - nv) ** 2.5
        ao = np.clip(f(p + nrm * 0.14) / 0.14, 0.25, 1)
        lit = ao * (0.09 + 0.72 * key ** 1.6 + 0.14 * fill)
        val[hi] = np.clip(lit + 0.7 * spec + 0.32 * rim, 0, 1)
        part = np.argmin(np.stack(f_parts(p), -1), -1)
        p_obj = p @ Minv.T
        ids = np.array([0, P_AORTA, P_PULM, P_CAVA, P_CORO])[part]
        lv = (p_obj[:, 0] + CENTER[0]) > groove_x(p_obj[:, 1] + CENTER[1])
        ids = np.where(part == 0, np.where(lv, P_LV, P_RV), ids)
        lvl = np.clip((lit * 4.6).astype(int), 0, 3)
        gloss = spec > 0.72
        tag[hi] = (ids | (lvl << 3) | (gloss.astype(int) << 5)).astype(np.uint8)
    G_, S_ = size, ss
    val = val.reshape(G_, S_, G_, S_).transpose(0, 2, 1, 3).reshape(G_, G_, S_ * S_)
    hitb = hit.reshape(G_, S_, G_, S_).transpose(0, 2, 1, 3).reshape(G_, G_, S_ * S_)
    tagb = tag.reshape(G_, S_, G_, S_).transpose(0, 2, 1, 3).reshape(G_, G_, S_ * S_)
    out_v = val.mean(-1)
    best = np.zeros((G_, G_), np.int32)
    out_t = np.zeros((G_, G_), np.uint8)
    for tv in np.unique(tagb[hitb]):
        cnt = np.sum((tagb == tv) & hitb, -1)
        m = cnt > best
        best[m] = cnt[m]
        out_t[m] = tv
    return np.clip(out_v * 255 + 0.5, 0, 255).astype(np.uint8), out_t


def heart_frame(yaw_deg, s, size=S, ss=rm.SS):
    M = rot_z(ROLL) @ rm.rot_x(TILT) @ rm.rot_y(np.radians(yaw_deg))
    return render_heart(heart_parts(s), M, size=size, ss=ss)


# ---------- The arteries over the glass ----------
def grow_tree(seed=5, n_trunks=7, r0=10.0):
    """Segments (x0, y0, x1, y1, half-width, path at the start, generation, hue) in LED units from the middle (y down).
    Each trunk owns a sector of the circle; at each fork the sector is split between the two branches, so the tree fans
    out evenly to the edge of the glass."""
    rng = np.random.default_rng(seed)
    segs = []
    base = rng.uniform(0, 2 * np.pi)

    def walk(x, y, ang, hw, path, gen, hue, lo, hi, curl=0.0):
        step = 0.6
        fork = rng.uniform(4.5, 7.5)
        dist = 0.0
        while True:
            r = np.hypot(x, y)
            if r > 34.5:
                return
            mid = 0.5 * (lo + hi)
            radial = mid + (np.arctan2(y, x) - mid + np.pi) % (2 * np.pi) - np.pi  # (unwrapped about the sector)
            want = np.clip(radial, lo, hi)
            want = lo + (hi - lo) * 0.5 if gen == 0 and r < 13 else want
            d = (want - ang + np.pi) % (2 * np.pi) - np.pi
            ang += 0.1 * d + curl + rng.normal(0, 0.09)
            nx, ny = x + step * np.cos(ang), y + step * np.sin(ang)
            segs.append((x, y, nx, ny, hw, path, gen, hue))
            x, y, path, dist = nx, ny, path + step, dist + step
            hw = max(0.32, hw * 0.992)
            if dist >= fork and gen < 3 and r < 29:
                side = rng.choice([-1, 1])
                c_lo, c_hi = (lo, mid) if side < 0 else (mid, hi)
                lo, hi = (mid, hi) if side < 0 else (lo, mid)
                walk(x, y, ang + side * 0.5, hw * 0.78, path, gen + 1, (hue + int(rng.integers(8, 24))) % 64,
                     c_lo, c_hi, -curl)
                ang -= side * 0.15
                hw *= 0.9
                gen += 1
                fork = dist + rng.uniform(4.5 + 1.5 * gen, 7 + 2 * gen)

    for t in range(n_trunks):
        a0 = base + 2 * np.pi * t / n_trunks
        a1 = a0 + 2 * np.pi / n_trunks
        a = 0.5 * (a0 + a1) + rng.normal(0, 0.1)
        # (angles kept continuous across the sector: arctan2 wraps at +-pi)
        walk(r0 * np.cos(a), r0 * np.sin(a), a, 0.9, 0.0, 0, int(rng.integers(0, 64)), a0, a1,
             (1 if t % 2 else -1) * 0.025)
    return np.array(segs, np.float32)


def raster_tree(segs, halo=1.6):
    """Per LED: cover (1 inside the vessel, falling to 0 over the halo), path length at the nearest point, tag."""
    j, i = np.mgrid[0:rm.G, 0:rm.G].astype(np.float32)
    u, w = i + 0.5 - 33, j + 0.5 - 33
    best = np.zeros(u.shape, np.float32)
    path = np.zeros(u.shape, np.float32)
    tag = np.zeros(u.shape, np.int32)
    for x0, y0, x1, y1, hw, p0, gen, hue in segs:
        bx, by = x1 - x0, y1 - y0
        L2 = bx * bx + by * by
        h = np.clip(((u - x0) * bx + (w - y0) * by) / L2, 0, 1)
        d = np.hypot(u - x0 - bx * h, w - y0 - by * h)
        cov = np.where(d <= hw, 1.0, np.clip(0.62 * (1 - (d - hw) / halo), 0, 1)).astype(np.float32)
        m = cov > best
        best[m] = cov[m]
        path[m] = (p0 + h * np.sqrt(L2))[m]
        tag[m] = int(gen) << 6 | (int(hue) & 63)
    on = np.hypot(u, w) <= 32.6
    best *= on
    return (np.clip(best * 255 + 0.5, 0, 255).astype(np.uint8), np.clip(path * 4, 0, 255).astype(np.uint8),
            tag.astype(np.uint8))


# ---------- Output ----------
def preview(frames, path, cols, hue_of=PREVIEW_HUE, pitch=7):
    ims = []
    for v, t in frames:
        tt = t.astype(np.int32)
        lut = np.array([hue_of.get(x, 0) for x in range(8)], np.int32)
        hues = (lut[tt & 7] + np.array([-28, -16, -6, 0])[tt >> 3 & 3] + (tt >> 5 & 1) * 30) % 256
        ims.append(rm.led_image(v, hues.astype(np.uint8), pitch=pitch))
    w, h = ims[0].size
    rows = (len(ims) + cols - 1) // cols
    out = Image.new("RGB", (cols * w, rows * h))
    for k, im in enumerate(ims):
        out.paste(im, ((k % cols) * w, (k // cols) * h))
    out.save(path)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default=os.path.join(ROOT, "firmware", "PharmacyRave", "models_heart.h"))
    ap.add_argument("--sheet", default=os.path.join(ROOT, "build", "rave", "heart"))
    ap.add_argument("--quick", action="store_true", help="a few frames at 2x supersampling, no header")
    a = ap.parse_args()
    os.makedirs(a.sheet, exist_ok=True)
    if a.quick:
        fr = [heart_frame(y, s, ss=2) for y in (-SWAY, 0, SWAY) for s in (PUMPS[0], 0.0, 1.0)]
        preview(fr, os.path.join(a.sheet, "model_quick.png"), 3)
        segs = grow_tree()
        cov, pth, tg = raster_tree(segs)
        hues = (tg & 63) * 2
        core = np.where(cov > 160, cov, 0).astype(np.uint8)
        im = Image.new("RGB", (66 * 7 * 2, 66 * 7))
        im.paste(rm.led_image(core, hues.astype(np.uint8)), (0, 0))
        im.paste(rm.led_image(np.where(cov > 0, 200, 0).astype(np.uint8), (pth.astype(np.int32) * 2 % 256).astype(np.uint8)),
                 (66 * 7, 0))
        im.save(os.path.join(a.sheet, "vessels.png"))
        print("segments", len(segs), "lit", int((cov > 150).sum()), "max path", pth.max() / 4)
        return
    frames = []  # pump-major: a row of sways for each pump phase (kf_pair blends the sway, the scene the pump)
    for s in PUMPS:
        for k in range(NS):
            frames.append(heart_frame(-SWAY + 2 * SWAY * k / (NS - 1), s))
        print(f"pump {s:+.2f}: {NS} sways", flush=True)
    segs = grow_tree()
    cov, pth, tg = raster_tree(segs)
    preview(frames, os.path.join(a.sheet, "model_all.png"), NS)
    rm.write_keyframes(a.out, "KF_HEART", frames, "tools/rave_model_heart.py")
    with open(a.out, "a") as f:
        f.write(f"#define HEART_NS {NS}  // sways, {-SWAY:.0f}..{SWAY:.0f} degrees (frame = pump phase * HEART_NS + sway)\n")
        f.write(f"#define HEART_NP {len(PUMPS)}  // pump phases: " + ", ".join(f"{p:g}" for p in PUMPS) +
                " (< 0 swollen, 0 relaxed, 1 contracted)\n")
        f.write(f"#define HEART_NP_REST {PUMPS.index(0.0)}  // the relaxed phase\n")
        f.write("static const float HEART_PUMPS[HEART_NP] = {" + ", ".join(f"{p:.2f}f" for p in PUMPS) + "};\n")
        f.write("// The arteries over the glass, per LED (66 x 66, row by row): cover 0..255 (the halo below ~150), the path\n"
                "// from the heart (x 4 LED units), tag (generation << 6 | hue 0..63)\n")
        f.write("static const uint8_t HEART_VES[66 * 66 * 3] = {\n")
        inter = np.stack([cov.reshape(-1), pth.reshape(-1), tg.reshape(-1)], -1).reshape(-1)
        for r in range(0, len(inter), 66 * 3):
            f.write("  " + ",".join(str(b) for b in inter[r:r + 66 * 3]) + ",\n")
        f.write("};\n")
    kb = len(frames) * S * S * 2 / 1024
    print(f"{len(frames)} frames of {S} x {S}: {kb:.0f} KB + arteries {66 * 66 * 3 / 1024:.0f} KB -> {a.out}")


if __name__ == "__main__":
    main()
