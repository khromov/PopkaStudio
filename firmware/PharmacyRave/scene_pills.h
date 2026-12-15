// scene_pills.h — Pill capsules — two-tone 3D capsules tumbling; on kicks they crack open and spill granules.
// A placeholder until it is built (SCENES.md): the shared background, dimmed, and the scene's name.
#pragma once

static void pills_enter() {}
static void pills_step(float dt) { (void)dt; }
static void pills_render(uint8_t *v, uint8_t *h, int j0, int j1) {
  for (int j = j0; j <= j1; j++)
    for (int i = row_i0[j]; i <= row_i1[j]; i++) {
      const int k = j * LG + i;
      float bv;
      int bh;
      bg_at(k, i, j, bv, bh);
      v[k] = clamp8(bv * 0.5f), h[k] = (uint8_t)bh;
    }
  text_draw(v, h, "PILLS", 33 - text_width("PILLS") / 2, 30, 255, 0, j0, j1);
}
static const Scene scene_pills = {"pills", pills_enter, pills_step, pills_render};
