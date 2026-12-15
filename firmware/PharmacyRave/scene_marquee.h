// scene_marquee.h — LED marquee — big scrolling sign text and clock-style digit readouts, warped by the bass.
// A placeholder until it is built (SCENES.md): the shared background, dimmed, and the scene's name.
#pragma once

static void marquee_enter() {}
static void marquee_step(float dt) { (void)dt; }
static void marquee_render(uint8_t *v, uint8_t *h, int j0, int j1) {
  for (int j = j0; j <= j1; j++)
    for (int i = row_i0[j]; i <= row_i1[j]; i++) {
      const int k = j * LG + i;
      float bv;
      int bh;
      bg_at(k, i, j, bv, bh);
      v[k] = clamp8(bv * 0.5f), h[k] = (uint8_t)bh;
    }
  text_draw(v, h, "MARQUEE", 33 - text_width("MARQUEE") / 2, 30, 255, 0, j0, j1);
}
static const Scene scene_marquee = {"marquee", marquee_enter, marquee_step, marquee_render};
