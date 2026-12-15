// scene_pills.h — PILLS: two-tone gelatin capsules (3D keyframes: models_pills.h, from tools/rave_model_pills.py)
// drifting across the panel at their own depths, sizes and phases over the shared background (pumped by the kick),
// through the warp. On a beat they all swell, get shoved and flip end over end (the louder, the more of them); every
// other beat cracks the ripest one open — a sparkling flash and a starburst, its halves pop apart spinning and pour their
// granules out in spirals, which fall, bounce on the round glass and jump on the next kicks — and a fresh one flies in.
// Their turning follows the loudness; each glows with its own band of the spectrum. A drop cracks them all at once and
// brings in a hero capsule and a storm of small ones (the hero cracks when the storm is over); a breakdown gathers them,
// slowly circling, in the middle (so the drop after it bursts them together); silence lets them drift and lazily flip.
#pragma once
#include "models_pills.h"

#define PILLS_MAX 22      // capsules and cracked halves at once (a bit each in pills_rows)
#define PILLS_GN 448      // granules
#define PILLS_NB 6        // crack flashes at once
#define PILLS_WALL 31.6f  // where the glass stops a granule (LED units from the middle)
#define PILLS_N 5         // capsules on screen, normally

enum { PILLS_FREE, PILLS_WHOLE, PILLS_HALF };
enum { PILLS_IN = 1, PILLS_HERO = 2, PILLS_STORM = 4 };  // flags: has come inside the glass (bounces), the drop's ones
struct PillsObj {
  float x, y, vx, vy;  // its middle (LED units from the panel's middle, y down), LED/s
  float z;             // depth: the larger, the nearer (drawn over the others); a capsule's size follows it
  float len;           // the whole capsule's length on screen, LEDs (a half: its capsule's)
  float ang, spin;     // turned in the panel's plane (rad), rad/s
  float tum, trate;    // a whole one: its rocking's phase (turns) and pace; a half: its free tumble (turns, turns/s)
  float flip, flipt;   // a whole one's flips end over end (turns): where it is, where it's going (whole and half turns)
  float age, ttl, pop; // s; a half fades out by ttl; a kick's swell
  float emit;          // a half: granules still to pour out of its open end
  uint8_t kind, flags, hue_a, hue_b, band;  // a half: hue_a its own, hue_b its inside's
};
struct PillsDraw {  // one object, ready for render (step makes these): its keyframes, where, a turn and a scale, colors
  const uint8_t *f0, *f1;
  float bl, cx, cy, r2, a, b, ox, oy, bright;
  float u0, u1;              // the columns (sample space) its lit box covers, turned
  int8_t w, x0, y0, x1, y1;  // the sprite's width; the box of taps worth sampling (lit in either frame)
  uint8_t hue[4], mul[4];    // per tag (0 cap, 1 body, 2 seam, 3 inside): hue, brightness ×/128
};
struct PillsGran {
  float x, y, vx, vy, life;
  uint8_t hue, on;
};
struct PillsBurst {  // a crack's flash: a bright core, then a ring running out
  float x, y, r, s, size;
  uint8_t hue;
};

static PillsObj pills_o[PILLS_MAX];
static PillsDraw pills_d[PILLS_MAX];  // near first
static uint32_t pills_rows[LG];       // which pills_d reach each row (of the sample space)
static PillsBurst pills_b[PILLS_NB];
static PillsGran *pills_g;            // the granules (rave_alloc)
static uint8_t *pills_gv, *pills_gh;  // the granules as drawn, per LED: brightness (fading trails), hue (rave_alloc)
static uint8_t pills_grow[LG];        // rows of pills_gv with anything lit (the rest: skipped by the fade and render)
static int pills_gnext;
static uint8_t pills_hue;
static float pills_spinup, pills_storm, pills_storm_cd, pills_storm_ang, pills_spawn_cd, pills_idle, pills_gather,
    pills_bgs, pills_tmul;

static inline float pills_rnd(float a, float b) { return a + (b - a) * rrandf(); }
// Where a capsule is in its end-over-end turn (turns): its flips, and a rocking of ±22° around showing its side — so
// between beats it reads as a capsule, never end on for long. A half: its own free tumble.
static inline float pills_phase(const PillsObj &p) {
  return p.kind == PILLS_HALF ? p.tum : p.flip + 0.06f * sinf(2 * RPI * p.tum);
}

static int pills_slot() {  // a free object; else the half nearest its end
  int best = -1;
  float most = -1;
  for (int o = 0; o < PILLS_MAX; o++) {
    if (pills_o[o].kind == PILLS_FREE) return o;
    if (pills_o[o].kind == PILLS_HALF && pills_o[o].age / pills_o[o].ttl > most) most = pills_o[o].age / pills_o[o].ttl, best = o;
  }
  return best;
}

static PillsObj *pills_new(uint8_t flags) {
  const int o = pills_slot();
  if (o < 0) return nullptr;
  PillsObj &p = pills_o[o];
  memset(&p, 0, sizeof p);
  p.kind = PILLS_WHOLE, p.flags = flags;
  p.z = rrandf(), p.len = 16 + 12 * p.z;
  p.ang = pills_rnd(0, 2 * RPI), p.spin = pills_rnd(0.35f, 1.3f) * (rrand() & 1 ? 1 : -1);
  p.tum = rrandf(), p.trate = pills_rnd(0.25f, 0.6f) * (rrand() & 1 ? 1 : -1);
  p.flip = p.flipt = rrand() & 1 ? 0.5f : 0;
  pills_hue += 97 + rrand() % 24;  // (each new one's colors well away from the last one's)
  p.hue_a = pills_hue, p.hue_b = (uint8_t)(p.hue_a + 80 + rrand() % 70);
  p.band = (uint8_t)(1 + rrand() % 24);
  return &p;
}

// A normal capsule: flying in from beyond the glass toward somewhere near the middle (or, at enter, already inside)
static void pills_spawn(bool inside) {
  PillsObj *p = pills_new(inside ? PILLS_IN : 0);
  if (!p) return;
  if (inside) {
    for (int tries = 0; tries < 12; tries++) {  // (somewhere not on top of another)
      const float r = pills_rnd(4, 21), a = pills_rnd(0, 2 * RPI);
      p->x = r * sinf(a), p->y = -r * cosf(a);
      bool ok = true;
      for (int o = 0; o < PILLS_MAX; o++)
        if (&pills_o[o] != p && pills_o[o].kind == PILLS_WHOLE &&
            (pills_o[o].x - p->x) * (pills_o[o].x - p->x) + (pills_o[o].y - p->y) * (pills_o[o].y - p->y) < 196)
          ok = false;
      if (ok) break;
    }
    const float a = pills_rnd(0, 2 * RPI), s = pills_rnd(5, 12);
    p->vx = s * cosf(a), p->vy = s * sinf(a);
    return;
  }
  const float a = pills_rnd(0, 2 * RPI), r = 33 + p->len * 0.5f;
  p->x = r * sinf(a), p->y = -r * cosf(a);
  const float tx = pills_rnd(-12, 12), ty = pills_rnd(-12, 12), dx = tx - p->x, dy = ty - p->y, d = sqrtf(dx * dx + dy * dy);
  const float s = pills_rnd(24, 34);
  p->vx = dx / d * s, p->vy = dy / d * s;
}

// The drop's storm: small capsules streaming across in one direction, fast, tumbling hard
static void pills_spawn_storm() {
  PillsObj *p = pills_new(PILLS_STORM);
  if (!p) return;
  const float a = pills_storm_ang + pills_rnd(-0.25f, 0.25f), dx = cosf(a), dy = sinf(a), off = pills_rnd(-28, 28);
  p->z = pills_rnd(0, 4), p->len = pills_rnd(12, 16);
  p->x = -dx * 42 - dy * off, p->y = -dy * 42 + dx * off;
  const float s = pills_rnd(42, 70);
  p->vx = dx * s, p->vy = dy * s;
  p->trate *= 1.5f, p->spin *= 2.5f;
}

static void pills_spawn_hero() {
  PillsObj *p = pills_new(PILLS_HERO | PILLS_IN);
  if (!p) return;
  p->z = 3, p->len = 36, p->x = 0, p->y = 0, p->vx = p->vy = 0, p->tum = 0;
  p->trate = 0.05f * (rrand() & 1 ? 1 : -1), p->spin = 0.35f * (rrand() & 1 ? 1 : -1);
}

static void pills_burst(float x, float y, uint8_t hue, float s, float size) {
  int best = 0;
  for (int n = 1; n < PILLS_NB; n++)
    if (pills_b[n].s < pills_b[best].s) best = n;
  pills_b[best] = {x, y, 2.0f * size, s, size, hue};
}

// One granule: mostly of the two colors given, now and then a bead of any color
static void pills_gran(float x, float y, float vx, float vy, uint8_t ha, uint8_t hb, float life = 0) {
  if (!pills_g) return;
  PillsGran &g = pills_g[pills_gnext];
  pills_gnext = (pills_gnext + 1) % PILLS_GN;
  g.x = x, g.y = y, g.vx = vx, g.vy = vy, g.life = life > 0 ? life : pills_rnd(0.6f, 1.25f), g.on = 1;
  const uint32_t r = rrand() % 10;
  g.hue = (uint8_t)((r < 5 ? ha : r < 8 ? hb : rrand()) + rrand() % 20);
}

// Crack capsule o open: its two halves where its cap and body were, flying apart and spinning; granules; a flash
static void pills_crack(int o, float str) {
  PillsObj p = pills_o[o];
  if (p.kind != PILLS_WHOLE) return;
  pills_o[o].kind = PILLS_FREE;
  const float th = pills_phase(p) * 2 * RPI, upm = p.len / PILLS_LEN, ca = cosf(p.ang), sa = sinf(p.ang);
  // the cap's middle: HALF_D up the axis in the capsule's frame; on screen (y down) the axis points (sin ang, −cos ang)
  const float d = PILLS_HALF_D * upm * cosf(th), ex = sa * d, ey = -ca * d;
  // the halves fly apart along the axis as the panel sees it — or, end-on, across it
  float fx = sa, fy = -ca;
  if (fabsf(cosf(th)) < 0.35f) {
    const float a = pills_rnd(0, 2 * RPI);
    fx = cosf(a), fy = sinf(a);
  } else if (cosf(th) < 0) fx = -fx, fy = -fy;
  const float sep = (38 + 40 * str) * (0.7f + 0.3f * upm / 12);  // (they pop apart, then the drag slows them)
  for (int side = 0; side < 2; side++) {
    const int s = pills_slot();
    if (s < 0) break;
    PillsObj &h = pills_o[s];
    h = p;
    h.kind = PILLS_HALF, h.flags = 0, h.age = 0, h.ttl = pills_rnd(0.8f, 1.3f) * (p.flags & PILLS_HERO ? 1.5f : 1);
    const float sg = side ? -1.f : 1.f;
    h.x = p.x + sg * ex, h.y = p.y + sg * ey;
    h.vx = p.vx * 0.6f + sg * fx * sep + pills_rnd(-6, 6), h.vy = p.vy * 0.6f + sg * fy * sep + pills_rnd(-6, 6) - 10 * str;
    h.ang = side ? p.ang + RPI : p.ang, h.tum = side ? -pills_phase(p) : pills_phase(p), h.flip = h.flipt = 0;
    h.spin = pills_rnd(3, 8) * (rrand() & 1 ? 1 : -1) * (0.5f + str), h.trate = pills_rnd(0.8f, 2.2f) * (rrand() & 1 ? 1 : -1);
    h.hue_a = side ? p.hue_b : p.hue_a, h.hue_b = (uint8_t)((side ? p.hue_a : p.hue_b) + 40);
    h.pop = 1, h.emit = (6 + 10 * str) * p.len / 22 * (p.flags & PILLS_HERO ? 3.0f : 1);
  }
  // a puff of granules where it broke, and the flash
  const int n = (int)((4 + 6 * str) * p.len / 22);
  for (int c = 0; c < n; c++) {
    const float a = pills_rnd(0, 2 * RPI), sp = pills_rnd(6, 26) * (0.6f + 0.6f * str), t = pills_rnd(-0.5f, 0.5f);
    pills_gran(p.x + ex * t, p.y + ey * t, p.vx * 0.5f + sp * cosf(a), p.vy * 0.5f + sp * sinf(a) - 8 * str, p.hue_a, p.hue_b);
  }
  const uint8_t fh = (uint8_t)((p.hue_a + p.hue_b) / 2 + 128);
  pills_burst(p.x, p.y, fh, 0.6f + 0.4f * str, p.len / 22);
  const int ns = (int)((8 + 14 * str) * (p.flags & PILLS_HERO ? 2.5f : 1));  // sparks: a starburst, fast and short
  for (int c = 0; c < ns; c++) {
    const float a = (c + rrandf()) * (2 * RPI) / ns, sp = pills_rnd(45, 90);
    pills_gran(p.x, p.y, sp * cosf(a), sp * sinf(a), fh, (uint8_t)(fh + 40), pills_rnd(0.18f, 0.4f));
  }
}

static int pills_ripest(uint8_t want, float min_age) {  // the oldest capsule of that kind (flags) well inside the glass
  int best = -1;
  float age = min_age;
  for (int o = 0; o < PILLS_MAX; o++) {
    const PillsObj &p = pills_o[o];
    if (p.kind != PILLS_WHOLE || (p.flags & (PILLS_HERO | PILLS_STORM)) != want) continue;
    if (p.x * p.x + p.y * p.y > 27 * 27) continue;
    if (p.age > age) age = p.age, best = o;
  }
  return best;
}

static void pills_enter() {
  if (!pills_g) {
    pills_g = (PillsGran *)rave_alloc(sizeof(PillsGran) * PILLS_GN);
    pills_gv = (uint8_t *)rave_alloc(LN), pills_gh = (uint8_t *)rave_alloc(LN);
  }
  memset(pills_o, 0, sizeof pills_o), memset(pills_b, 0, sizeof pills_b), memset(pills_rows, 0, sizeof pills_rows);
  if (pills_g) memset(pills_g, 0, sizeof(PillsGran) * PILLS_GN), memset(pills_gv, 0, LN);
  memset(pills_grow, 0, sizeof pills_grow);
  pills_storm = 0, pills_spinup = 1.2f, pills_gather = 0, pills_idle = 0, pills_spawn_cd = 0.6f;
  for (int n = 0; n < PILLS_N - 1; n++) pills_spawn(true);  // (it arrives with them already there, and one flying in)
  pills_spawn(false);
}

// What render needs of object p, into pills_d[slot]: its frames, its turn and scale, its box, its colors
static void pills_prep(const PillsObj &p, int slot) {
  PillsDraw &d = pills_d[slot];
  float len = p.len * (1 + 0.16f * p.pop);
  if (p.flags & PILLS_HERO) {
    const float t = rmin(1, p.age / 0.45f);
    len *= rmax(0.05f, 1 - (1 - t) * (1 - t) * (1 - t)) * (1 + 0.06f * A.BASS);
  }
  const bool half = p.kind == PILLS_HALF, small = len < 21;
  const Keyframes &kf = half ? (small ? PILLS_HALF_S : PILLS_HALF_L) : (small ? PILLS_CAP_S : PILLS_CAP_L);
  const uint8_t(*box)[4] = half ? (small ? PILLS_BOX_HALF_S : PILLS_BOX_HALF_L) : (small ? PILLS_BOX_CAP_S : PILLS_BOX_CAP_L);
  const float s = len / PILLS_LEN / (small ? PILLS_PPU_S : PILLS_PPU_L);  // panel LEDs per sprite LED
  float fr = pills_phase(p) * kf.n;
  fr -= kf.n * floorf(fr / kf.n);
  int fa = (int)fr;
  if (fa >= kf.n) fa = 0;
  const int fb = (fa + 1) % kf.n;
  const size_t sz = (size_t)kf.w * kf.h * 2;
  d.f0 = kf.data + fa * sz, d.f1 = kf.data + fb * sz, d.bl = fr - fa;
  d.cx = p.x, d.cy = p.y;
  const float ca = cosf(p.ang), sa = sinf(p.ang);
  d.a = ca / s, d.b = sa / s;
  d.ox = kf.w * 0.5f, d.oy = kf.h * 0.5f, d.w = kf.w;
  const int bx0 = rmin(box[fa][0], box[fb][0]), by0 = rmin(box[fa][1], box[fb][1]);
  const int bx1 = rmax(box[fa][2], box[fb][2]), by1 = rmax(box[fa][3], box[fb][3]);
  d.x0 = (int8_t)rmax(0, bx0 - 1), d.y0 = (int8_t)rmax(0, by0 - 1);  // (taps ix, ix + 1 both inside the sprite)
  d.x1 = (int8_t)rmin(bx1, kf.w - 2), d.y1 = (int8_t)rmin(by1, kf.h - 2);
  const float ex = rmax(fabsf(bx0 - d.ox), fabsf(bx1 + 1 - d.ox)), ey = rmax(fabsf(by0 - d.oy), fabsf(by1 + 1 - d.oy));
  const float r = sqrtf(ex * ex + ey * ey) * s + 1;
  d.r2 = r * r;
  // the lit box turned onto the panel: its bounding rows and columns (tighter than the circle for a lying capsule)
  const float cs = ca * s, sn = sa * s;
  float lo_u = 1e9f, hi_u = -1e9f, lo_w = 1e9f, hi_w = -1e9f;
  for (int c = 0; c < 4; c++) {
    const float X = (c & 1 ? bx1 + 1 : bx0) - d.ox, Y = (c & 2 ? by1 + 1 : by0) - d.oy;
    const float du = X * cs - Y * sn, dw = X * sn + Y * cs;
    lo_u = rmin(lo_u, du), hi_u = rmax(hi_u, du), lo_w = rmin(lo_w, dw), hi_w = rmax(hi_w, dw);
  }
  d.u0 = p.x + lo_u - 1, d.u1 = p.x + hi_u + 1;
  const int j0 = (int)rmax(0, floorf(p.y + lo_w - 1 + LMID)), j1 = (int)rmin(LG - 1, floorf(p.y + hi_w + 1 + LMID));
  for (int j = j0; j <= j1; j++) pills_rows[j] |= 1u << slot;
  // brightness: the nearer the brighter, its band of the spectrum, the kick's swell; a half fades out
  float br;
  if (half) br = (1.1f + 0.5f * p.pop) * rclamp01((p.ttl - p.age) / 0.45f);
  else if (p.flags & PILLS_HERO) br = 0.95f + 0.35f * p.pop;
  else br = (0.8f + 0.25f * rmin(1, p.z)) * (0.8f + 0.35f * A.lvl[p.band]) * (1 + 0.3f * p.pop);
  d.bright = br;
  if (half) {  // outside its own color, inside glowing in another
    d.hue[0] = d.hue[1] = d.hue[2] = p.hue_a, d.hue[3] = p.hue_b;
    d.mul[0] = d.mul[1] = 128, d.mul[2] = 128, d.mul[3] = 220;
  } else {
    d.hue[0] = p.hue_a, d.hue[1] = p.hue_b, d.hue[2] = p.hue_a, d.hue[3] = p.hue_b;
    d.mul[0] = d.mul[1] = 128, d.mul[2] = 40, d.mul[3] = 128;  // (the seam: dark — two pieces)
  }
}

static void pills_step(float dt) {
  const float E = A.E;
  if (A.beat) pills_spinup += 0.9f * A.beat_str;
  if (A.drop) pills_spinup += 2.5f;
  pills_spinup *= expf(-dt / 0.35f);
  pills_tmul = 0.2f + 1.2f * E + pills_spinup;  // the pace of turning: the loudness, kicked forward by beats
  const bool calm = A.since_beat > 1.2f;
  // a breakdown (no beat for a while, the music still on): they gather in the middle, turning slowly around it
  pills_gather += ((A.since_beat > 1.2f && E > 0.06f ? 1.f : 0.f) - pills_gather) * (1 - expf(-dt / 0.8f));
  // the background: dim between hits (the capsules stand out), pumped by the kick, brighter at the drop's start
  pills_bgs = 0.27f + 0.28f * A.K + 0.15f * rclamp01(pills_storm - 3.5f) + 0.1f * pills_gather;

  bool hero = false;
  int normals = 0, storms = 0;
  for (const auto &p : pills_o)
    if (p.kind == PILLS_WHOLE) hero |= (p.flags & PILLS_HERO) != 0, normals += !(p.flags & (PILLS_HERO | PILLS_STORM)),
                                storms += (p.flags & PILLS_STORM) != 0;

  if (A.drop) {  // all of them at once (after a breakdown: gathered in the middle), and the hero and its storm come in
    for (int o = 0; o < PILLS_MAX; o++)
      if (pills_o[o].kind == PILLS_WHOLE && !(pills_o[o].flags & PILLS_HERO)) pills_crack(o, 1);
    if (!hero) pills_spawn_hero(), hero = true;
    pills_storm = 4.5f, pills_storm_ang = pills_rnd(0, 2 * RPI), pills_storm_cd = 0.35f;
  } else if (A.beat) {  // a crack on every other beat (and on a very strong one); in the storm, on every beat
    if (pills_storm > 0) {
      for (int c = 0; c < 2; c++) {
        const int o = pills_ripest(PILLS_STORM, 0.15f);
        if (o >= 0) pills_crack(o, A.beat_str);
      }
    } else if (!(A.beats & 1) || A.beat_str > 0.92f) {
      const int o = pills_ripest(0, 1.5f);
      if (o >= 0) pills_crack(o, A.beat_str);
    }
    if (hero && pills_storm <= 0)  // the storm over: the hero cracks on the next beat
      for (int o = 0; o < PILLS_MAX; o++)
        if (pills_o[o].kind == PILLS_WHOLE && (pills_o[o].flags & PILLS_HERO)) pills_crack(o, 1), pills_spawn_cd = 0.15f;
  }
  if (A.beat) {
    for (auto &p : pills_o) {  // every capsule jolts: a swell, a shove, a spin
      if (p.kind != PILLS_WHOLE) continue;
      p.pop = rmax(p.pop, A.beat_str);
      // a flip: end over end, quick (a full one on a strong beat) — the louder, the more of them flip
      if (rrandf() < 0.3f + 0.6f * E) p.flipt += (A.beat_str > 0.7f ? 1.0f : 0.5f) * (p.trate < 0 ? -1 : 1);
      if (p.flags & PILLS_HERO) continue;
      const float a = pills_rnd(0, 2 * RPI), s = 5 + 14 * A.beat_str;
      p.vx += s * cosf(a), p.vy += s * sinf(a), p.spin += pills_rnd(-2, 2) * A.beat_str;
    }
    if (pills_g)  // the granules lying on the glass jump
      for (int c = 0; c < PILLS_GN; c++) {
        PillsGran &g = pills_g[c];
        if (g.on && g.y > 8 && g.x * g.x + g.y * g.y > 24 * 24)
          g.vy -= (30 + 55 * A.beat_str) * pills_rnd(0.5f, 1), g.vx += pills_rnd(-14, 14), g.life += 0.3f;
      }
  }
  // silence (or a long breakdown): now and then one cracks anyway, gently
  if (A.since_beat > 3) {
    if ((pills_idle += dt) > 3.5f) {
      const int o = pills_ripest(0, 2);
      if (o >= 0) pills_crack(o, 0.3f);
      pills_idle = 0;
    }
  } else pills_idle = 0;
  if (hero && pills_storm <= -1.5f)  // (no beat came to crack the hero)
    for (int o = 0; o < PILLS_MAX; o++)
      if (pills_o[o].kind == PILLS_WHOLE && (pills_o[o].flags & PILLS_HERO)) pills_crack(o, 0.8f);
  // new ones
  pills_spawn_cd -= dt;
  if (pills_storm > 0) {
    if ((pills_storm_cd -= dt) <= 0 && storms < 9) pills_spawn_storm(), pills_storm_cd = pills_rnd(0.1f, 0.22f);
  } else if (!hero && normals < PILLS_N && pills_spawn_cd <= 0)
    pills_spawn(false), pills_spawn_cd = normals < PILLS_N - 2 ? 0.08f : 0.25f;  // (after the hero: a quick refill)
  pills_storm -= dt;

  // Motion
  const float vc = 5 + 12 * E, drag = 1 - expf(-dt / 0.7f);
  for (int o = 0; o < PILLS_MAX; o++) {
    PillsObj &p = pills_o[o];
    if (p.kind == PILLS_FREE) continue;
    p.age += dt, p.pop *= expf(-dt / 0.16f);
    if (p.kind == PILLS_HALF) p.tum += p.trate * dt;
    else {
      p.tum += p.trate * (0.15f + 0.8f * E) * dt;
      if (calm && !(p.flags & PILLS_HERO) && rrandf() < 0.22f * dt) p.flipt += 0.5f * (p.trate < 0 ? -1 : 1);
    }
    p.flip += (p.flipt - p.flip) * (1 - expf(-dt / (calm ? 0.3f : 0.075f)));  // (calm: lazy flips now and then)
    const float wf = floorf(p.flip);
    p.tum -= floorf(p.tum), p.flip -= wf, p.flipt -= wf;
    p.ang += p.spin * (p.kind == PILLS_HALF ? 1 : pills_tmul) * dt;
    if (p.ang > 2 * RPI) p.ang -= 2 * RPI;
    if (p.ang < 0) p.ang += 2 * RPI;
    if (p.kind == PILLS_HALF) {
      const float dr = expf(-dt / 0.3f);
      p.vx *= dr, p.vy = p.vy * dr + 60 * dt, p.spin *= expf(-dt / 1.5f);
      if (p.age > p.ttl) p.kind = PILLS_FREE;
      if (p.emit >= 1) {  // pouring its granules out of the open end, as it spins (spiral sprays)
        float take = p.emit * (1 - expf(-dt / 0.16f));
        p.emit -= take;
        const float th = 2 * RPI * p.tum, ct = cosf(th), upm = p.len / PILLS_LEN;
        const float ox = -sinf(p.ang), oy = cosf(p.ang), sg = ct < 0 ? -1.f : 1.f, reach = 0.5f * 1.04f * upm * ct;
        for (; take > 0; take -= 1) {
          if (take < 1 && rrandf() > take) break;
          const float sp = pills_rnd(12, 34), sx = pills_rnd(-9, 9), sy = pills_rnd(-9, 9);
          pills_gran(p.x + ox * reach, p.y + oy * reach, p.vx + ox * sg * sp + sx, p.vy + oy * sg * sp + sy, p.hue_b, p.hue_a);
        }
      }
    } else if (p.flags & PILLS_HERO) {  // held in the middle on a spring (beats don't shove it)
      p.vx += (-p.x * 9 - p.vx * 4) * dt, p.vy += (-p.y * 9 - p.vy * 4) * dt;
    } else if (p.flags & PILLS_STORM) {
      if (p.x * p.x + p.y * p.y > 46 * 46 && p.x * p.vx + p.y * p.vy > 0) p.kind = PILLS_FREE;
    } else {
      const float d = sqrtf(p.x * p.x + p.y * p.y), lim = PILLS_WALL - 0.28f * p.len;
      if (p.flags & PILLS_IN) {  // the cruising speed (the nearer, the faster), the round glass to bounce on
        const float sp = sqrtf(p.vx * p.vx + p.vy * p.vy), want = vc * (0.6f + 0.6f * p.z);
        if (sp > 0.01f) {
          const float f = 1 + (want / sp - 1) * drag;
          p.vx *= f, p.vy *= f;
        }
        if (d > lim && d > 0.01f) {
          const float nx = p.x / d, ny = p.y / d, vn = p.vx * nx + p.vy * ny;
          if (vn > 0) p.vx -= 1.9f * vn * nx, p.vy -= 1.9f * vn * ny, p.spin += pills_rnd(-1.5f, 1.5f);
        }
      } else if (d < lim) p.flags |= PILLS_IN;
      else if (d > 60) p.kind = PILLS_FREE;
      const float g = (0.35f + 1.1f * pills_gather) * dt;  // (a mild pull to the middle — a breakdown's: and around it)
      p.vx += (-p.x - p.y * 0.8f * pills_gather) * g, p.vy += (-p.y + p.x * 0.8f * pills_gather) * g;
      for (int q = o + 1; q < PILLS_MAX; q++) {  // a soft push between two capsules (keeps them readable)
        PillsObj &r = pills_o[q];
        if (r.kind != PILLS_WHOLE || (r.flags & (PILLS_HERO | PILLS_STORM))) continue;
        const float dx = r.x - p.x, dy = r.y - p.y, dd = dx * dx + dy * dy, near = 0.42f * (p.len + r.len);
        if (dd < near * near && dd > 0.01f) {
          const float l = sqrtf(dd), f = (near - l) / near * 70 * dt / l;
          p.vx -= dx * f, p.vy -= dy * f, r.vx += dx * f, r.vy += dy * f;
        }
      }
    }
    p.x += p.vx * dt, p.y += p.vy * dt;
  }

  // Granules: gravity, the round glass (they bounce, roll down), fading trails; crack flashes
  if (pills_g) {
    const int keep = (int)(256 * expf(-dt / 0.045f));
    for (int j = 0; j < LG; j++) {
      if (!pills_grow[j]) continue;
      uint8_t any = 0, *r = pills_gv + j * LG;
      for (int i = 0; i < LG; i++) any |= r[i] = r[i] * keep >> 8;
      pills_grow[j] = any;
    }
    const float damp = expf(-dt / 1.6f);
    for (int c = 0; c < PILLS_GN; c++) {
      PillsGran &g = pills_g[c];
      if (!g.on) continue;
      if ((g.life -= dt) <= 0) {
        g.on = 0;
        continue;
      }
      g.vy += 110 * dt, g.vx *= damp, g.vy *= damp;
      g.x += g.vx * dt, g.y += g.vy * dt;
      const float d2 = g.x * g.x + g.y * g.y;
      if (d2 > PILLS_WALL * PILLS_WALL) {
        const float d = sqrtf(d2), nx = g.x / d, ny = g.y / d, vn = g.vx * nx + g.vy * ny;
        if (vn > 0) g.vx -= 1.4f * vn * nx, g.vy -= 1.4f * vn * ny, g.vx *= 0.9f, g.vy *= 0.9f;
        g.x = nx * PILLS_WALL, g.y = ny * PILLS_WALL;
      }
      float b = 255 * rmin(1, g.life * 1.6f);
      if ((rrand() & 15) < 3) b *= 0.35f + 0.65f * (1 - A.TREB);  // (they glitter with the treble)
      const int i = rfloor(g.x + LMID), j = rfloor(g.y + LMID);
      if ((unsigned)i < LG && (unsigned)j < LG) {
        const int k = j * LG + i;
        if (b > pills_gv[k]) pills_gv[k] = (uint8_t)b, pills_gh[k] = g.hue, pills_grow[j] = 1;
      }
    }
    for (auto &f : pills_b) {
      if (f.s < 0.03f) continue;
      const float rc = f.size * (1.2f + 4.5f * f.s * f.s);  // the core: a bright disc, shrinking as it fades
      for (int j = rfloor(f.y - rc + LMID); j <= rfloor(f.y + rc + LMID); j++)
        for (int i = rfloor(f.x - rc + LMID); i <= rfloor(f.x + rc + LMID); i++) {
          if ((unsigned)i >= LG || (unsigned)j >= LG) continue;
          const float dx = i + 0.5f - LMID - f.x, dy = j + 0.5f - LMID - f.y, q = (dx * dx + dy * dy) / (rc * rc);
          const int b = (int)(255 * f.s * (1.2f - q)), k = j * LG + i;
          if (q < 1 && b > pills_gv[k])  // (sparkling, its hue running out from the middle: it bursts in color)
            pills_gv[k] = (uint8_t)rmin(255, b), pills_gh[k] = (uint8_t)(f.hue + (int)(q * 110) + (rrand() & 31)), pills_grow[j] = 1;
        }
      const int n = 8 + (int)(f.r * 6.3f), b = (int)(230 * f.s);  // the ring
      for (int c = 0; c < n; c++) {
        const float a = c * (2 * RPI) / n;
        const int i = rfloor(f.x + f.r * rcos(a) + LMID), j = rfloor(f.y + f.r * rsin(a) + LMID);
        if ((unsigned)i < LG && (unsigned)j < LG && b > pills_gv[j * LG + i])
          pills_gv[j * LG + i] = b, pills_gh[j * LG + i] = f.hue + 20, pills_grow[j] = 1;
      }
      f.r += 80 * dt, f.s *= expf(-dt / 0.13f);
    }
  }

  // What render draws: the objects nearest first, each with the rows it reaches
  int idx[PILLS_MAX], n = 0;
  for (int o = 0; o < PILLS_MAX; o++)
    if (pills_o[o].kind != PILLS_FREE) {
      int m = n++;
      for (; m > 0 && pills_o[idx[m - 1]].z < pills_o[o].z; m--) idx[m] = idx[m - 1];
      idx[m] = o;
    }
  memset(pills_rows, 0, sizeof pills_rows);
  for (int m = 0; m < n; m++) pills_prep(pills_o[idx[m]], m);
}

// One object's sprite at (X, Y) (its own LED units): brightness, tag — bilinear, the two frames blended (as kf_at)
static inline int pills_kf(const PillsDraw &d, float X, float Y, int &tag) {
  const float fx = X - 0.5f, fy = Y - 0.5f;
  const int ix = rfloor(fx), iy = rfloor(fy);
  if (ix < d.x0 || iy < d.y0 || ix > d.x1 || iy > d.y1) return 0;
  const float ax = fx - ix, ay = fy - iy, bl = d.bl;
  const int o = (iy * d.w + ix) * 2, r = d.w * 2;
  const uint8_t *a = d.f0 + o, *b = d.f1 + o;
  const float m00 = a[0] + (b[0] - a[0]) * bl, m10 = a[2] + (b[2] - a[2]) * bl;
  const float m01 = a[r] + (b[r] - a[r]) * bl, m11 = a[r + 2] + (b[r + 2] - a[r + 2]) * bl;
  const float c00 = (1 - ax) * (1 - ay) * m00, c10 = ax * (1 - ay) * m10, c01 = (1 - ax) * ay * m01, c11 = ax * ay * m11;
  const int q = c00 >= c10 && c00 >= c01 && c00 >= c11 ? 0 : c10 >= c01 && c10 >= c11 ? 2 : c01 >= c11 ? r : r + 2;
  tag = (bl < 0.5f ? a : b)[q + 1] & 3;
  return (int)(c00 + c10 + c01 + c11);
}

// The capsules at (su, sw) (sample space, LED units from the middle): the nearest one lit there — brightness, hue.
// Each has a dark outline baked in (sprite values 1..7): what lies behind it — a farther capsule, the background
// (shade) — darkens there, so they stay apart and read over any background. A near one's soft edge over a farther
// one darkens that too.
static inline float pills_at(float su, float sw, int &hue, float &shade) {
  shade = 1;
  const int jr = rfloor(sw + LMID);
  if ((unsigned)jr >= LG) return 0;
  uint32_t m = pills_rows[jr];
  float edge = 0, ev = 0;
  int eh = 0;
  while (m) {
    const int o = __builtin_ctz(m);
    m &= m - 1;
    const PillsDraw &d = pills_d[o];
    if (su < d.u0 || su > d.u1) continue;
    const float dx = su - d.cx, dy = sw - d.cy;
    if (dx * dx + dy * dy > d.r2) continue;
    int tag;
    const int v = pills_kf(d, d.ox + d.a * dx + d.b * dy, d.oy - d.b * dx + d.a * dy, tag);
    if (v < 8) {
      if (v >= 2) shade = 0.12f;
      continue;
    }
    const float f = v * d.bright * d.mul[tag] * (1 / 128.0f) * shade;
    if (v >= 56) {
      hue = d.hue[tag];
      return edge > 0 ? rmax(ev, f * (1 - edge * (1 / 80.0f))) : f;
    }
    if (edge == 0) edge = v, ev = f, eh = d.hue[tag];
  }
  hue = eh;
  return ev;
}

static void pills_render(uint8_t *v, uint8_t *h, int j0, int j1) {
  // the warp at 60% (a field of small capsules dissolves under the full scatter), less while a drop twists and bulges
  const float bgs = pills_bgs, wk = 0.6f - 0.25f * rclamp01(W.drop_env);
  for (int j = j0; j <= j1; j++)
    for (int i = row_i0[j]; i <= row_i1[j]; i++) {
      const int k = j * LG + i;
      const float u = i + 0.5f - LMID, w = j + 0.5f - LMID;
      float bv, su, sw;
      int bh, ph = 0;
      bg_at(k, i, j, bv, bh);
      bv *= bgs;
      warp_uv(k, j, u, w, su, sw);
      su = u + (su - u) * wk, sw = w + (sw - w) * wk;
      float shade, pv = pills_at(su, sw, ph, shade);  // (no kick ghosts: a field of capsules turns to mush with them)
      bv *= shade;
      if (pills_gv && pills_grow[j]) {
        const int gr = pills_gv[k];
        if (gr >= 90 || (gr > pv && gr > 36)) pv = rmax(pv, gr), ph = pills_gh[k];  // (bright ones, flashes: in front)
      }
      put(v, h, k, bv, bh, pv, ph);
    }
}
static const Scene scene_pills = {"pills", pills_enter, pills_step, pills_render};
