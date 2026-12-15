// scene_ecg.h — ECG: a heart monitor's sweep; the QRS spike fires on each kick (its height — the beat's strength), the
// trace fades like phosphor, the BPM above with a heart that beats. The trace goes through the warp like a motif (the
// bass sways it, beats tear it into slices, drops twist it); the shared background runs dim behind it.
// The worked example for a procedural scene (SCENES.md).
#pragma once

#define EC_BASE 6.0f  // the baseline's row below the middle
#define EC_AMP 19.0f  // LED rows for an R wave of 1
static float ec_head, ec_lo[LG], ec_hi[LG], ec_last, ec_t;
static float ec_beats[3], ec_amp[3];  // the last beats' times (ec_t) and sizes
static int ec_headi, ec_gh;
static inline float ec_gauss(float x, float m, float s) {
  const float z = (x - m) / s;
  return expf(-0.5f * z * z);
}
static float ecg_at(float t) {  // the trace at time t (s): the complexes of the last beats, a little noise
  float y = 0;
  for (int n = 0; n < 3; n++) {
    const float x = t - ec_beats[n];
    if (x < 0 || x > 0.5f) continue;
    y += ec_amp[n] * (0.12f * ec_gauss(x, 0.02f, 0.012f) - 0.15f * ec_gauss(x, 0.05f, 0.006f) +
                      1.0f * ec_gauss(x, 0.068f, 0.008f) - 0.32f * ec_gauss(x, 0.086f, 0.008f) +
                      0.26f * ec_gauss(x, 0.24f, 0.04f));
  }
  return y + (A.TREB * 0.05f + 0.006f) * (rrandf() * 2 - 1);
}
static void ecg_enter() {
  for (int x = 0; x < LG; x++) ec_lo[x] = ec_hi[x] = 0;
  ec_head = 0, ec_last = 0;
}
static void ecg_step(float dt) {
  ec_t += dt;
  if (A.beat) {
    memmove(ec_beats + 1, ec_beats, 2 * sizeof(float)), memmove(ec_amp + 1, ec_amp, 2 * sizeof(float));
    ec_beats[0] = ec_t, ec_amp[0] = 0.6f + 0.5f * A.beat_str;
  }
  // The sweep: LG columns in 2.4 s; each new column — the trace's range over its time (the spike is never missed)
  const float speed = LG / 2.4f, h0 = ec_head;
  ec_head += speed * dt;
  for (int c = rfloor(h0) + 1; c <= rfloor(ec_head); c++) {
    const int x = ((c % LG) + LG) % LG;
    const float ta = ec_t - dt + ((c - 1) - h0) / speed, tb = ec_t - dt + (c - h0) / speed;
    float lo = ec_last, hi = ec_last;
    for (int s = 1; s <= 8; s++) {
      const float y = ecg_at(ta + (tb - ta) * s / 8);
      lo = rmin(lo, y), hi = rmax(hi, y), ec_last = y;
    }
    ec_lo[x] = lo, ec_hi[x] = hi;
  }
  if (ec_head >= LG) ec_head -= LG;
  ec_headi = (int)ec_head, ec_gh = (int)(ec_t * 20);
}
static void ecg_render(uint8_t *v, uint8_t *h, int j0, int j1) {
  const float glow = 1.5f + 1.5f * A.BASS;  // (the trace's glow widens with the bass)
  for (int j = j0; j <= j1; j++)
    for (int i = row_i0[j]; i <= row_i1[j]; i++) {
      const int k = j * LG + i;
      float bv, su, sw;
      int bh;
      bg_at(k, i, j, bv, bh);
      warp_uv(k, j, i + 0.5f - LMID, j + 0.5f - LMID, su, sw);
      const int c = rfloor(su + LMID);  // the trace's column this LED shows
      const float y = sw - EC_BASE;
      float out = 0;
      if ((unsigned)c < LG) {
        const int age = ((ec_headi - c) % LG + LG) % LG;  // columns since it was written
        if (age < LG - 4) {                               // (4 columns ahead of the head: erased)
          const float y0 = -ec_hi[c] * EC_AMP - 0.5f, y1 = -ec_lo[c] * EC_AMP + 0.5f;  // (up is negative)
          const float dd = y < y0 ? y0 - y : y > y1 ? y - y1 : 0, a = 1 - 0.82f * age / (float)LG;
          if (dd < 0.5f) out = 255 * a;
          else if (dd < glow) out = 90 * a;
          if (age == 0) out = rmin(255, out * 1.3f + 40 * (dd < 2.5f));
        }
      }
      const bool grid = ((i + 3) % 11 == 0) || ((j + 2) % 11 == 0);
      const float back = rmax(bv * 0.4f, grid ? 16.0f : 0.0f);
      v[k] = clamp8(rmax(out, back)), h[k] = (uint8_t)(out > back ? i * 4 + ec_gh : bh);
    }
  // The tempo above: a heart that beats with the kick, the digits; "BPM" under the trace
  const int top_y = 7;
  bits_draw(v, h, HEART7, 7, 7, 17, top_y, 1, clamp8(150 + 105 * A.K), 240, j0, j1);
  char num[8];
  if (A.bpm > 0) snprintf(num, sizeof num, "%d", (int)(A.bpm + 0.5f));
  else snprintf(num, sizeof num, "---");
  text_draw(v, h, num, 27, top_y, 230, 200, j0, j1);
  text_draw(v, h, "BPM", 23, 53, 120, 200, j0, j1);
}
static const Scene scene_ecg = {"ecg", ecg_enter, ecg_step, ecg_render};
