// scene_caduceus.h — CADUCEUS: the winged caduceus spinning (keyframes: models.h, from tools/rave_models.py) over the
// shared heavy background, through the warp. Its spin follows the loudness and kicks forward on each beat; its parts
// (rod, ball, the two snakes, the wings) keep their own tones as the hue cycles.
#pragma once
#include "models.h"

static const Keyframes KF_CAD = {&CAD_KF[0][0], KF_G, KF_G, CAD_N};
static float cd_phase, cd_spin, cd_zoom, cd_fg;
static KfPair cd_p;

static void cad_enter() { cd_spin = 1.0f; }
static void cad_step(float dt) {
  if (A.beat) cd_spin += 0.45f * A.beat_str;
  if (A.drop) cd_spin += 2.0f;
  cd_spin *= expf(-dt / 0.55f);
  const float rps = 0.06f + 0.32f * A.E + cd_spin;
  cd_phase = fmodf(cd_phase + CAD_N * rps * dt, CAD_N);
  cd_p = kf_pair(KF_CAD, cd_phase);
  cd_zoom = 0.88f + 0.06f * A.E + 0.16f * A.K;
  cd_fg = 0.65f + 0.35f * rclamp01(A.E * 1.4f + A.K);
}
static void cad_render(uint8_t *v, uint8_t *h, int j0, int j1) {
  for (int j = j0; j <= j1; j++)
    for (int i = row_i0[j]; i <= row_i1[j]; i++) {
      const int k = j * LG + i;
      const float u = i + 0.5f - LMID, w = j + 0.5f - LMID;
      float bv;
      int bh, mv, mt, gv, gt, gs;
      bg_at(k, i, j, bv, bh);
      motif_at(cd_p, cd_zoom, k, j, u, w, mv, mt, gv, gt, gs);
      float fv = mv * cd_fg;
      int fh = mt;
      if (gv && fv < 30) fv = gv * 0.75f, fh = gt + gs * 70;
      put(v, h, k, bv * 0.8f, bh, fv, fh);
    }
}
static const Scene scene_caduceus = {"caduceus", cad_enter, cad_step, cad_render};
