// rave.h — PharmacyRave's core, the same on the board and in the desktop simulator (tools/rave_sim.cpp): the LED panel,
// what the music is doing (A), keyframes, a font, the shared heavy backgrounds (bg_*), the motif's distortion (warp_*),
// and the show (which scene, the dissolve between two, the cycling hue). No Halo, no Arduino in here: a scene file
// includes only this. How to write a scene: SCENES.md.
#pragma once
#ifdef ARDUINO
#pragma GCC optimize("O3", "fast-math")
#include <esp_heap_caps.h>
#endif
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// ---------- The panel: LG × LG LEDs, those whose middle lies within LRAD of the middle are on the round glass ----------
#define LG 66
#define LN (LG * LG)
#define LMID 33.0f  // the middle in LED units: LED (i, j) has its middle at u = i + 0.5 − LMID, w = j + 0.5 − LMID
#define LRAD 32.6f
#define NB 32       // spectrum bands, 60 Hz … 10 kHz on a log scale
#define RPI 3.14159265f

static int8_t row_i0[LG], row_i1[LG];  // each LED row: its first and last LED on the glass (i0 > i1: none)
static float L_r[LN];                  // an LED's distance from the middle, LED units
static uint8_t L_a[LN];                // its angle: 0 — straight up, 64 — right, 128 — down (clockwise)
static float L_cs[LN];                 // the "cross distance": the half-width of the plus sign (arms 3× as long) it lies on
static uint8_t L_n[LN], L_n2[LN];      // two fixed random numbers per LED
static uint8_t L_plus[LN];             // part of a little plus sign of a 7 × 7 grid of them (the grid background)
static float L_cd[LN];                 // that plus sign's distance (in cells) from the middle one
static float SIN_T[1024];
static uint8_t hpal[256][3];           // hue → full-saturation RGB

// ---------- Small fast helpers (no libm in per-LED loops: sinf, expf, atan2f cost hundreds of cycles on the S3) ----------
static inline float rclamp01(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
static inline float rmin(float a, float b) { return a < b ? a : b; }
static inline float rmax(float a, float b) { return a > b ? a : b; }
static inline int rfloor(float x) {
  const int i = (int)x;
  return i - (x < i);
}
static inline float rfrac(float x) { return x - rfloor(x); }
static inline float rsqrt(float x) {  // √x, ~20 cycles
  if (x <= 0) return 0;
  union {
    float f;
    uint32_t i;
  } u = {x};
  u.i = 0x5f3759df - (u.i >> 1);
  float y = u.f;
  y = y * (1.5f - 0.5f * x * y * y);
  y = y * (1.5f - 0.5f * x * y * y);
  return x * y;
}
static inline float rsin(float x) { return SIN_T[rfloor(x * (1024 / (2 * RPI))) & 1023]; }  // (nearest of 1024)
static inline float rcos(float x) { return SIN_T[(rfloor(x * (1024 / (2 * RPI))) + 256) & 1023]; }
static uint32_t rng_s = 0x12345678;
static inline uint32_t rrand() { return rng_s ^= rng_s << 13, rng_s ^= rng_s >> 17, rng_s ^= rng_s << 5; }
static inline float rrandf() { return (rrand() >> 8) * (1.0f / 16777216); }  // 0..1
static inline uint8_t clamp8(float v) { return v <= 0 ? 0 : v >= 255 ? 255 : (uint8_t)v; }
// Memory for big per-LED state: PSRAM on the board (keep internal RAM for the hot tables), plain calloc in the simulator
static inline void *rave_alloc(size_t n) {
#ifdef ARDUINO
  void *p = heap_caps_calloc(1, n, MALLOC_CAP_SPIRAM);
  return p ? p : calloc(1, n);
#else
  return calloc(1, n);
#endif
}

// ---------- What the music is doing (rave_audio.h fills it once a frame) ----------
struct RaveAudio {
  float t;                 // seconds since the start
  float lvl[NB];           // each band 0..1 (automatic gain: the loudest band sits near 1), up fast, down 1.6 a second
  float E, BASS, MID, TREB;  // smoothed 0..1: all bands, 60–140 Hz, ~200 Hz–2 kHz, ~3–10 kHz
  float K;                 // the kick: jumps to the beat's strength on each beat, decays (~0.16 s)
  bool beat;               // a beat in this frame
  float beat_str;          // its strength, 0.25..1
  bool drop;               // a drop in this frame (the loudness jumped well over its long average)
  float bpm;               // the tempo, 80–160; 0 — no steady beat
  float since_beat;        // seconds since the last beat (long — a breakdown or silence)
  float loud_s, loud_l;    // loudness, dBFS: short (0.3 s) and long (6 s) averages
  int beats;               // beats so far
};
static RaveAudio A;
// The show's (rave_show.h sets them each frame; scenes may read them): the hue added to every LED (0..256, cycling with
// the music, jumping on beats and drops) — a scene wanting a fixed color writes (wanted - ghue) as its hue; and the
// white flash mixed into every LED (0..1)
static float ghue, flash;

// ---------- Keyframes: n frames of w × h LEDs, two bytes each — a brightness and a tag (a part, a tone: the scene's) ----------
struct Keyframes {
  const uint8_t *data;
  uint16_t w, h, n;
};
struct KfPair {  // two neighbouring frames and how far between them: kf_pair once a frame, kf_at per LED
  const uint8_t *f0, *f1;
  float bl;
  int w, h;
  int x0, y0, x1, y1;  // where either frame has anything lit (kf_at returns at once outside it)
};
static inline KfPair kf_pair(const Keyframes &kf, float frame) {
  const float f = frame - kf.n * rfloor(frame / kf.n);
  const int a = (int)f % kf.n, b = (a + 1) % kf.n;
  const size_t sz = (size_t)kf.w * kf.h * 2;
  KfPair p = {kf.data + a * sz, kf.data + b * sz, f - (int)f, kf.w, kf.h, kf.w, kf.h, -1, -1};
  for (int y = 0; y < kf.h; y++)
    for (int x = 0, o = y * kf.w * 2; x < kf.w; x++, o += 2)
      if (p.f0[o] | p.f1[o]) {
        if (x < p.x0) p.x0 = x;
        if (x > p.x1) p.x1 = x;
        if (y < p.y0) p.y0 = y;
        p.y1 = y;
      }
  return p;
}
// The keyframe at (X, Y) in its own LED units (a LED's middle at x + 0.5): bilinear, the two frames blended
static inline void kf_at(const KfPair &p, float X, float Y, int &v, int &tag) {
  const float fx = X - 0.5f, fy = Y - 0.5f;
  const int ix = rfloor(fx), iy = rfloor(fy);
  v = 0, tag = 0;
  if (ix < p.x0 - 1 || iy < p.y0 - 1 || ix > p.x1 || iy > p.y1) return;  // (nothing lit there)
  const float ax = fx - ix, ay = fy - iy;
  if (ix >= 0 && iy >= 0 && ix + 1 < p.w && iy + 1 < p.h) {  // all four inside: no checks
    const int o = (iy * p.w + ix) * 2, r = p.w * 2;
    const float bl = p.bl, w00 = (1 - ax) * (1 - ay), w10 = ax * (1 - ay), w01 = (1 - ax) * ay, w11 = ax * ay;
    const uint8_t *a = p.f0 + o, *b = p.f1 + o;
    const float m00 = a[0] + (b[0] - a[0]) * bl, m10 = a[2] + (b[2] - a[2]) * bl;
    const float m01 = a[r] + (b[r] - a[r]) * bl, m11 = a[r + 2] + (b[r + 2] - a[r + 2]) * bl;
    v = (int)(w00 * m00 + w10 * m10 + w01 * m01 + w11 * m11);
    const float c00 = w00 * m00, c10 = w10 * m10, c01 = w01 * m01, c11 = w11 * m11;  // the tag: the heaviest tap's
    const int q = c00 >= c10 && c00 >= c01 && c00 >= c11 ? 0 : c10 >= c01 && c10 >= c11 ? 2 : c01 >= c11 ? r : r + 2;
    tag = (bl < 0.5f ? a : b)[q + 1];
    return;
  }
  float s = 0, best = 0;
  for (int dy = 0; dy < 2; dy++)
    for (int dx = 0; dx < 2; dx++) {
      const int x = ix + dx, y = iy + dy;
      if ((unsigned)x >= (unsigned)p.w || (unsigned)y >= (unsigned)p.h) continue;
      const float wt = (dx ? ax : 1 - ax) * (dy ? ay : 1 - ay);
      const int o = (y * p.w + x) * 2;
      const float a = p.f0[o], b = p.f1[o], m = a + (b - a) * p.bl;
      s += wt * m;
      if (wt * m > best) best = wt * m, tag = p.bl < 0.5f ? p.f0[o + 1] : p.f1[o + 1];
    }
  v = (int)s;
}

// ---------- A 5 × 7 font (rows, 5 bits, the left column the highest bit) and a heart (7 wide) ----------
static const char FONT_CH[] = " !%*+-./0123456789:?ABCDEFGHIJKLMNOPQRSTUVWXYZ^";  // '*' — a bullet, '^' — a degree sign
static const uint8_t FONT5[][7] = {
    {0, 0, 0, 0, 0, 0, 0},                       // ' '
    {0x04, 0x04, 0x04, 0x04, 0x04, 0x00, 0x04},  // !
    {0x18, 0x19, 0x02, 0x04, 0x08, 0x13, 0x03},  // %
    {0x00, 0x00, 0x0E, 0x0E, 0x0E, 0x00, 0x00},  // * (bullet)
    {0x00, 0x04, 0x04, 0x1F, 0x04, 0x04, 0x00},  // +
    {0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00},  // -
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x0C, 0x0C},  // .
    {0x01, 0x01, 0x02, 0x04, 0x08, 0x10, 0x10},  // /
    {0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E}, {0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E},
    {0x0E, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1F}, {0x1F, 0x02, 0x04, 0x02, 0x01, 0x11, 0x0E},
    {0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02}, {0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E},
    {0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E}, {0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08},
    {0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E}, {0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C},
    {0x00, 0x0C, 0x0C, 0x00, 0x0C, 0x0C, 0x00},  // :
    {0x0E, 0x11, 0x01, 0x02, 0x04, 0x00, 0x04},  // ?
    {0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11}, {0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E},  // A B
    {0x0E, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0E}, {0x1E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x1E},  // C D
    {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F}, {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10},  // E F
    {0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0F}, {0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11},  // G H
    {0x0E, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E}, {0x07, 0x02, 0x02, 0x02, 0x02, 0x12, 0x0C},  // I J
    {0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11}, {0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F},  // K L
    {0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11}, {0x11, 0x11, 0x19, 0x15, 0x13, 0x11, 0x11},  // M N
    {0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E}, {0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10},  // O P
    {0x0E, 0x11, 0x11, 0x11, 0x15, 0x12, 0x0D}, {0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11},  // Q R
    {0x0F, 0x10, 0x10, 0x0E, 0x01, 0x01, 0x1E}, {0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04},  // S T
    {0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E}, {0x11, 0x11, 0x11, 0x11, 0x11, 0x0A, 0x04},  // U V
    {0x11, 0x11, 0x11, 0x15, 0x15, 0x15, 0x0A}, {0x11, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x11},  // W X
    {0x11, 0x11, 0x11, 0x0A, 0x04, 0x04, 0x04}, {0x1F, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1F},  // Y Z
    {0x0C, 0x12, 0x12, 0x0C, 0x00, 0x00, 0x00},  // ^ (degree)
};
static const uint8_t HEART7[7] = {0x36, 0x7F, 0x7F, 0x7F, 0x3E, 0x1C, 0x08};
static inline const uint8_t *font_glyph(char c) {
  if (c >= 'a' && c <= 'z') c -= 32;
  const char *p = strchr(FONT_CH, c);
  return p && c ? FONT5[p - FONT_CH] : FONT5[0];
}
static inline int text_width(const char *s, int scale = 1) { return (int)strlen(s) * 6 * scale - scale; }
// Rows of bits (w wide) at LED (x0, y0), each lit bit scale × scale LEDs; only rows j0..j1 are touched (a scene renders
// a band of rows at a time)
static void bits_draw(uint8_t *v, uint8_t *h, const uint8_t *rows, int nrows, int w, int x0, int y0, int scale,
                      uint8_t bright, uint8_t hu, int j0, int j1) {
  for (int r = 0; r < nrows; r++)
    for (int c = 0; c < w; c++)
      if (rows[r] >> (w - 1 - c) & 1)
        for (int dy = 0; dy < scale; dy++) {
          const int y = y0 + r * scale + dy;
          if (y < j0 || y > j1 || y < 0 || y >= LG) continue;
          for (int dx = 0; dx < scale; dx++) {
            const int x = x0 + c * scale + dx;
            if ((unsigned)x < LG) v[y * LG + x] = bright, h[y * LG + x] = hu;
          }
        }
}
static void text_draw(uint8_t *v, uint8_t *h, const char *s, int x0, int y0, uint8_t bright, uint8_t hu, int j0, int j1,
                      int scale = 1) {
  for (; *s; s++, x0 += 6 * scale) bits_draw(v, h, font_glyph(*s), 7, 5, x0, y0, scale, bright, hu, j0, j1);
}

// ---------- The background: heavy, shared by the scenes ----------
// Seven patterns; the music drives them hard: their brightness follows the bass and the kick, every 8 beats the pattern
// changes, a strong kick floods the whole panel with a color, a drop strobes it and jumps to another pattern; the
// treble throws sparkles over any of them. bg_step once a frame (the show calls it), bg_at per LED (a scene's render).
enum { BG_TUNNEL, BG_GRID, BG_RAYS, BG_RINGS, BG_CHECKER, BG_PLASMA, BG_SPECTRUM, BG_N };
static const char *const BG_NAMES[BG_N] = {"tunnel", "grid", "rays", "rings", "checker", "plasma", "spectrum"};
struct BgRing {
  float r, s;
  uint8_t h;
};
struct Bg {
  int mode, beats;
  float t, tun, rot, amp, flood, strobe, rays_w;
  uint8_t flood_h, check;
  bool strobe_on;
  int strobe_f;
  BgRing rings[8];
  uint8_t spk[LN];  // the sparkles, fading
  float spk_owe;
  bool locked;      // a scene may hold one pattern (bg_lock)
};
static Bg BG;
static void bg_mode(int m) { BG.mode = m, BG.beats = 0; }
static void bg_lock(int m) { bg_mode(m), BG.locked = true; }  // (a scene's enter(): this pattern only, until it leaves)
static void bg_step(float dt) {
  BG.t += dt;
  BG.amp = rmin(225, 55 + 150 * A.BASS + 110 * A.K);
  BG.tun += dt * (0.4f + 2.2f * A.E);
  BG.rot += dt * (0.15f + 0.9f * A.E);
  BG.rays_w = 0.16f + 0.34f * A.BASS;
  BG.flood *= expf(-dt / 0.12f);
  if (A.beat) {
    BG.tun += 0.45f * A.beat_str, BG.rot += 0.08f * A.beat_str, BG.check ^= 1;
    for (int n = 0; n < 8; n++)  // a ring from the middle
      if (BG.rings[n].s <= 0.02f) {
        BG.rings[n] = {3, A.beat_str, (uint8_t)rrand()};
        break;
      }
    if (A.beat_str > 0.55f) BG.flood = rmax(BG.flood, 0.25f + 0.5f * A.beat_str), BG.flood_h = (uint8_t)rrand();
    if (!BG.locked && ++BG.beats >= 8) bg_mode((BG.mode + 1 + rrand() % (BG_N - 1)) % BG_N);
  }
  if (A.drop) {
    BG.strobe = 0.5f, BG.flood = 1, BG.flood_h = (uint8_t)rrand();
    if (!BG.locked) bg_mode((BG.mode + 1 + rrand() % (BG_N - 1)) % BG_N);
  }
  if (BG.strobe > 0) BG.strobe -= dt, BG.strobe_on = (++BG.strobe_f / 3) & 1;
  else BG.strobe_on = false;
  for (auto &r : BG.rings)
    if (r.s > 0.02f) r.r += (22 + 22 * A.E) * dt, r.s = r.r > 36 ? 0 : r.s * expf(-dt / 1.0f);
  const int keep = (int)(256 * expf(-dt / 0.12f));
  for (int k = 0; k < LN; k++) BG.spk[k] = BG.spk[k] * keep >> 8;
  BG.spk_owe += A.TREB * A.TREB * 320 * dt;
  for (; BG.spk_owe >= 1; BG.spk_owe -= 1) BG.spk[rrand() % LN] = 255;
}
// The background at LED k (i, j; u, w from the middle): brightness 0..255 in v, hue in h
static inline void bg_at(int k, int i, int j, float &v, int &h) {
  const float amp = BG.amp;
  v = 0, h = 0;
  switch (BG.mode) {
    case BG_TUNNEL: {  // nested plus signs rushing outward
      const float s = L_cs[k], q = s * (1 / 2.6f) - BG.tun, f = q - rfloor(q);
      v = f < 0.38f ? amp * (1 - f * (1 / 0.38f)) : 0, h = (int)(rfloor(q) * 22 + s * 2);
      break;
    }
    case BG_GRID:  // a grid of little plus signs, rippling out from the middle
      if (L_plus[k]) {
        const float l = 0.5f + 0.5f * rsin(L_cd[k] * 1.1f - BG.tun * 7);
        v = (0.15f + 0.85f * l * l) * amp, h = (int)(L_cd[k] * 20);
      }
      break;
    case BG_RAYS: {  // a sunburst of 12 rays turning, as wide as the bass
      const float x = L_a[k] * (12 / 256.0f) + BG.rot * 2;
      if (rfrac(x) < BG.rays_w) v = amp * (0.45f + 0.55f * rclamp01(L_r[k] * (1 / 30.0f))), h = rfloor(x) * 21;
      break;
    }
    case BG_RINGS:  // a ring from the middle on each beat
      for (const auto &r : BG.rings)
        if (r.s > 0.02f) {
          const float e = fabsf(L_r[k] - r.r);
          if (e < 2.2f) {
            const float x = (1 - e * (1 / 2.2f)) * r.s * (90 + amp) * (1 - r.r * (1 / 40.0f));
            if (x > v) v = x, h = r.h + (int)(L_r[k] * 3);
          }
        }
      break;
    case BG_CHECKER: {  // 6 × 6 squares, the lit half swapping on each beat
      const int ci = i / 6, cj = j / 6;
      v = ((ci + cj + BG.check) & 1) ? amp * (0.3f + 0.7f * A.K) : amp * 0.05f, h = ci * 20 + cj * 35;
      break;
    }
    case BG_PLASMA: {
      const float s = rsin(i * 0.23f + BG.t * 1.3f) + rsin(j * 0.19f - BG.t * 1.1f) + rsin(L_r[k] * 0.35f - BG.tun * 3);
      const float x = (s + 3) * (1 / 6.0f);
      v = amp * x * x, h = (int)(x * 160 + BG.t * 30);
      break;
    }
    case BG_SPECTRUM: {  // the spectrum as rays from the middle, mirrored: the bass at the bottom
      const int a = L_a[k], m = a < 128 ? a : 255 - a, b = (m * NB) >> 7;
      const float len = 3 + A.lvl[b] * 30;
      if (L_r[k] < len) v = amp * (0.35f + 0.65f * L_r[k] / len), h = b * 8;
      break;
    }
  }
  if (BG.spk[k] > v) v = BG.spk[k], h = L_n[k];
  if (BG.flood > 0.02f) {
    const float f = BG.flood * 200 * (0.6f + 0.4f * rclamp01(L_r[k] * (1 / 32.0f)));
    if (f > v) v = f, h = BG.flood_h + (int)(L_r[k] * 2);
  }
  if (BG.strobe_on) v = rmax(v, 235);
}

// ---------- The motif's distortion: what a scene's main picture goes through ----------
// The bass sways its rows like a flag; a beat tears it into glitch slices; the kick bulges its middle like a fisheye and
// splits off two ghost copies in other hues; a strong beat scatters its LEDs; a drop twists it like a whirlpool, all at
// once. warp_step once a frame (the show), warp_uv per LED: where to sample the motif for this LED (u, w → su, sw).
struct Warp {
  float wave_ph, glitch, bulge, twist, scatter, split, drop_env;
  float roff[LG];   // each row's sideways shift (the wave and the glitch)
  int8_t slice[LG]; // the glitch's slices at full strength
};
static Warp W;
static void warp_slices(float str) {
  memset(W.slice, 0, sizeof W.slice);
  const int n = 2 + rrand() % 4;
  for (int s = 0; s < n; s++) {
    const int y0 = rrand() % LG, hgt = 2 + rrand() % 6, off = (int)((2 + rrand() % 8) * (0.5f + str)) * (rrand() & 1 ? 1 : -1);
    for (int y = y0; y < y0 + hgt && y < LG; y++) W.slice[y] = off;
  }
  W.glitch = 1;
}
static void warp_step(float dt) {
  W.glitch *= expf(-dt / 0.14f), W.scatter *= expf(-dt / 0.09f), W.drop_env *= expf(-dt / 0.6f);
  if (A.beat && A.beat_str > 0.35f) {
    warp_slices(A.beat_str);
    if (A.beat_str > 0.7f) W.scatter = rmax(W.scatter, 2.5f * A.beat_str);
  }
  if (A.drop) W.drop_env = 1, W.scatter = 5, warp_slices(1);
  W.wave_ph += dt * (4 + 8 * A.E);
  const float wa = 0.3f + 2.0f * A.BASS + 1.5f * W.drop_env;
  for (int j = 0; j < LG; j++) W.roff[j] = wa * rsin(j * 0.33f + W.wave_ph) + W.slice[j] * W.glitch;
  W.bulge = 0.45f * A.K + 0.35f * W.drop_env;
  W.twist = 0.12f * A.E + 1.1f * W.drop_env;
  W.split = 2.6f * A.K + 3 * W.drop_env;
}
static inline void warp_uv(int k, int j, float u, float w, float &su, float &sw) {
  float x = u + W.roff[j], y = w;
  const float q = L_r[k] * (1 / LRAD);
  if (W.bulge > 0.01f) {
    const float f = 1 - W.bulge * rmax(0, 1 - q * q);
    x *= f, y *= f;
  }
  if (W.twist > 0.01f) {
    const float th = W.twist * rmax(0, 1 - q) * RPI, c = rcos(th), s = rsin(th), nx = x * c - y * s;
    y = x * s + y * c, x = nx;
  }
  if (W.scatter > 0.05f) x += (L_n[k] - 128) * (1 / 128.0f) * W.scatter, y += (L_n2[k] - 128) * (1 / 128.0f) * W.scatter;
  su = x, sw = y;
}
// A keyframe motif filling the panel (its middle on the panel's middle, zoom 1 — its LEDs one to one) at LED k, through
// the warp: v, tag; where it is dark, its ghosts: gv (0 — none) and gside (−1 left copy, +1 right copy)
static inline void motif_at(const KfPair &p, float zoom, int k, int j, float u, float w, int &v, int &tag, int &gv,
                            int &gtag, int &gside) {
  float su, sw;
  warp_uv(k, j, u, w, su, sw);
  const float iz = 1 / zoom, cx = p.w * 0.5f, cy = p.h * 0.5f;
  kf_at(p, cx + su * iz, cy + sw * iz, v, tag);
  gv = 0, gside = 0;
  if (W.split > 0.4f && v < 40) {
    int a, t;
    kf_at(p, cx + (su - W.split) * iz, cy + sw * iz, a, t);
    if (a > 30) gv = a, gtag = t, gside = -1;
    else {
      kf_at(p, cx + (su + W.split) * iz, cy + sw * iz, a, t);
      if (a > 30) gv = a, gtag = t, gside = 1;
    }
  }
}
// One LED: the motif (fv, fh) over the background (bv, bh) — the motif covers it by its own brightness
static inline void put(uint8_t *v, uint8_t *h, int k, float bv, int bh, float fv, int fh) {
  const float al = rclamp01(fv * (1 / 40.0f)), out = rmax(fv, bv * (1 - al));
  v[k] = clamp8(out), h[k] = (uint8_t)(al > 0.5f ? fh : bh);
}

// ---------- Scenes ----------
// enter() — it comes on screen; step(dt) — once a frame while on screen (all its state changes here); render(v, h, j0,
// j1) — fill rows j0..j1 (every LED on the glass in them, nothing else, no state changes: the board renders the top
// and the bottom half on its two cores at once)
struct Scene {
  const char *name;
  void (*enter)();
  void (*step)(float dt);
  void (*render)(uint8_t *v, uint8_t *h, int j0, int j1);
};

static void rave_init() {
  for (int k = 0; k < 1024; k++) SIN_T[k] = sinf(k * (2 * RPI / 1024));
  uint32_t s = 0x9E3779B9;
  for (int j = 0; j < LG; j++) {
    row_i0[j] = LG, row_i1[j] = -1;
    for (int i = 0; i < LG; i++) {
      const int k = j * LG + i;
      const float u = i + 0.5f - LMID, w = j + 0.5f - LMID, au = fabsf(u), aw = fabsf(w);
      if (u * u + w * w <= LRAD * LRAD) {
        if (row_i0[j] > i) row_i0[j] = i;
        row_i1[j] = i;
      }
      L_r[k] = sqrtf(u * u + w * w);
      float a = atan2f(u, -w) / (2 * RPI);
      L_a[k] = (uint8_t)((int)rfloor((a < 0 ? a + 1 : a) * 256) & 255);
      L_cs[k] = rmin(rmax(au, aw / 3), rmax(au / 3, aw));
      s ^= s << 13, s ^= s >> 17, s ^= s << 5, L_n[k] = s >> 24;
      s ^= s << 13, s ^= s >> 17, s ^= s << 5, L_n2[k] = s >> 24;
      const int gi = i + 41, gj = j + 41, ci = gi / 7, cj = gj / 7, a7 = gi - ci * 7 - 3, b7 = gj - cj * 7 - 3;
      L_plus[k] = (a7 == 0 && b7 >= -2 && b7 <= 2) || (b7 == 0 && a7 >= -2 && a7 <= 2);
      L_cd[k] = sqrtf((ci - 10.0f) * (ci - 10.0f) + (cj - 10.0f) * (cj - 10.0f));
    }
  }
  for (int hh = 0; hh < 256; hh++) {
    const float x = hh / 256.0f * 6, f = x - (int)x, q = 1 - f;
    float r, g, b;
    switch ((int)x % 6) {
      case 0: r = 1, g = f, b = 0; break;
      case 1: r = q, g = 1, b = 0; break;
      case 2: r = 0, g = 1, b = f; break;
      case 3: r = 0, g = q, b = 1; break;
      case 4: r = f, g = 0, b = 1; break;
      default: r = 1, g = 0, b = q; break;
    }
    hpal[hh][0] = 255 * r, hpal[hh][1] = 255 * g, hpal[hh][2] = 255 * b;
  }
}

// An LED's color: hue + the cycling hue, brightness v, a white flash mixed in (fl 0..256)
static inline void rave_rgb(int v, int hu, int gh, int fl, int &r, int &g, int &b) {
  const uint8_t *p = hpal[(hu + gh) & 255];
  r = p[0] * v >> 8, g = p[1] * v >> 8, b = p[2] * v >> 8;
  if (fl) r += (v - r) * fl >> 8, g += (v - g) * fl >> 8, b += (v - b) * fl >> 8;
}
