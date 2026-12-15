// scene_molecules.h — MOLECULES: ball-and-stick serotonin and dopamine spinning (keyframes: models_molecules.h, from
// tools/rave_model_molecules.py) over the shared heavy background (dimmed behind the molecule), through the warp.
// Every atom flashes with its own band (the skeleton along the bass and the mids, the hydrogens on the treble) and
// keeps its element's hue (C, N, O, H apart as the hue cycles); a hot atom swells a glow around itself. The bonds glow
// with the kick, the kick punches the molecule's size. The beats flip it — a half turn every other beat, every beat
// when it's loud, a whole turn on a strong one — on a spring that lets it rest face-on in between, so it reads as a
// molecule between the hits; a breakdown spins it slowly, winding up (closer, faster, shivering) toward the drop.
// Every 8 beats it bursts into its atoms (streaking out, a shock wave) and the other molecule assembles from atoms
// flying in, its name flashing; the name scrolls along the bottom like a pharmacy sign's ticker.
// The drop (A.drop: the groove starting, the kick coming back after a breakdown): the molecule blows apart, a shock wave falls back
// inward with the other molecule's atoms, and it slams in huge, spinning hard, a rainbow running along its atoms, its
// name strobing in the middle — then it settles.
#pragma once
#include "models_molecules.h"

#define MOLECULES_NMAX 32     // atoms per molecule at most (the tags: atom, 32 + atom on a bond)
#define MOLECULES_CY (-3.0f)  // the molecule's middle, LED rows below the panel's middle
#define MOLECULES_TY 51       // the ticker's top row (7 rows)
#define MOLECULES_CELL 10     // the glow layer's grid: 10 × 10 cells of 8 LEDs over the (warped) panel

struct MoleculesDef {
  const Keyframes *kf;
  const float (*P)[4];
  const uint8_t *el, *band;
  int na, x0, y0;
  const char *name, *tick;
};
static const MoleculesDef MOLECULES_DEF[2] = {
    {&MOLECULES_KF_SERO, MOLECULES_KF_SERO_P, MOLECULES_KF_SERO_EL, MOLECULES_KF_SERO_BAND, MOLECULES_KF_SERO_NA,
     MOLECULES_KF_SERO_X0, MOLECULES_KF_SERO_Y0, "SEROTONIN", "SEROTONIN * 5-HT * "},
    {&MOLECULES_KF_DOPA, MOLECULES_KF_DOPA_P, MOLECULES_KF_DOPA_EL, MOLECULES_KF_DOPA_BAND, MOLECULES_KF_DOPA_NA,
     MOLECULES_KF_DOPA_X0, MOLECULES_KF_DOPA_Y0, "DOPAMINE", "DOPAMINE * DA * "},
};
static const uint8_t MOLECULES_EL_HUE[4] = {0, 96, 164, 40};  // C, N, O, H: offsets from the cycling hue

// The state (step writes it, render only reads it)
static int molecules_cur, molecules_beats, molecules_st;  // st: 0 — whole, 1 — bursting apart, 2 — assembling
static bool molecules_isdrop;
static float molecules_phi, molecules_om, molecules_tgt, molecules_ex, molecules_quiet, molecules_t;
static int molecules_fb;  // beats since the last flip
static float molecules_lastdrop;  // seconds since the last drop
static float molecules_slam, molecules_dropenv, molecules_namet, molecules_tick, molecules_swr, molecules_swa, molecules_swv;
static float molecules_zoom, molecules_iz, molecules_cr, molecules_sr, molecules_kx, molecules_ky, molecules_split;
static float molecules_bgk, molecules_kffade;
static KfPair molecules_p;
static float molecules_tg[64];  // per tag: brightness gain
static uint8_t molecules_th[64];  // per tag: hue
static float molecules_jit[MOLECULES_NMAX][2];  // each atom's own direction in a burst
// The glow layer: discs around atoms in panel space (a hot atom's glow; in a burst, the flying atoms themselves)
static float molecules_gx[MOLECULES_NMAX], molecules_gy[MOLECULES_NMAX], molecules_gr2[MOLECULES_NMAX];
static float molecules_gir2[MOLECULES_NMAX], molecules_gI[MOLECULES_NMAX], molecules_ghard[MOLECULES_NMAX];
static float molecules_gtx[MOLECULES_NMAX], molecules_gty[MOLECULES_NMAX], molecules_gti[MOLECULES_NMAX];  // its streak
static float molecules_build, molecules_shx, molecules_shy;  // a breakdown's wind-up (0..1), the shiver it brings
static uint8_t molecules_gh[MOLECULES_NMAX];
static uint32_t molecules_cell[MOLECULES_CELL * MOLECULES_CELL];
static bool molecules_anyglow;  // (any atom in the glow layer this frame)
static uint8_t molecules_lut[256];  // the keyframe's shading lifted (a gamma): the balls read as solid, lit spheres

// Where atom a (at px, py from the molecule's middle when whole) is in a burst that has gone e of the way (0..1):
// pushed out from the middle, off along its own direction, swirled by the angle whose cos, sin are cs, sn
static float molecules_spread;
static inline void molecules_burst_at(float px, float py, int a, float e, float cs, float sn, float &x, float &y) {
  const float s = 1 + molecules_spread * e, qx = px * s + molecules_jit[a][0] * e * 14, qy = py * s + molecules_jit[a][1] * e * 14;
  x = qx * cs - qy * sn, y = qx * sn + qy * cs;
}
static void molecules_burst(bool drop) {
  molecules_st = 1, molecules_isdrop = drop, molecules_beats = 0;
  if (molecules_ex < 0) molecules_ex = 0;
  molecules_swr = 3, molecules_swv = 1, molecules_swa = drop ? 1.0f : 0.25f + 0.4f * rclamp01(A.E * 3);
  molecules_tgt += drop ? 4 * RPI : 2 * RPI;  // (it spins as it bursts; on the drop, hard)
  for (int a = 0; a < MOLECULES_NMAX; a++) {
    const float th = rrandf() * 2 * RPI, s = 0.5f + rrandf();
    molecules_jit[a][0] = s * cosf(th), molecules_jit[a][1] = s * sinf(th);
  }
}
static void molecules_enter() {
  for (int x = 0; x < 256; x++) molecules_lut[x] = (uint8_t)(255 * powf(x / 255.0f, 0.7f) + 0.5f);
  molecules_st = 2, molecules_ex = 1, molecules_isdrop = false, molecules_beats = 0;  // (it arrives assembling)
  molecules_tgt = molecules_phi + 2 * RPI, molecules_om = 0, molecules_fb = 0, molecules_namet = 0.9f;
  molecules_lastdrop = 10, molecules_quiet = 0, molecules_build = 0;  // (a drop right away still counts)
  molecules_slam = 0, molecules_dropenv = 0, molecules_swa = 0;
  for (int a = 0; a < MOLECULES_NMAX; a++) {
    const float th = rrandf() * 2 * RPI, s = 0.5f + rrandf();
    molecules_jit[a][0] = s * cosf(th), molecules_jit[a][1] = s * sinf(th);
  }
}

static void molecules_step(float dt) {
  molecules_t += dt;
  // ---- Switching: every 8 beats, on the drop, and now and then when there are no beats at all ----
  molecules_quiet += dt, molecules_lastdrop += dt;
  if (A.drop && molecules_lastdrop > 3) molecules_burst(true), molecules_quiet = 0, molecules_slam = 0, molecules_lastdrop = 0;
  else if (A.beat && molecules_st == 0 && ++molecules_beats >= 8) molecules_burst(false), molecules_quiet = 0;
  else if (molecules_st == 0 && molecules_quiet > 14 && A.since_beat > 4) molecules_burst(false), molecules_quiet = 0;
  if (molecules_st == 1) {  // bursting: the atoms fly apart
    molecules_ex += dt / (molecules_isdrop ? 0.13f : 0.24f);
    if (molecules_ex >= 1) {
      molecules_ex = 1, molecules_st = 2, molecules_cur ^= 1, molecules_namet = molecules_isdrop ? 1.2f : 0.9f;
      if (molecules_isdrop)  // the drop: a shock wave falls inward with the atoms, the molecule slams in
        molecules_slam = 0.75f, molecules_dropenv = 1, molecules_swr = 36, molecules_swv = -1, molecules_swa = 1;
    }
  } else if (molecules_st == 2) {  // assembling: the atoms fly in
    molecules_ex -= dt / (molecules_isdrop ? 0.28f : 0.42f);
    if (molecules_ex <= 0) molecules_ex = 0, molecules_st = 0;
  }
  molecules_slam *= expf(-dt / 0.45f), molecules_dropenv *= expf(-dt / 1.1f);
  molecules_namet -= dt;
  if (molecules_swv > 0) molecules_swr += dt * (55 + 40 * molecules_swa), molecules_swa *= expf(-dt / 0.3f);
  else molecules_swr -= dt * 120;
  if (molecules_swr > 48 || molecules_swr < 1) molecules_swa = 0;

  // ---- The spin: the music pushes it, beats shove it, a soft detent holds it face-on between the beats ----
  // A beat flips it a half turn (every beat when it's loud, every other beat otherwise; a strong beat in a loud
  // passage — a whole turn) and a spring carries it there: a snap, a little overshoot, then it rests face-on until the
  // next flip. Without beats (a breakdown, silence) it turns slowly, faster with the loudness.
  if (A.beat && molecules_st == 0 && (++molecules_fb >= 2 || A.E > 0.42f)) {
    molecules_fb = 0;
    molecules_tgt = (rfloor(molecules_tgt / RPI + 0.5f) + (A.beat_str > 0.85f && A.E > 0.45f ? 2 : 1)) * RPI;
  }
  // A breakdown winds it up toward the drop: it comes closer, turns faster and faster, shivers
  const float bt = A.since_beat > 1.2f && A.E > 0.08f ? rclamp01((A.since_beat - 1.2f) * (1 / 3.0f)) : 0;
  molecules_build += (bt - molecules_build) * (1 - expf(-dt / (bt > molecules_build ? 0.4f : 0.12f)));
  if (A.since_beat > 1.2f) molecules_tgt += dt * (0.3f + 1.6f * A.E + 4.0f * molecules_build * molecules_build);
  molecules_shx = (rrandf() - 0.5f) * 1.6f * molecules_build * molecules_build;
  molecules_shy = (rrandf() - 0.5f) * 1.6f * molecules_build * molecules_build;
  const float w0 = molecules_st ? 9.0f : 12.0f, zeta = 0.5f;
  molecules_om += (w0 * w0 * (molecules_tgt - molecules_phi) - 2 * zeta * w0 * molecules_om) * dt;
  molecules_om = rmax(-20, rmin(20, molecules_om));
  molecules_phi += molecules_om * dt;
  if (molecules_phi > 2 * RPI) molecules_phi -= 2 * RPI, molecules_tgt -= 2 * RPI;
  const MoleculesDef &M = MOLECULES_DEF[molecules_cur];
  const int N = M.kf->n;
  molecules_p = kf_pair(*M.kf, molecules_phi * (N / (2 * RPI)));
  {  // slow: step from frame to frame rather than cross-fading two (no double images while it rests)
    const float fps = fabsf(molecules_om) * (N / (2 * RPI)), sharp = 1 + 2.0f * rclamp01(1 - fps / 8);
    molecules_p.bl = rclamp01((molecules_p.bl - 0.5f) * sharp + 0.5f);
  }

  // ---- Where and how big: a punch on the kick, a slam on the drop, a slow roll ----
  molecules_zoom = 0.94f + 0.07f * A.E + 0.14f * A.K + molecules_slam + 0.2f * molecules_build;
  molecules_iz = 1 / molecules_zoom;
  const float roll = 0.13f * sinf(molecules_t * 0.45f) + 0.25f * molecules_dropenv * sinf(molecules_t * 9);
  molecules_cr = cosf(roll), molecules_sr = sinf(roll);
  molecules_kx = MOLECULES_KF_G * 0.5f - M.x0 + molecules_shx, molecules_ky = MOLECULES_KF_G * 0.5f - M.y0 + molecules_shy;
  molecules_split = W.split > 1.2f ? W.split * 2 : 0;  // (a sparse motif: only strong kicks' ghosts, further off)
  molecules_bgk = (0.72f + 0.2f * molecules_dropenv) * (1 - 0.45f * molecules_ex);  // (a burst: the atoms first)
  // the keyframe fades out as the atoms fly apart and in as they arrive
  molecules_kffade = molecules_st == 1 ? rclamp01(1 - molecules_ex * 3) : rclamp01(1 - molecules_ex * 2.2f);

  // ---- The atoms: each one's band → its brightness and hue; its place on the panel (for its glow, the burst) ----
  const float th = molecules_phi, ct = cosf(th), st = sinf(th), cti = cosf(MOLECULES_KF_TILT), sti = sinf(MOLECULES_KF_TILT);
  const float kscale = MOLECULES_KF_G * 0.5f / MOLECULES_KF_TANF;
  // the burst's look: out — accelerating; in — fast then settling, with a swirl
  const float e = molecules_st == 1 ? molecules_ex * molecules_ex : molecules_ex * molecules_ex * (3 - 2 * molecules_ex);
  molecules_spread = molecules_isdrop ? 2.6f : 2.2f;
  const float swk = molecules_st == 2 ? 1.6f : 0.5f;  // (the swirl: where it is now, and a moment ago — the streak)
  const float e2 = molecules_st == 1 ? e * 0.55f : rmin(1, e * 1.6f + 0.05f);
  const float c1 = cosf(swk * e), s1 = sinf(swk * e), c2 = cosf(swk * e2), s2 = sinf(swk * e2);
  memset(molecules_cell, 0, sizeof molecules_cell);
  molecules_anyglow = false;
  memset(molecules_tg, 0, sizeof molecules_tg);
  const int gh = (int)(molecules_t * 14);
  for (int a = 0; a < M.na; a++) {
    const int el = M.el[a];
    const float lv = A.lvl[M.band[a]], heat = lv * lv;
    const bool hyd = el == 3;
    float g = (hyd ? 0.62f : 0.74f) + 1.0f * heat + (hyd ? 0.0f : 0.25f * A.K);
    int hu = MOLECULES_EL_HUE[el] + a + (int)(heat * 22);
    if (molecules_dropenv > 0.05f) hu += (int)(molecules_dropenv * (M.band[a] * 9 + gh * 4));  // (the drop: a rainbow
                                                                                               // running along it)
    molecules_tg[a] = g * molecules_kffade, molecules_th[a] = (uint8_t)hu;
    molecules_tg[32 + a] = (0.5f + 0.9f * A.K + 0.15f * heat + 0.5f * molecules_dropenv) * molecules_kffade;
    molecules_th[32 + a] = (uint8_t)(hu + (int)(24 * A.K));
    // projected exactly as the keyframes were rendered (rave_models.render: spin about y, then the tilt)
    const float *P = M.P[a];
    const float x1 = ct * P[0] + st * P[2], z1 = -st * P[0] + ct * P[2];
    const float y2 = cti * P[1] - sti * z1, z2 = sti * P[1] + cti * z1, s = kscale / (MOLECULES_KF_D - z2);
    const float dx = x1 * s, dy = -y2 * s, rr = P[3] * s;  // keyframe LEDs from the frame's middle
    float px = molecules_zoom * (dx * molecules_cr - dy * molecules_sr);  // → the panel (undo the roll and the zoom)
    float py = molecules_zoom * (dx * molecules_sr + dy * molecules_cr);
    float R = rr * molecules_zoom, I = 0, hard = 1, tx = 0, ty = 0;
    if (molecules_ex > 0.001f) {  // a burst: the atoms themselves, flying, each with a streak behind it
      float hx, hy, bx, by;
      molecules_burst_at(px, py, a, e, c1, s1, hx, hy);
      molecules_burst_at(px, py, a, e2, c2, s2, bx, by);
      tx = bx - hx, ty = by - hy, px = hx, py = hy;
      R = rr * rmin(molecules_zoom, 1.2f) * (1.05f + 0.35f * e), I = 255 * (1 - molecules_kffade * 0.6f), hard = 3;
    } else if (heat > 0.25f) {  // a hot atom's glow
      R = rr * molecules_zoom * (1.3f + 1.4f * heat), I = 200 * (heat - 0.25f) * (1 / 0.75f), hard = 0;
    }
    py += MOLECULES_CY;
    molecules_gx[a] = px, molecules_gy[a] = py, molecules_gr2[a] = R * R, molecules_gir2[a] = 1 / (R * R + 1e-3f);
    molecules_gI[a] = I, molecules_ghard[a] = hard, molecules_gh[a] = (uint8_t)hu;
    const float tl = tx * tx + ty * ty;
    molecules_gtx[a] = tx, molecules_gty[a] = ty, molecules_gti[a] = tl > 0.01f ? 1 / tl : 0;
    if (I < 8) continue;
    molecules_anyglow = true;
    const int c0 = rfloor((rmin(px, px + tx) - R + 40) * 0.125f), c1 = rfloor((rmax(px, px + tx) + R + 40) * 0.125f);
    const int r0 = rfloor((rmin(py, py + ty) - R + 40) * 0.125f), r1 = rfloor((rmax(py, py + ty) + R + 40) * 0.125f);
    for (int cy = r0 < 0 ? 0 : r0; cy <= r1 && cy < MOLECULES_CELL; cy++)
      for (int cx = c0 < 0 ? 0 : c0; cx <= c1 && cx < MOLECULES_CELL; cx++) molecules_cell[cy * MOLECULES_CELL + cx] |= 1u << a;
  }
  molecules_tick += dt * (15 + 8 * A.E);
}

static void molecules_render(uint8_t *v, uint8_t *h, int j0, int j1) {
  const KfPair &p = molecules_p;
  const float cr = molecules_cr * molecules_iz, sr = molecules_sr * molecules_iz, kx = molecules_kx, ky = molecules_ky;
  const float split = molecules_split, bgk = molecules_bgk, swr = molecules_swr, swa = molecules_swa;
  const int swh = (int)(molecules_t * 40);
  for (int j = j0; j <= j1; j++) {
    const bool tick = j >= MOLECULES_TY - 1 && j <= MOLECULES_TY + 7;
    for (int i = row_i0[j]; i <= row_i1[j]; i++) {
      const int k = j * LG + i;
      const float u = i + 0.5f - LMID, w = j + 0.5f - LMID;
      float bv, su, sw;
      int bh, mv, mt;
      bg_at(k, i, j, bv, bh);
      warp_uv(k, j, u, w, su, sw);
      const float my = sw - MOLECULES_CY, X = kx + su * cr + my * sr, Y = ky - su * sr + my * cr;
      kf_at(p, X, Y, mv, mt);
      float fv = molecules_lut[mv] * molecules_tg[mt];
      int fh = molecules_th[mt];
      if (mv < 40 && split > 0) {  // the kick's ghosts, in other hues
        int a, t;
        kf_at(p, X - split * cr, Y + split * sr, a, t);
        if (a > 30) fv = molecules_lut[a] * 0.42f * molecules_tg[t], fh = molecules_th[t] - 70;
        else {
          kf_at(p, X + split * cr, Y - split * sr, a, t);
          if (a > 30) fv = molecules_lut[a] * 0.42f * molecules_tg[t], fh = molecules_th[t] + 70;
        }
      }
      // the glow layer: hot atoms' glows; in a burst, the flying atoms
      const int ci = (int)(su + 40) >> 3, cj = (int)(sw + 40) >> 3;
      if (molecules_anyglow && (unsigned)ci < MOLECULES_CELL && (unsigned)cj < MOLECULES_CELL) {
        uint32_t m = molecules_cell[cj * MOLECULES_CELL + ci];
        while (m) {
          const int a = __builtin_ctz(m);
          m &= m - 1;
          const float dx = su - molecules_gx[a], dy = sw - molecules_gy[a];
          const float t = rclamp01((dx * molecules_gtx[a] + dy * molecules_gty[a]) * molecules_gti[a]);  // (its streak)
          const float ex = dx - molecules_gtx[a] * t, ey = dy - molecules_gty[a] * t, d2 = ex * ex + ey * ey;
          if (d2 >= molecules_gr2[a]) continue;
          const float q = 1 - d2 * molecules_gir2[a];  // (hard 0: a soft glow; more: a solid disc, its edge soft)
          const float g = molecules_gI[a] * (molecules_ghard[a] > 0 ? rmin(1, q * molecules_ghard[a]) : q * q) * (1 - 0.8f * t);
          if (g > fv) fv = g, fh = molecules_gh[a];
        }
      }
      if (swa > 0.02f) {  // the burst's shock wave
        const float d = L_r[k] - swr, e = d < 0 ? -d : d;
        if (e < 2.5f) {
          const float g = (1 - e * 0.4f) * 255 * swa;
          if (g > fv) fv = g, fh = swh + (int)(L_r[k] * 4);
        }
      }
      const float bf = tick ? bgk * 0.25f : bgk * (0.22f + 0.78f * rclamp01((L_r[k] - 8) * (1 / 20.0f)));
      put(v, h, k, bv * bf, bh, tick ? fv * 0.35f : fv, fh);  // (the background dimmed behind the molecule)
    }
  }
  // The ticker along the bottom: the name scrolling, letter by letter in the hue cycle, punched by the kick
  const MoleculesDef &M = MOLECULES_DEF[molecules_cur];
  const char *s = M.tick;
  const int n = (int)strlen(s), period = n * 6, off = (int)molecules_tick % period;
  const uint8_t tb = clamp8(170 + 85 * A.K);
  for (int x = -off; x < LG; x += period)
    for (int c = 0; c < n; c++) {
      const int cx = x + c * 6;
      if (cx > LG || cx < -6) continue;
      bits_draw(v, h, font_glyph(s[c]), 7, 5, cx, MOLECULES_TY, 1, tb, (uint8_t)(c * 9 + 120), j0, j1);
    }
  // The name in the middle after a switch: flashing (strobing on the drop) over a dark plate
  if (molecules_namet > 0 && molecules_st != 1) {
    const bool on = ((int)(molecules_namet * (molecules_isdrop ? 12 : 6.67f)) & 1) == 0;
    if (on) {
      const int tw = text_width(M.name), x0 = 33 - tw / 2, y0 = 30;
      for (int y = y0 - 2; y <= y0 + 8; y++) {
        if (y < j0 || y > j1) continue;
        for (int x = x0 - 2; x <= x0 + tw + 1; x++)
          if ((unsigned)x < LG) v[y * LG + x] = v[y * LG + x] >> 3;
      }
      text_draw(v, h, M.name, x0, y0, 255, (uint8_t)(molecules_th[0] + 128), j0, j1);
    }
  }
}
static const Scene scene_molecules = {"molecules", molecules_enter, molecules_step, molecules_render};
