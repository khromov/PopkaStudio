// scene_kaleido.h — KALEIDO: the pharmacy cross in an 8-segment kaleidoscope, fed back into itself — an endless tunnel
// of crosses streaming out of the middle. The mandala (one 45° wedge, mirrored around), drawn live on top: the 3D cross
// (models.h) folded into the wedge — face on, rocking, flipping over on each kick, swelling with the kick; four crosses
// between its arms (the bass: they swell and push out with it); a ring of small crosses near the rim orbiting between
// the mirrors, meeting their reflections and parting (the treble: they grow with it). A strong kick whips the whole
// kaleidoscope a quarter turn, the bass sways it.
// Behind it the tunnel holds the echoes: on each kick, and on a clock between (half beats), a cross outline is stamped
// around the middle — its edge pushed out by the spectrum (the lows along the arms, the highs at the corners), each
// stamp the next hue round the rainbow. Every frame the tunnel is sampled zoomed (the flow: out with the loudness, a
// shove on each kick), turned (a twist the bass drives, faster outside: spiral arms), faded by the way travelled, its
// hue moved on: the outlines rush outward as nested rainbow crosses carrying the spectrum's history, brighter as they
// come near; treble sparks streak out with them. A breakdown (the music on, no kick) breathes it in: the flow reverses,
// big outlines are stamped by the rim and close in on the cross, faster as the riser climbs, the cross breathes. A drop
// explodes it: the whole mandala stamped and blown out in a whirl, the kaleidoscope doubled to 16 segments for 2.6 s
// (the cross becomes an eight-armed star), the twist and the turns reversed, a jump round the rainbow.
// Through the shared warp, gentler and done in polar form (render); no background — the tunnel is the background.
//
// The tunnel lives in log-polar form, a quarter turn of it (it repeats 4×, as the mandala does): 64 columns (1/256
// turn each, L_a's units) × 128 rows spaced by the logarithm of the radius (1.5 to 34 LEDs). There a zoom is a shift
// across rows and a turn a shift across columns — the same for every cell — so nothing is resampled: the buffer is a
// ring, its origin moves by whole rows and columns, render() adds the fractions (and the bass's spiral) when it reads,
// and the fade is one number (the stored values are scaled up as it grows, renormalized now and then). step() only
// stamps the outlines (just the few rows by their edge in each column), the sparks and, on a drop, the mandala; and
// draws the mandala into its wedge texture (the folded 3D cross cached per keyframe, scaled across the rows to the
// frame's zoom). Outlines stay sharp however far they travel.
#pragma once
#include "models.h"

#define KAL_NA 64    // the tunnel's columns: a quarter turn, 1/256 turn each
#define KAL_NL 128   // its rows: e^(KAL_L0 + i·KAL_LD) LEDs from the middle, 1.5 … 34
#define KAL_L0 0.4054651f   // ln 1.5
#define KAL_LD 0.0245740f   // ln(34 / 1.5) / 127: 0.8 LED apart at the rim
#define KAL_ILD 40.69343f   // 1 / KAL_LD
#define KAL_RMIN 1.5f
#define KAL_LAM 0.8f  // the tunnel's fade: e^(−distance travelled (ln of the zoom) / KAL_LAM)
#define KAL_DR 0.8f   // the mandala's wedge texture: rows 0.8 LED apart
#define KAL_NR 42     // out to 33.6 LEDs
#define KAL_WC 32     // its columns (1/256 turn each): 32 — 8 segments; 16 segments use 16 of them
#define KAL_WN (KAL_NR * KAL_WC)
#define KAL_KZ 0.55f  // the folded cross's cache: its zoom,
#define KAL_KR 22     //   its rows (31 · KAL_KZ = 17 LEDs)
#define KAL_KN (KAL_KR * KAL_WC * 2)

static const Keyframes kaleido_kf = {&CROSS_KF[0][0], KF_G, KF_G, CROSS_N};
static uint16_t *kal_tv;  // the tunnel (KAL_NL × KAL_NA, a ring of rows): brightness × 64 × e^kal_L
static uint8_t *kal_th;   //   and hue − kal_hoff when written
static uint8_t *kal_sv, *kal_sh;  // the mandala in the wedge (KAL_NR × KAL_WC): brightness, hue — drawn live
static uint8_t *kal_kc;  // the 3D cross folded into the wedge, each keyframe (CROSS_N × KAL_KN: brightness, tag), at
static uint64_t kal_kok;  //   zoom KAL_KZ — built the first time a keyframe is needed (kal_kok: which are)
static int kal_kf;        // this frame's keyframe
static uint16_t *kal_la;          // each LED's angle, a quarter turn folded: 1/256 turns × 1024 (0 up, clockwise)
static float kal_lr[KAL_NL];      // a tunnel row's radius (with no fraction)
static float kal_ws[KAL_WC], kal_wc[KAL_WC];  // a wedge column's middle: sin, cos
static float kal_cm[KAL_WC];                  // the outline's push by the spectrum, per wedge column
// the ring: row i shows physical row (i + kal_rb) & 127, displaced outward by kal_rf more (0..1 rows); physical col. c
// shows at the angle c + kal_cb + kal_cf + 0.5; kal_L — the fade so far (ln), kal_hoff — the hue's drift so far
static int kal_rb, kal_cb;
static float kal_rf, kal_cf, kal_L, kal_spd;
static uint8_t kal_hoff;
static int kal_ww = 32;  // the wedge's width (1/256 turns): 32 — 8 segments, 16 — 16
static float kal_rot, kal_rot_to, kal_rot_at, kal_sway, kal_flip, kal_flip_to, kal_rock, kal_spin, kal_push, kal_boom,
    kal_inhale, kal_hacc, kal_quiet, kal_dir = 1, kal_seg_t, kal_hue, kal_clock, kal_orb, kal_breath;
static float kal_since_boom = 9;
static int kal_stamps;
// the small crosses: each set's middle in the wedge, half-width, brightness, hue (0 — the bass, 1 — the treble)
static float kal_cx[2], kal_cy[2], kal_chw[2], kal_cbv[2], kal_cang[2];  // (kal_cang: in wedge columns)
static float kal_iR[KAL_NR];  // 1 / a wedge row's radius
static uint8_t kal_chh[2];
static float kal_flow;  // this frame's flow (ln of the zoom a second, > 0 out)

// 1/x (x > 0): a guess from the bits, two Newton steps (the S3 divides in software: __divsf3, ~80 cycles)
static inline float kaleido_recip(float x) {
  union {
    float f;
    uint32_t i;
  } g = {x};
  g.i = 0x7EF311C7 - g.i;
  float y = g.f;
  y = y * (2 - x * y);
  return y * (2 - x * y);
}
static inline float kaleido_ln(float x) {  // ln x (x > 0): the exponent's bits, a parabola for the rest (~0.004)
  union {
    float f;
    uint32_t i;
  } g = {x};
  const int e = (int)(g.i >> 23) - 128;  // (the parabola below gives log2(m) + 1)
  g.i = (g.i & 0x7FFFFF) | 0x3F800000;
  const float m = g.f;
  return (e + (-0.34484843f * m + 2.02466578f) * m - 0.67487759f) * 0.69314718f;
}
// One keyframe (not two blended — half the flash reads) at (X, Y) in its LED units: bilinear, the heaviest tap's tag
static inline void kaleido_kf1(const uint8_t *fr, float X, float Y, int &v, int &tag) {
  const float fx = X - 0.5f, fy = Y - 0.5f;
  const int ix = rfloor(fx), iy = rfloor(fy);
  v = 0, tag = 0;
  if ((unsigned)ix >= KF_G - 1 || (unsigned)iy >= KF_G - 1) return;
  const float ax = fx - ix, ay = fy - iy;
  const uint8_t *p = fr + (iy * KF_G + ix) * 2;
  const int r = KF_G * 2;
  const float m00 = p[0] * (1 - ax) * (1 - ay), m10 = p[2] * ax * (1 - ay);
  const float m01 = p[r] * (1 - ax) * ay, m11 = p[r + 2] * ax * ay;
  v = (int)(m00 + m10 + m01 + m11);
  const int q = m00 >= m10 && m00 >= m01 && m00 >= m11 ? 0 : m10 >= m01 && m10 >= m11 ? 2 : m01 >= m11 ? r : r + 2;
  tag = p[q + 1];
}
static inline float kaleido_plus(float x, float y) {  // the plus-sign distance (arms 3× the half-width) at |x|, |y|
  return rmin(rmax(x, y * (1 / 3.0f)), rmax(x * (1 / 3.0f), y));
}

static void kaleido_enter() {
  if (!kal_tv) {
    kal_tv = (uint16_t *)rave_alloc(KAL_NL * KAL_NA * 2), kal_th = (uint8_t *)rave_alloc(KAL_NL * KAL_NA);
    kal_sv = (uint8_t *)rave_alloc(KAL_WN * 2);
    if (kal_sv) kal_sh = kal_sv + KAL_WN;
    kal_kc = (uint8_t *)rave_alloc(CROSS_N * KAL_KN), kal_kok = 0;
    kal_la = (uint16_t *)rave_alloc(LN * 2);
    if (kal_la)
      for (int k = 0; k < LN; k++) {
        const float u = k % LG + 0.5f - LMID, w = k / LG + 0.5f - LMID, a = atan2f(u, -w) * (256 / (2 * RPI));
        kal_la[k] = (uint16_t)((int)((a < 0 ? a + 256 : a) * 1024) & 0xFFFF);  // (mod 64 units: the low 16 bits)
      }
  }
  if (!kal_tv || !kal_th || !kal_sv || !kal_la || !kal_kc) return;
  memset(kal_tv, 0, KAL_NL * KAL_NA * 2), memset(kal_th, 0, KAL_NL * KAL_NA), memset(kal_sv, 0, KAL_WN * 2);
  for (int i = 0; i < KAL_NL; i++) kal_lr[i] = expf(KAL_L0 + i * KAL_LD);
  for (int ri = 0; ri < KAL_NR; ri++) kal_iR[ri] = 1 / ((ri + 0.5f) * KAL_DR);
  for (int q = 0; q < KAL_WC; q++)
    kal_ws[q] = sinf((q + 0.5f) * (2 * RPI / 256)), kal_wc[q] = cosf((q + 0.5f) * (2 * RPI / 256));
  kal_rb = kal_cb = 0, kal_rf = kal_cf = kal_L = 0;
  kal_spin = 1.5f, kal_boom = 0.7f, kal_push = 0, kal_inhale = 0, kal_quiet = 0, kal_seg_t = 0, kal_ww = 32;
  kal_clock = 1;
  kal_flip_to = kal_flip + CROSS_N;  // (it arrives flipping)
}

// Keyframe f folded into the wedge at zoom KAL_KZ, into the cache (~400 lookups, once per keyframe ever)
static void kaleido_kf_build(int f) {
  const uint8_t *fr = kaleido_kf.data + (size_t)f * KF_G * KF_G * 2;
  uint8_t *o = kal_kc + f * KAL_KN;
  memset(o, 0, KAL_KN);
  const float iz = 1 / KAL_KZ, xmax = 11.5f * KAL_KZ;
  for (int ri = 0; ri < KAL_KR; ri++) {
    const float R = (ri + 0.5f) * KAL_DR;
    for (int q = 0; q < KAL_WC; q++) {
      const float x = R * kal_ws[q];
      if (x >= xmax + 1) break;
      int kv, kt;
      kaleido_kf1(fr, 33 + x * iz, 33 - R * kal_wc[q] * iz, kv, kt);
      o[(ri * KAL_WC + q) * 2] = (uint8_t)(kv > 255 ? 255 : kv), o[(ri * KAL_WC + q) * 2 + 1] = (uint8_t)kt;
    }
  }
  kal_kok |= 1ull << f;
}

// The mandala in the wedge (x across, y along the mirror axis; x ≤ y): the folded 3D cross, the small crosses — each
// only over the cells it can reach (most of the wedge is dark)
static void kaleido_wedge(float zc, float cb) {
  memset(kal_sv, 0, KAL_WN);
  const int hb = (int)kal_hue;
  // the folded 3D cross (~31 of its keyframe's LEDs long; its upper arm and middle, 11.5 wide, all of it in the wedge):
  // from the cache, scaled across the rows to this frame's zoom
  if (!(kal_kok >> kal_kf & 1)) kaleido_kf_build(kal_kf);
  const uint8_t *kc = kal_kc + kal_kf * KAL_KN;
  const float kfr = 31 * zc, xmax = 11.5f * zc, ks = KAL_KZ * kaleido_recip(zc) * (1 / KAL_DR);
  for (int ri = 0; ri < KAL_NR; ri++) {
    const float R = (ri + 0.5f) * KAL_DR, cy = R * ks - 0.5f;
    if (R >= kfr) break;
    int c0 = rfloor(cy);
    float fc = cy - c0;
    if (c0 < 0) c0 = 0, fc = 0;
    if (c0 >= KAL_KR - 1) break;
    const uint8_t *k0 = kc + c0 * KAL_WC * 2, *k1 = k0 + KAL_WC * 2, *kt = fc < 0.5f ? k0 : k1;
    uint8_t *sv = kal_sv + ri * KAL_WC, *sh = kal_sh + ri * KAL_WC;
    const float a0 = (1 - fc) * 1.5f * cb, a1 = fc * 1.5f * cb;
    for (int q = 0; q < kal_ww; q++) {
      if (R * kal_ws[q] >= xmax) break;
      const float v = k0[q * 2] * a0 + k1[q * 2] * a1;
      if (v > 9) sv[q] = clamp8(rmin(255 * cb, v)), sh[q] = (uint8_t)(kt[q * 2 + 1] + hb);
    }
  }
  for (int n = 0; n < 2; n++) {  // the small crosses: the rows around each, the columns its width covers there
    const float cx = kal_cx[n], cy = kal_cy[n], w = kal_chw[n], bw = 3 * w, rc = rsqrt(cx * cx + cy * cy);
    const float ac = kal_cang[n], bv = kal_cbv[n];
    const uint8_t hh = (uint8_t)(kal_chh[n] + hb);
    int r0 = (int)((rc - bw - 1) * (1 / KAL_DR)), r1 = (int)((rc + bw + 1) * (1 / KAL_DR));
    if (r0 < 0) r0 = 0;
    if (r1 > KAL_NR - 1) r1 = KAL_NR - 1;
    for (int ri = r0; ri <= r1; ri++) {
      const float R = (ri + 0.5f) * KAL_DR, dq = (bw + 1) * kal_iR[ri] * (256 / (2 * RPI));
      int q0 = (int)(ac - dq), q1 = (int)(ac + dq) + 1;
      if (q0 < 0) q0 = 0;
      if (q1 > kal_ww - 1) q1 = kal_ww - 1;
      uint8_t *sv = kal_sv + ri * KAL_WC, *sh = kal_sh + ri * KAL_WC;
      for (int q = q0; q <= q1; q++) {
        const float dx = fabsf(R * kal_ws[q] - cx), dy = fabsf(R * kal_wc[q] - cy);
        if (dx >= bw || dy >= bw) continue;
        const float cs = kaleido_plus(dx, dy);
        if (cs >= w) continue;
        const float b = bv * (cs > w - 1 ? 1 : 0.45f);
        if (b > sv[q]) sv[q] = clamp8(b), sh[q] = hh;
      }
    }
  }
}

// The fold: where the tunnel's physical column c lies in the wedge (folded angle, units) this frame
static inline float kaleido_fold(int c) {
  const float per = 2.0f * kal_ww, iper = kal_ww == 32 ? 1 / 64.0f : 1 / 32.0f;
  float ph = ((c + kal_cb) & (KAL_NA - 1)) + kal_cf + 0.5f - kal_rot;
  ph -= per * rfloor(ph * iper);
  return ph > kal_ww ? per - ph : ph;
}
// Stamp a cross outline into the tunnel: plus-distance ce (pushed out by the spectrum), brightness gc, hue hu. Along
// each column's ray the plus-distance grows linearly (R · max(sin φ, cos φ / 3)), so the edge is at one radius R*:
// only the rows within its width are touched
static void kaleido_stamp_outline(float ce, float gc, int hu) {
  const float g = expf(kal_rf * KAL_LD), up = 64 * expf(kal_L) * gc;
  const uint8_t hs = (uint8_t)(hu - kal_hoff);
  for (int c = 0; c < KAL_NA; c++) {
    const float ph = kaleido_fold(c), fr = ph * (2 * RPI / 256), sn = rsin(fr), cs = rcos(fr);
    int q = (int)ph;
    if (q > kal_ww - 1) q = kal_ww - 1;
    const bool side = sn * 3 > cs;
    const float kk = side ? sn : cs, rs = ce * kal_cm[q] * kaleido_recip(side ? sn : cs * (1 / 3.0f));
    const float hw = 0.825f * kaleido_recip(kk), kw = kk * (1 / 0.55f);
    const float lo = rmax(KAL_RMIN, rs - hw), hi = rs + hw;
    int i0 = (int)((kaleido_ln(lo) - KAL_L0) * KAL_ILD - kal_rf) + 1;
    int i1 = (int)((kaleido_ln(hi) - KAL_L0) * KAL_ILD - kal_rf);
    if (i0 < 0) i0 = 0;
    if (i1 > KAL_NL - 1) i1 = KAL_NL - 1;
    for (int i = i0; i <= i1; i++) {
      const float e = 1.5f - fabsf(kal_lr[i] * g - rs) * kw;
      if (e <= 0) continue;
      const int k = ((i + kal_rb) & (KAL_NL - 1)) * KAL_NA + c;
      const float val = rmin(1, e) * up;
      if (val > kal_tv[k]) kal_tv[k] = (uint16_t)rmin(65535, val), kal_th[k] = hs;
    }
  }
}
// Stamp the whole mandala (its wedge texture, × gain) into the tunnel: a drop
static void kaleido_stamp_mandala(float gain, int hu) {
  const float g = expf(kal_rf * KAL_LD), up = 64 * expf(kal_L) * gain;
  const uint8_t hs = (uint8_t)(hu - kal_hoff);
  uint8_t qc[KAL_NA];
  for (int c = 0; c < KAL_NA; c++) {
    const int q = (int)kaleido_fold(c);
    qc[c] = (uint8_t)(q > kal_ww - 1 ? kal_ww - 1 : q);
  }
  for (int i = 0; i < KAL_NL; i++) {
    const float ys = kal_lr[i] * g * (1 / KAL_DR) - 0.5f;
    int y0 = rfloor(ys);
    float fy = ys - y0;
    if (y0 < 0) y0 = 0, fy = 0;
    if (y0 >= KAL_NR - 1) break;
    const uint8_t *s0 = kal_sv + y0 * KAL_WC, *s1 = s0 + KAL_WC, *hr = kal_sh + (fy < 0.5f ? y0 : y0 + 1) * KAL_WC;
    uint16_t *tv = kal_tv + ((i + kal_rb) & (KAL_NL - 1)) * KAL_NA;
    uint8_t *th = kal_th + ((i + kal_rb) & (KAL_NL - 1)) * KAL_NA;
    const float a0 = (1 - fy) * up, a1 = fy * up;
    for (int c = 0; c < KAL_NA; c++) {
      const int q = qc[c];
      const float val = s0[q] * a0 + s1[q] * a1;
      if (val > tv[c]) tv[c] = (uint16_t)rmin(65535, val), th[c] = (uint8_t)(hr[q] + hs);
    }
  }
}

static void kaleido_step(float dt) {
  if (!kal_tv || !kal_th || !kal_sv || !kal_la || !kal_kc) return;
  // What the music did: a kick shoves the tunnel out, flips the cross, stamps an outline; a strong one whips the
  // kaleidoscope a quarter turn. A drop explodes it. A while without a kick while the music goes on (a breakdown)
  // breathes it in
  kal_quiet = A.beat ? 0 : kal_quiet + dt;
  const bool boom = A.drop && kal_since_boom > 2.5f;  // (the drop: rave_audio.h — also the beat coming back strong)
  kal_since_boom = boom ? 0 : kal_since_boom + dt;
  kal_push *= expf(-dt / 0.12f), kal_spin *= expf(-dt / 0.5f), kal_boom *= expf(-dt / 0.6f);
  if (A.beat) {
    kal_push += 0.3f * A.beat_str, kal_spin += 2 * A.beat_str;
    if (A.beat_str > 0.4f) kal_flip_to += CROSS_N;               // (half a turn: it looks the same after it)
    if (A.beat_str > 0.75f) kal_rot_to += 64 * kal_dir;          // (a quarter turn: the same after it)
  }
  if (boom) {
    kal_boom = 1, kal_push += 0.5f, kal_spin += 6, kal_dir = -kal_dir, kal_seg_t = 2.6f, kal_hue += 96;
    kal_flip_to += 2 * CROSS_N, kal_rot_to += 128 * kal_dir;
  }
  kal_seg_t -= dt;
  kal_ww = kal_seg_t > 0 ? 16 : 32;
  const float inh = (kal_quiet > 0.9f && A.E > 0.1f) ? 1.0f : 0.0f;
  kal_inhale += (inh - kal_inhale) * (1 - expf(-dt / 0.7f));

  // The flow (ln zoom a second), the twist (turns a second, units), the bass's spiral, the fade, the hue's drift
  kal_flow = (0.3f + 1.2f * A.E) * (1 - 1.7f * kal_inhale) + kal_push / 0.12f + 5 * kal_boom;
  const float zl = kal_flow * dt, tw = kal_dir * (4 + 30 * A.BASS + 14 * kal_spin) + 20 * kal_inhale;
  const float spd = kal_dir * (0.15f + 0.9f * A.BASS + 3.5f * kal_boom);  // (units of turn per LED of radius)
  kal_spd += (spd - kal_spd) * (1 - expf(-dt / 0.15f));
  kal_L += (fabsf(zl) + (0.1f + 1.1f * kal_inhale) * dt) * (1 / KAL_LAM);  // (by the way travelled: deep at any speed)
  kal_hacc += dt * (30 + 90 * A.E + 300 * kal_boom);
  const int hst = (int)kal_hacc;
  kal_hacc -= hst, kal_hoff = (uint8_t)(kal_hoff + hst);
  kal_hue += dt * (6 + 16 * A.E);
  if (kal_hue >= 256) kal_hue -= 256;
  // The ring moves: whole rows out (or in) — the rows that come round are cleared —, whole columns round
  {
    const float zr = zl * KAL_ILD + kal_rf;
    const int n = rfloor(zr);
    kal_rf = zr - n;
    if (n) {
      kal_rb = (kal_rb - n) & (KAL_NL - 1);
      const int m = n > 0 ? (n < KAL_NL ? n : KAL_NL) : (-n < KAL_NL ? -n : KAL_NL), i0 = n > 0 ? 0 : KAL_NL - m;
      for (int i = i0; i < i0 + m; i++) memset(kal_tv + ((i + kal_rb) & (KAL_NL - 1)) * KAL_NA, 0, KAL_NA * 2);
    }
    const float cr = tw * dt + kal_cf;
    const int mc = rfloor(cr);
    kal_cf = cr - mc, kal_cb = (kal_cb + mc) & (KAL_NA - 1);
    if (kal_L > 1.386f) {  // (the stored values have grown 4×: back to 1×, all at once)
      const uint32_t f = (uint32_t)(65536 * expf(-kal_L));
      for (int k = 0; k < KAL_NL * KAL_NA; k++) kal_tv[k] = (uint16_t)(kal_tv[k] * f >> 16);
      kal_L = 0;
    }
  }

  // The stamps: on each kick and between on a clock (half beats, or with no steady beat a pace the loudness sets): the
  // outline; on a drop the whole mandala too
  float gc = 0;
  kal_clock += dt * (kal_inhale > 0.5f ? 1.2f + 9 * A.TREB * A.TREB : A.bpm > 0 ? A.bpm / 30 : 1.2f + 5 * A.E);
  if (A.beat) gc = 255, kal_clock = 0;
  else if (kal_clock >= 1) gc = 200 + 150 * A.E, kal_clock -= rfloor(kal_clock);
  if (gc > 0 || boom) kal_stamps++;
  for (int q = 0; q < kal_ww; q++) {  // the spectrum along the wedge: the lows on the arm, the highs at the corner
    const int b = q * (NB - 4) / kal_ww + 2;
    const float l = rmax(A.lvl[b], A.lvl[b + 1]);
    kal_cm[q] = 1 + 0.4f * l * l;
  }

  // The kaleidoscope: upright between the whips, the bass sways it. The 3D cross: face on, rocking, flipping on kicks.
  // The small crosses: the bass four between the arms, the treble ring orbiting between the mirrors
  kal_rot_at += (kal_rot_to - kal_rot_at) * (1 - expf(-dt / 0.07f));
  if (kal_rot_to > 2048 || kal_rot_to < -2048) {
    const float o = 256 * rfloor(kal_rot_to * (1 / 256.0f));
    kal_rot_to -= o, kal_rot_at -= o;
  }
  kal_sway += dt * (2.2f + 4 * A.E);
  kal_rot = kal_rot_at + (1.5f + 6 * A.BASS) * sinf(kal_sway);
  kal_rot -= 256 * rfloor(kal_rot * (1 / 256.0f));
  kal_flip += (kal_flip_to - kal_flip) * (1 - expf(-dt / 0.09f));
  if (kal_flip_to > 1000 * CROSS_N) kal_flip_to -= 900 * CROSS_N, kal_flip -= 900 * CROSS_N;
  kal_rock += dt * (1.3f + 2 * A.E);
  {  // (the nearest keyframe — no kf_pair: its lit-box scan reads 2 × 66 × 66 bytes of flash a frame)
    float ph = kal_flip + (2.5f + 3 * A.MID) * sinf(kal_rock) + 0.5f;
    ph -= CROSS_N * rfloor(ph * (1.0f / CROSS_N));
    kal_kf = (int)ph % CROSS_N;
  }
  kal_orb += dt * (0.4f + 2.0f * A.E + 2 * kal_spin) * kal_dir;
  {
    const float wr = kal_ww * (2 * RPI / 256), o = 0.5f - 0.5f * cosf(kal_orb);  // 0 — on the axis, 1 — the far mirror
    const float r0 = 17.5f + 2.5f * A.BASS + 2 * A.K, r1 = 26.5f + 2 * A.TREB;
    kal_cx[0] = r0 * sinf(wr), kal_cy[0] = r0 * cosf(wr), kal_cx[1] = r1 * sinf(o * wr), kal_cy[1] = r1 * cosf(o * wr);
    kal_cang[0] = kal_ww - 0.5f, kal_cang[1] = o * kal_ww - 0.5f;  // (their middles' wedge columns)
    kal_chw[0] = 1.3f + 0.9f * A.K + 0.5f * A.BASS, kal_cbv[0] = (0.55f + 0.45f * rclamp01(A.BASS * 1.2f + A.K)) * 255;
    kal_chw[1] = 1.0f + 1.0f * A.TREB + 0.3f * A.K;
    kal_cbv[1] = (0.45f + 0.55f * rclamp01(A.TREB * 2.2f + 0.4f * A.K)) * 255;
    kal_chh[0] = 85, kal_chh[1] = 170;
  }
  kal_breath += dt * 3.2f;
  kal_sway = fmodf(kal_sway, 2 * RPI), kal_rock = fmodf(kal_rock, 2 * RPI);  // (precise after hours)
  kal_orb = fmodf(kal_orb, 2 * RPI), kal_breath = fmodf(kal_breath, 2 * RPI);

  // The mandala into its wedge; the stamps into the tunnel. The outline: just around the cross; breathing in, out by
  // the rim (it flows inward from there)
  const float zc = 0.4f + 0.05f * A.BASS + 0.1f * A.K + 0.12f * kal_boom + 0.035f * kal_inhale * sinf(kal_breath);
  const float ce = (3.5f * zc / 0.4f + 0.8f) * (1 - kal_inhale) + 11.5f * kal_inhale;
  const float cb = 0.7f + 0.3f * rclamp01(A.K + 1.2f * A.E);
  kaleido_wedge(zc, cb);
  const int hu = (int)kal_hue + kal_stamps * 41;
  if (boom) kaleido_stamp_mandala(1, hu);
  if (gc > 0) kaleido_stamp_outline(ce, gc, hu);

  // The treble: sparks, short streaks, where the flow starts (around the cross, or at the rim while it breathes in)
  const bool in = kal_flow < 0;  // (breathing in: fewer, shorter — the riser's treble would make it rain)
  for (float n = A.TREB * A.TREB * (in ? 50 : 160) * dt; n > 0; n -= 1) {
    if (n < 1 && rrandf() > n) break;
    const int c = rrand() % KAL_NA, len = in ? 2 : 3 + rrand() % 5, i0 = in ? 112 + rrand() % 10 : 60 + rrand() % 28;
    const float up = 64 * expf(kal_L) * 255;
    for (int i = i0; i < i0 + len && i < KAL_NL; i++) {
      const int k = ((i + kal_rb) & (KAL_NL - 1)) * KAL_NA + c;
      kal_tv[k] = (uint16_t)rmin(65535, up * (1 - 0.12f * (i - i0))), kal_th[k] = (uint8_t)(rrand() - kal_hoff);
    }
  }
}

static void kaleido_render(uint8_t *v, uint8_t *h, int j0, int j1) {
  if (!kal_tv || !kal_th || !kal_sv || !kal_la || !kal_kc) {
    for (int j = j0; j <= j1; j++) memset(v + j * LG, 0, LG), memset(h + j * LG, 0, LG);
    return;
  }
  const float rot = kal_rot, per = 2.0f * kal_ww, iper = kal_ww == 32 ? 1 / 64.0f : 1 / 32.0f, ww = (float)kal_ww;
  const int wl = kal_ww - 1, rb = kal_rb;
  const bool wb = W.bulge > 0.01f, wt = W.twist > 0.01f, ws = W.scatter > 0.05f;
  const float bul = 1.15f * W.bulge, twu = W.twist * 128, sc = 0.3f * W.scatter * (1 / 128.0f), RU = 256 / (2 * RPI);
  const float tg = (1 + 0.6f * A.K) * expf(-kal_L) * (1 / 64.0f);  // (the fade; the tunnel flashes with the kick)
  const float rf = kal_rf, csh = kal_cb + kal_cf + 0.5f, spd = kal_spd;
  const uint8_t hoff = kal_hoff;
  for (int j = j0; j <= j1; j++) {
    const float dx = 0.5f * W.roff[j], w = j + 0.5f - LMID;
    const bool wx = dx > 0.02f || dx < -0.02f;
    for (int i = row_i0[j]; i <= row_i1[j]; i++) {
      const int k = j * LG + i;
      const float r0 = L_r[k], q = r0 * (1 / LRAD);
      float r = r0, a = kal_la[k] * (1 / 1024.0f);
      if (wx || ws) {
        const float ir = kaleido_recip(rmax(r0, 1.5f)), u = i + 0.5f - LMID;  // (∂r/∂x = u/r, ∂θ/∂x = −w/r²…)
        float ex = wx ? dx : 0, ey = 0;
        if (ws) ex += (L_n[k] - 128) * sc, ey = (L_n2[k] - 128) * sc;
        r += (ex * u + ey * w) * ir, a += (ey * u - ex * w) * ir * ir * RU;
      }
      if (wb) r *= 1 - bul * rmax(0, 1 - q * q);
      if (wt) a += twu * rmax(0, 1 - q);
      if (r < 0) r = 0;
      // the tunnel: its log-polar ring, the fractions of the move and the spiral added here
      float bv = 0;
      int bh = 0;
      if (r >= KAL_RMIN) {
        const float lp = (kaleido_ln(r) - KAL_L0) * KAL_ILD - rf;
        const int li = rfloor(lp);
        if (li >= 0 && li < KAL_NL) {
          const float ly = li < KAL_NL - 1 ? lp - li : 0, at = a + spd * rmax(0, r - 7) - csh;  // (fresh ones straight)
          const int x0 = rfloor(at), o0 = ((li + rb) & (KAL_NL - 1)) * KAL_NA;
          const int o1 = ly > 0 ? ((li + 1 + rb) & (KAL_NL - 1)) * KAL_NA : o0;
          const float fx = at - x0;
          const int ca = x0 & (KAL_NA - 1), cb = (x0 + 1) & (KAL_NA - 1);
          const float p00 = kal_tv[o0 + ca] * (1 - fx) * (1 - ly), p01 = kal_tv[o0 + cb] * fx * (1 - ly);
          const float p10 = kal_tv[o1 + ca] * (1 - fx) * ly, p11 = kal_tv[o1 + cb] * fx * ly;
          if (p00 >= p01 && p00 >= p10 && p00 >= p11) bh = kal_th[o0 + ca];
          else if (p01 >= p10 && p01 >= p11) bh = kal_th[o0 + cb];
          else bh = p10 >= p11 ? kal_th[o1 + ca] : kal_th[o1 + cb];
          bh += hoff;
          bv = (p00 + p01 + p10 + p11) * tg * (0.6f + rmin(0.7f, r * (1 / 30.0f)));  // (nearer, brighter)
        }
      }
      // the mandala, live: this LED's place in the wedge (rows 0.8 LED apart, the nearest column)
      const float ys = r * (1 / KAL_DR) - 0.5f;
      int y0 = rfloor(ys);
      float fy = ys - y0;
      if (y0 < 0) y0 = 0, fy = 0;
      float fv = 0;
      int fh = 0;
      if (y0 < KAL_NR - 1) {
        float ph = a - rot;
        ph -= per * rfloor(ph * iper);
        if (ph > ww) ph = per - ph;
        int q0 = (int)ph;
        if (q0 > wl) q0 = wl;
        const int m0 = y0 * KAL_WC + q0, m1 = m0 + KAL_WC;
        const float s0 = kal_sv[m0] * (1 - fy), s1 = kal_sv[m1] * fy;
        fv = s0 + s1, fh = s0 >= s1 ? kal_sh[m0] : kal_sh[m1];
      }
      put(v, h, k, bv, bh, fv, fh);
    }
  }
}
static const Scene scene_kaleido = {"kaleido", kaleido_enter, kaleido_step, kaleido_render};
