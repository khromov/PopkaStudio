// scene_cross.h — CROSS: a stepped 3D pharmacy cross spinning (keyframes: models.h, from tools/rave_models.py) over the
// shared heavy background, through the warp — the bass sways it, a beat tears it into slices, the kick bulges it and
// splits off two ghosts in other hues, a drop twists it. Its spin follows the loudness and kicks forward on each beat.
// The worked example for a keyframe scene (SCENES.md).
#pragma once
#include "models.h"

static const Keyframes KF_CROSS = {&CROSS_KF[0][0], KF_G, KF_G, CROSS_N};
static float cr_phase, cr_spin, cr_zoom, cr_fg;
static KfPair cr_p;

static void cross_enter() { cr_spin = 1.5f; }  // (it arrives spinning)
static void cross_step(float dt) {
  if (A.beat) cr_spin += 0.7f * A.beat_str;
  if (A.drop) cr_spin += 2.5f;
  cr_spin *= expf(-dt / 0.45f);
  const float rps = 0.08f + 0.55f * A.E + cr_spin;  // turns a second; the frames cover half a turn (it looks the same)
  cr_phase = fmodf(cr_phase + 2 * CROSS_N * rps * dt, CROSS_N);
  cr_p = kf_pair(KF_CROSS, cr_phase);
  cr_zoom = 0.8f + 0.12f * A.E + 0.25f * A.K;
  cr_fg = 0.6f + 0.4f * rclamp01(A.E * 1.4f + A.K);
}
static void cross_render(uint8_t *v, uint8_t *h, int j0, int j1) {
  for (int j = j0; j <= j1; j++)
    for (int i = row_i0[j]; i <= row_i1[j]; i++) {
      const int k = j * LG + i;
      const float u = i + 0.5f - LMID, w = j + 0.5f - LMID;
      float bv;
      int bh, mv, mt, gv, gt, gs;
      bg_at(k, i, j, bv, bh);
      motif_at(cr_p, cr_zoom, k, j, u, w, mv, mt, gv, gt, gs);
      float fv = mv * cr_fg;
      int fh = mt + 100;
      if (gv && fv < 30) fv = gv * 0.75f, fh = gt + 100 + gs * 70;
      put(v, h, k, bv * 0.8f, bh, fv, fh);
    }
}
static const Scene scene_cross = {"cross", cross_enter, cross_step, cross_render};
