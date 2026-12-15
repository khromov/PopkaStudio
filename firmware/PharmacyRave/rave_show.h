// rave_show.h — the show: which scene is on, the dissolve into the next one, the cycling hue and the white flash. After
// scenes.h (SCENES, SCENE_N). show_step once a frame, then show_render over all rows (the board: two halves at once).
#pragma once
#include "rave.h"

static uint8_t val[LN], hue[LN];                 // what the LEDs show: brightness, hue (before the cycling hue)
static uint8_t sva[LN], sha[LN], svb[LN], shb[LN];  // the scene on screen, the one coming
static int show_scene, show_to = -1, show_beats;
static float show_trans, show_age;  // (ghue, flash: rave.h, so the scenes can read them)
static bool show_auto = true, show_entered;

// Start the dissolve into scene s (half a second; LEDs switch over in a random order)
static void show_go(int s) {
  if (show_to >= 0 || s == show_scene || s < 0 || s >= SCENE_N) return;
  show_to = s, show_trans = 0;
  BG.locked = false;
  SCENES[s].enter();
  ghue += 70;
}
static void show_step(float dt) {
  if (show_to >= 0 && show_trans >= 1) show_scene = show_to, show_to = -1, show_age = 0, show_beats = 0;
  flash *= expf(-dt / 0.07f);
  if (A.beat) {
    ghue += 10 * A.beat_str, show_beats++;
    if (A.beat_str > 0.7f) flash = rmax(flash, 0.35f * (A.beat_str - 0.6f) / 0.4f);
  }
  if (A.drop) ghue += 128, flash = rmax(flash, 0.6f);
  ghue += dt * (5 + 28 * A.E);
  while (ghue >= 256) ghue -= 256;
  show_age += dt;
  // Next scene: 16 beats (8 s at least) or 30 s. Not on a drop: a scene's build-up (a countdown, a defib's charge, pills
  // gathering) pays off in that scene's own drop
  if (show_auto && show_to < 0 && ((show_beats >= 16 && show_age > 8) || show_age > 30))
    show_go((show_scene + 1) % SCENE_N);
  bg_step(dt);
  warp_step(dt);
  if (!show_entered) SCENES[show_scene].enter(), show_entered = true;
  SCENES[show_scene].step(dt);
  if (show_to >= 0) SCENES[show_to].step(dt), show_trans += dt / 0.5f;
}
static void show_render(int j0, int j1) {
  SCENES[show_scene].render(sva, sha, j0, j1);
  const int k0 = j0 * LG, k1 = (j1 + 1) * LG;
  if (show_to >= 0) {
    SCENES[show_to].render(svb, shb, j0, j1);
    const int cut = (int)(show_trans * 256);
    for (int k = k0; k < k1; k++) {
      const bool b = L_n[k] < cut;
      val[k] = b ? svb[k] : sva[k], hue[k] = b ? shb[k] : sha[k];
    }
  } else {
    memcpy(val + k0, sva + k0, k1 - k0), memcpy(hue + k0, sha + k0, k1 - k0);
  }
}
static int show_find(const char *name) {
  for (int s = 0; s < SCENE_N; s++)
    if (!strcmp(SCENES[s].name, name)) return s;
  return -1;
}
