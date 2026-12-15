// scene_xray.h — X-RAY: an airport-style scanner bar sweeps back and forth across the panel and shows the skeleton of
// a raver dancing to the beat inside a faint body silhouette. The skeleton is a 2D rig (skull with sockets, nose and a
// chattering jaw, a segmented spine, ribs, clavicles, pelvis, arms, hands, knees and feet) posed in step() from a set
// of classic rave moves (fist pumps, hands in the air, the running man, the shuffle, flexing, disco pointing, the robot,
// the sprinkler, the floss, head-banging) stepping on the beats with snappy overshooting ease, legs by IK so the feet
// stay on the floor while the hips bounce. step() only poses the rig into a list of parts (bands and dots); each half's
// render() draws the parts that reach its rows into its own pair of small signed-distance buffers (the bones at the
// LEDs' resolution, the flesh at half of it) — in integers, the two cores sharing the work — and samples them through
// the warp (a gentler one for thin lines: xr_warp). The bar sweeps once a bar (twice as fast after a drop), locked to
// the beats; where it passed, the bones glow through the flesh and fade back; every kick X-rays the whole body for a
// moment, chatters the jaw and lights the pupils. A breakdown makes the skeleton crouch and reach up, shaking, the scan racing; the drop
// electrocutes it like a cartoon — full-panel X-ray flickering skeleton / body / negative, lightning — then it throws
// its hands up and jumps on the kicks.
#pragma once

// ---------- The rig (LED units from the panel's middle, y down) ----------
#define XR_PY 4.3f      // the pelvis' row at rest
#define XR_SPINE 16.5f  // pelvis → the neck's base
#define XR_UARM 8.3f
#define XR_FARM 7.4f
#define XR_THIGH 10.6f
#define XR_SHIN 10.4f
#define XR_FLOOR 26.0f  // the ankles' row standing

// A pose; per screen side [0 left, 1 right]: the arm (a1 — the upper arm's angle from hanging down, outward positive,
// 180 — straight up; a2 — the forearm's, relative to it, the same way), the hand (0 open … 1 a fist), the foot (fx —
// its distance out from the middle, fl — lifted off the floor); the pelvis' shift (py down), the torso's lean and the
// head's tilt (degrees, clockwise), the jaw (0 shut … 1 open)
struct XrPose {
  float a1[2], a2[2], fist[2], fx[2], fl[2];
  float px, py, lean, head, jaw;
};
#define XR_NF ((int)(sizeof(XrPose) / sizeof(float)))  // (only floats in it)
enum {
  XP_REST, XP_PUMP_UP, XP_PUMP_DN, XP_HANDS_A, XP_HANDS_B, XP_RUN, XP_SHUF_A, XP_SHUF_B, XP_FLEX_A, XP_FLEX_B,
  XP_DISCO_A, XP_DISCO_B, XP_ROBOT, XP_SPR_1, XP_SPR_2, XP_SPR_3, XP_SPR_4, XP_FLOSS, XP_BANG_A, XP_BANG_B,
  XP_REACH, XP_ZAP, XP_N
};
static const XrPose XR_POSES[XP_N] = {
    //  a1 L,R        a2 L,R        fist        fx L,R        lift        px    py    lean  head  jaw
    {{14, 14}, {10, 10}, {0, 0}, {4.5f, 4.5f}, {0, 0}, 0, 0, 0, 0, 0},              // rest
    {{42, 172}, {-105, 2}, {0, 1}, {6, 6}, {0, 0}, 0, 0.5f, 5, -10, 1},             // fist up (the other on the hip)
    {{42, 112}, {-105, 70}, {0, 1}, {6, 6}, {0, 0}, 0, 3, 1, 6, 0},                 // … and down
    {{148, 148}, {12, 12}, {0, 0}, {7, 7}, {0, 0}, 0, 0, -6, -8, 1},                // hands in the air
    {{166, 166}, {-14, -14}, {0, 0}, {7, 7}, {0, 0}, 0, 2.5f, 6, 8, 0.4f},          // … waving
    {{22, 48}, {112, 72}, {1, 1}, {3.5f, 4.5f}, {8, 0}, 1, 0.5f, -3, 0, 0},         // the running man (left knee up)
    {{42, 42}, {84, 84}, {1, 1}, {3.5f, 11}, {0, 2.5f}, -1.5f, 1, -7, 5, 0},        // shuffle: the right foot out
    {{30, 30}, {104, 104}, {1, 1}, {3.5f, 3.5f}, {0, 0}, 0, 3, 0, 0, 0},            // … feet together
    {{92, 92}, {96, 96}, {1, 1}, {8.5f, 8.5f}, {0, 0}, 0, 4, 0, 0, 1},              // flex, squatting
    {{102, 102}, {66, 66}, {1, 1}, {7.5f, 7.5f}, {0, 0}, 0, 1, 0, 0, 0},            // … up
    {{42, 152}, {-105, 0}, {0, 0.6f}, {3, 7}, {0, 1.5f}, -1.5f, 0.5f, 9, -12, 0.3f}, // disco: point up
    {{42, -28}, {-105, 0}, {0, 0.6f}, {4, 5}, {0, 0}, 1, 2, -6, 8, 0},              // … point down across
    {{90, 90}, {-90, 90}, {0, 0}, {5, 5}, {0, 0}, 0, 1, 0, 14, 0},                  // the robot (mirrored on the next)
    {{150, 70}, {120, 0}, {0, 0}, {5, 5}, {0, 0}, 0, 1, -3, 4, 0},                  // the sprinkler: hand behind the
    {{150, 88}, {120, 0}, {0, 0}, {5, 5}, {0, 0}, 0, 2, -3, 4, 0},                  // head, the other arm ticking
    {{150, 106}, {120, 0}, {0, 0}, {5, 5}, {0, 0}, 0, 1, -3, 4, 0},                 // round
    {{150, 124}, {120, 0}, {0, 0}, {5, 5}, {0, 0}, 0, 2, -3, 4, 0.6f},
    {{30, -32}, {6, 0}, {1, 1}, {4.5f, 4.5f}, {0, 0}, 2, 0.5f, -4, 6, 0},           // the floss (mirrored on the next)
    {{138, 138}, {34, 34}, {1, 1}, {6.5f, 6.5f}, {0, 0}, 0, 3.5f, 0, 24, 1},        // head-banging, horns up
    {{152, 152}, {22, 22}, {1, 1}, {6.5f, 6.5f}, {0, 0}, 0, 0.5f, 0, -16, 0},
    {{150, 150}, {8, 8}, {0, 0}, {7.5f, 7.5f}, {0, 0}, 0, 5, 0, -12, 1},            // the breakdown: crouch, reach up
    {{118, 118}, {-48, -48}, {0, 0}, {9.5f, 9.5f}, {0, 1}, 0, -1, 0, 0, 1},         // electrocuted
};
// The moves: steps (a pose; | XR_M — mirrored), each step on a beat; a move lasts 8 beats
#define XR_M 0x80
struct XrMove {
  uint8_t n, hype;  // steps; 1 — fits the hype after a drop
  uint8_t s[4];
};
static const XrMove XR_MOVES[] = {
    {2, 1, {XP_PUMP_UP, XP_PUMP_DN}},
    {2, 1, {XP_HANDS_A, XP_HANDS_B}},
    {2, 1, {XP_RUN, XP_RUN | XR_M}},
    {4, 1, {XP_SHUF_A, XP_SHUF_B, XP_SHUF_A | XR_M, XP_SHUF_B}},
    {2, 1, {XP_FLEX_A, XP_FLEX_B}},
    {2, 0, {XP_DISCO_A, XP_DISCO_B}},
    {2, 0, {XP_ROBOT, XP_ROBOT | XR_M}},
    {4, 0, {XP_SPR_1, XP_SPR_2, XP_SPR_3, XP_SPR_4}},
    {2, 0, {XP_FLOSS, XP_FLOSS | XR_M}},
    {2, 1, {XP_BANG_A, XP_BANG_B}},
};
#define XR_NMOVES (int)(sizeof(XR_MOVES) / sizeof(XR_MOVES[0]))
#define XR_HANDS_MOVE 1

// ---------- State ----------
// step() poses the rig into a list of parts (xr_prim); render() draws the parts that reach its rows into its own
// scratch buffers (a pair per half: the board's two cores each render a half at once), then samples them
#define XR_FG 34   // the flesh's grid: half the LEDs' resolution (it is smooth and faint)
#define XR_NP 112  // parts at most
struct XrPrim {    // a part, in buffer units (LED (i, j) spans [i, i + 1] × [j, j + 1])
  float ax, ay, bx, by;  // a band from a to b (a dot: at a)
  float rb, rf;          // the bone's radius, the flesh's (0: none)
  float seg, r2;         // a knobbly bone (the spine): seg bulges along it, up to radius r2
  bool dot;
};
static XrPrim *xr_prim;                     // (rave_alloc)
static int xr_np;
static uint8_t *xr_bone_h[2], *xr_fl_h[2];  // render's scratch, per half: the bones' codes (LG × LG), the flesh's
static XrPose xr_from, xr_to, xr_cur;       // the dance: the step's start, its target, now
static float xr_tt, xr_tlen;                // the step's progress, its length (s)
static int xr_move, xr_k, xr_mirror;
static float xr_t, xr_since, xr_sb, xr_groove, xr_tension, xr_idle, xr_hype, xr_pulse, xr_zap, xr_zap_t, xr_zap_at;
static float xr_sw, xr_xb, xr_dir, xr_bright, xr_sway;
static float xr_exp[LG];       // each column: how freshly the scanner passed it (1 → 0)
static float xr_ce[LG], xr_cb[LG];  // each column, for render: the X-ray exposure, the bar's brightness
static int xr_zmode, xr_zslot;      // the electrocution's frame: 0 none, 1 skeleton, 2 body, 3 negative
static uint8_t xr_bolt[LN / 8 + 1];  // the lightning (a bit per LED)
static bool xr_bolts_on;
static float xr_skx, xr_sky, xr_skc, xr_sks, xr_skjaw;  // the skull: its middle (buffer units, on the LED grid), turn, jaw
static float xr_ex[2], xr_ey[2], xr_eyev;  // the pupils (render's sample units) and how bright they glow

// ---------- Rasterizing (render: integers and steps — the S3 has no hardware divide and slow float chains) ----------
// The codes: bone q = (r − d)·64 + 96 (the bone's edge at 96), flesh q = (r − d)·64 + 64 (d in LEDs: the skin at 64,
// solid 3 LEDs in); max-blended: the union of the parts. A part is a band (a segment widened, flat ends: along a row
// its distance is linear — an add per LED) or a dot (a circle: the squared distance stepped in integers, √ from a
// table) at the joints and ends. Only what render's bilinear sampling needs is written: bones to ¾ LED out, flesh to
// one. The skull: a precomputed distance table in its own frame (xr_skull_init), turned and sampled.
#define XR_SQN 640                        // the √ table: d² (in 1/32ths) → d in 1/256ths, d² < 20
static uint16_t xr_sqt[XR_SQN];         // (internal RAM: read for every LED of a dot)
#define XR_SKW 29                          // the skull's table: x −7 … 7, y −8 … 7.5 every half LED (int8: sd · 32)
#define XR_SKH 32
static int8_t *xr_sku, *xr_skj;           // the skull without its lower jaw; the lower jaw (in its own frame)
struct XrBox {                             // the cells drawn
  int x0, y0, x1, y1;
};
static inline float xr_isqrt(float x) {   // 1 / √x, x > 0 (no divide, no libm)
  union {
    float f;
    uint32_t i;
  } u = {x};
  u.i = 0x5f3759df - (u.i >> 1);
  const float y = u.f * (1.5f - 0.5f * x * u.f * u.f);
  return y * (1.5f - 0.5f * x * y * y);
}
static inline int xr_ceil(float x) { return -rfloor(-x); }
static inline int xr_imax(int a, int b) { return a > b ? a : b; }
static inline int xr_imin(int a, int b) { return a < b ? a : b; }
static inline void xr_grow(XrBox &b, int x0, int y0, int x1, int y1) {
  if (x0 < b.x0) b.x0 = x0;
  if (x1 > b.x1) b.x1 = x1;
  if (y0 < b.y0) b.y0 = y0;
  if (y1 > b.y1) b.y1 = y1;
}
// A band's direction (buffer units): its length, unit vector and the latter's reciprocals (0: that one is ~0) — set
// up once, shared by a part's bone and flesh
struct XrDir {
  float L, ux, uy, iux, iuy;
};
static inline bool xr_dir_of(float ax, float ay, float bx, float by, XrDir &d) {
  const float dx = bx - ax, dy = by - ay, L2 = dx * dx + dy * dy;
  if (L2 < 1e-4f) return false;
  const float il = xr_isqrt(L2);
  d.L = L2 * il, d.ux = dx * il, d.uy = dy * il;
  const float rx = xr_isqrt(d.ux * d.ux + 1e-12f), ry = xr_isqrt(d.uy * d.uy + 1e-12f);  // (1 / |u|: no divide)
  d.iux = fabsf(d.ux) > 1e-3f ? (d.ux < 0 ? -rx : rx) : 0, d.iuy = fabsf(d.uy) > 1e-3f ? (d.uy < 0 ? -ry : ry) : 0;
  return true;
}
// A band into grid g (G × G cells; sc — cells per buffer unit; a cell's middle at c + 0.5), rows r0 … r1 only: the
// segment from a (buffer units) along d widened to ±m (cells), q = q0 − K · distance (cells) (+ bump · a bulge seg
// times along it: vertebrae). Floats once; then each row's span (four lines, stepped) and each LED's distance
// (stepped) in integers
static void xr_band(uint8_t *g, int G, float sc, float ax, float ay, const XrDir &d, float m, float K, float q0,
                    float seg, float bump, int r0, int r1, XrBox &bb) {
  ax *= sc, ay *= sc;
  const float L = d.L * sc, ux = d.ux, uy = d.uy, bx = ax + ux * L, by = ay + uy * L;
  const bool hx = d.iux != 0, hy = d.iuy != 0;
  const float ex = fabsf(uy * m), ey = hx ? fabsf(ux * m) : 0;  // (vertical: flat ends, no rows past them)
  const int yb = xr_imax(0, xr_ceil(rmin(ay, by) - ey - 0.5f));  // (its first row: set up there, whatever the clip)
  const int y0 = xr_imax(r0, yb), y1 = xr_imin(r1, rfloor(rmax(ay, by) + ey - 0.5f));
  const int X0 = xr_imax(0, rfloor(rmin(ax, bx) - ex)), X1 = xr_imin(G - 1, rfloor(rmax(ax, bx) + ex));
  if (y0 > y1 || X0 > X1) return;
  xr_grow(bb, X0, y0, X1, y1);
  // The span on row y: the LEDs whose middles lie within m of the line and between the ends — four lines in x, at
  // row yb, in 1/256ths, less half an LED (so the first LED is the ceiling, the last the floor), and their steps
  const float Y0 = yb + 0.5f - ay, a0 = ax - 0.5f;
  int l1 = -(1 << 28), h1 = 1 << 28, d1 = 0, l2 = -(1 << 28), h2 = 1 << 28, d2 = 0;
  if (hy) {
    const float a = (Y0 * ux - m) * d.iuy, b = (Y0 * ux + m) * d.iuy;
    l1 = (int)((a0 + rmin(a, b)) * 256), h1 = (int)((a0 + rmax(a, b)) * 256), d1 = (int)(ux * d.iuy * 256);
  }
  if (hx) {
    const float a = -Y0 * uy * d.iux, b = (L - Y0 * uy) * d.iux;
    l2 = (int)((a0 + rmin(a, b)) * 256), h2 = (int)((a0 + rmax(a, b)) * 256), d2 = (int)(-uy * d.iux * 256);
  }
  // The distance (signed, × K, in 1/256ths) at LED x of row y: x · dE + C, C stepped by dC a row
  const float K8 = K * 256;
  const int dE = (int)(uy * K8), dC = (int)(-ux * K8), Q0 = (int)q0;
  int C = (int)(((0.5f - ax) * uy - Y0 * ux) * K8);
  if (y0 > yb) {  // (clipped: the same steps, taken at once — the same LEDs whichever half draws it)
    const int k = y0 - yb;
    l1 += d1 * k, h1 += d1 * k, l2 += d2 * k, h2 += d2 * k, C += dC * k;
  }
  const float sk = seg > 0 ? seg * xr_isqrt(L * L) : 0;  // (bulges per cell along it)
  for (int y = y0; y <= y1; y++, l1 += d1, h1 += d1, l2 += d2, h2 += d2, C += dC) {
    const int x0 = xr_imax(X0, (xr_imax(l1, l2) + 255) >> 8), x1 = xr_imin(X1, xr_imin(h1, h2) >> 8);
    if (x0 > x1) continue;
    int E = C + x0 * dE, Q = Q0;
    if (seg > 0) {  // (the bulge at the row's middle: a spine is near vertical)
      const float s = ((x0 + x1) * 0.5f + 0.5f - ax) * ux + (y + 0.5f - ay) * uy, f = rfrac(s * sk) - 0.5f;
      Q += (int)(bump * (1 - 4 * f * f));
    }
    uint8_t *row = g + y * G;
    for (int x = x0; x <= x1; x++, E += dE) {
      const int q = Q - ((E < 0 ? -E : E) >> 8);
      if (q > row[x]) row[x] = q > 255 ? 255 : q;
    }
  }
}
// A dot into grid g, rows r0 … r1: a circle round (cx, cy) (cells) out to m (< 4.4), q = q0 − K · distance (K a whole
// number); integers
static void xr_dot(uint8_t *g, int G, float cx, float cy, float m, int K, float q0, int r0, int r1, XrBox &bb) {
  const int y0 = xr_imax(r0, xr_ceil(cy - m - 0.5f)), y1 = xr_imin(r1, rfloor(cy + m - 0.5f));
  const int X0 = xr_imax(0, rfloor(cx - m)), X1 = xr_imin(G - 1, rfloor(cx + m));
  if (y0 > y1 || X0 > X1) return;
  xr_grow(bb, X0, y0, X1, y1);
  const int Q0 = (int)q0, cx8 = (int)(cx * 256), cy8 = (int)(cy * 256), m2 = (int)(m * m * 32);  // (d² in 1/32ths)
  for (int y = y0; y <= y1; y++) {
    const int dy8 = y * 256 + 128 - cy8, dy2 = (dy8 * dy8) >> 11, w2 = m2 - dy2;
    if (w2 <= 0) continue;
    const int w8 = xr_sqt[w2 < XR_SQN ? w2 : XR_SQN - 1];  // (the chord's half, in 1/256ths)
    const int x0 = xr_imax(X0, (cx8 - w8 - 128 + 255) >> 8), x1 = xr_imin(X1, (cx8 + w8 - 128) >> 8);
    if (x0 > x1) continue;
    const int dx8 = x0 * 256 + 128 - cx8;
    int D = (dx8 * dx8 + dy8 * dy8) >> 3, dD = 64 * dx8 + 8192;  // (d² · 32, in 1/256ths, and its step)
    uint8_t *row = g + y * G;
    for (int x = x0; x <= x1; x++, D += dD, dD += 16384) {
      const int i = D >> 8, q = Q0 - ((xr_sqt[i < XR_SQN ? i : XR_SQN - 1] * K) >> 8);
      if (q > row[x]) row[x] = q > 255 ? 255 : q;
    }
  }
}
// The skull's shape (once, in its own frame: x right, y down, the cranium's middle at (0, −1); the teeth on the LED
// grid when the skull's middle is): the cranium, the face down to the upper teeth, the eye sockets (3 × 3), the
// nose (2 × 1), the gaps between the upper teeth; the lower jaw with its teeth (its own table, dropped by the jaw)
static float xr_skull_sd(float lx, float ly, bool jaw) {
  const float ax = fabsf(lx);
  float sd;
  if (!jaw) {
    sd = sqrtf(lx * lx + (ly + 1.0f) * (ly + 1.0f)) - 6.0f;
    const float qx = ax - 2.9f, qy = fabsf(ly - 2.5f) - 1.5f, mx = rmax(qx, 0), my = rmax(qy, 0);
    sd = rmin(sd, (mx > 0 || my > 0 ? sqrtf(mx * mx + my * my) : rmax(qx, qy)) - 1.0f);
    const float ex = ax - 2.4f, ey = ly - 0.4f;
    sd = rmax(sd, -(ex * ex + ey * ey - 1.75f * 1.75f) * (1 / 3.5f));
    const float ny = (ly - 2.5f) * 1.8f;
    sd = rmax(sd, -(ax * ax + ny * ny - 0.85f) * (1 / 1.8f));
    if (ly > 3.9f) sd = rmax(sd, 0.3f - fabsf(ax - 1.5f));
    sd = rmax(sd, ly - 5.0f);  // (the upper teeth end at 5)
  } else {
    const float qx = ax - 2.1f, qy = fabsf(ly - 6.0f) - 0.5f, mx = rmax(qx, 0), my = rmax(qy, 0);
    sd = (mx > 0 || my > 0 ? sqrtf(mx * mx + my * my) : rmax(qx, qy)) - 0.5f;
    if (ly < 6.1f) sd = rmax(sd, 0.3f - fabsf(ax - 1.5f));
    sd = rmax(sd, 5.0f - ly);  // (the lower teeth start at 5)
  }
  return sd;
}
static void xr_skull_init() {
  for (int i = 0; i < XR_SQN; i++) xr_sqt[i] = (uint16_t)(sqrtf(i / 32.0f) * 256 + 0.5f);
  for (int t = 0; t < 2; t++)
    for (int y = 0; y < XR_SKH; y++)
      for (int x = 0; x < XR_SKW; x++) {
        const float sd = xr_skull_sd(x * 0.5f - 7, y * 0.5f - 8, t);
        (t ? xr_skj : xr_sku)[y * XR_SKW + x] = (int8_t)rmax(-127, rmin(127, sd * 32));
      }
}
// The skull into g (LG × LG), rows r0 … r1: middle (cx, cy) (on the LED grid), turned by (c, s), the jaw open 0..1.
// Each LED: its place in the tables (stepped, in 1/256ths of a table cell), bilinear in integers; the lower jaw's
// table only low in the face
static inline int xr_sk_at(const int8_t *tb, int TX, int TY) {  // sd · 32; outside the table: far
  const int ix = TX >> 8, iy = TY >> 8;
  if ((unsigned)ix >= XR_SKW - 1 || (unsigned)iy >= XR_SKH - 1) return 127;
  const int fx = TX & 255, fy = TY & 255;
  const int8_t *p = tb + iy * XR_SKW + ix;
  const int a = p[0] * (256 - fx) + p[1] * fx, b = p[XR_SKW] * (256 - fx) + p[XR_SKW + 1] * fx;
  return (a * (256 - fy) + b * fy) >> 16;
}
static void xr_skull(uint8_t *g, float cx, float cy, float c, float s, float jaw, int r0, int r1, XrBox &bb) {
  const float jo = 2.0f * jaw, hx = cx - s * jaw, hy = cy + c * jaw, hr = 7.6f + jaw;  // (a circle round it all)
  const int y0 = xr_imax(r0, xr_ceil(hy - hr - 0.5f)), y1 = xr_imin(r1, rfloor(hy + hr - 0.5f));
  const int dTX = (int)(c * 512), dTY = (int)(-s * 512), JO = (int)(jo * 512), JY = (int)((3.6f + 8) * 512);
  for (int y = y0; y <= y1; y++) {
    const float ry = y + 0.5f - hy, w2 = hr * hr - ry * ry;
    if (w2 <= 0) continue;
    const float w = w2 * xr_isqrt(w2);
    const int x0 = xr_imax(0, xr_ceil(hx - w - 0.5f)), x1 = xr_imin(LG - 1, rfloor(hx + w - 0.5f));
    if (x0 > x1) continue;
    xr_grow(bb, x0, y, x1, y);
    const float gx = x0 + 0.5f - cx, gy = y + 0.5f - cy;
    int TX = (int)((gx * c + gy * s + 7) * 512), TY = (int)((-gx * s + gy * c + 8) * 512);  // (the skull's frame)
    uint8_t *row = g + y * LG;
    for (int x = x0; x <= x1; x++, TX += dTX, TY += dTY) {
      int v = xr_sk_at(xr_sku, TX, TY);
      if (TY > JY) {
        const int j = xr_sk_at(xr_skj, TX, TY - JO);
        if (j < v) v = j;
      }
      const int q = 96 - 2 * v;  // (96 − 64 · sd)
      if (q > row[x]) row[x] = q > 255 ? 255 : q;
    }
  }
}
// The parts this frame (step): a band (bone radius rb, flesh rf; 0 — none) or a dot
static inline void xr_add(float ax, float ay, float bx, float by, float rb, float rf, bool dot, float seg = 0,
                          float r2 = 0) {
  if (xr_np >= XR_NP) return;
  XrPrim &p = xr_prim[xr_np++];
  p.ax = ax, p.ay = ay, p.bx = bx, p.by = by, p.rb = rb, p.rf = rf, p.seg = seg, p.r2 = r2, p.dot = dot;
}
static inline void xr_add_band(float ax, float ay, float bx, float by, float rb, float rf = 0) {
  xr_add(ax, ay, bx, by, rb, rf, false);
}
static inline void xr_add_dot(float cx, float cy, float rb, float rf = 0) { xr_add(cx, cy, cx, cy, rb, rf, true); }
// Render's half: draw the parts reaching rows r0 … r1 (the bones'; the flesh's: half those) into its buffers
static void xr_draw(uint8_t *bone, uint8_t *fl, int r0, int r1, XrBox &bb, XrBox &fb) {
  const int f0 = r0 >> 1, f1 = xr_imin(XR_FG - 1, (r1 >> 1) + 1);
  memset(bone + r0 * LG, 0, (r1 - r0 + 1) * LG), memset(fl + f0 * XR_FG, 0, (f1 - f0 + 1) * XR_FG);
  bb = {LG, LG, -1, -1}, fb = {XR_FG, XR_FG, -1, -1};
  // (a part reaches a grid's rows when its extent, widened by its reach, meets them: rows' middles, buffer units)
  const float blo = r0 + 0.5f, bhi = r1 + 0.5f, flo = 2 * f0 + 1.0f, fhi = 2 * f1 + 1.0f;
  for (int n = 0; n < xr_np; n++) {
    const XrPrim &p = xr_prim[n];
    const float ylo = rmin(p.ay, p.by), yhi = rmax(p.ay, p.by), mb = rmax(p.rb, p.r2) + 0.75f, mf = p.rf + 1;
    const bool db = p.rb > 0 && yhi + mb >= blo && ylo - mb <= bhi, df = p.rf > 0 && yhi + mf >= flo && ylo - mf <= fhi;
    if (!db && !df) continue;  // (not in these rows)
    if (p.dot) {
      if (db) xr_dot(bone, LG, p.ax, p.ay, mb, 64, 64 * p.rb + 96, r0, r1, bb);
      if (df) xr_dot(fl, XR_FG, p.ax * 0.5f, p.ay * 0.5f, mf * 0.5f, 128, 64 * p.rf + 64, f0, f1, fb);
      continue;
    }
    XrDir d;
    if (!xr_dir_of(p.ax, p.ay, p.bx, p.by, d)) continue;
    if (db) xr_band(bone, LG, 1, p.ax, p.ay, d, mb, 64, 64 * p.rb + 96, p.seg, 64 * (p.r2 - p.rb), r0, r1, bb);
    if (df) xr_band(fl, XR_FG, 0.5f, p.ax, p.ay, d, mf * 0.5f, 128, 64 * p.rf + 64, 0, 0, f0, f1, fb);
  }
  xr_skull(bone, xr_skx, xr_sky, xr_skc, xr_sks, xr_skjaw, r0, r1, bb);
}
static inline float xr_ease(float t) {  // ease out with an overshoot: snappy
  if (t >= 1) return 1;
  const float c1 = 2.0f, c3 = c1 + 1, x = t - 1;
  return 1 + c3 * x * x * x + c1 * x * x;
}
static void xr_mirrored(const XrPose &a, XrPose &b) {
  for (int s = 0; s < 2; s++)
    b.a1[s] = a.a1[1 - s], b.a2[s] = a.a2[1 - s], b.fist[s] = a.fist[1 - s], b.fx[s] = a.fx[1 - s], b.fl[s] = a.fl[1 - s];
  b.px = -a.px, b.py = a.py, b.lean = -a.lean, b.head = -a.head, b.jaw = a.jaw;
}
static void xr_blend(XrPose &o, const XrPose &a, const XrPose &b, float t) {  // (all its floats, as arrays)
  float fa[XR_NF], fb[XR_NF];
  memcpy(fa, &a, sizeof fa), memcpy(fb, &b, sizeof fb);
  for (int n = 0; n < XR_NF; n++) fa[n] += (fb[n] - fa[n]) * t;
  memcpy(&o, fa, sizeof fa);
}
static void xr_pick_move(bool hype) {
  int m;
  do m = rrand() % XR_NMOVES;
  while (m == xr_move || (hype && !XR_MOVES[m].hype));
  xr_move = m, xr_k = -1, xr_mirror = rrand() & 1;
}
// A step of the dance: the next pose of the move (a new move every 8 steps)
static void xr_step_pose(float len) {
  xr_from = xr_cur, xr_tt = 0, xr_tlen = len;
  if (++xr_k >= 8) xr_pick_move(xr_hype > 0.4f);
  const XrMove &mv = XR_MOVES[xr_move];
  const uint8_t s = mv.s[xr_k % mv.n];
  if (((s & XR_M) != 0) ^ (xr_mirror != 0)) xr_mirrored(XR_POSES[s & 0x7F], xr_to);
  else xr_to = XR_POSES[s & 0x7F];
}
// A bolt of lightning from the rim to (tx, ty) (buffer units): a jagged line of LEDs
static void xr_bolt_to(float tx, float ty) {
  const float a = rrandf() * 2 * RPI, sx = LMID + 31 * sinf(a), sy = LMID - 31 * cosf(a);
  float x = sx, y = sy;
  const int segs = 5;
  for (int n = 1; n <= segs; n++) {
    float nx = sx + (tx - sx) * n / segs, ny = sy + (ty - sy) * n / segs;
    if (n < segs) nx += (rrandf() - 0.5f) * 7, ny += (rrandf() - 0.5f) * 7;
    const int steps = (int)(rmax(fabsf(nx - x), fabsf(ny - y)) + 1);
    for (int q = 0; q <= steps; q++) {
      const int px = (int)(x + (nx - x) * q / steps), py = (int)(y + (ny - y) * q / steps);
      if ((unsigned)px < LG && (unsigned)py < LG) {
        const int k = py * LG + px;
        xr_bolt[k >> 3] |= 1 << (k & 7);
      }
    }
    x = nx, y = ny;
  }
}

static void xray_enter() {
  if (!xr_prim) {
    xr_prim = (XrPrim *)rave_alloc(XR_NP * sizeof(XrPrim));
    for (int n = 0; n < 2; n++) xr_bone_h[n] = (uint8_t *)rave_alloc(LN), xr_fl_h[n] = (uint8_t *)rave_alloc(XR_FG * XR_FG);
    xr_sku = (int8_t *)rave_alloc(XR_SKW * XR_SKH), xr_skj = (int8_t *)rave_alloc(XR_SKW * XR_SKH);
    xr_skull_init();
  }
  xr_cur = xr_from = xr_to = XR_POSES[XP_REST], xr_tt = 1, xr_tlen = 0.15f;
  xr_move = -1, xr_pick_move(false);
  xr_since = 0, xr_sb = 0, xr_tension = 0, xr_idle = 0, xr_pulse = 0, xr_zap = 0, xr_zap_at = -10, xr_hype = 0;
  xr_sw = 0, xr_xb = -36, xr_dir = 1;
  for (int i = 0; i < LG; i++) xr_exp[i] = 0;
  xr_zmode = 0, xr_bolts_on = false;
}

static void xray_step(float dt) {
  if (!xr_prim) xray_enter();
  xr_t += dt, xr_since += dt, xr_sb += dt;
  const float period = A.bpm > 0 ? 60 / A.bpm : 0.5f;
  xr_groove = A.bpm > 0 ? 1 : rmax(0, xr_groove - dt / 8);
  // ---- the drop (also the beat coming back strong after a breakdown): the electrocution ----
  if (A.drop && xr_t - xr_zap_at > 2) {
    xr_zap = 1, xr_zap_t = 0, xr_zap_at = xr_t, xr_hype = 1, xr_zslot = -1;
    xr_move = XR_HANDS_MOVE, xr_k = -1, xr_mirror = 0;  // (after the shock: hands in the air)
  }
  // ---- the dance's clock: a step on each beat; a missed beat is filled in; no beat — a slow noodle ----
  bool stepped = false;
  if (A.beat) {
    if (xr_sb > 0.4f * period) xr_step_pose(rmin(0.15f, rmax(0.07f, 0.3f * period))), stepped = true;  // (not twice)
    xr_since = 0, xr_sb = 0, xr_pulse = rmax(xr_pulse, 0.35f + 0.5f * A.beat_str);
  } else if (A.bpm > 0 && xr_sb > 1.25f * period && xr_since < 3 * period) {
    xr_step_pose(rmin(0.15f, rmax(0.07f, 0.3f * period))), xr_sb = 0, stepped = true;
  } else if (A.bpm <= 0 && A.E > 0.08f && xr_sb > 0.95f) {
    xr_step_pose(0.3f), xr_sb = 0, stepped = true;
  }
  (void)stepped;
  xr_tt += dt / xr_tlen;
  xr_blend(xr_cur, xr_from, xr_to, xr_ease(xr_tt));
  // ---- the breakdown's tension, silence's idling, the hype after a drop ----
  const bool quiet = A.E < 0.06f;
  if (xr_since > 0.9f && !quiet && xr_groove > 0.2f) xr_tension = rmin(1, xr_tension + dt / 3.2f);
  else xr_tension = rmax(0, xr_tension - dt * (A.beat ? 50 : 2));
  if (xr_since > 2.5f && quiet) xr_idle = rmin(1, xr_idle + dt);
  else xr_idle = rmax(0, xr_idle - dt * 3);
  xr_hype = rmax(0, xr_hype - dt / 12);
  xr_pulse *= expf(-dt / 0.11f);
  // ---- the electrocution ----
  if (xr_zap > 0) {
    xr_zap_t += dt;
    const int slot = (int)(xr_zap_t * 15);
    if (slot != xr_zslot) {
      xr_zslot = slot;
      static const uint8_t pat[] = {3, 1, 2, 1, 3, 2, 1, 3, 1, 2, 3, 1, 2, 1, 3, 1, 2, 1};
      xr_zmode = slot < (int)sizeof pat ? pat[slot] : 1;
      if (rrand() % 5 == 0) xr_zmode = 1 + rrand() % 3;
    }
    if (xr_zap_t > 1.25f) xr_zap = rmax(0, xr_zap - dt / 0.3f), xr_zmode = 1;
    if (xr_zap <= 0) xr_zmode = 0;
  }
  // ---- the pose this frame: the dance, then idling, the breakdown's reach, the shock; the bounce on top ----
  XrPose P = xr_cur;
  if (xr_idle > 0) {
    XrPose idle = XR_POSES[XP_REST];
    idle.py = 0.4f + 0.4f * sinf(xr_t * 1.6f), idle.head = 7 * sinf(xr_t * 0.45f), idle.a2[0] = idle.a2[1] = 10 + 6 * sinf(xr_t * 1.6f);
    xr_blend(P, P, idle, xr_idle);
  }
  if (xr_tension > 0) {
    const float tw = xr_tension * xr_tension * (3 - 2 * xr_tension);
    XrPose reach = XR_POSES[XP_REACH];
    reach.a1[0] = reach.a1[1] = 40 + 110 * tw;  // (the arms rise as it builds)
    xr_blend(P, P, reach, tw);
    const float sh = tw * (0.4f + A.TREB) * 7;  // shaking with the riser
    for (int s = 0; s < 2; s++) P.a1[s] += (rrandf() - 0.5f) * sh, P.a2[s] += (rrandf() - 0.5f) * sh;
    P.head += (rrandf() - 0.5f) * sh, P.px += (rrandf() - 0.5f) * sh * 0.08f;
  }
  if (xr_zap > 0) {
    const float zw = rmin(1, xr_zap * 1.5f);
    xr_blend(P, P, XR_POSES[XP_ZAP], zw);
    const float j = 22 * zw;
    for (int s = 0; s < 2; s++)
      P.a1[s] += (rrandf() - 0.5f) * j, P.a2[s] += (rrandf() - 0.5f) * j * 1.5f, P.fl[s] += rrandf() * 2 * zw;
    P.head += (rrandf() - 0.5f) * j, P.lean += (rrandf() - 0.5f) * j * 0.3f, P.py += (rrandf() - 0.5f) * 2 * zw;
    P.jaw = rrandf() < 0.5f ? 1 : 0.2f;
  }
  xr_sway += dt * (A.bpm > 0 ? A.bpm / 60 * RPI : 2.0f);
  const float hop = xr_hype * A.K * 3.5f;  // (after a drop the kick makes it jump; before, it dips)
  P.py += (1 - xr_hype) * A.K * 2.2f;
  P.px += (0.6f + 1.4f * A.BASS) * sinf(xr_sway * 0.5f) * (1 - xr_idle);
  P.head += 7 * A.K * (xr_k & 1 ? 1 : -1);
  P.jaw = rclamp01(P.jaw + 0.6f * A.K * (1 - xr_idle));
  // ---- forward kinematics (panel units), the legs by IK; the parts listed for render ----
  const float D = RPI / 180;
  const float lean = P.lean * D, tx = rsin(lean), ty = -rcos(lean), rx = -ty, ry = tx;  // up, right
  const float gy = -hop;
  const float Px = P.px, Py = XR_PY + P.py + gy;
  const float Nx = Px + tx * XR_SPINE, Ny = Py + ty * XR_SPINE;
  const float hd = (P.lean + P.head) * D, hc = rcos(hd), hs = rsin(hd);
  const float Cx = Nx + 8.0f * hs, Cy = Ny - 8.0f * hc;  // the skull's middle
  xr_np = 0;
  const float O = LMID;  // panel → buffer units
  // the torso's flesh: chest, waist, the neck
  {
    const float ax = O + Nx - tx * 3.4f, ay = O + Ny - ty * 3.4f, bx = O + Nx - tx * 9, by = O + Ny - ty * 9;
    xr_add_band(ax, ay, bx, by, 0, 6.2f), xr_add_dot(ax, ay, 0, 6.2f), xr_add_dot(bx, by, 0, 6.2f);
    xr_add_band(O + Nx - tx * 10, O + Ny - ty * 10, O + Px, O + Py, 0, 4.9f), xr_add_dot(O + Px, O + Py, 0, 4.9f);
    xr_add_band(O + Nx, O + Ny, O + Cx, O + Cy, 0, 2.4f);
  }
  // the skull (on the LED grid: its teeth crisp) and the head's flesh; the pupils
  xr_skx = rfloor(O + Cx + 0.5f), xr_sky = rfloor(O + Cy + 0.5f);
  xr_skc = hc, xr_sks = hs, xr_skjaw = P.jaw;
  xr_add_dot(xr_skx + hs, xr_sky - hc, 0, 7.3f);
  for (int s = 0; s < 2; s++) {
    const float lx = s ? 2.4f : -2.4f, ly = 0.4f;  // (the sockets' middles)
    xr_ex[s] = xr_skx + lx * hc - ly * hs - 0.5f, xr_ey[s] = xr_sky + lx * hs + ly * hc - 0.5f;
  }
  xr_eyev = 255 * rmax(xr_zap > 0 ? 1.0f : 0.0f, rclamp01((A.K - 0.45f) * 2.5f));
  // the spine: vertebrae from the pelvis to the skull
  xr_add(O + Px, O + Py, O + Px + tx * (XR_SPINE + 2.2f), O + Py + ty * (XR_SPINE + 2.2f), 0.62f, 0, false, 11.5f, 1.0f);
  // the ribs: four pairs of arches
  for (int n = 0; n < 4; n++) {
    static const float wd[4] = {4.0f, 5.2f, 5.7f, 5.4f};
    const float d0 = 3.0f + 2.15f * n, W = wd[n];
    for (int s = -1; s <= 1; s += 2) {
      const float ax = O + Nx - tx * d0 + rx * s * 0.6f, ay = O + Ny - ty * d0 + ry * s * 0.6f;
      const float bx = O + Nx - tx * (d0 + 0.9f) + rx * s * W, by = O + Ny - ty * (d0 + 0.9f) + ry * s * W;
      const float cx = O + Nx - tx * (d0 + 2.6f) + rx * s * (W - 0.7f), cy = O + Ny - ty * (d0 + 2.6f) + ry * s * (W - 0.7f);
      xr_add_band(ax, ay, bx, by, 0.42f), xr_add_band(bx, by, cx, cy, 0.42f);
    }
  }
  // the pelvis: two wings and the hip sockets (turned with half the lean); the hips' flesh
  const float pl = lean * 0.4f, pcx = rcos(pl), psx = rsin(pl);
  float Hx[2], Hy[2];
  for (int s = 0; s < 2; s++) {
    const float sg = s ? 1.0f : -1.0f;
    static const float wing[5][2] = {{0.8f, -1.6f}, {4.6f, -2.8f}, {5.4f, -0.6f}, {3.5f, 1.7f}, {1.0f, 2.6f}};
    float lx = 0, ly = 0;
    for (int n = 0; n < 5; n++) {
      const float x = wing[n][0] * sg, y = wing[n][1], X = O + Px + x * pcx - y * psx, Y = O + Py + x * psx + y * pcx;
      if (n) xr_add_band(lx, ly, X, Y, 0.65f);
      lx = X, ly = Y;
    }
    Hx[s] = Px + 3.6f * sg * pcx - 1.9f * psx, Hy[s] = Py + 3.6f * sg * psx + 1.9f * pcx;
  }
  xr_add_band(O + Hx[0], O + Hy[0], O + Hx[1], O + Hy[1], 0, 3.6f);
  // the legs: IK to the feet (the knees bend outward), kneecaps, feet
  for (int s = 0; s < 2; s++) {
    const float sg = s ? 1.0f : -1.0f;
    const float Fx = sg * P.fx[s] + P.px * 0.25f, Fy = XR_FLOOR - P.fl[s] + gy;
    const float dx = Fx - Hx[s], dy = Fy - Hy[s], il = xr_isqrt(rmax(dx * dx + dy * dy, 1e-4f));
    const float a = XR_THIGH, b = XR_SHIN, d = rmax(3, rmin(a + b - 0.1f, (dx * dx + dy * dy) * il));
    const float ux = dx * il, uy = dy * il;
    const float ca = rmax(-1, rmin(1, (a * a + d * d - b * b) * (0.5f / a) * xr_isqrt(d * d))), sa = sqrtf(rmax(0, 1 - ca * ca));
    const float Kx = Hx[s] + a * (ca * ux + sg * sa * uy), Ky = Hy[s] + a * (ca * uy - sg * sa * ux);
    const float Ax = Hx[s] + ux * d, Ay = Hy[s] + uy * d;  // the ankle (the target, if it can reach)
    const float Tx = Ax + sg * 3.3f, Ty = Ay + 1.1f;        // the toes
    xr_add_band(O + Hx[s], O + Hy[s], O + Kx, O + Ky, 1.0f, 3.0f);
    xr_add_band(O + Kx, O + Ky, O + Ax, O + Ay, 0.85f, 2.4f);
    xr_add_band(O + Ax, O + Ay, O + Tx, O + Ty, 0.65f, 1.7f);
    xr_add_dot(O + Hx[s], O + Hy[s], 1.25f, 3.6f), xr_add_dot(O + Kx, O + Ky, 1.35f, 3.0f);
    xr_add_dot(O + Ax, O + Ay, 0.95f, 2.4f), xr_add_dot(O + Tx, O + Ty, 0.65f, 1.7f);
  }
  // the arms: clavicles, shoulders, upper arm, forearm, a hand (three fingers fanned, curled into a fist)
  for (int s = 0; s < 2; s++) {
    const float sg = s ? 1.0f : -1.0f;
    const float Sx = Nx + rx * sg * 6.2f - tx * 1.3f, Sy = Ny + ry * sg * 6.2f - ty * 1.3f;
    xr_add_band(O + Nx - tx * 0.8f, O + Ny - ty * 0.8f, O + Sx, O + Sy, 0.55f);
    const float t1 = P.a1[s] * D, t2 = (P.a1[s] + P.a2[s]) * D, c1 = rcos(t1), s1 = rsin(t1), c2 = rcos(t2), s2 = rsin(t2);
    const float ox = rx * sg, oy = ry * sg;  // outward
    const float d1x = -tx * c1 + ox * s1, d1y = -ty * c1 + oy * s1, d2x = -tx * c2 + ox * s2, d2y = -ty * c2 + oy * s2;
    const float Ex = Sx + d1x * XR_UARM, Ey = Sy + d1y * XR_UARM, Wx = Ex + d2x * XR_FARM, Wy = Ey + d2y * XR_FARM;
    const float fist = rclamp01(P.fist[s]), Hn = 1.0f + 0.3f * fist, pr = 0.8f + 0.35f * fist;
    const float Mx = Wx + d2x * Hn, My = Wy + d2y * Hn;  // the palm's end
    xr_add_band(O + Sx, O + Sy, O + Ex, O + Ey, 0.8f, 2.3f);
    xr_add_band(O + Ex, O + Ey, O + Wx, O + Wy, 0.72f, 2.0f);
    xr_add_band(O + Wx, O + Wy, O + Mx, O + My, pr, 1.9f);
    xr_add_dot(O + Sx, O + Sy, 1.15f, 2.4f), xr_add_dot(O + Ex, O + Ey, 1.0f, 2.3f);
    xr_add_dot(O + Wx, O + Wy, 0.75f), xr_add_dot(O + Mx, O + My, pr, 1.9f);
    const float fl = 2.6f * (1 - 0.75f * fist);
    static const float FC = 0.9004471f, FS = 0.4349655f;  // (the fingers fanned ±0.45 rad)
    for (int f = -1; f <= 1; f++) {
      const float ca2 = f ? FC : 1, sa2 = f * sg * FS;
      const float fx = d2x * ca2 - d2y * sa2, fy = d2x * sa2 + d2y * ca2;
      xr_add_band(O + Mx, O + My, O + Mx + fx * fl, O + My + fy * fl, 0.38f);
    }
  }
  // ---- the scanner: one sweep a bar (two beats after a drop), locked to the beats; it races in a breakdown ----
  const float bps = xr_hype > 0.4f ? 2.0f : 4.0f;
  float rate = A.bpm > 0 ? A.bpm / 60 / bps : 0.3f + 0.4f * A.E;
  rate *= 1 + 2.5f * xr_tension;
  rate = rate * (1 - xr_idle) + 0.18f * xr_idle;
  xr_sw += rate * dt;
  if (A.beat && A.bpm > 0) xr_sw += (rfloor(xr_sw * bps + 0.5f) / bps - xr_sw) * 0.5f;
  xr_sw = fmodf(xr_sw, 2.0f);
  if (xr_sw < 0) xr_sw += 2;
  const float pos = xr_sw < 1 ? xr_sw : 2 - xr_sw, xb0 = xr_xb;
  xr_dir = xr_sw < 1 ? 1.0f : -1.0f, xr_xb = -36 + 72 * pos;
  const float keep = expf(-dt / (xr_idle > 0.5f ? 1.2f : 0.75f));
  const float lo = rmin(xb0, xr_xb) - 0.6f, hi = rmax(xb0, xr_xb) + 0.6f;
  const float w0 = 0.6f + 1.2f * A.BASS;
  xr_bright = (0.55f + 0.3f * A.E + 0.5f * A.K) * (1 - 0.5f * xr_idle);
  const float full = xr_zap > 0 ? (xr_zmode == 2 ? 0 : 1) : 0;
  for (int i = 0; i < LG; i++) {
    const float u = i + 0.5f - LMID;
    xr_exp[i] *= keep;
    if (u >= lo && u <= hi) xr_exp[i] = 1;
    xr_ce[i] = rmax(rmax(xr_exp[i], xr_pulse), full);
    if (xr_zap > 0 && xr_zmode == 2) xr_ce[i] = 0;
    const float d = (u - xr_xb) * xr_dir;  // ahead of the bar: positive
    float b = 1;
    if (d > w0) b = rmax(0, 1 - (d - w0) * (1 / 1.3f));
    else if (d < -w0) {  // the trail: 0.45 · e^((d + w0) / 5), roughly (no libm per column)
      const float g = rmax(0, 1 + (d + w0) * (1 / 20.0f)), g2 = g * g;
      b = 0.45f * g2 * g2;
    }
    xr_cb[i] = b * xr_bright * (1 - xr_zap);
  }
  // the lightning (redrawn each flicker)
  xr_bolts_on = xr_zap > 0.3f;
  if (xr_bolts_on && (stepped || (int)(xr_zap_t * 30) != (int)((xr_zap_t - dt) * 30))) {
    memset(xr_bolt, 0, sizeof xr_bolt);
    xr_bolt_to(xr_skx, xr_sky - 3);
    for (int n = 0; n < 2; n++) xr_bolt_to(O + (rrandf() - 0.5f) * 16, O + (rrandf() - 0.3f) * 30);
  }
}

// The warp (warp_uv) for one-LED bones: the bass' sway and the glitch slices all there, the kick's bulge at half
// strength (at full it blows the skeleton up into a blob), the drop's twist at a third (a whirlpool hides the shock),
// no scatter (it turns thin lines into noise)
static inline void xr_warp(int k, int j, float u, float w, float &su, float &sw) {
  float x = u + W.roff[j], y = w;
  const float q = L_r[k] * (1 / LRAD);
  if (W.bulge > 0.01f) {
    const float f = 1 - 0.5f * W.bulge * rmax(0, 1 - q * q);
    x *= f, y *= f;
  }
  if (W.twist > 0.06f) {  // (below that the third is under 4°: skipped)
    const float th = 0.33f * W.twist * rmax(0, 1 - q) * RPI, c = rcos(th), s = rsin(th), nx = x * c - y * s;
    y = x * s + y * c, x = nx;
  }
  su = x, sw = y;
}
static void xray_render(uint8_t *v, uint8_t *h, int j0, int j1) {
  if (!xr_prim) return;
  // The skeleton into this half's own buffers: the rows its LEDs sample — the bulge pulls toward the middle row and
  // the sway and glitches are sideways, so a half samples itself and a few rows past the middle; the drop's twist
  // turns them round: then all of it
  const int half = j0 >= LG / 2;
  uint8_t *const bone = xr_bone_h[half], *const fl = xr_fl_h[half];
  const int r0 = W.twist > 0.06f ? 0 : xr_imax(0, xr_imin(j0, LG / 2 - 1) - 2);
  const int r1 = W.twist > 0.06f ? LG - 1 : xr_imin(LG - 1, xr_imax(j1, LG / 2) + 2);
  XrBox bb, fb;
  xr_draw(bone, fl, r0, r1, bb, fb);
  // (bilinear reads a cell and the next: from one before the box to one past it, within the rows cleared just now)
  const int f0 = r0 >> 1, f1 = xr_imin(XR_FG - 1, (r1 >> 1) + 1);
  const float sx0 = xr_imax(0, bb.x0 - 1), sy0 = xr_imax(r0, bb.y0 - 1);
  const float sx1 = xr_imin(bb.x1 + 1, LG - 1), sy1 = xr_imin(bb.y1 + 1, r1);
  const float gx0 = xr_imax(0, fb.x0 - 1), gy0 = xr_imax(f0, fb.y0 - 1);
  const float gx1 = xr_imin(fb.x1 + 1, XR_FG - 1), gy1 = xr_imin(fb.y1 + 1, f1);
  const int zm = xr_zmode;
  const float split = W.split;
  for (int j = j0; j <= j1; j++) {
    const float scan = (j & 1) ? 1.0f : 0.62f;
    for (int i = row_i0[j]; i <= row_i1[j]; i++) {
      const int k = j * LG + i;
      const float u = i + 0.5f - LMID, w = j + 0.5f - LMID;
      float bv;
      int bh;
      bg_at(k, i, j, bv, bh);
      const float e = xr_ce[i];
      float su, sw;
      xr_warp(k, j, u, w, su, sw);
      const float fx = su + (LMID - 0.5f), fy = sw + (LMID - 0.5f);
      float qb = 0, qf = 0;
      if (fx >= sx0 && fx < sx1 && fy >= sy0 && fy < sy1) {  // the bones: bilinear
        const int ix = (int)fx, iy = (int)fy;
        const float ax = fx - ix, ay = fy - iy;
        const uint8_t *p = bone + iy * LG + ix, *q = p + LG;
        const float b0 = p[0] + (p[1] - p[0]) * ax, b1 = q[0] + (q[1] - q[0]) * ax;
        qb = b0 + (b1 - b0) * ay;
      }
      const float gx = (fx - 0.5f) * 0.5f, gy = (fy - 0.5f) * 0.5f;
      if (gx >= gx0 && gx < gx1 && gy >= gy0 && gy < gy1) {  // the flesh: bilinear on its half-resolution grid
        const int ix = (int)gx, iy = (int)gy;
        const float ax = gx - ix, ay = gy - iy;
        const uint8_t *p = fl + iy * XR_FG + ix, *q = p + XR_FG;
        const float f0 = p[0] + (p[1] - p[0]) * ax, f1 = q[0] + (q[1] - q[0]) * ax;
        qf = f0 + (f1 - f0) * ay;
      }
      const float cb = rclamp01((qb - 64) * (1 / 64.0f));  // the bone's coverage (its edge at 96)
      const float sf = qf * (1 / 64.0f) - 1;               // depth under the skin (LED)
      const float fill = rclamp01(sf * 1.5f + 0.5f), ol = rclamp01(1 - fabsf(sf - 0.35f) * 1.4f);
      const int hb = (int)(sw * 0.8f);                     // the bones' hue (a little gradient down the body)
      float ov, back = bv;
      int oh = bh;
      if (zm == 3) {  // the negative: a bright field, the bones black
        ov = 150 + 60 * rclamp01(1 - fill), oh = 64 + hb;
        ov *= 1 - cb * 0.97f;
        ov *= 1 - ol * 0.5f;
      } else if (zm == 2) {  // the body, lit up
        ov = bv * 0.2f;
        const float fv = fill * 170 + ol * 85;
        if (fv > ov) ov = fv, oh = 128 + hb;
      } else {
        ov = back * (0.34f - 0.2f * e);
        const float film = 20 * e;  // (the scanned region: faintly lit, like X-ray film)
        if (film > ov) ov = film, oh = 150;
        // the flesh: a dim body with a brighter outline; in the X-ray only a faint ghost of it
        const float fv = fill * (34 - 22 * e) + ol * (88 - 64 * e);
        if (fv > ov * 0.8f) oh = 128 + hb;
        ov = fv + ov * (1 - fill * 0.85f);
        // the bar (scan lines)
        const float bar = xr_cb[i] * scan * 230;
        if (bar > ov * 0.6f) oh = 70;
        ov = rmax(ov, bar + ov * 0.3f);
        // the bones: hidden under the flesh, glowing in the X-ray
        const float bv2 = cb * 255 * e;
        if (bv2 > 40) oh = hb;
        ov = rmax(ov * (1 - cb), bv2);
        // ghosts of the bones on the kick (the warp's split)
        if (split > 1.2f && cb < 0.3f && e > 0.15f) {
          const int gl = (int)(fx - split + 0.5f), gr = (int)(fx + split + 0.5f), gy2 = (int)(fy + 0.5f);
          if (gy2 >= r0 && gy2 <= r1) {
            const int gb = (unsigned)gl < LG ? bone[gy2 * LG + gl] : 0, gr2 = (unsigned)gr < LG ? bone[gy2 * LG + gr] : 0;
            if (gb > 120 && gb >= gr2) ov = rmax(ov, 70 * e), oh = hb - 64;
            else if (gr2 > 120) ov = rmax(ov, 70 * e), oh = hb + 64;
          }
        }
      }
      if (xr_eyev > 8 && zm != 2 && zm != 3 && e > 0.3f) {  // the pupils, glowing
        const float ax0 = fx - xr_ex[0], ay0 = fy - xr_ey[0], ax1 = fx - xr_ex[1], ay1 = fy - xr_ey[1];
        const float d2 = rmin(ax0 * ax0 + ay0 * ay0, ax1 * ax1 + ay1 * ay1);
        if (d2 < 1.0f) ov = rmax(ov, xr_eyev * (1 - d2)), oh = hb + 90;
      }
      if (xr_bolts_on && (xr_bolt[k >> 3] >> (k & 7) & 1)) ov = 255, oh = 40;
      v[k] = clamp8(ov), h[k] = (uint8_t)oh;
    }
  }
}
static const Scene scene_xray = {"xray", xray_enter, xray_step, xray_render};
