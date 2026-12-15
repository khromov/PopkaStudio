// scene_heart.h — HEART: a glossy 3D anatomical heart (keyframes: models_heart.h, from tools/rave_model_heart.py — 6
// pump phases, swollen .. relaxed .. contracted, x 9 sways) pumping on every kick, over a tree of arteries that branches
// out to the edge of the glass (models_heart.h too), on the shared background (dark about the heart), through the warp.
// Each kick: the ventricles squeeze and wring (the contracted keyframes; the heart shrinks and flushes bright, a band of
// color sweeping over it from the middle), then it swells past its rest and settles; a pulse of blood leaves the heart
// and races out along every artery to the edge, swelling the vessel as it passes. The heart rocks to the beats and sways
// with the bass. Without a beat it keeps a resting rhythm, lub-dub — the BPM at half time, ~52 a minute in silence —
// and in a breakdown it races faster and harder, turning, as the tension builds. The drop: an overdrive pump — a hard
// squeeze, then the heart balloons over the glass in rainbow rings — a shock ring, a spray of droplets, the arteries
// crackling like a defibrillator, then 4.5 s of overdrive (harder lub-dub beats, spray on the strong ones).
#pragma once
#include "models_heart.h"

#define HEART_PULSES 5  // pulses travelling the arteries at once
#define HEART_DROPS 48  // droplets of the spray
#define HEART_OY 1.5f   // the heart's middle below the glass's middle (LED rows)

struct HeartDrop {
  float x, y, vx, vy, life;
  uint8_t h;
};
static float heart_t, heart_quiet, heart_tension, heart_since_pump, heart_last_drop;
static float heart_v0t, heart_v0s, heart_v1t, heart_v1s, heart_dub_in, heart_dub_s;  // the two voices: lub, dub
static float heart_sq, heart_sw, heart_flush, heart_fr, heart_hue, heart_sway, heart_swv, heart_side;
static float heart_drop, heart_drop_t, heart_od, heart_ring_r, heart_ring_a;
static float heart_pf[HEART_PULSES], heart_pamp[HEART_PULSES], heart_tail, heart_itail;
static HeartDrop heart_drops[HEART_DROPS];
static uint8_t *heart_spl;  // the spray, fading: brightness, hue per LED (PSRAM)
static uint8_t heart_lut[256];
// What render reads (set once a frame in step)
static KfPair heart_pa;
static float heart_iz, heart_rc, heart_rs, heart_fg, heart_bgk, heart_pocket, heart_bulge, heart_split;
static float heart_vbase, heart_crack, heart_rainbow, heart_rb_ph;
static int heart_fh, heart_vh, heart_crk, heart_gside, heart_np;

static const int8_t HEART_PART_H[8] = {0, -5, 5, 24, -100, -116, 20, 0};  // (tag & 7): -, RV, LV, aorta, pulmonary, cava, coronary
static const int8_t HEART_LIT_H[4] = {-28, -16, -6, 0};                  // (tag >> 3 & 3): in shadow .. lit

static inline float heart_alpha(float x, float tau) {  // a pulse shape: 0 at 0, 1 at tau, then gone by ~4 tau (step only)
  if (x <= 0) return 0;
  const float q = x / tau, a = q * expf(1 - q);
  return a * a;
}
static KfPair heart_pair(int a, int b, float bl) {  // kf_pair for any two frames (rave.h's takes neighbours)
  const size_t sz = (size_t)KF_HEART.w * KF_HEART.h * 2;
  KfPair p = kf_pair(KF_HEART, a);  // (its bounding box: a and a + 1 …)
  p.f1 = KF_HEART.data + b * sz, p.bl = bl;
  for (int y = 0; y < p.h; y++)  // (… and b)
    for (int x = 0, o = y * p.w * 2; x < p.w; x++, o += 2)
      if (p.f1[o]) {
        if (x < p.x0) p.x0 = x;
        if (x > p.x1) p.x1 = x;
        if (y < p.y0) p.y0 = y;
        if (y > p.y1) p.y1 = y;
      }
  return p;
}
static void heart_burst(int n, float speed, float r0) {
  for (int m = 0; m < HEART_DROPS && n > 0; m++) {
    HeartDrop &d = heart_drops[m];
    if (d.life > 0) continue;
    const float a = rrandf() * 2 * RPI, c = cosf(a), s = sinf(a), sp = speed * (0.55f + 0.7f * rrandf());
    d = {r0 * c, r0 * s + HEART_OY, sp * c, sp * s - 8, 0.7f + 0.3f * rrandf(), (uint8_t)(heart_fh + 108 + (int)(rrand() % 40))};
    n--;
  }
}
static void heart_pump(float s, float dub) {
  heart_v0t = 0, heart_v0s = s, heart_since_pump = 0;
  heart_dub_in = 0.19f, heart_dub_s = s * dub;
  int o = 0;  // the weakest pulse makes room
  for (int n = 1; n < HEART_PULSES; n++)
    if (heart_pamp[n] < heart_pamp[o]) o = n;
  heart_pf[o] = 3, heart_pamp[o] = rmin(1.3f, 0.45f + 0.6f * s);
  heart_flush = rmax(heart_flush, rmin(1.2f, s)), heart_fr = 0;
  heart_side = -heart_side, heart_swv += heart_side * 1.6f * s;
}
static void heart_enter() {
  if (!heart_spl) heart_spl = (uint8_t *)rave_alloc(LN * 2);
  if (heart_spl) memset(heart_spl, 0, LN * 2);
  for (int x = 0; x < 256; x++) heart_lut[x] = clamp8(255 * powf(x / 255.0f, 0.9f));
  for (int n = 0; n < HEART_PULSES; n++) heart_pamp[n] = 0, heart_pf[n] = 99;
  for (auto &d : heart_drops) d.life = 0;
  heart_quiet = heart_tension = heart_drop = heart_od = heart_flush = heart_ring_a = 0;
  heart_v0s = heart_v1s = heart_dub_in = 0, heart_v0t = heart_v1t = 9;
  heart_since_pump = 0, heart_last_drop = 9, heart_drop_t = 9, heart_side = 1, heart_sway = 0, heart_swv = 0;
  heart_pump(0.6f, 0.4f);  // (it arrives beating)
}
static void heart_step(float dt) {
  heart_t += dt, heart_quiet += dt, heart_since_pump += dt, heart_last_drop += dt;
  heart_v0t += dt, heart_v1t += dt;
  const float period = A.bpm > 0 ? 60 / A.bpm : 0.47f;
  // The tension: music without a kick (a breakdown) builds it; beats or silence let it go
  if (heart_quiet > 0.8f && A.E > 0.1f) heart_tension = rmin(1, heart_tension + dt / 3.5f);
  else heart_tension = rmax(0, heart_tension - dt * (heart_quiet < 0.8f ? 1.5f : 0.6f));
  const bool drop = A.drop && heart_last_drop > 2;  // (the analysis' drop: a jump in loudness, or the beat back strong)
  if (drop) {
    heart_last_drop = 0, heart_drop = 1, heart_drop_t = 0, heart_od = 4.5f, heart_tension = 0;
    heart_ring_r = 12, heart_ring_a = 1;
    heart_pump(1.2f, 0.5f);
    heart_burst(HEART_DROPS, 100, 13);
    heart_hue += 40;
  } else if (A.beat) {
    const float s = A.beat_str * (heart_od > 0 ? 1.25f : 1.0f);
    heart_pump(rmin(1.25f, 0.3f + 0.8f * s), heart_od > 0 ? 0.4f : 0);
    if (heart_od > 0 && A.beat_str > 0.6f) heart_burst(12, 70, 13);
  } else {
    // No beat: a resting rhythm — the BPM at half time (a breakdown breathes), racing up with the tension; in silence
    // a calm ~52 a minute
    float bpm = A.bpm > 0 ? A.bpm * 0.5f : 52 + 20 * rclamp01(A.E * 3);
    bpm += (175 - bpm) * heart_tension * heart_tension;
    if (heart_quiet > 1.3f * period && heart_since_pump > 60 / bpm)
      heart_pump(0.3f + 0.25f * rclamp01(A.E * 2.5f) + 0.55f * heart_tension, 0.45f);
  }
  if (A.beat) heart_quiet = 0;
  if (heart_dub_in > 0 && (heart_dub_in -= dt) <= 0) heart_v1t = 0, heart_v1s = heart_dub_s, heart_fr = 0,
                                                     heart_flush = rmax(heart_flush, heart_dub_s);
  // The pump's envelopes: the squeeze (fast), then the swell
  heart_sq = heart_v0s * heart_alpha(heart_v0t, 0.045f) + heart_v1s * heart_alpha(heart_v1t, 0.04f);
  heart_sw = heart_v0s * heart_alpha(heart_v0t - 0.05f, 0.12f) + heart_v1s * heart_alpha(heart_v1t - 0.045f, 0.1f);
  heart_flush *= expf(-dt / 0.22f);
  heart_fr += dt * 150;
  // The drop's own envelope, the overdrive after it
  heart_drop_t += dt;
  heart_drop *= expf(-dt / 0.7f);
  heart_od = rmax(0, heart_od - dt);
  // (the drop: squeezed hard, then ballooning over the glass, snapping back with a wobble)
  const float dt0 = heart_drop_t, dz = dt0 < 2 ? 0.22f * heart_alpha(dt0 - 0.06f, 0.16f) - 0.15f * heart_alpha(dt0, 0.05f) +
                                                     0.1f * sinf(dt0 * 17) * expf(-dt0 / 0.3f) * (dt0 > 0.3f)
                                               : 0;
  // Sway: a slow swing, the bass rocking it, each pump kicking it the other way (a spring)
  const float tgt = 0.55f * sinf(heart_t * 0.55f) + 0.3f * A.BASS * sinf(heart_t * 2.1f);
  heart_swv += (-26 * (heart_sway - tgt) - 4.5f * heart_swv) * dt;
  heart_sway += heart_swv * dt;
  if (heart_sway > 1) heart_sway = 1, heart_swv = rmin(heart_swv, 0);
  if (heart_sway < -1) heart_sway = -1, heart_swv = rmax(heart_swv, 0);
  // The keyframes: pump phase (two neighbouring rows, blended per LED — one at rest) x sway (blended by kf_pair)
  const float pv = rmax(-1, rmin(1, 1.15f * heart_sq - 0.85f * heart_sw - 0.6f * dz));
  float pf = HEART_NP - 1;
  for (int n = 0; n < HEART_NP - 1; n++)
    if (pv <= HEART_PUMPS[n + 1]) {
      pf = n + rclamp01((pv - HEART_PUMPS[n]) / (HEART_PUMPS[n + 1] - HEART_PUMPS[n]));
      break;
    }
  // One pair of frames per LED (the budget): while the pump moves, two pump phases at the nearest sway; at rest, two
  // sways at the pump phase (the sway's snap hides in the pump's motion)
  const float sf = rmin((heart_sway + 1) * 0.5f * (HEART_NS - 1), HEART_NS - 1.001f);
  const int p0 = pf >= HEART_NP - 1 ? HEART_NP - 2 : (int)pf, s0 = (int)sf;
  const float pfr = pf - p0, sfr = sf - s0;
  if (pfr > 0.08f && pfr < 0.92f) {
    const int sn = s0 + (sfr > 0.5f);
    heart_pa = heart_pair(p0 * HEART_NS + sn, (p0 + 1) * HEART_NS + sn, pfr);
  } else {
    const int pn = p0 + (pfr > 0.5f);
    heart_pa = heart_pair(pn * HEART_NS + s0, pn * HEART_NS + s0 + 1, sfr);
  }
  // Size, roll, light, color
  const float zoom = (0.72f + 0.06f * A.E + 0.05f * heart_tension) * (1 - 0.1f * heart_sq + 0.24f * heart_sw) + dz;
  heart_iz = 1 / rmax(0.3f, zoom);
  const float roll = -0.1f * heart_sway + 0.25f * heart_drop * sinf(heart_drop_t * 19);
  heart_rc = cosf(roll), heart_rs = sinf(roll);
  heart_fg = 0.85f + 0.35f * heart_flush + 0.12f * A.E + 0.3f * heart_drop;
  heart_hue += dt * (2 + 70 * (heart_od > 0) + 30 * heart_tension);
  if (heart_hue >= 256) heart_hue -= 256;
  heart_fh = (int)(heart_hue + 26 * heart_flush);
  heart_vh = heart_fh + 6;
  heart_bgk = 0.62f + 0.35f * heart_drop;
  heart_pocket = 24 * zoom;
  heart_bulge = 0.08f * heart_sw + 0.05f * heart_drop;
  heart_split = W.split * 0.8f, heart_gside = heart_side > 0 ? 1 : -1;
  heart_vbase = 55 + 50 * A.BASS + 30 * heart_tension + 60 * heart_drop;
  heart_crack = heart_drop > 0.45f ? heart_drop : 0;
  heart_rainbow = heart_drop > 0.3f ? (heart_drop - 0.3f) * 1.43f : 0, heart_rb_ph = heart_drop_t * 300;
  heart_crk += 77;
  // The pulses race out along the arteries
  const float speed = 80 + 40 * A.E + 60 * heart_drop + 40 * heart_tension;
  int live = 0;  // (the live ones packed at the front: render loops over heart_np of them)
  for (int n = 0; n < HEART_PULSES; n++) {
    heart_pf[n] += speed * dt;
    if (heart_pamp[n] > 0 && heart_pf[n] < 48) heart_pf[live] = heart_pf[n], heart_pamp[live++] = heart_pamp[n];
  }
  for (int n = live; n < HEART_PULSES; n++) heart_pamp[n] = 0, heart_pf[n] = 99;
  heart_np = live;
  heart_tail = 7 + 5 * heart_drop, heart_itail = 1 / heart_tail;
  // The shock ring, the spray
  if (heart_ring_a > 0.02f) heart_ring_r += dt * 85, heart_ring_a *= expf(-dt / 0.5f);
  if (heart_ring_r > 44) heart_ring_a = 0;
  if (heart_spl) {
    const int keep = (int)(256 * expf(-dt / 0.12f));
    for (int k = 0; k < LN; k++) heart_spl[k * 2] = heart_spl[k * 2] * keep >> 8;
    const float drag = expf(-dt / 0.7f);
    for (auto &d : heart_drops) {
      if (d.life <= 0) continue;
      d.x += d.vx * dt, d.y += d.vy * dt, d.vx *= drag, d.vy = d.vy * drag + 30 * dt, d.life -= dt / 1.3f;
      const int i = rfloor(d.x + LMID), j = rfloor(d.y + LMID);
      if ((unsigned)i >= LG || (unsigned)j >= LG || d.life <= 0) {  // (off the glass: gone)
        d.life = 0;
        continue;
      }
      const uint8_t b = clamp8(130 + 125 * d.life), b2 = b * 5 >> 3;  // a droplet: a little plus sign
      const int k = j * LG + i;
      if (heart_spl[k * 2] < b) heart_spl[k * 2] = b, heart_spl[k * 2 + 1] = d.h;
      if (d.life > 0.45f) {
        const int nb[4] = {i > 0 ? k - 1 : k, i < LG - 1 ? k + 1 : k, j > 0 ? k - LG : k, j < LG - 1 ? k + LG : k};
        for (int q : nb)
          if (heart_spl[q * 2] < b2) heart_spl[q * 2] = b2, heart_spl[q * 2 + 1] = d.h;
      }
    }
  }
}

// The heart's own warp: the shared one (rows swaying with the bass, glitch slices, the scatter, the drop's twist), but
// the bulge is the pump's swell, not the kick's (the heart squeezes on the kick, then swells)
static inline void heart_warp(int k, int j, float u, float w, float &su, float &sw) {
  float x = u + W.roff[j] - W.slice[j] * W.glitch * 0.3f, y = w;  // (the glitch a little tamer on the heart)
  const float q = L_r[k] * (1 / LRAD);
  if (heart_bulge > 0.01f) {
    const float f = 1 - heart_bulge * rmax(0, 1 - q * q);
    x *= f, y *= f;
  }
  if (W.twist > 0.2f) {  // (a third of the shared twist: only a drop's shows)
    const float th = W.twist * rmax(0, 1 - q) * (0.3f * RPI), c = rcos(th), s = rsin(th), nx = x * c - y * s;
    y = x * s + y * c, x = nx;
  }
  if (W.scatter > 0.05f) {
    const float sc = W.scatter * (0.45f / 128);
    x += (L_n[k] - 128) * sc, y += (L_n2[k] - 128) * sc;
  }
  su = x, sw = y;
}

static void heart_render(uint8_t *v, uint8_t *h, int j0, int j1) {
  const float fcx = KF_HEART.w * 0.5f, fcy = KF_HEART.h * 0.5f, iz = heart_iz, rc = heart_rc, rs = heart_rs;
  const float gx = heart_gside * heart_split * iz;
  for (int j = j0; j <= j1; j++)
    for (int i = row_i0[j]; i <= row_i1[j]; i++) {
      const int k = j * LG + i;
      const float u = i + 0.5f - LMID, w = j + 0.5f - LMID, r = L_r[k];
      float bv;
      int bh;
      bg_at(k, i, j, bv, bh);
      float ov = bv * heart_bgk * rclamp01(0.2f + (r - heart_pocket) * 0.1f);  // (dark about the heart)
      int oh = bh;
      // The arteries: a dim glow in the core, the pulses lighting the core and its halo (the vessel swells as it passes)
      const uint8_t *ve = HEART_VES + k * 3;
      if (ve[0]) {
        const float path = ve[1] * 0.25f, cov = ve[0] * (1 / 255.0f);
        const bool core = ve[0] > 150;
        float g = 0;  // the pulses: a bolus at the front (it swells the vessel into its halo), a glowing tail in the core
        for (int n = 0; n < heart_np; n++) {
          const float e = heart_pf[n] - path;
          if (e > -1 && e < (core ? heart_tail : 3)) g += heart_pamp[n] * (e < 0 ? 1 + e : e < 2 ? 1 : 1 - (e - 2) * heart_itail);
        }
        if (heart_crack > 0) g += heart_crack * (((L_n[k] + heart_crk) & 96) == 96 ? 1.2f : 0.35f);
        const float vv = (core ? heart_vbase : 0) + 255 * g * cov * (1 - path * (1 / 70.0f));
        if (vv > 4) {
          const float al = rclamp01(vv * (1 / 50.0f));
          ov = rmax(vv, ov * (1 - al));
          if (al > 0.5f) oh = heart_vh + (ve[2] & 31) + (int)(path * 1.5f) + (int)(g * 24);
        }
      }
      // The heart through its warp (one pair of keyframes: see step)
      float su, sw;
      heart_warp(k, j, u, w - HEART_OY, su, sw);
      const float X = (rc * su - rs * sw) * iz + fcx, Y = (rs * su + rc * sw) * iz + fcy;
      int mv, mt;
      kf_at(heart_pa, X, Y, mv, mt);
      float fv = 0;
      int fh = 0;
      if (mv > 0) {
        fv = heart_lut[mv] * heart_fg, fh = heart_fh + HEART_PART_H[mt & 7] + HEART_LIT_H[mt >> 3 & 3];
        if (mt & 32) fv = rmax(fv * 1.3f, 245), fh += 10;           // the glossy highlight
        else if ((mt & 7) == 6) fv = rmax(fv * 1.7f, 110);          // (the coronary arteries: bright threads)
        const float e = r - heart_fr;               // the flush sweeping out from the middle
        if (e > -7 && e < 0) fv *= 1 + 0.6f * heart_flush, fh += (int)(36 * heart_flush);
        if (heart_rainbow > 0.02f) fh += (int)(heart_rainbow * (r * 3.5f - heart_rb_ph));  // (the drop: rainbow rings out)
      } else if (heart_split > 0.4f) {              // a ghost split off by the kick, in another hue
        int gv, gt;
        kf_at(heart_pa, X - gx, Y, gv, gt);
        if (gv > 30) fv = gv * 0.55f, fh = heart_fh + HEART_PART_H[gt & 7] + heart_gside * 75;
      }
      const float al = rclamp01(fv * (1 / 22.0f));
      ov = rmax(fv, ov * (1 - al));
      if (al > 0.5f) oh = fh;
      if (heart_ring_a > 0.02f) {  // the drop's shock ring, over the heart
        const float e = r - heart_ring_r;
        if (e > -2.5f && e < 2.5f) {
          const float rv = 255 * heart_ring_a * (1 - (e < 0 ? -e : e) * (1 / 2.5f));
          if (rv > ov * 0.8f) ov = rmax(ov, rv), oh = heart_fh + 128 + (int)(r * 4);
        }
      }
      if (heart_spl) {  // the spray, in front of everything
        const int sv = heart_spl[k * 2];
        if (sv > ov * 0.7f) ov = rmax(ov, sv), oh = heart_spl[k * 2 + 1];
      }
      v[k] = clamp8(ov), h[k] = (uint8_t)oh;
    }
}
static const Scene scene_heart = {"heart", heart_enter, heart_step, heart_render};
