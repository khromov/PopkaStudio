"""rave_model_molecules.py — the keyframes of PharmacyRave's "molecules" scene: ball-and-stick serotonin and dopamine,
each spinning a full turn, ray-marched with tools/rave_models.py (numpy SDF, 4x supersampling) and cropped to where
they ever light up. Each LED's tag says which atom it shows: tag = atom index (0..31) on a ball, 32 + atom index on the
half of a bond nearest that atom — so the board can flash every atom with its own band and keep an element's hue.

  .venv/bin/python tools/rave_model_molecules.py [--frames 40] [--sheet build/rave/molecules] [--only sero|dopa]

Writes firmware/PharmacyRave/models_molecules.h: MOLECULES_KF_SERO and MOLECULES_KF_DOPA (write_keyframes), and for each molecule its
atoms (element, band) and their 3D positions, so the board can project them (halos, the burst) exactly as the
keyframes show them.
"""
import argparse
import os
import sys
from multiprocessing import Pool

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import rave_models as rm  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
EL_C, EL_N, EL_O, EL_H = 0, 1, 2, 3
EL_RAD = {EL_C: 0.40, EL_N: 0.40, EL_O: 0.39, EL_H: 0.25}  # ball radii, Å (ball-and-stick: heteroatoms as big as C)
BOND_R = 0.13                                                # stick radius, Å
SCALE = 0.29                                                 # world units per Å (the camera sits at D = 9)
TILT = np.radians(16)                                        # the spin axis leans toward the camera
HALF_EXT = 1.70                                              # the frame's half-width at the middle, world units


# ---------- Geometry ----------
def unit(v):
    return v / np.linalg.norm(v)


def place(a, b, c, bond, angle, dihedral):
    """The atom d bonded to c: |cd| = bond, angle b-c-d, dihedral a-b-c-d (degrees) — NeRF."""
    bc = unit(c - b)
    n = unit(np.cross(b - a, bc))
    m = np.cross(n, bc)
    th, ph = np.radians(angle), np.radians(dihedral)
    d2 = np.array([-bond * np.cos(th), bond * np.sin(th) * np.cos(ph), bond * np.sin(th) * np.sin(ph)])
    return c + d2[0] * bc + d2[1] * m + d2[2] * n


class Mol:
    def __init__(self):
        self.pos, self.el, self.bonds = [], [], []

    def add(self, p, el, bonded_to=()):
        self.pos.append(np.asarray(p, float))
        self.el.append(el)
        i = len(self.pos) - 1
        for j in bonded_to:
            self.bonds.append((j, i))
        return i

    def p(self, i):
        return self.pos[i]

    def sp2_out(self, c, n1, n2, bond, el):
        """A substituent on a ring atom c (ring neighbours n1, n2): in the ring's plane, straight out."""
        d = unit(unit(self.p(c) - self.p(n1)) + unit(self.p(c) - self.p(n2)))
        return self.add(self.p(c) + bond * d, el, [c])

    def sp3_pair(self, c, x, y, bond, el):
        """Two hydrogens on an sp3 atom c with heavy neighbours x, y (tetrahedral)."""
        a, b = unit(self.p(x) - self.p(c)), unit(self.p(y) - self.p(c))
        bis = -unit(a + b)
        n = unit(np.cross(a, b))
        h = np.radians(54.75)
        for s in (1, -1):
            self.add(self.p(c) + bond * (np.cos(h) * bis + s * np.sin(h) * n), el, [c])


def hexagon(m, center, r, a0, els):
    ids = []
    for k, el in enumerate(els):
        a = np.radians(a0 + 60 * k)
        ids.append(m.add(center + r * np.array([np.cos(a), np.sin(a), 0.0]), el))
    for k in range(6):
        m.bonds.append((ids[k], ids[(k + 1) % 6]))
    return ids


def serotonin(hyd=True):
    """5-hydroxytryptamine: an indole (benzene fused with a pyrrole), OH on C5, an ethylamine chain on C3."""
    m = Mol()
    # The benzene ring: C3a (top right), C4 (top), C5, C6, C7 (bottom), C7a (bottom right)
    c3a, c4, c5, c6, c7, c7a = hexagon(m, np.zeros(3), 1.40, 30, [EL_C] * 6)
    # The pyrrole on the C3a–C7a edge: a regular pentagon
    R5 = 1.40 / (2 * np.sin(np.radians(36)))
    cx = 1.40 * np.cos(np.radians(30)) + R5 * np.cos(np.radians(36))
    pent = lambda deg: np.array([cx + R5 * np.cos(np.radians(deg)), R5 * np.sin(np.radians(deg)), 0.0])
    c3 = m.add(pent(72), EL_C, [c3a])
    c2 = m.add(pent(0), EL_C, [c3])
    n1 = m.add(pent(-72), EL_N, [c2, c7a])
    o5 = m.sp2_out(c5, c4, c6, 1.36, EL_O)
    cb = m.sp2_out(c3, c2, c3a, 1.50, EL_C)
    ca = m.add(place(m.p(c2), m.p(c3), m.p(cb), 1.53, 112, 105), EL_C, [cb])
    na = m.add(place(m.p(c3), m.p(cb), m.p(ca), 1.47, 111, 175), EL_N, [ca])
    if hyd:
        m.sp2_out(n1, c2, c7a, 1.01, EL_H)
        m.sp2_out(c2, c3, n1, 1.08, EL_H)
        for c, a, b in ((c4, c3a, c5), (c6, c5, c7), (c7, c6, c7a)):
            m.sp2_out(c, a, b, 1.08, EL_H)
        m.add(place(m.p(c6), m.p(c5), m.p(o5), 0.96, 109, 180), EL_H, [o5])
        m.sp3_pair(cb, c3, ca, 1.09, EL_H)
        m.sp3_pair(ca, cb, na, 1.09, EL_H)
        for d in (65, -65):
            m.add(place(m.p(cb), m.p(ca), m.p(na), 1.01, 109, 180 + d), EL_H, [na])
    return m


def dopamine(hyd=True):
    """3,4-dihydroxyphenethylamine: a catechol ring (OH on C3 and C4), an ethylamine chain on C1."""
    m = Mol()
    c1, c2, c3, c4, c5, c6 = hexagon(m, np.zeros(3), 1.40, 0, [EL_C] * 6)  # C1 right, then counter-clockwise
    o3 = m.sp2_out(c3, c2, c4, 1.36, EL_O)
    o4 = m.sp2_out(c4, c3, c5, 1.36, EL_O)
    cb = m.sp2_out(c1, c2, c6, 1.51, EL_C)
    ca = m.add(place(m.p(c2), m.p(c1), m.p(cb), 1.53, 112, 100), EL_C, [cb])
    na = m.add(place(m.p(c1), m.p(cb), m.p(ca), 1.47, 111, 175), EL_N, [ca])
    if hyd:
        for c, a, b in ((c2, c1, c3), (c5, c4, c6), (c6, c5, c1)):
            m.sp2_out(c, a, b, 1.08, EL_H)
        m.add(place(m.p(c4), m.p(c3), m.p(o3), 0.96, 109, 180), EL_H, [o3])
        m.add(place(m.p(c3), m.p(c4), m.p(o4), 0.96, 109, 0), EL_H, [o4])  # (the two OH: one H-bonded to the other O)
        m.sp3_pair(cb, c1, ca, 1.09, EL_H)
        m.sp3_pair(ca, cb, na, 1.09, EL_H)
        for d in (65, -65):
            m.add(place(m.p(cb), m.p(ca), m.p(na), 1.01, 109, 180 + d), EL_H, [na])
    return m


def frame_mol(m):
    """Atom positions in object space (world units): the middle at the origin, the long axis along x, the ring plane
    facing the camera (z), and the atom radii."""
    P = np.array(m.pos)
    heavy = np.array([e != EL_H for e in m.el])
    c = P[heavy].mean(0)
    Q = P - c
    _, _, vt = np.linalg.svd(Q[heavy])
    R = vt.copy()
    if np.linalg.det(R) < 0:
        R[2] *= -1
    Q = Q @ R.T
    Q -= (Q.max(0) + Q.min(0)) / 2 * np.array([1, 1, 0])  # (the bounding box's middle in the picture plane)
    rad = np.array([EL_RAD[e] for e in m.el])
    return (Q * SCALE).astype(np.float32), (rad * SCALE).astype(np.float32)


# ---------- SDF and tags ----------
class Model:
    def __init__(self, m, flip=(1, 1, 1)):
        P, rad = frame_mol(m)
        self.P = P * np.asarray(flip, np.float32)
        self.rad = rad
        self.el = list(m.el)
        self.bonds = np.array(m.bonds, int)
        self.A = self.P[self.bonds[:, 0]]
        self.B = self.P[self.bonds[:, 1]]

    def atoms_d(self, p):
        d = np.sqrt(((p[:, None, :] - self.P[None]) ** 2).sum(-1)) - self.rad[None]
        return d

    def bonds_d(self, p):
        pa = p[:, None, :] - self.A[None]
        ba = (self.B - self.A)[None]
        h = np.clip((pa * ba).sum(-1) / (ba * ba).sum(-1), 0, 1)
        return np.sqrt(((pa - ba * h[..., None]) ** 2).sum(-1)) - BOND_R * SCALE, h

    def parts(self, p):
        sh = p.shape[:-1]
        q = p.reshape(-1, 3)
        a = self.atoms_d(q).min(1)
        b = self.bonds_d(q)[0].min(1)
        return [a.reshape(sh), b.reshape(sh)]

    def tags(self, p, part, n):
        q = p.reshape(-1, 3)
        ta = np.argmin(self.atoms_d(q), 1)
        bd, h = self.bonds_d(q)
        bi = np.argmin(bd, 1)
        hb = h[np.arange(len(q)), bi]
        tb = np.where(hb < 0.5, self.bonds[bi, 0], self.bonds[bi, 1]) + 32
        return np.where(part == 0, ta, tb).astype(np.uint8)


def M_for(theta):
    return rm.rot_x(TILT) @ rm.rot_y(theta)


_MODEL = None


def _init(model):
    global _MODEL
    _MODEL = model


def _render(theta):
    return rm.render(_MODEL.parts, [0, 32], half_extent=HALF_EXT, M=M_for(theta), tag_fn=_MODEL.tags)


def render_set(model, n):
    with Pool(min(8, os.cpu_count() or 4), initializer=_init, initargs=(model,)) as pool:
        return pool.map(_render, [2 * np.pi * k / n for k in range(n)])


def crop(frames_by_name):
    """One crop box per molecule: every frame's lit LEDs, plus a margin; returns the frames and the box."""
    out = {}
    for name, fr in frames_by_name.items():
        lit = np.zeros_like(fr[0][0], bool)
        for v, _ in fr:
            lit |= v > 0
        ys, xs = np.nonzero(lit)
        x0, x1, y0, y1 = xs.min() - 1, xs.max() + 2, ys.min() - 1, ys.max() + 2
        x0, y0 = max(x0, 0), max(y0, 0)
        x1, y1 = min(x1, rm.G), min(y1, rm.G)
        out[name] = ([(v[y0:y1, x0:x1].copy(), t[y0:y1, x0:x1].copy()) for v, t in fr], (x0, y0, x1, y1))
    return out


def band_map(model):
    """Each atom's band of A.lvl: the skeleton from the bass (one end of the molecule) up through the mids along its
    long axis; the hydrogens on the treble (the hats make them twinkle)."""
    x = model.P[:, 0]
    heavy = [i for i, e in enumerate(model.el) if e != EL_H]
    hyd = [i for i, e in enumerate(model.el) if e == EL_H]
    band = np.zeros(len(x), int)
    order = sorted(heavy, key=lambda i: x[i])
    for r, i in enumerate(order):
        band[i] = int(round(1 + r * 17 / max(1, len(order) - 1)))  # bands 1..18
    order = sorted(hyd, key=lambda i: x[i])
    for r, i in enumerate(order):
        band[i] = int(round(19 + r * 12 / max(1, len(order) - 1)))  # bands 19..31
    return band


def write_header(path, sets):
    tmp = []
    for name, (frames, _box, _model) in sets.items():
        t = path + f".{name}.tmp"
        rm.write_keyframes(t, f"MOLECULES_KF_{name.upper()}", frames, comment="tools/rave_model_molecules.py")
        tmp.append(t)
    with open(path, "w") as f:
        f.write("// Generated by tools/rave_model_molecules.py: ball-and-stick serotonin and dopamine, a full turn each "
                "(tag: atom index on a ball, 32 + atom index on the half of a bond nearest it), and their atoms\n")
        f.write("#pragma once\n#include <stdint.h>\n")
        f.write(f"#define MOLECULES_KF_D {rm.D:.4f}f        // the camera's distance (world units)\n")
        f.write(f"#define MOLECULES_KF_TANF {HALF_EXT / rm.D:.6f}f  // the frame's half-width / D\n")
        f.write(f"#define MOLECULES_KF_G {rm.G}              // the frame before cropping (LEDs)\n")
        f.write(f"#define MOLECULES_KF_TILT {TILT:.6f}f\n")
        for name, (frames, box, model) in sets.items():
            N = name.upper()
            x0, y0, x1, y1 = box
            band = band_map(model)
            f.write(f"#define MOLECULES_KF_{N}_X0 {x0}  // the crop's corner in the {rm.G} x {rm.G} frame\n")
            f.write(f"#define MOLECULES_KF_{N}_Y0 {y0}\n")
            f.write(f"#define MOLECULES_KF_{N}_NA {len(model.el)}\n")
            f.write(f"static const float MOLECULES_KF_{N}_P[{len(model.el)}][4] = {{  // x, y, z (world units), ball radius\n")
            for p, r in zip(model.P, model.rad):
                f.write(f"  {{{p[0]:.4f}f, {p[1]:.4f}f, {p[2]:.4f}f, {r:.4f}f}},\n")
            f.write("};\n")
            f.write(f"static const uint8_t MOLECULES_KF_{N}_EL[{len(model.el)}] = {{{', '.join(str(e) for e in model.el)}}};"
                    "  // 0 C, 1 N, 2 O, 3 H\n")
            f.write(f"static const uint8_t MOLECULES_KF_{N}_BAND[{len(model.el)}] = {{{', '.join(str(b) for b in band)}}};\n")
        for t in tmp:
            with open(t) as g:
                lines = g.read().splitlines()
            f.write("\n".join(l for l in lines if not l.startswith("#pragma once")) + "\n")
            os.remove(t)
    return path


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--frames", type=int, default=40)
    ap.add_argument("--out", default=os.path.join(ROOT, "firmware", "PharmacyRave", "models_molecules.h"))
    ap.add_argument("--sheet", metavar="DIR")
    ap.add_argument("--only", choices=["sero", "dopa"])
    ap.add_argument("--no-h", action="store_true", help="heavy atoms only")
    a = ap.parse_args()
    mols = {"sero": Model(serotonin(not a.no_h)), "dopa": Model(dopamine(not a.no_h))}
    if a.only:
        mols = {a.only: mols[a.only]}
    raw = {}
    for name, model in mols.items():
        raw[name] = render_set(model, a.frames)
        print(name, len(model.el), "atoms,", len(model.bonds), "bonds,", a.frames, "frames")
    cropped = crop(raw)
    total = 0
    for name, (fr, box) in cropped.items():
        h, w = fr[0][0].shape
        total += len(fr) * w * h * 2
        print(f"{name}: crop {box} -> {w} x {h}, {len(fr) * w * h * 2} bytes")
    print("keyframes:", total, "bytes")
    if a.sheet:
        os.makedirs(a.sheet, exist_ok=True)
        for name, fr in raw.items():
            rm.sheet([(v, (t.astype(int) % 32 * 8).astype(np.uint8)) for v, t in fr],
                     os.path.join(a.sheet, f"kf_{name}.png"), pick=12)
    if not a.only:
        write_header(a.out, {n: (cropped[n][0], cropped[n][1], mols[n]) for n in mols})
        print("written", a.out)


if __name__ == "__main__":
    main()
