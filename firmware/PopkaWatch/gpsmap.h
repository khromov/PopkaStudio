// gpsmap.h — GPS map (Layers → Maps, the round AMOLED boards — made on the 1.75 G; 14 Dec 2026): experiments/GpsMapDemo moved into the firmware
// as one layer, so the project PopkaMaps is a project like any other — the editor's Try shows it, Load builds it.
// The look is the stand's "Neon Blue" (studio/web/mockups/nfsmap.html): a car drives real routes on a real piece of the
// map (gpsmap_data.h — a piece of a real city from OpenStreetMap: the centre of Manhattan) the way a calm driver does (15 Dec 2026,
// the user's word): 50 km/h on every street, braking smoothly before a turn, taking it at the lateral acceleration a
// car's comfort allows, speeding up after; the route's corners rounded (the green line and the car's path alike). The GPS
// is simulated as the LC76G gives it (a fix a second, a few metres of noise); the screen follows the car itself, or —
// `gmap gps` — the fixes by map-matched dead reckoning (jerky: a filter for the real module comes with it). Measured —
// experiments/GpsMapDemo/README.md; the code here is the demo's, its measurements (live roads, the vector way, the
// benches) left out.
//
// The map is a picture (north up, 1024², RGB565 in 8 × 8 tiles, PSRAM) drawn on core 0 in its spare time (gm_job), each
// frame turned onto the screen by both cores' bands; over it the route ahead and the car as capsules, the fade at the
// top and the bottom, the HUD (turn card, speed, street, N on the rim, home on the rim).
// The layer (FaceLayer): p2 — the zoom (0: 0.6, 1: 1, 2: 1.6, 3: 2.4, 4: 3.6), p3 — the speed (1 or 3) + 10 × the look. A tap — the next
// zoom. The looks (18 Dec 2026, the bicycle: web/mockups/bikemap2.html) — LookDef below; `gmap look <n | name>`.
// The command "gmap": zoom <z> · speed <v> · pause · go · home · car · gps · raw · stat; rb · rp · rm · re · where —
// a ready route from the agent (take_ext); A/B for measuring:
// kskip 0|1 (the map under the card), pace 0|1 (the job giving way), noroute 0|1. `gmap stat` also gives each part's
// time a frame on each core, the layout's, the job's, and late frames by turning / the map's angle / the job.
// Speed (15 Dec 2026, experiments/GpsMapDemo/README.md "Плавность кадров"): the frame ~17.8 → ~16 ms
// The slow turns (22 Dec 2026, docs/gps-map-parts.md "Плавность Road"): `gmap ride <s> <theme> <zoom> <seed> [speed]
// [from, m]` — the same trip each time, its frames counted straight and turning; `gmap ride 0` — all as it was. During
// it: spin <°/frame> (the turn's cost at every angle), and A/B — simd, rows, blk, job
// The map's state is the board's (one map, whatever layer shows it). Included from face.h (HAS_GPSMAP: FN_GPSMAP in
// config.h — a project with the layer; the editor's page — when the data file is there).
#include "gpsmap_data.h"
// studio.py ROUND_APP_FONTS["gpsmap"]: the HUD's letters and digits, the turns' icons (Material Symbols Rounded)
extern const HaloFont gm_n26, gm_t15;
extern const HaloFont gm_d56;  // (Tilt: the metres to the turn)
extern const HaloFont gm_t22, gm_c132;  // (the looks: the street's sign, the speed; c — narrow)
extern const HaloFont gm_d66, gm_d54, gm_t28, gm_t18;  // (Road: the speed, the metres, the street along the rim, km/h)
#ifndef __EMSCRIPTEN__
#include <Preferences.h>
#endif
extern const HaloMask gm_ic_left, gm_ic_right, gm_ic_sleft, gm_ic_sright, gm_ic_hleft, gm_ic_hright, gm_ic_straight,
    gm_ic_finish, gm_ic_home, gm_ic_homeb;

namespace gm {

static constexpr float CAR_DY = 62;  // the car below the centre (heading up)
static constexpr float PI_F = 3.14159265f, TAU_F = 6.2831853f;
static constexpr float INV_U = 1.0f / MAP_UNIT;
#define GM_NB ((HALO_H + HALO_ROWS - 1) / HALO_ROWS)
// The glass (24 Dec 2026: the 7-inch ESP32-P4 too, 1024 × 600). GM_R — the circle round the screen's middle a picture must
// hold, whichever way the map is turned: the round glass itself, a rectangle's corners; the rings, the overview and the first
// quick picture are as big as that asks (GM_CVS … below)
#ifdef HALO_ROUND
#define GM_RECT 0
#define GM_R 236
#define GM_QR 268     // (a quick picture's reach: GM_QK / 2 less the snap)
#else
#define GM_RECT 1
#define GM_R 597
#define GM_QR 620
#endif
// (whatever runs in every row belongs here, small helpers too: from flash they push each other out of the instruction
// cache, differently after every edit — half a millisecond a frame, 22 Dec 2026)
#define GM_HOT IRAM_ATTR
#ifndef __EMSCRIPTEN__
#define GM_CC0() esp_cpu_get_cycle_count()
#else
#define GM_CC0() 0u
#endif

enum : uint8_t { M_TURN, M_ARRIVE };
struct Man { float s, a; uint16_t name; uint8_t kind; };
struct Cap { float ax, ay, bx, by, ux, uy, L, iux, iuy, rc, rg; uint8_t layer; };
struct Edge { float x0, y0, y1, k; int8_t dir; uint8_t set; uint16_t pid; };
struct Adj { uint16_t e, to; uint8_t fwd; };
struct EdgeP { float x, k; int16_t r0, r1; uint16_t pid; };  // an edge on rows r0..r1: x at row r0's centre, + k a row; pid — its area (set in the top 2 bits)
// A map picture: S × S, RGB565 in the display's order, in 8 × 8 tiles; size — pixels; ro / co — a pixel's address as a
// row part + a column part. Centred on (cx, cy) world metres at z px a metre
// A picture: px in tiles 8×8 (ro/co: a row's and a column's offset); grid pixel (gu, gv) shows the world point
// (ox + gu / z, oy + gv / z). V — the grid rectangle it holds (vu0 ≤ gu < vu1, vv0 ≤ gv < vv1); T — the ring's target
struct Pic {
  uint16_t *px; int S; uint32_t size; uint32_t *ro; uint16_t *co; float ox, oy, z; bool ring;
  volatile int vu0, vu1, vv0, vv1; volatile int tu0, tv0;
};

// ---------- small helpers ----------
static uint32_t rs = 0x9E3779B9;
static inline uint32_t xr() { rs ^= rs << 13, rs ^= rs >> 17, rs ^= rs << 5; return rs; }
static inline float frand() { return (xr() & 0xFFFFFF) / 16777216.0f; }
static inline float gauss() { return (frand() + frand() + frand() + frand() - 2) * 1.7320508f; }  // ~N(0, 1)
static inline int iceil(float v) { const int i = (int)v; return v > i ? i + 1 : i; }  // (no ceilf: a library call)
static inline float wrap(float a) { while (a > PI_F) a -= TAU_F; while (a < -PI_F) a += TAU_F; return a; }
static inline float GM_HOT fsqrt(float x) {  // (no sqrtf in hot code) — the bit trick and one Newton step: ~0.2 %
  if (x <= 0) return 0;
  union { float f; uint32_t i; } u = {x};
  u.i = 0x5F3759DF - (u.i >> 1);
  const float r = u.f * (1.5f - 0.5f * x * u.f * u.f);
  return x * r;
}
static inline uint16_t rgb565(uint32_t c) { return ((c >> 8) & 0xF800) | ((c >> 5) & 0x07E0) | ((c >> 3) & 0x1F); }
static inline __attribute__((always_inline)) uint32_t spread(uint16_t c) { return (c | ((uint32_t)c << 16)) & 0x07E0F81F; }
// A band's row, always inline: Halo's halo_row is compiled out of line into flash, and called from the hot loops (IRAM) a
// row at a time it missed the cache the picture's turn keeps flooding (15 Dec 2026)
static inline __attribute__((always_inline)) uint16_t *gm_row(int y) { return hb.buf + (y - hb.y) * hb.w - hb.bx; }
template <class T> static T *ps(int n) { return (T *)heap_caps_calloc(n, sizeof(T), MALLOC_CAP_SPIRAM); }
static bool opt_noroute = false;  // (gmap noroute 0|1: measure)
// Free ride (18 Dec 2026, the user: "a mode of just driving in a random direction, the map shows no route"): the demo's
// random trips with no route, no finish and no turns shown — the shade's button (shade_watch.h SI_ROAM), `gmap roam`;
// kept in flash
static bool roam = false;
// The themes (22 Dec 2026, the user: "leave them all" — web/mockups/navthemes.html): the colours of the map and the HUD, the
// roads' width, the route's edge, the rider's mark (THEME below; apply_theme). Each look has its own; the project's
// (the layer's p3) or the one picked on the board over it — kept in flash (gm_pick_theme, `gmap theme`). theme_want — the
// one of the look on show; the frame takes it (the map's pictures are drawn anew)
enum : uint8_t { TH_NIGHT, TH_DAY, TH_NEON, TH_ROADSTER, TH_FALLOUT, TH_CYBER, TH_GTA_NIGHT, TH_GTA_DAY, TH_N };
static uint8_t theme = TH_NEON, theme_want = TH_NEON;
static bool theme_mine = true;  // (the project's own theme is on: the colours set in the studio are its)
static bool home_on = true;   // (home's mark on the map: the shade's button Home — SI_MAPHOME, `gmap mark`; kept in flash)
// (a project without that button — the YouTube tab's as released — drives by itself as before: FN_MAPDEMO, config.h)
#if defined(FN_MAPDEMO) && FN_MAPDEMO
#define GM_DEMO_DEF false
#else
#define GM_DEMO_DEF true
#endif
static bool demo_on = GM_DEMO_DEF;  // (the random trips by itself: the shade's button Demo — SI_MAPDEMO, `gmap demo [0|1]`; kept in flash.
// 21 Dec 2026, the user: "it drives somewhere all the time — a switch in the quick settings; off — the car stands by home")
// The phone's own position (21 Dec 2026, the user: "outside it takes my point from the iPhone's GPS and leads as it
// really is — or just shows where I am as I ride; a button in the quick settings turns it on and off"): the shade's
// button GPS — SI_MAPGPS, `gmap live [0|1]`; kept in flash. On: no demo, the car is where the phone says (NV_LIVE; no
// place — nv_free: it just rides the map), a place from the phone or the agent is a route followed by the phone's fixes
// (never driven by itself), made anew when the phone leaves it. The phone is told (the 'N' message's flags) and sends
// its fix once a second while the link stands
static bool gps_on = false;
static volatile bool opt_hand = false;  // (gmap hand 1: the fixes by hand only — navlink.h drops the phone's)
// The map that loads as the rider goes (gpsmap_tiles.h, docs/gps-map-stream.md): on with the phone's GPS — the tiles
// come from the phone, the built-in map is not read; the world is the tiles' (metres from a point that moves with him)
#if FN_WXBLE && defined(MAP_LAT0) && !defined(__EMSCRIPTEN__) && __has_include("gpsmap_tiles.h")
#define GM_TILES 1
static bool tl_on = false;
static int8_t tl_ring = -1;  // the ring the job draws a piece of (−1 — none of them)
static void tl_ll_xy(double lat, double lon, float &x, float &y);
static void tl_xy_ll(float x, float y, double &lat, double &lon);
static uint16_t tl_street(float ax, float ay, float bx, float by);
static const char *tl_name(uint16_t id);
static void tl_build(float x0, float y0, float x1, float y1, float in);
static void tl_set(bool on);
static void tl_far_fix(double lat, double lon);
static int tl_snap(float x, float y, float ux, float uy, float reach, uint16_t &keep, float &sx, float &sy, float &rx, float &ry);
#else
#define GM_TILES 0
static const bool tl_on = false;
#endif

// ---------- the road graph ----------
static Adj *adj;
static uint16_t adj_at[MAP_NODES + 1];
static float *elen;
static const float COST[5] = {1.0f, 1.0f, 1.15f, 1.35f, 1.9f};
// make_route's scratch (a route now and then: PSRAM)
#define GM_RMAX 6000
struct RouteWork {
  float dist[MAP_NODES];
  int16_t prev[MAP_NODES];
  uint16_t how[MAP_NODES], hops[MAP_NODES];
  uint8_t done[MAP_NODES];
  int joints[MAP_NODES];
  float tx[GM_RMAX], ty[GM_RMAX];  // the route as the roads have it, before its corners are rounded
  uint16_t te[GM_RMAX];
  int at[GM_RMAX];                 // a raw vertex → its point in the rounded route (a rounded corner: the arc's middle)
};
static RouteWork *rw;

static bool build_graph() {
  int *cnt = ps<int>(MAP_NODES), *fill = ps<int>(MAP_NODES);
  elen = ps<float>(MAP_EDGES);
  if (!cnt || !fill || !elen) return free(cnt), free(fill), false;
  for (int i = 0; i < MAP_EDGES; i++) {
    const MapEdge &e = map_edges[i];
    cnt[e.a]++;
    if (!e.ow) cnt[e.b]++;
    float L = 0;
    const int16_t *p = map_epts + e.off * 2;
    for (int k = 1; k < e.n; k++) {
      const float dx = (p[2 * k] - p[2 * k - 2]) * INV_U, dy = (p[2 * k + 1] - p[2 * k - 1]) * INV_U;
      L += sqrtf(dx * dx + dy * dy);
    }
    elen[i] = L;
  }
  adj_at[0] = 0;
  for (int i = 0; i < MAP_NODES; i++) adj_at[i + 1] = adj_at[i] + cnt[i];
  adj = ps<Adj>(adj_at[MAP_NODES] + 1);
  if (adj)
    for (int i = 0; i < MAP_EDGES; i++) {
      const MapEdge &e = map_edges[i];
      adj[adj_at[e.a] + fill[e.a]++] = {(uint16_t)i, e.b, 1};
      if (!e.ow) adj[adj_at[e.b] + fill[e.b]++] = {(uint16_t)i, e.a, 0};
    }
  free(cnt), free(fill);
  return adj != nullptr;
}
static float nx(int n) { return map_nodes[2 * n] * INV_U; }
static float ny(int n) { return map_nodes[2 * n + 1] * INV_U; }

// ---------- a route: one polyline with distances, the edge of every vertex, the turns ----------
#define GM_MMAX 200
struct Route {
  float *x, *y, *d;
  float *vl;  // the fastest speed at each point: the curve's (√(lateral / curvature)), the cruise's, 0 at the end
  uint16_t *e;
  int n = 0, end = 0, nman = 0;
  float len = 0;
  bool home = false;
  Man man[GM_MMAX];
};
static Route rt;

static __attribute__((optimize("O2"))) int ridx(float s) {
  if (s <= 0) return 0;
  if (s >= rt.len) return rt.n - 2;
  int lo = 0, hi = rt.n - 1;
  while (hi - lo > 1) { const int m = (lo + hi) >> 1; (rt.d[m] <= s ? lo : hi) = m; }
  return lo;
}
static __attribute__((optimize("O2"))) void rat(float s, float &x, float &y) {
  s = s < 0 ? 0 : s > rt.len ? rt.len : s;
  const int i = ridx(s), j = i + 1 < rt.n ? i + 1 : i;
  const float seg = rt.d[j] - rt.d[i], t = seg > 0 ? (s - rt.d[i]) / seg : 0;
  x = rt.x[i] + (rt.x[j] - rt.x[i]) * t, y = rt.y[i] + (rt.y[j] - rt.y[i]) * t;
}
static __attribute__((optimize("O2"))) float rhead(float s) {
  float ax, ay, bx, by;
  rat(s - 6, ax, ay), rat(s + 6, bx, by);
  return atan2f(by - ay, bx - ax);
}

// The drive's numbers — a calm driver in town (comfort limits of passenger cars: longitudinal ±1–2 m/s², lateral
// 2–2.5 m/s², jerk under ~2 m/s³; a 90° corner of 12 m is taken at ~19 km/h)
static const float CRUISE = 40 / 3.6f;  // m/s on every street (40 km/h: the user, 15 Dec 2026 — was 50)
static const float A_LAT = 2.2f;        // the lateral acceleration a curve is taken at, m/s²
static const float A_UP = 1.2f;         // speeding up, m/s²
static const float B_PLAN = 1.4f;       // braking, as planned, m/s² (the controller may use up to B_MAX to keep to it)
static const float B_MAX = 2.5f;
static const float JERK = 1.6f;         // how fast the acceleration changes, m/s³ (no step in it: no jolt)
static const float LOOK = 1.0f;         // the speed aimed for is the plan's this many seconds ahead
static const float KV = 0.9f;           // acceleration per m/s off the plan, 1/s
static const float R_CORNER = 12;       // a corner of the route rounded to this radius, m (less where its streets are short)

// The raw route (RW.t*) → rt: each corner whose turn is over ~3° becomes an arc tangent to both of its streets, points
// ~2 m apart; then the distances, and each point's speed limit by the curvature there (the turn over the mean of the
// two segments around it: an arc's points give 1 / its radius)
static void round_route(RouteWork &RW) {
  const int n0 = rt.n;
  int n = 0;
  auto put = [&](float x, float y, uint16_t e) {
    if (n < GM_RMAX) rt.x[n] = x, rt.y[n] = y, rt.e[n] = e, n++;
  };
  put(RW.tx[0], RW.ty[0], RW.te[0]);
  RW.at[0] = 0;
  for (int i = 1; i < n0 - 1; i++) {
    const float ax = RW.tx[i] - RW.tx[i - 1], ay = RW.ty[i] - RW.ty[i - 1], bx = RW.tx[i + 1] - RW.tx[i], by = RW.ty[i + 1] - RW.ty[i];
    const float L1 = sqrtf(ax * ax + ay * ay), L2 = sqrtf(bx * bx + by * by);
    const float th = L1 > 0.01f && L2 > 0.01f ? atan2f(ax * by - ay * bx, ax * bx + ay * by) : 0;  // + to the right (y down)
    if (fabsf(th) < 0.05f) {
      RW.at[i] = n;
      put(RW.tx[i], RW.ty[i], RW.te[i]);
      continue;
    }
    const float ta = tanf(fabsf(th) / 2), lim = 0.45f * (L1 < L2 ? L1 : L2);
    const float tl = R_CORNER * ta < lim ? R_CORNER * ta : lim, r = tl / ta;  // (the tangent's length, the radius)
    const float ux = ax / L1, uy = ay / L1;
    const float sx = RW.tx[i] - ux * tl, sy = RW.ty[i] - uy * tl;  // where the arc starts
    const float sg = th > 0 ? 1 : -1, cx = sx - uy * r * sg, cy = sy + ux * r * sg;  // its centre: beside, on the turn's side
    const int N = 2 + (int)(fabsf(th) * r / 2);
    const float a0 = atan2f(sy - cy, sx - cx);
    for (int k = 0; k <= N; k++) {
      const float a = a0 + th * k / N;
      if (k == N / 2) RW.at[i] = n;
      put(cx + r * cosf(a), cy + r * sinf(a), k <= N / 2 ? RW.te[i] : RW.te[i + 1]);
    }
  }
  RW.at[n0 - 1] = n;
  put(RW.tx[n0 - 1], RW.ty[n0 - 1], RW.te[n0 - 1]);
  rt.n = n, rt.d[0] = 0;
  for (int i = 1; i < n; i++) {
    const float dx = rt.x[i] - rt.x[i - 1], dy = rt.y[i] - rt.y[i - 1];
    rt.d[i] = rt.d[i - 1] + sqrtf(dx * dx + dy * dy);
  }
  rt.len = rt.d[n - 1];
  // (over a window of ±8 m, by the chords' turn — exact on an arc: a street's own kinks and the small jogs at crossings,
  // a few metres apart, must not read as tight curves)
  for (int i = 0, j = 0, k = 0; i < n; i++) {
    while (j < i && rt.d[i] - rt.d[j + 1] >= 8) j++;
    if (k < i) k = i;
    while (k < n - 1 && rt.d[k] - rt.d[i] < 8) k++;
    float v = CRUISE;
    if (j < i && k > i) {
      const float ax = rt.x[i] - rt.x[j], ay = rt.y[i] - rt.y[j], bx = rt.x[k] - rt.x[i], by = rt.y[k] - rt.y[i];
      const float L = (rt.d[k] - rt.d[j]) / 2;
      const float c = L > 0.01f ? fabsf(atan2f(ax * by - ay * bx, ax * bx + ay * by)) / L : 0;  // curvature, 1/m
      if (c > 1e-4f && sqrtf(A_LAT / c) < v) v = sqrtf(A_LAT / c);
    }
    rt.vl[i] = i == n - 1 ? 0 : v;
  }
}

static bool rt_ext = false;  // the route on the screen was made elsewhere (take_ext, below): the board does not remake it
static bool make_route(int s, int t) {
  RouteWork &RW = *rw;
  rt_ext = false;
  for (int i = 0; i < MAP_NODES; i++) RW.dist[i] = 1e30f, RW.prev[i] = -1, RW.done[i] = 0;
  RW.dist[s] = 0;
  for (;;) {  // (549 nodes: a plain scan for the nearest is fine)
    int u = -1;
    float best = 1e30f;
    for (int i = 0; i < MAP_NODES; i++)
      if (!RW.done[i] && RW.dist[i] < best) best = RW.dist[i], u = i;
    if (u < 0 || u == t) break;
    RW.done[u] = 1;
    for (int k = adj_at[u]; k < adj_at[u + 1]; k++) {
      const Adj &h = adj[k];
      const float nd = best + elen[h.e] * COST[map_edges[h.e].cls];
      if (nd < RW.dist[h.to]) RW.dist[h.to] = nd, RW.prev[h.to] = u, RW.how[h.to] = k;
    }
  }
  if (RW.prev[t] < 0) return false;
  int nh = 0;
  for (int v = t; v != s; v = RW.prev[v]) RW.hops[nh++] = RW.how[v];
  rt.n = 0, rt.nman = 0;
  int nj = 0;
  for (int k = nh - 1; k >= 0; k--) {
    const Adj &h = adj[RW.hops[k]];
    const MapEdge &e = map_edges[h.e];
    const int16_t *p = map_epts + e.off * 2;
    if (rt.n) RW.joints[nj++] = rt.n - 1;
    for (int q = rt.n ? 1 : 0; q < e.n && rt.n < GM_RMAX; q++) {
      const int i = h.fwd ? q : e.n - 1 - q;
      RW.tx[rt.n] = p[2 * i] * INV_U, RW.ty[rt.n] = p[2 * i + 1] * INV_U, RW.te[rt.n] = h.e, rt.n++;
    }
  }
  if (rt.n < 2) return false;
  round_route(RW);
  rt.end = t;
  for (int k = 0; k < nj && rt.nman < GM_MMAX - 1; k++) {
    const int j = RW.at[RW.joints[k]];
    if (j + 1 >= rt.n) continue;
    const float sj = rt.d[j];
    float ax, ay, bx, by, cx, cy;
    rat(sj - 14, ax, ay), rat(sj, bx, by), rat(sj + 14, cx, cy);
    const float a = wrap(atan2f(cy - by, cx - bx) - atan2f(by - ay, bx - ax));
    const uint16_t nin = map_edges[rt.e[j]].name, nout = map_edges[rt.e[j + 1]].name;
    if (fabsf(a) > 0.55f || (nin != nout && fabsf(a) > 0.3f)) rt.man[rt.nman++] = {sj, a, nout, M_TURN};
  }
  rt.man[rt.nman++] = {rt.len, 0, 0, M_ARRIVE};
  return true;
}

// ---------- the drive ----------
static int home_node = 0, *inner, ninner = 0, trips = 0;
static float sim_s = 0, sim_v = 0, sim_t = 0;
static float opt_zoom = 1.6f, opt_speed = 1;
static bool opt_pause = false, want_home = false;
static uint8_t opt_view = 0;  // what the screen follows: 0 — the car, 1 — the GPS (dead reckoning), 2 — its raw fixes

static int nearest_node(float x, float y) {
  int b = 0;
  float bd = 1e30f;
  for (int i = 0; i < MAP_NODES; i++) {
    if (adj_at[i + 1] == adj_at[i]) continue;
    const float d = (nx(i) - x) * (nx(i) - x) + (ny(i) - y) * (ny(i) - y);
    if (d < bd) bd = d, b = i;
  }
  return b;
}
// Only places the car can come back from (20 Dec 2026: one-way ends of the map let it in and not out — on Manhattan the
// demo stood for ever after a few hundred trips): those home leads to and that lead home
static void keep_round_trips() {
  RouteWork &RW = *rw;
  uint8_t *in = RW.done;  // bit 0 — home leads there, bit 1 — it leads home
  memset(in, 0, MAP_NODES), in[home_node] = 3;
  for (bool more = true; more;) {
    more = false;
    for (int u = 0; u < MAP_NODES; u++)
      for (int k = adj_at[u]; k < adj_at[u + 1]; k++) {
        const int w = adj[k].to;
        if ((in[u] & 1) && !(in[w] & 1)) in[w] |= 1, more = true;
        if ((in[w] & 2) && !(in[u] & 2)) in[u] |= 2, more = true;
      }
  }
  int n = 0;
  for (int i = 0; i < ninner; i++) n += in[inner[i]] == 3;
  if (n < 2) return;  // (home itself is cut off: as they were)
  n = 0;
  for (int i = 0; i < ninner; i++)
    if (in[inner[i]] == 3) inner[n++] = inner[i];
  ninner = n;
}
static void next_route(int from) {
  const bool go_home = want_home || (trips % 3 == 2 && from != home_node);
  want_home = false;
  for (int k = 0; k < 80; k++) {
    const int t = go_home && k < 5 ? home_node : inner[xr() % ninner];
    if (t == from) continue;
    if (!go_home || k >= 5) {
      const float dx = nx(t) - nx(from), dy = ny(t) - ny(from);
      if (dx * dx + dy * dy < 700.0f * 700.0f) continue;
    }
    if (make_route(from, t) && rt.len > 300) {
      rt.home = t == home_node, trips++, sim_s = 0;
      return;
    }
  }
  if (from != home_node) LOG("gmap: no way on from here — from home again\n"), next_route(home_node);
}
// The fastest speed at s from which every limit ahead (within braking reach) is met braking at B_PLAN
static float plan_v(float s) {
  float v2 = CRUISE * CRUISE;
  for (int i = ridx(sim_s); i < rt.n; i++) {
    const float d = rt.d[i] - s;
    if (d > 130) break;
    const float q = rt.vl[i] * rt.vl[i] + 2 * B_PLAN * (d > 0 ? d : 0);
    if (q < v2) v2 = q;
  }
  return sqrtf(v2);
}
static float sim_a = 0;
struct Gps { float t_next, fx, fy, fv, fh, tf, s_fix, s_disp; bool reset; } gps = {0, 0, 0, 0, 0, 0, 0, 0, true};
static void step_sim(float dt) {
  if (dt <= 0) return;
  const float ahead = sim_s + sim_v * LOOK;
  float vt = plan_v(ahead < rt.len ? ahead : rt.len);
  if (vt < 0.8f) vt = 0.8f;  // (rolled into the finish, not stopped short of it: the next route starts there)
  float ac = KV * (vt - sim_v);
  ac = ac > A_UP ? A_UP : ac < -B_MAX ? -B_MAX : ac;
  const float da = ac - sim_a, dj = JERK * dt;
  sim_a += da > dj ? dj : da < -dj ? -dj : da;
  sim_v += sim_a * dt;
  if (sim_v < 0) sim_v = 0, sim_a = sim_a < 0 ? 0 : sim_a;
  sim_s += sim_v * dt, sim_t += dt;
  if (sim_t > 36000) sim_t -= 36000, gps.t_next -= 36000, gps.tf -= 36000;  // (a float: in a day and a half it would stand still)
}

// The GPS as the LC76G gives it: a fix a second (~2.6 m noise), speed and course from the module
static float project(float x, float y, float s0, float win) {
  float best = 1e30f, bs = s0;
  const int i0 = ridx(s0 - win), i1 = ridx(s0 + win) + 1;
  for (int i = i0; i < i1 && i < rt.n - 1; i++) {
    const float ax = rt.x[i], ay = rt.y[i], dx = rt.x[i + 1] - ax, dy = rt.y[i + 1] - ay;
    const float L2 = dx * dx + dy * dy;
    if (L2 <= 0) continue;
    float t = ((x - ax) * dx + (y - ay) * dy) / L2;
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    const float px = ax + dx * t - x, py = ay + dy * t - y, d = px * px + py * py;
    if (d < best) best = d, bs = rt.d[i] + (rt.d[i + 1] - rt.d[i]) * t;
  }
  return bs;
}
static void step_gps(float dt) {
  if (gps.reset) {
    gps.s_disp = gps.s_fix = sim_s, gps.t_next = sim_t, gps.reset = false;
    rat(sim_s, gps.fx, gps.fy), gps.fh = rhead(sim_s), gps.fv = 0, gps.tf = sim_t;
  }
  if (sim_t >= gps.t_next) {
    gps.t_next += 1;
    float x, y;
    rat(sim_s, x, y);
    gps.fx = x + gauss() * 2.6f, gps.fy = y + gauss() * 2.6f;
    gps.fv = sim_v * (1 + gauss() * 0.03f);
    if (sim_v > 1) gps.fh = rhead(sim_s) + gauss() * 0.04f;
    gps.tf = sim_t;
    gps.s_fix = project(gps.fx, gps.fy, gps.s_disp, 80);
  }
  // map-matched dead reckoning: on at the fix's speed, pulled softly toward where the fix says we are now
  const float target = gps.s_fix + gps.fv * (sim_t - gps.tf);
  const float k = dt * 1.8f < 1 ? dt * 1.8f : 1;
  gps.s_disp += gps.fv * dt + (target - gps.s_disp) * k;
  gps.s_disp = gps.s_disp < 0 ? 0 : gps.s_disp > rt.len ? rt.len : gps.s_disp;
}

// ---------- the phone: its position and the destination (navlink.h, 15 Dec 2026) ----------
// The user: "type McDonald's on the phone, it lists the nearest, I tap one and the route goes to the device". The phone
// (the PopkaWatch app's Map screen) searches with Apple's maps and sends the place picked and then its own GPS once a
// second; the route is made here, on the board's own road graph — the green line lies on the roads it draws. Written by
// the Bluetooth task (navlink.h) under nav_mux, taken by the frame:
// - no destination: the demo as before (random trips from home);
// - a destination, "drive": the car drives there by itself from where the phone is (or the car is) and parks — the
//   demo at the desk;
// - a destination, live: the screen follows the phone's fixes along the route (map-matched dead reckoning, as `gmap
//   gps` did with the simulated ones); off the route for two fixes — a new route from there.
// What the phone is told back (nav_out): the map's centre and size (so it can say "outside the watch's map" itself), the
// state, the route's length and what is left.
struct NavIn {
  uint32_t pos_seq, dest_seq;
  double lat, lon;
  float acc, spd, crs;  // m, m/s (−1 — not known), radians from north clockwise (−1 — not known)
  double dlat, dlon;
  uint16_t did;
  uint8_t dflags;  // bit 0 — the car drives there by itself; bit 1 — home (the place is the map's home, not dlat/dlon)
  bool stop;       // the car stops where it is
};
enum { NV_DEMO = 0, NV_DRIVE = 1, NV_LIVE = 2 };
// The demo for now (15 Dec 2026, the user: "by default the device is a point where I stand at home (the map's
// own home, MAP_HOME); the route is made from it; a Home button; the route picked — it drives there by itself at 40"):
// the car starts parked at home (MAP_HOME_X/Y), each place drives it there from where it stands (NV_DRIVE, parked at
// the end), Home drives it home, Stop parks it where it is. The random trips — `gmap demo`; the phone's own GPS (NV_LIVE)
// stays for later.
// the state the phone is told: 0 — parked, 1 — on the route, 2 — the place is off the map, 3 — no road there,
// 4 — arrived, 5 — the phone is off the map, 6 — waiting for the phone's position
struct NavOut { uint8_t state; uint16_t did, len, left; float cx, cy; uint8_t live, tiles; double clat, clon; };  // (cx, cy: the car, m — clat, clon: in degrees; live: the phone's GPS leads; tiles: the map comes from the phone)
static NavIn nav_in;
static NavOut nav_out;
static portMUX_TYPE nav_mux = portMUX_INITIALIZER_UNLOCKED;
static volatile uint32_t nav_seen_ms;  // the map last laid out (navlink.h: the phone's link stands while it is shown)
static uint8_t nv_mode = NV_DEMO;
static uint16_t nv_did;
static int nv_dnode = -1;
static float nv_t = 0;               // the live mode's own clock (s)
static uint32_t nv_pos_seq, nv_dest_seq;
static bool nv_fix = false, nv_arrived = false;
static float nv_fx, nv_fy, nv_fv, nv_fh, nv_ft, nv_reroute_t = -100;
// (a route just taken: not yet ridden along — nv_settled; nv_fresh: routes in a row he never rode along)
static bool nv_settled = true;
static float nv_taken_t = -100;
static int nv_fresh = 0;
static uint32_t nv_fix_ms;
static int nv_off = 0;
static bool nv_free = false;         // the phone's GPS with no place: the car rides where the fixes are
static float fr_x, fr_y, fr_h;       // … where it is shown (m; the map's angle)
static uint16_t fr_edge;             // … and the street it is on (its name)
// (the tiles: the fix held on the road under it — tl_snap; sn_due: a fix waits to be looked up)
static bool sn_due = false, sn_on = false;
static float sn_x, sn_y, sn_rx, sn_ry, nv_facc = 10;
static uint16_t sn_keep = 0;
static uint32_t sn_n = 0, sn_miss = 0;

#ifdef MAP_LAT0
static void ll_xy(double lat, double lon, float &x, float &y) {  // as build.py: metres from the map's centre
  x = (float)((lon - MAP_LON0) * 111320.0 * cos(MAP_LAT0 * 0.017453292519943295));
  y = (float)(-(lat - MAP_LAT0) * 110540.0);
}
#endif
static void w_ll_xy(double lat, double lon, float &x, float &y) {  // … or the tiles' world
#if GM_TILES
  if (tl_on) return tl_ll_xy(lat, lon, x, y);
#endif
#ifdef MAP_LAT0
  ll_xy(lat, lon, x, y);
#endif
}
static void w_xy_ll(float x, float y, double &lat, double &lon) {
#if GM_TILES
  if (tl_on) return tl_xy_ll(x, y, lat, lon);
#endif
#ifdef MAP_LAT0
  lat = MAP_LAT0 - y / 110540.0, lon = MAP_LON0 + x / (111320.0 * cos(MAP_LAT0 * 0.017453292519943295));
#endif
}
// (the tiles: a route's point holds no edge — the street is asked of the tiles where the rider is)
static inline uint16_t e_name(uint16_t e) { return tl_on ? 0 : map_edges[e].name; }
static bool on_map(float x, float y) {
  if (tl_on) return true;  // (the map comes to wherever he is)
  const float h = MAP_HALF * INV_U - 30;
  return fabsf(x) < h && fabsf(y) < h;
}
static void nav_tell(uint8_t st) {
  portENTER_CRITICAL(&nav_mux);
  nav_out.state = st, nav_out.did = nv_did;
  nav_out.len = (uint16_t)(rt.len < 65535 ? rt.len : 65535);
  const float s = nv_mode == NV_LIVE ? gps.s_disp : sim_s, left = rt.len - s;
  nav_out.left = (uint16_t)(left < 0 ? 0 : left < 65535 ? left : 65535);
  nav_out.live = gps_on, nav_out.tiles = tl_on;
  rat(s, nav_out.cx, nav_out.cy);
  const float cx = nav_out.cx, cy = nav_out.cy;
  portEXIT_CRITICAL(&nav_mux);
  double la = 0, lo = 0;  // (doubles: not inside the critical section)
  w_xy_ll(cx, cy, la, lo);
  portENTER_CRITICAL(&nav_mux);
  nav_out.clat = la, nav_out.clon = lo;
  portEXIT_CRITICAL(&nav_mux);
}
static uint8_t nv_out_state() {
  portENTER_CRITICAL(&nav_mux);
  const uint8_t s = nav_out.state;
  portEXIT_CRITICAL(&nav_mux);
  return s;
}
// Parked: a route of half a metre where the car stands (rt is never empty: the HUD, the camera read it), facing h
static void park(float x, float y, float h, uint16_t edge) {
  rt.n = 2, rt.nman = 0, rt.home = true, rt.len = 0.5f;
  rt.x[0] = x, rt.y[0] = y, rt.x[1] = x + cosf(h) * 0.5f, rt.y[1] = y + sinf(h) * 0.5f;
  rt.d[0] = 0, rt.d[1] = 0.5f, rt.vl[0] = rt.vl[1] = 0, rt.e[0] = rt.e[1] = edge;
  sim_s = 0, sim_v = sim_a = 0, nv_arrived = true, nv_mode = NV_DRIVE, nv_free = false;
  gps.reset = true;
}
static void park_home() {  // at home's node, facing along its first street
  const int n = home_node;
  rt.end = n;
  float h = -PI_F / 2;
  uint16_t edge = 0;
  if (adj_at[n + 1] > adj_at[n]) {
    const Adj &a = adj[adj_at[n]];
    const MapEdge &e = map_edges[a.e];
    const int16_t *p = map_epts + e.off * 2;
    const int i = a.fwd ? 1 : e.n - 2;  // (the street's next point from the node)
    h = atan2f(p[2 * i + 1] * INV_U - ny(n), p[2 * i] * INV_U - nx(n)), edge = a.e;
  }
  park(nx(n), ny(n), h, edge);
}
static void park_here() {  // where the car is now, as it faces
  float x, y;
  rat(sim_s, x, y);
  const float h = rhead(sim_s);
  const uint16_t edge = rt.e[ridx(sim_s)];
  const int end = nearest_node(x, y);
  park(x, y, h, edge);
  rt.end = end;
}
// The phone's GPS with no place: the half-metre route (as parked) goes where the car is shown — every frame
static uint16_t edge_by(float x, float y) {
  if (tl_on) return 0;
  const int n = nearest_node(x, y);
  return adj_at[n + 1] > adj_at[n] ? adj[adj_at[n]].e : 0;
}
static void free_stub() {
  rt.n = 2, rt.nman = 0, rt.home = true, rt.len = 0.5f;
  rt.x[0] = fr_x, rt.y[0] = fr_y, rt.x[1] = fr_x + cosf(fr_h) * 0.5f, rt.y[1] = fr_y + sinf(fr_h) * 0.5f;
  rt.d[0] = 0, rt.d[1] = 0.5f, rt.vl[0] = rt.vl[1] = 0, rt.e[0] = rt.e[1] = fr_edge;
  gps.s_disp = gps.s_fix = 0;
}
// (glide — off a route: the arrow leaves the line from where it is and step_free draws it to the fix, no jump)
static void free_begin(bool glide = false) {  // from where the car is shown now (a fresh fix: from there)
  const float s = nv_mode == NV_LIVE ? gps.s_disp : sim_s;
  rat(s, fr_x, fr_y), fr_h = rhead(s);
  if (!glide && nv_fix && halo_ms() - nv_fix_ms < 5000) fr_x = nv_fx, fr_y = nv_fy;
  fr_edge = edge_by(fr_x, fr_y), rt.end = nearest_node(fr_x, fr_y);
  nv_mode = NV_LIVE, nv_free = true, nv_arrived = true, nv_off = 0, sim_s = sim_v = sim_a = 0, gps.fv = 0, gps.reset = false;
  free_stub();
}
// A route to the destination from (x, y): false — no road leads there
static bool nav_route(float x, float y) {
  const int s = nearest_node(x, y);
  if (s == nv_dnode) return false;
  if (!make_route(s, nv_dnode)) return false;
  rt.home = false;
  sim_s = sim_v = sim_a = 0, nv_arrived = false;
  gps.s_disp = gps.s_fix = 0, gps.reset = false, gps.fv = 0;
  return true;
}
// ---------- a route made elsewhere (21 Dec 2026) ----------
// The user: "the agent makes the route itself — a bicycle's, by the rules, on bike lanes — and sends it ready; the
// device only shows it". The board's own routes are a car's (COST: the bigger the street, the cheaper; no cycleways in
// the map at all), so the line comes whole: the commands `gmap rb <id> <lat> <lon> [flags]` (begin: the first point,
// degrees; flags as a place's — bit 0 the car drives it itself, bit 1 it leads home), `gmap rp <dlat> <dlon> …` (the next
// points: steps from the one before, degrees × 10⁶ — a command line holds 191 characters, ~14 points), `gmap rm <i> …`
// (the points where the route's maker says a turn is; none — every corner is looked at), `gmap re <n>` (end: n — how many
// points were sent; another number here — a line was lost, the route is dropped). `gmap where` — the map's centre and
// half its side, where the car is, the state: what the maker starts from. The street under each piece of the line is
// the map's nearest one along it (the HUD's street, a turn's name); a bike path beside an avenue reads as the avenue.
// Off the route in the live mode: the board says so and makes none of its own — the maker's business.
#ifdef MAP_LAT0
#define GM_XMAX 2000
struct ExtRoute {
  float x[GM_XMAX], y[GM_XMAX];
  uint16_t e[GM_XMAX], turn[GM_MMAX];
  int n, nturn;
  double lat, lon;  // the last point (the steps add to it)
  uint16_t id;
  uint8_t flags;
  bool open;
};
static ExtRoute *ex;  // (PSRAM; written by the command, read by the frame — under nav_mux)
static volatile uint32_t ext_seq;
static uint32_t nv_ext_seq;

// The map's street a piece of the route (a → b) lies on: the nearest, and one that runs along it rather than across
static uint16_t street_of(float ax, float ay, float bx, float by) {
  const float mx = (ax + bx) / 2, my = (ay + by) / 2;
  float ux = bx - ax, uy = by - ay;
  const float ul = sqrtf(ux * ux + uy * uy);
  if (ul > 0.01f) ux /= ul, uy /= ul;
  float best = 1e30f;
  int be = 0;
  for (int i = 0; i < MAP_EDGES; i++) {
    const MapEdge &e = map_edges[i];
    if (mx < e.x0 * INV_U - 60 || mx > e.x1 * INV_U + 60 || my < e.y0 * INV_U - 60 || my > e.y1 * INV_U + 60) continue;
    const int16_t *p = map_epts + e.off * 2;
    for (int k = 1; k < e.n; k++) {
      const float px = p[2 * k - 2] * INV_U, py = p[2 * k - 1] * INV_U, dx = p[2 * k] * INV_U - px, dy = p[2 * k + 1] * INV_U - py;
      const float L2 = dx * dx + dy * dy;
      if (L2 <= 0) continue;
      float t = ((mx - px) * dx + (my - py) * dy) / L2;
      t = t < 0 ? 0 : t > 1 ? 1 : t;
      const float qx = px + dx * t - mx, qy = py + dy * t - my;
      const float along = ul > 0.01f ? fabsf(ux * dx + uy * dy) / sqrtf(L2) : 1;
      const float c = sqrtf(qx * qx + qy * qy) + 14 * (1 - along);  // (across: as 14 m further)
      if (c < best) best = c, be = i;
    }
  }
  return (uint16_t)be;
}
// The frame takes a route the command finished
static void take_ext() {
  RouteWork &RW = *rw;
  portENTER_CRITICAL(&nav_mux);
  const int n = ex->n, nt = ex->nturn;
  const uint8_t fl = ex->flags;
  const uint16_t id = ex->id;
  for (int i = 0; i < n; i++) RW.tx[i] = ex->x[i], RW.ty[i] = ex->y[i], RW.te[i] = ex->e[i];
  for (int k = 0; k < nt; k++) RW.joints[k] = ex->turn[k];
  portEXIT_CRITICAL(&nav_mux);
  if (n < 2) return;
  nv_did = id;
  if (!on_map(RW.tx[0], RW.ty[0]) || !on_map(RW.tx[n - 1], RW.ty[n - 1]))
    return LOG("gmap route: its %s is off the map\n", on_map(RW.tx[0], RW.ty[0]) ? "end" : "start"), nav_tell(2);
  const float ex_x = RW.tx[n - 1], ex_y = RW.ty[n - 1];
  rt.n = n;
  round_route(RW);
  rt.end = nearest_node(ex_x, ex_y), rt.nman = 0;
  float last = -100;
  for (int k = 0; k < (nt ? nt : n - 2) && rt.nman < GM_MMAX - 1; k++) {
    const int i = nt ? RW.joints[k] : k + 1;
    if (i < 1 || i >= n - 1) continue;
    const int j = RW.at[i];
    if (j + 1 >= rt.n) continue;
    const float sj = rt.d[j];
    if (sj - last < 15 || rt.len - sj < 8) continue;  // (one corner drawn with two points: one turn)
    float ax, ay, bx, by, cx, cy;
    rat(sj - 14, ax, ay), rat(sj, bx, by), rat(sj + 14, cx, cy);
    const float a = wrap(atan2f(cy - by, cx - bx) - atan2f(by - ay, bx - ax));
    const uint16_t nin = e_name(rt.e[j]), nout = e_name(rt.e[j + 1]);
    if (fabsf(a) > 0.55f || ((nin != nout || (tl_on && nt)) && fabsf(a) > 0.3f)) rt.man[rt.nman++] = {sj, a, nout, M_TURN}, last = sj;
  }
  rt.man[rt.nman++] = {rt.len, 0, 0, M_ARRIVE};
  rt.home = fl & 2, rt_ext = true;
  sim_s = sim_v = sim_a = 0, nv_arrived = false;
  gps.s_disp = gps.s_fix = 0, gps.reset = false, gps.fv = 0;
  nv_mode = fl & 1 ? NV_DRIVE : NV_LIVE, nv_off = 0, nv_dnode = rt.end, nv_free = false;
  LOG("gmap route: taken — %d points, %.0f m, %d turns, %s\n", n, rt.len, rt.nman - 1, fl & 1 ? "the car drives it" : "following the position");
  nv_settled = false, nv_taken_t = nv_t;
  nav_tell(1);
}
// The same from the phone, whole (navlink.h PL_MAP 'R' — a bicycle's route by Apple's maps): [lat i32, lon i32: degrees
// × 10⁷] [points u16] [turns u16] then points − 1 steps (dlat i16, dlon i16: degrees × 10⁶) and the turns' points (u16)
static void ext_blob(const uint8_t *d, int len, uint16_t id, uint8_t flags) {
  if (!ex || len < 12) return;
  auto i32 = [&](int at) { return (int32_t)(d[at] | d[at + 1] << 8 | d[at + 2] << 16 | (uint32_t)d[at + 3] << 24); };
  auto u16 = [&](int at) { return (uint16_t)(d[at] | d[at + 1] << 8); };
  const int n = u16(8), nt = u16(10);
  if (n < 2 || n > GM_XMAX || len < 12 + (n - 1) * 4 + nt * 2) return (void)LOG("gmap route: the phone's — bad (%d points, %d bytes)\n", n, len);
  portENTER_CRITICAL(&nav_mux);
  double la = i32(0) * 1e-7, lo = i32(4) * 1e-7;
  ex->n = n, ex->nturn = 0, ex->id = id, ex->flags = flags, ex->open = false;
  for (int i = 0; i < n; i++) {
    if (i) la += (int16_t)u16(12 + (i - 1) * 4) * 1e-6, lo += (int16_t)u16(14 + (i - 1) * 4) * 1e-6;
    w_ll_xy(la, lo, ex->x[i], ex->y[i]);
    ex->e[i] = 0;
  }
  ex->lat = la, ex->lon = lo;
  for (int k = 0; k < nt && k < GM_MMAX; k++) ex->turn[ex->nturn++] = u16(12 + (n - 1) * 4 + k * 2);
  ext_seq++;
  portEXIT_CRITICAL(&nav_mux);
}
// The commands (gmap rb | rp | rm | re | where): w — the word, a — the whole line
static bool ext_command(const char *w, const char *a) {
  if (!ex) return false;
  if (!strcmp(w, "rb")) {
    unsigned id = 0, f = 0;
    double la = 0, lo = 0;
    if (sscanf(a, "%*s %u %lf %lf %u", &id, &la, &lo, &f) < 3) return true;
    portENTER_CRITICAL(&nav_mux);
    ex->n = 1, ex->nturn = 0, ex->id = (uint16_t)id, ex->flags = (uint8_t)f, ex->lat = la, ex->lon = lo, ex->open = true;
    w_ll_xy(la, lo, ex->x[0], ex->y[0]);
    portEXIT_CRITICAL(&nav_mux);
  } else if (!strcmp(w, "rp") || !strcmp(w, "rm")) {
    if (!ex->open) return true;
    char *q = (char *)a + 2;
    portENTER_CRITICAL(&nav_mux);
    for (;;) {
      char *r;
      const long u = strtol(q, &r, 10);
      if (r == q) break;
      q = r;
      if (w[1] == 'm') {
        if (ex->nturn < GM_MMAX) ex->turn[ex->nturn++] = (uint16_t)u;
        continue;
      }
      const long v = strtol(q, &r, 10);
      if (r == q) break;
      q = r;
      if (ex->n >= GM_XMAX) continue;
      ex->lat += u * 1e-6, ex->lon += v * 1e-6;
      w_ll_xy(ex->lat, ex->lon, ex->x[ex->n], ex->y[ex->n]);
      ex->n++;
    }
    portEXIT_CRITICAL(&nav_mux);
  } else if (!strcmp(w, "re")) {
    int n = 0;
    sscanf(a, "%*s %d", &n);
    if (!ex->open) return true;
    ex->open = false;
    if (n != ex->n || n < 2) return LOG("gmap route: dropped — %d points here, %d sent\n", ex->n, n), true;
    for (int i = 1; i < n; i++) ex->e[i] = tl_on ? 0 : street_of(ex->x[i - 1], ex->y[i - 1], ex->x[i], ex->y[i]);
    ex->e[0] = ex->e[1];
    ext_seq++;
  } else if (!strcmp(w, "where")) {
    float x, y;
    rat(nv_mode == NV_LIVE ? gps.s_disp : sim_s, x, y);
    double cla, clo;
    w_xy_ll(x, y, cla, clo);
    LOG("gmap where: map %.6f %.6f half %d m; car %.6f %.6f; %s, state %u, left %.0f m\n", (double)MAP_LAT0, (double)MAP_LON0,
        (int)(MAP_HALF * INV_U), cla, clo,
        nv_mode == NV_LIVE ? "live" : nv_mode == NV_DRIVE ? "drive" : "demo", nv_out_state(),
        rt.len - (nv_mode == NV_LIVE ? gps.s_disp : sim_s));
  } else return false;
  return true;
}
#endif

// ---------- the measured ride (22 Dec 2026): `gmap ride <seconds> <theme> <zoom> <seed> [speed] [from, m]` ----------
// The same trip from home each time — the seed picks it —, begun once the pictures are whole; the finger's taps and the
// phone wait meanwhile. `gmap` after "ride: over" — what it took; `gmap ride 0` (or 20 s) — everything as it was. The frames
// by the real clock: shown twice (a gap over 25 ms), the longest gaps and where on the trip they were
static struct {
  volatile uint8_t st;  // 0 — none, 1 — asked, 2 — the pictures are being drawn, 3 — riding, 4 — over
  volatile bool stop;
  float sec, zoom, speed, from;
  int theme, seed;
  bool demo, roam, gps;
  uint8_t was_theme;
  float was_zoom, was_speed;
  uint32_t t0, last, n[2], twice[2], more[2], sum[2], gap[6];
  float gap_s[6];
} rb = {};
static void ride_step();
static void ride_count(bool turning);
static void nav_poll() {
  if (rb.st) return;  // (measuring: the phone waits)
#ifdef MAP_LAT0
  if (ex && ext_seq != nv_ext_seq) nv_ext_seq = ext_seq, take_ext();
  NavIn in;
  portENTER_CRITICAL(&nav_mux);
  in = nav_in, nav_in.stop = false;
  portEXIT_CRITICAL(&nav_mux);
  if (in.pos_seq != nv_pos_seq) {  // a new fix
    nv_pos_seq = in.pos_seq;
#if GM_TILES
    if (tl_on) tl_far_fix(in.lat, in.lon);  // (another city: the world anew there)
#endif
    w_ll_xy(in.lat, in.lon, nv_fx, nv_fy);
    nv_fix = on_map(nv_fx, nv_fy), nv_fix_ms = halo_ms(), nv_ft = nv_t;
    nv_fv = in.spd >= 0 ? in.spd : 0, nv_facc = in.acc, sn_due = tl_on;
    if (in.crs >= 0) nv_fh = in.crs - PI_F / 2;  // (north-clockwise → the map's angle: x east, y south)
    if (nv_mode == NV_LIVE && nv_free) {  // (no place: the car rides where the fix is — step_free)
      if (nv_fix) {
        fr_edge = edge_by(nv_fx, nv_fy);
        const uint8_t st = nv_out_state();
        if (st == 0 || st == 5) nav_tell(0);
        if (st == 7 && nv_t - nv_reroute_t > 30) nav_tell(0);  // (nobody sent a new route: just riding)
      }
    } else if (nv_mode == NV_LIVE && nv_fix) {
      if (!rt.n || nv_out_state() == 6) {  // (the first fix: the route starts here)
        if (nav_route(nv_fx, nv_fy)) nav_tell(1);
        else {
          if (gps_on) free_begin();
          nav_tell(3);
        }
      } else {
        gps.s_fix = project(nv_fx, nv_fy, gps.s_disp, 120);
        float rx, ry;
        rat(gps.s_fix, rx, ry);
        const float off = sqrtf((rx - nv_fx) * (rx - nv_fx) + (ry - nv_fy) * (ry - nv_fy));
        // Off the route (21 Dec 2026, the user: "I turned earlier than the route says — notice it, and once it is sure
        // I ride another way, make the route anew through the way I chose"). A fix counts against the route when it is
        // - far: over 30 m and over 1.5 of its own accuracy from the line (a poor fix is not believed), or
        // - another way: over 14 m from the line, moving (> 2 m/s), and the course over 50° off the route's there —
        //   a side street taken is seen in the first seconds, long before it is 30 m away.
        // Three such fixes in a row (3 s; a GPS jump is one or two), or two over 80 m; one fix on the line — from zero
        float turn = 0;
        if (in.crs >= 0 && nv_fv > 2) turn = fabsf(wrap(nv_fh - rhead(gps.s_fix)));
        // The first ride (22 Dec 2026, its log): 12 new routes in 4.5 minutes, some 8 s after the one before — the fixes
        // were ±14 m, right at the threshold, and a route made anew starts beside him or the other way. So: "another
        // way" needs 18 m and 1.2 of the accuracy; a new route is first given time to be ridden along (20 s, 40, 60
        // when he never rode along the ones before — he goes his own way; far off still counts at once); 10 s apart
        if (!nv_settled && off < (in.acc > 12 ? in.acc : 12) && (turn < 0.6f || nv_fv <= 2)) nv_settled = true, nv_fresh = 0;
        const float grace = nv_fresh >= 2 ? 60 : nv_fresh == 1 ? 40 : 20;
        const bool far = off > 30 && off > 1.5f * in.acc;
        const bool away = off > 18 && off > 1.2f * in.acc && turn > 0.87f && (nv_settled || nv_t - nv_taken_t > grace);
        nv_off = far || away ? nv_off + 1 : 0;
        if ((nv_off >= 3 || (nv_off >= 2 && off > 80 && in.acc < 40)) && nv_t - nv_reroute_t > 10) {  // off the route: a new one from here
          nv_off = 0, nv_reroute_t = nv_t;
          if (!nv_settled) nv_fresh++;
          if (rt_ext) {  // (the agent's or the phone's route: a new one is its maker's — the phone is told)
            LOG("gmap: off the route by %.0f m, the course %.0f° off it\n", off, turn * 57.3f);
            // (the phone's map: the arrow leaves the old line at once and rides where he is — on the road under him;
            // the phone is told and sends a route from here, the way he goes)
            if (tl_on) {
              const float keep_v = gps.fv;
              free_begin(true), gps.fv = keep_v, nav_tell(7);
            }
          }
          else {
            LOG("gmap: off the route by %.0f m — a new route\n", off);
            if (nav_route(nv_fx, nv_fy)) gps.s_fix = project(nv_fx, nv_fy, 0, 120);
          }
        }
      }
    }
    if (nv_mode == NV_LIVE && !nv_fix) nav_tell(5);
  }
  if (in.dest_seq != nv_dest_seq || in.stop) {
    nv_dest_seq = in.dest_seq;
    if (in.stop) {
      LOG("gmap: stopped — parked where it is\n");
      nv_did = 0;
      if (gps_on) free_begin();  // (the phone's GPS: the car stays with the phone)
      else park_here();
      nav_tell(0);
      return;
    }
    if (tl_on) return (void)LOG("gmap: a place — with the phone's map its route is the phone's to make\n");
    float dx, dy;
    const bool home = in.dflags & 2;
    if (home) dx = nx(home_node), dy = ny(home_node);
    else ll_xy(in.dlat, in.dlon, dx, dy);
    nv_did = in.did;
    if (!on_map(dx, dy)) return LOG("gmap: the place is off the map (%.0f, %.0f m)\n", dx, dy), nav_tell(2);
    nv_dnode = nearest_node(dx, dy);
    const bool drive = (in.dflags & 1) && !gps_on, fresh = nv_fix && halo_ms() - nv_fix_ms < 5000;  // (the phone's GPS on: never by itself)
    float sx, sy;  // (the car drives from where it stands; the phone's GPS only in the live mode)
    if (fresh && !drive) sx = nv_fx, sy = nv_fy;
    else rat(nv_mode == NV_LIVE ? gps.s_disp : sim_s, sx, sy);
    if (!drive && fresh && nearest_node(sx, sy) == nv_dnode) return LOG("gmap: already there\n"), nav_tell(4);
    if (drive && nearest_node(sx, sy) == nv_dnode) {  // (there already)
      LOG("gmap: already there\n");
      if (home) park_home();
      return nav_tell(4);
    }
    if (drive && !nav_route(sx, sy)) return LOG("gmap: no road to the place\n"), nav_tell(3);  // (it goes on as it was going)
    nv_mode = drive ? NV_DRIVE : NV_LIVE, nv_off = 0, nv_free = false;
    if (!drive && !fresh) {  // (live, and no fix yet: the route from the first one)
      LOG("gmap: a destination — waiting for the phone's position\n");
      return nav_tell(6);
    }
    if (!drive && !nav_route(sx, sy)) {
      LOG("gmap: no road to the place\n");
      if (gps_on) free_begin();
      return nav_tell(3);
    }
    rt.home = home;  // (home: its own mark on the rim, no flag)
    LOG("gmap: a route to the phone's place — %.0f m, %s\n", rt.len, drive ? "the car drives it" : "following the phone");
    nav_tell(1);
  }
#endif
}
// The live mode a frame: on along the route at the fix's speed, pulled softly toward where the last fix says we are
static void step_free(float dt) {  // no place: toward where the last fix says we are by now (no further than 2 s of it)
  const float age = nv_t - nv_ft, run = age < 2 ? age : 2, k = dt * 1.8f < 1 ? dt * 1.8f : 1;
  const bool moving = nv_fix && age < 3 && nv_fv > 1.0f;  // (standing: the fix wanders and its course is noise)
  const float v = moving ? nv_fv : 0;
#if GM_TILES
  if (sn_due && tl_on && nv_fix) {  // (a new fix: the road under it — asked till the tiles are free)
    const float reach = nv_facc > 30 ? 35 : 22;
    const int r = tl_snap(nv_fx, nv_fy, moving ? cosf(nv_fh) : 0, moving ? sinf(nv_fh) : 0, reach, sn_keep, sn_x, sn_y, sn_rx, sn_ry);
    if (r >= 0) sn_due = false, sn_on = r == 1, sn_n++, sn_miss += r == 0;
  }
  if (!tl_on) sn_on = false;
#endif
  if (nv_fix) {
    // (on a road: from the point on it, along it; the map's angle is the road's)
    const float bx = sn_on ? sn_x : nv_fx, by = sn_on ? sn_y : nv_fy;
    const float hx = sn_on && moving ? sn_rx : cosf(nv_fh), hy = sn_on && moving ? sn_ry : sinf(nv_fh);
    const float tx = bx + hx * v * run, ty = by + hy * v * run;
    const float dx = tx - fr_x, dy = ty - fr_y;
    if (dx * dx + dy * dy > 300 * 300) fr_x = tx, fr_y = ty;  // (the first fix, or far from the last: there at once)
    else if (moving || dx * dx + dy * dy > 12 * 12) fr_x += dx * k, fr_y += dy * k;  // (standing: no creeping about)
    if (moving) fr_h = wrap(fr_h + wrap((sn_on ? atan2f(sn_ry, sn_rx) : nv_fh) - fr_h) * k);
  }
  gps.fv += (v - gps.fv) * k;
  free_stub();
}
static void step_live(float dt) {
  nv_t += dt;
  if (nv_t > 36000) nv_t -= 36000, nv_ft -= 36000, nv_reroute_t -= 36000, nv_taken_t -= 36000;
  if (nv_free) return step_free(dt);
  if (!rt.n || nv_out_state() == 6) return;
  const float age = nv_t - nv_ft, run = age < 2 ? age : 2;  // (an old fix: no further than 2 s of it)
  const float v = age < 2 ? nv_fv : 0;
  const float target = gps.s_fix + nv_fv * run;
  const float k = dt * 1.8f < 1 ? dt * 1.8f : 1;
  gps.s_disp += v * dt + (target - gps.s_disp) * k;
  gps.s_disp = gps.s_disp < 0 ? 0 : gps.s_disp > rt.len ? rt.len : gps.s_disp;
  gps.fv = gps.fv + (v - gps.fv) * k;
  if (!nv_arrived && gps.s_fix > rt.len - 15) nv_arrived = true, LOG("gmap: arrived\n");
}

// ---------- the buildings copied to PSRAM: read for every piece of a picture, flash would miss its cache ----------
static MapPoly *bld;
static int16_t *bld_pts;

// ---------- a grid over the buildings (64 m cells): a piece looks only at the cells it sees ----------
#define GM_GCELL 256
#define GM_GN ((2 * MAP_HALF + GM_GCELL - 1) / GM_GCELL + 1)
static uint32_t *g_at;
static uint16_t *g_list;
static int g_pad = 1;  // cells round the piece to look in: the biggest building's half
static inline int gcell(int v) { v = (v + MAP_HALF) / GM_GCELL; return v < 0 ? 0 : v > GM_GN - 1 ? GM_GN - 1 : v; }
static bool build_grid() {  // each building in the one cell of its bbox's centre (they are far smaller than a cell)
  g_at = ps<uint32_t>(GM_GN * GM_GN + 1);
  if (!g_at) return false;
  auto cell = [](const MapPoly &p) { return gcell((p.y0 + p.y1) / 2) * GM_GN + gcell((p.x0 + p.x1) / 2); };
  int half = 0;
  for (int i = 0; i < MAP_BLD; i++) {
    half = max(half, max(bld[i].x1 - bld[i].x0, bld[i].y1 - bld[i].y0) / 2 + 1);
    g_at[cell(bld[i]) + 1]++;
  }
  g_pad = (half + GM_GCELL - 1) / GM_GCELL;  // (it was 1: a block-long building was cut off at some pieces' borders)
  for (int c = 0; c < GM_GN * GM_GN; c++) g_at[c + 1] += g_at[c];
  g_list = ps<uint16_t>(g_at[GM_GN * GM_GN] + 1);
  uint32_t *fill = ps<uint32_t>(GM_GN * GM_GN);
  if (!g_list || !fill) return free(fill), false;
  for (int i = 0; i < MAP_BLD; i++) {
    const int c = cell(bld[i]);
    g_list[g_at[c] + fill[c]++] = i;
  }
  free(fill);
  return true;
}

// ---------- the look: Neon Blue ----------
// (the theme's: apply_theme sets them — Neon Blue's here)
static uint32_t C_BG0 = 0x0A1838, C_BG1 = 0x01040C, C_PARK = 0x061A1C, C_WATER = 0x0B2D63, C_BLD = 0x0F2249;
static uint32_t C_ROAD[5] = {0x62C2FF, 0x4CB0FF, 0x3896F0, 0x2B74C4, 0x1F5596};
static uint32_t C_GLOW = 0x3CA0FF, C_ROUTE = 0xA6FF3D, C_ROUTE_GLOW = 0x96FF3C, C_CAR = 0xFFFFFF, C_CAR_GLOW = 0x58C8FF;
static uint32_t C_INK = 0xEAF6FF, C_DIM = 0x7FA6D6, C_ACCENT = 0x62C2FF;
static uint32_t C_DARK = 0x020816, C_LINE = 0x36709A, C_HOME_INK = 0x1A0D00, C_DOT = 0;
static const float WID[5] = {10, 8, 6, 4.4f, 2.8f};
enum : uint8_t { L_ROUTE = 5, L_CARGLOW = 6, L_ARROWB = 7, L_ARROW = 8,
               L_CASE = 9, L_WALL = 10, L_MELT = 11, NMELT = 8, L_MELTR = L_MELT + NMELT, NLAYERS = L_MELTR + NMELT };
// (L_CASE: the roads' edge, L_WALL: the houses' outline, L_MELT…: the route coming out of nothing by the rider, L_MELTR…: its edge; L_ARROW: the turn's arrow on the road, its dark edge — the look Road)
static uint32_t lay_core[NLAYERS], lay_glow[NLAYERS];  // spread 565 (0x07E0F81F)
static uint8_t lay_ga[NLAYERS];                        // glow alpha 0..32
enum : uint8_t { S_PARK, S_WATER, S_BLD, S_CAR, NSETS };
static uint16_t set_col[NSETS];
static uint32_t C_STREET = 0x62C2FF, C_NEAR = 0xA6FF3D, C_OUT = 0x03101F, C_ARROW = 0xFFFFFF, C_ARROWB = 0x03101F, C_CAROUT = 0, C_HOMERING = 0;
static uint32_t car_rim = 0;  // (the arrow's outline, spread: black, or the part Arrow's)

static uint16_t bg_lut[1024];  // the radial background by (dx² + dy²) >> 9, in the display's order
static uint16_t fade_b[HALO_H];  // (the HUD's darkening alone; fade_k = it × the layer's alpha — the shade's Fade)
static uint16_t fade_k[HALO_H];  // 256 — as is; less — darker (the HUD reads at the top and bottom); 1/256 steps, dithered
static int16_t circ_w[HALO_H];   // per row: half-width of the glass's circle (what lies outside it is never seen)

// ---------- geometry in screen pixels ----------
// What a build makes, and the view it builds for. Two of them: the frame's (the route and the car: the layout on core 1
// builds it, both cores' bands read it) and the background job's (core 0 draws the next map picture with it, in its
// spare time). C — which one this task uses: a thread-local pointer, so the same code serves both
struct Ctx {
  Cap *caps;
  Edge *edges;
  uint16_t *cap_b, *edge_b;
  EdgeP *edge_in;
  int edge_in_max, cap_max, edge_max, cb_max;
  float disc;      // the rider's mark is a disc of this radius under the arrow (GTA; 0 — none)
  float disc_x, disc_y;
  int ncap, nedge;
  bool car;
  int car_y0, car_y1;  // (the rows the arrow and its disc are in)
  uint16_t poly_id;
  uint16_t cap_at[GM_NB + 1], edge_at[GM_NB + 1];
  uint8_t *cap_lo, *cap_hi;  // (bucketing: each one's band range)
  uint8_t *edge_lo, *edge_hi;
  bool over_cap;
  float v_px, v_py, v_cr, v_sr, v_z, v_cary;
  float v_ox;    // where the world point (v_px, v_py) lands: (v_ox, v_cary)
  int VW, VH;    // the target being built: the screen, or a piece of the map's picture
  bool g_fade;   // the top and bottom darkening (the screen only)
  float sx[512], sy[512];  // (add_poly's points)
};
static Ctx ctx_frame, ctx_job;
static HALO_TLS Ctx *C = &ctx_frame;

static float v_rot, v_h, v_s;
static float gm_vs = 1, gm_vy = 0;  // the screen's view (scale from its middle, shift): the shade's Fade moves the map
static int v_man = -1;
static char s_speed[8], s_dist[16], s_street[48];
static bool home_vis = false, dest_vis = false;
static float home_sx, home_sy, dest_sx, dest_sy;

// ---------- the looks (18 Dec 2026: the bicycle; web/mockups/bikemap2.html — the user's picks 2, 3, 3b, 12, 13, 13d) ----------
// Where the map is (the rest of the circle is a plain panel: nothing of the picture is read there), where the rider
// stands, what the HUD shows and where. The look is the board's: the layer's number
// (p3's tens: the project's), then whatever a gallery card picked (face.h gallery_tick: a card's p2 10 + look) — kept in
// flash with the project's number it was picked over, so a new Load with another look in the project wins
// Tilt (19 Dec 2026, the user, by a car navigator's picture: "the map not straight from above but leaning, narrowing
// ahead, as in a game from behind the car; the turn's arrow, the metres to it and the street above" —
// web/mockups/tiltmap.html, variant 1 without the speed). The map lies on the ground seen by a camera pitched GM_TL_DEG
// from straight down: screen row y shows one line of the flat (heading-up) map — tl_fy[y] flat pixels from the rider —
// stretched by tl_inv[y]; so the turn reads a row as before, with the row's own step (blit_tilt). Far rows need a
// coarser picture: each row reads the ring (or the overview) nearest to its own scale that holds it. The look brings
// its own colours (graphite, a blue route) and roads twice as wide: the pictures are drawn anew when it comes and goes
// (numbers, not constants, since 21 Dec 2026: the studio's parts Map and Panel move them — part_place)
static int tilt_cx = GM_RECT ? 512 : 233, tl_cary = GM_RECT ? 520 : 372;  // the rider's column and row
static int tl_hz = GM_RECT ? 40 : 150;                 // the horizon's row (never shown: the map ends at tl_y0, faded out)
static int tl_y0 = GM_RECT ? 196 : 244;                 // the map's first row (the fade starts 10 rows above it: those would be black anyway)
#define GM_TL_DEG 60.0f
static float tl_P, tl_S, tl_C, tl_dmax;                  // the camera's distance (px), sin and cos of the pitch, the farthest depth shown
static float tl_fy[HALO_H], tl_inv[HALO_H], tl_need[HALO_H];  // per row: the flat map's row (from the rider, − ahead), 1 / scale, the picture's zoom it asks for (at camera zoom 1)
static bool tilt_on = false;                             // (the pictures are the tilt's: its colours and widths)
// The 7-inch (24 Dec 2026, the user: no hitch at a new look or theme): the new theme's picture is drawn aside, into a
// fourth ring's memory (5.5 MB), while the old one rides on; then the picture, the colours and the look change in one
// frame. So the job has a theme of its own (PT_*) — ahead of the frame's meanwhile. The roads', houses' and areas'
// colours (lay_core 0–4, L_CASE, L_WALL, set_col but S_CAR) are read by the job only
#if defined(CONFIG_IDF_TARGET_ESP32P4) && !defined(__EMSCRIPTEN__)
#define GM_ASIDE 1
static struct { float wide; bool glow, edge, wall, tilt; uint16_t bg; } PT;
#define PT_WIDE PT.wide
#define PT_GLOW PT.glow
#define PT_EDGE PT.edge
#define PT_WALL PT.wall
#define PT_TILT PT.tilt
#define PT_BG PT.bg
#else
#define GM_ASIDE 0
#define PT_WIDE TH.wide
#define PT_GLOW TH.glow
#define PT_EDGE TH.edge
#define PT_WALL TH.wall
#define PT_TILT tilt_on
#define PT_BG cv_bg
#endif
// a point of the flat map (the screen as to_screen gives it) onto the tilted one; k — its scale there
static inline bool tilt_pt(float fx, float fy, float &sx, float &sy, float &k) {
  const float d = tl_cary - fy, w = tl_P + d * tl_S;
  if (d > tl_dmax || w < tl_P * 0.3f) return false;
  k = tl_P / w, sx = tilt_cx + (fx - tilt_cx) * k, sy = tl_cary - d * tl_C * k;
  return true;
}
// (22 Dec 2026, the user: Road, Tilt and Wide stay; Classic, Chip, Panel, Top, Cells and Side are gone — in git, ada1b1e)
enum : uint8_t { LK_ROAD, LK_TILT, LK_WIDE, LK_NFS, LK_N };  // (LK_NFS: a mode, not a pick — below)
static const char *const LK_NAME[LK_N] = {"road", "tilt", "wide", "nfs"};
struct LookDef {
  int16_t car_x, car_y;  // the rider
  int16_t x0, y0, y1;    // the map: columns from x0, rows y0 .. y1 - 1 (inside the glass's circle)
  int16_t sign_x, sign_y, sign_w;        // the street's sign: its middle, the widest it may be (0 — none)
};
#if GM_RECT  // (1024 × 600)
static const LookDef LK[LK_N] = {
    {512, 410, 0, 0, HALO_H, 0, 0, 0},
    {512, 520, 0, 196, HALO_H, 512, 150, 620},
    {680, 400, 336, 0, HALO_H, 680, 552, 520},
    {512, 300, 0, 0, HALO_H, 0, 0, 0},
};
#else
static const LookDef LK[LK_N] = {
    {233, 322, 0, 0, 466, 0, 0, 0},         // Road: all over the map, the turn's arrow lying on the road (road_frame)
    {233, 372, 0, 244, 466, 244, 162, 268}, // Tilt: the map leaning away, as from behind the car
    {330, 290, 196, 0, 466, 330, 348, 210}, // Wide: a wide strip on the left, the speed huge (13d)
    {233, 233, 0, 0, 466, 0, 0, 0},         // NFS: the arrow in the very middle, nothing else
};
#endif
// ---------- the parts (21 Dec 2026, the user: "in the studio each piece of the map mine to set, in every look: the map
// and its zoom, the arrow, the route, its end, home's mark, the panel and all that is on it") ----------
// What the studio's part layers say (studio.py GPSMAP_PARTS, map_parts; state.js MAP_PARTS — the same order): a move, a
// size, two colours (−1 — the look's own), one more number (−1 — the look's: the panel's height or width, home's
// distance from the edge, the sign's widest, the route's glow in %), shown or not, the letters' fonts at that size (none
// — the look's font, scaled). A set for each look; nothing said — the look exactly as it is without them.
// Roadster is one red: there only the places and the sizes count
enum : uint8_t { GMP_MAP, GMP_CAR, GMP_ROUTE, GMP_END, GMP_HOME, GMP_PANEL, GMP_HICON, GMP_HDIST, GMP_SPEED, GMP_KMH,
                 GMP_TURN, GMP_DIST, GMP_STREET,
                 GMP_ROAD, GMP_NEAR, GMP_RIM, GMP_NOTE, GMP_N };  // (from GMP_ROAD on: the look Road's own)
struct PartV { float dx, dy, k; int32_t c[2]; int16_t v; bool on; const HaloFont *f1, *f2; };
static const PartV PART0 = {0, 0, 1, {-1, -1}, -1, true, nullptr, nullptr};
static PartV pt[GMP_N] = {PART0, PART0, PART0, PART0, PART0, PART0, PART0, PART0, PART0, PART0, PART0, PART0, PART0, PART0, PART0, PART0, PART0};
static PartV *pt_tab = nullptr;  // LK_N × GMP_N (PSRAM; none — nothing is set)
static bool pt_any = false;      // (this look has something set: its letters are blended, not made for the panel's colour)
static bool sign_new = true;     // (the street's sign: measured anew)
static bool rd_rim_new = false;  // (Road's outlines: the parts changed, or their fonts — all anew)
static LookDef LD = LK[0];       // the look as shown: LK[look] with the parts' moves (apply_look)
#ifdef __EMSCRIPTEN__
static float pt_box[GMP_N][4];   // (the page: where each was drawn — its frame in the editor)
static void pt_grow(int p, float x0, float y0, float x1, float y1) {
  float *b = pt_box[p];
  if (b[2] < b[0]) b[0] = x0, b[1] = y0, b[2] = x1, b[3] = y1;
  else b[0] = fminf(b[0], x0), b[1] = fminf(b[1], y0), b[2] = fmaxf(b[2], x1), b[3] = fmaxf(b[3], y1);
}
#define GM_BOX(p, x0, y0, x1, y1) pt_grow(p, x0, y0, x1, y1)
static int pt_sel = -1;  // (the part picked in the editor: the route's end is shown while it is, however far it is)
#else
#define GM_BOX(p, x0, y0, x1, y1) ((void)0)
#endif
static uint32_t C_HOME = 0xFFB020, C_PANEL = 0x010611, C_SIGN_INK = 0x021226;
struct Theme {
  const char *name;
  uint32_t bg0, bg1, park, water, bld, wall, road[5], edge;  // wall — the houses' outline, edge — the roads' (0 — none)
  float wide;                                                // the roads' width × Neon's; > 1.5 — asphalt, as wide as the street is
  uint32_t glow, route, rim, route_glow;                     // the roads' glow; the route, its edge or its glow (0 — none)
  float route_w;                                             // its width × Neon's
  bool melt, disc, north, cut, scan;                         // the route comes out of nothing by the rider; the rider on a disc; N on the rim; home's cut corners; an old monitor's lines
  uint32_t ink, dim, street, near, out, home, home_ink, home_ring, car, car_out, arrow, arrow_out;
  uint32_t accent, sign_ink, panel, line, dark, dot;         // (Wide: the street's sign, the panel, its edge)
};
static const Theme THEME[TH_N] = {
    {"Standard", 0x1B1E25, 0x1B1E25, 0x1C3327, 0x16324C, 0x262A33, 0, {0x5A6270, 0x525A67, 0x485060, 0x414855, 0x3A404C}, 0, 2.34f, 0,
     0x4A9BFF, 0x1C5FB8, 0, 1.15f, false, false, false, false, false, 0xFFFFFF, 0xA9B1BD, 0xCFD6E0, 0x7DB8FF, 0x0B0D11, 0xFFB020, 0x291400,
     0x0B0D11, 0xFFFFFF, 0x262626, 0xFFFFFF, 0x0B2A52, 0x4A9BFF, 0xFFFFFF, 0x101216, 0x3A404C, 0, 0},
    {"Standard Day", 0xE9EBEE, 0xE9EBEE, 0xBFE3C0, 0x9FD0F2, 0xD9DCE2, 0, {0xFFFFFF, 0xFFFFFF, 0xFFFFFF, 0xFFFFFF, 0xFBFBFB}, 0xC3C8D0, 2.34f, 0,
     0x1A73E8, 0x0B4FB0, 0, 1.15f, false, false, false, false, false, 0x17191D, 0x4D5560, 0x1F4F9C, 0x1A5FD0, 0xFFFFFF, 0xF29900, 0xFFFFFF,
     0xFFFFFF, 0x1A73E8, 0xFFFFFF, 0xFFFFFF, 0x0B3F91, 0x1A73E8, 0xFFFFFF, 0xF6F7F9, 0xC3C8D0, 0, 0},
    {"Neon Blue", 0x0A1838, 0x01040C, 0x061A1C, 0x0B2D63, 0x0F2249, 0, {0x62C2FF, 0x4CB0FF, 0x3896F0, 0x2B74C4, 0x1F5596}, 0, 1, 0x3CA0FF,
     0xA6FF3D, 0, 0x96FF3C, 1, false, false, false, false, false, 0xEAF6FF, 0x7FA6D6, 0x62C2FF, 0xA6FF3D, 0x03101F, 0xFFB020, 0x291400,
     0x000000, 0xFFFFFF, 0x262626, 0xFFFFFF, 0x03101F, 0x62C2FF, 0x021226, 0x010611, 0x36709A, 0x020816, 0},
    // Roadster: black and one red — the ground nearly black, the houses a dark red, the roads red (the big ones
    // brighter), the route white-hot in a red glow, the letters red; sharp plates, a dotted ground on the panels
    {"Roadster", 0x160303, 0x040000, 0x1F0504, 0x000000, 0x340807, 0, {0xD62A20, 0xC0241B, 0xA01C15, 0x7C1510, 0x5A0F0B}, 0, 1, 0xFF2414,
     0xFFE2DA, 0, 0xFF3A28, 1, false, false, false, false, false, 0xFF4636, 0xC0392C, 0xFF3B2E, 0xFFE2DA, 0x0C0101, 0xFFE2DA, 0x1A0000,
     0xFF3B2E, 0xFFFFFF, 0x200000, 0xFFFFFF, 0x5A0A06, 0xFF3B2E, 0xFF4636, 0x0B0101, 0xC8261C, 0x0C0101, 0x5A0E0A},
    {"Fallout", 0x02140A, 0x010C06, 0x06220F, 0x000502, 0x072A14, 0x1A8A44, {0x2CC264, 0x27AD59, 0x22984E, 0x1D8443, 0x186F38}, 0, 1.13f, 0,
     0x7DFFB0, 0, 0x1AFF80, 1, false, false, false, false, true, 0x6BFFAE, 0x3FE088, 0x4DFF9A, 0xD6FFE6, 0x001006, 0x1AFF80, 0x00180A,
     0x001006, 0xD6FFE6, 0x003315, 0xD6FFE6, 0x00401B, 0x1AFF80, 0x00180A, 0x010A05, 0x1A8A44, 0, 0},
    {"Cyberpunk", 0x07060D, 0x07060D, 0x0B2420, 0x071B33, 0x0A1620, 0x0F6F7D, {0xD8344A, 0xBD2C42, 0x982439, 0x741D30, 0x551827}, 0, 1, 0xFF2A4A,
     0xFCEE0A, 0, 0xFCEE0A, 1, false, false, false, true, false, 0x00F0FF, 0xFF5A70, 0xFCEE0A, 0xFCEE0A, 0x07060D, 0x00F0FF, 0x04222A,
     0x07060D, 0xFCEE0A, 0x1A1700, 0xFFFFFF, 0xA01030, 0xFCEE0A, 0x07060D, 0x07060D, 0x0F6F7D, 0, 0},
    {"GTA 6 Night", 0x454651, 0x454651, 0x243530, 0x182742, 0x2A2E42, 0x3A4059, {0x565764, 0x545562, 0x52535F, 0x50515D, 0x4D4E5A}, 0, 3.7f, 0,
     0xF277BB, 0xFFE3F2, 0, 1.15f, true, true, true, false, false, 0xFFFFFF, 0xC9C8D4, 0xFFFFFF, 0xFF8FCB, 0x0C0C12, 0xF277BB, 0x1A0610,
     0x0C0C12, 0xFFFFFF, 0x0A0A0C, 0xFFFFFF, 0x8E2F66, 0xF277BB, 0x1A0610, 0x17171D, 0x454651, 0, 0},
    {"GTA 6 Day", 0xB4B2AD, 0xB4B2AD, 0x84A287, 0x7FA3BF, 0x8C919D, 0xA2A8B5, {0xC8C6C1, 0xC6C4BF, 0xC4C2BD, 0xC2C0BB, 0xBFBDB8}, 0, 3.7f, 0,
     0xF05FAE, 0xFFFFFF, 0, 1.15f, true, true, true, false, false, 0xFFFFFF, 0xFFFFFF, 0xFFFFFF, 0xFF9AD0, 0x15151A, 0xF05FAE, 0x22000F,
     0x15151A, 0xFFFFFF, 0x0A0A0C, 0xFFFFFF, 0x99296A, 0xF05FAE, 0x22000F, 0x33343C, 0x8C919D, 0, 0},
};
// Tilt's own Standard: graphite — a nearly black ground, grey asphalt, the route blue, the letters white
static const Theme THEME_TILT = {"Standard", 0x101013, 0x0D0D10, 0x10190F, 0x0D1B2B, 0x1A1A1F, 0, {0x787883, 0x6E6E79, 0x60606A, 0x52525B, 0x45454D}, 0, 2, 0x34343C,
     0x2F8FFF, 0, 0x2F8FFF, 1, false, false, false, false, false, 0xFFFFFF, 0x8E8E93, 0x8E8E93, 0xFFFFFF, 0, 0xFFB020, 0x1A0D00,
     0x000000, 0xFFFFFF, 0x000000, 0xFFFFFF, 0, 0x2F8FFF, 0xFFFFFF, 0x000000, 0x2C2C30, 0, 0};
static Theme TH = THEME[TH_NEON];  // the one on show
static void apply_theme() {
  TH = tilt_on && theme == TH_NIGHT ? THEME_TILT : THEME[theme];
  // (Tilt: the ground ends in black and the letters are over it — light ones, whatever the theme's day is)
  if (tilt_on && theme == TH_DAY) TH.ink = 0xFFFFFF, TH.dim = 0xA9B1BD, TH.car_out = 0x0B3F91;
  const Theme &p = TH;
  C_BG0 = p.bg0, C_BG1 = p.bg1, C_PARK = p.park, C_WATER = p.water, C_BLD = p.bld;
  for (int i = 0; i < 5; i++) C_ROAD[i] = p.road[i];
  C_GLOW = p.glow, C_ROUTE = p.route, C_ROUTE_GLOW = p.rim ? p.rim : p.route_glow, C_INK = p.ink, C_DIM = p.dim, C_ACCENT = p.accent;
  C_DARK = p.dark, C_LINE = p.line, C_HOME_INK = p.home_ink, C_DOT = p.dot, C_HOME = p.home, C_PANEL = p.panel;
  C_SIGN_INK = p.sign_ink, C_STREET = p.street, C_NEAR = p.near, C_OUT = p.out, C_ARROW = p.arrow, C_ARROWB = p.arrow_out;
  C_CAR = p.car, C_CAROUT = p.car_out, C_HOMERING = p.home_ring;
}
static uint8_t look = LK_ROAD;
static uint8_t th_proj[3] = {TH_NEON, TH_NIGHT, TH_NEON}, th_pick[3] = {TH_NEON, TH_NIGHT, TH_NEON};  // each look's theme: the project's, the one on show
// The NFS mode (18 Dec 2026, the user: "as in Need for Speed — the arrow exactly in the middle, always up, the map turns
// under it, no interface at all: the map, the route and the arrow"). A mode over the look picked ("classic": whichever
// of the looks above): the shade's buttons Classic and NFS (shade_watch.h SI_MAPC, SI_NFS), `gmap nfs`; kept in flash. look — what is shown
static uint8_t look_pick = LK_ROAD;
static void theme_of_look() { theme_want = th_pick[look_pick < 3 ? look_pick : 0]; }
static bool nfs = false;
static int look_proj = -1;           // (the project's look the board's was last taken from or picked over)
static int16_t mp_xa[HALO_H], mp_xb[HALO_H];  // per row: the map's columns (xa > xb — none)
static float fa_was = -1;            // (the layer's alpha fade_k was made for; -1 — make it anew)
static char s_sign[48], s_dnum[12], s_dunit[4], s_hdist[16];
static int sign_w = 0;

static inline void to_screen(float x, float y, float &sx, float &sy) {
  const float dx = (x - C->v_px) * C->v_z, dy = (y - C->v_py) * C->v_z;
  sx = C->v_ox + C->v_cr * dx - C->v_sr * dy, sy = C->v_cary + C->v_sr * dx + C->v_cr * dy;
}
static __attribute__((optimize("O2"))) void add_cap(float ax, float ay, float bx, float by, float rc, float rg, uint8_t layer) {
  Ctx &X = *C;
  if (X.ncap >= X.cap_max) { X.over_cap = true; return; }
  const float r = rg > rc ? rg : rc;
  if ((ax < -r && bx < -r) || (ax > X.VW + r && bx > X.VW + r) || (ay < -r && by < -r) || (ay > X.VH + r && by > X.VH + r)) return;
  Cap &c = X.caps[X.ncap];
  float dx = bx - ax, dy = by - ay, L = sqrtf(dx * dx + dy * dy);
  if (L < 0.01f) dx = 1, dy = 0, L = 0;
  const float il = L > 0 ? 1 / L : 1;
  c.ax = ax, c.ay = ay, c.bx = bx, c.by = by, c.ux = dx * il, c.uy = dy * il, c.L = L;
  c.iux = fabsf(c.ux) > 1e-4f ? 1 / c.ux : 0, c.iuy = fabsf(c.uy) > 1e-4f ? 1 / c.uy : 0;
  c.rc = rc, c.rg = rg, c.layer = layer;
  int lo = (int)((ay < by ? ay : by) - r), hi = (int)((ay > by ? ay : by) + r) + 1;
  lo = lo < 0 ? 0 : lo, hi = hi > X.VH - 1 ? X.VH - 1 : hi;
  if (lo > hi) return;
  X.cap_lo[X.ncap] = lo / HALO_ROWS, X.cap_hi[X.ncap] = hi / HALO_ROWS;
  X.ncap++;
}
static void add_edge(float x0, float y0, float x1, float y1, uint8_t set) {
  Ctx &X = *C;
  if (X.nedge >= X.edge_max) { X.over_cap = true; return; }
  if (y0 == y1) return;
  int8_t dir = 1;
  if (y0 > y1) { float t = x0; x0 = x1, x1 = t; t = y0; y0 = y1, y1 = t; dir = -1; }
  if (y1 < 0 || y0 > X.VH) return;
  Edge &e = X.edges[X.nedge];
  e.k = (x1 - x0) / (y1 - y0), e.x0 = x0, e.y0 = y0, e.y1 = y1, e.dir = dir, e.set = set, e.pid = X.poly_id;
  int lo = (int)y0, hi = (int)y1;
  lo = lo < 0 ? 0 : lo, hi = hi > X.VH - 1 ? X.VH - 1 : hi;
  X.edge_lo[X.nedge] = lo / HALO_ROWS, X.edge_hi[X.nedge] = hi / HALO_ROWS;
  X.nedge++;
}
static void add_poly(const int16_t *p, int n, uint8_t set) {
  Ctx &X = *C;
  float fx, fy;
  to_screen(p[0] * INV_U, p[1] * INV_U, fx, fy);
  float x0 = fx, x1 = fx, y0 = fy, y1 = fy;
  float *sx = X.sx, *sy = X.sy;
  int m = 0;
  sx[m] = fx, sy[m++] = fy;
  for (int i = 1; i < n && m < 512; i++) {
    float x, y;
    to_screen(p[2 * i] * INV_U, p[2 * i + 1] * INV_U, x, y);
    sx[m] = x, sy[m++] = y;
    x0 = x < x0 ? x : x0, x1 = x > x1 ? x : x1, y0 = y < y0 ? y : y0, y1 = y > y1 ? y : y1;
  }
  if (x1 < 0 || x0 > X.VW || y1 < 0 || y0 > X.VH) return;
  X.poly_id = (X.poly_id + 1) & 0x3FFF;
  for (int i = 0; i < m; i++) {
    const int j = i + 1 < m ? i + 1 : 0;
    add_edge(sx[i], sy[i], sx[j], sy[j], set);
    if (set == S_BLD && PT_WALL) add_cap(sx[i], sy[i], sx[j], sy[j], 0.35f, 0.35f, L_WALL);
  }
}

static __attribute__((optimize("O2"))) void bucket(int n, const uint8_t *lo, const uint8_t *hi, uint16_t *at, uint16_t *out, int max) {
  uint16_t cnt[GM_NB] = {};
  for (int i = 0; i < n; i++)
    for (int b = lo[i]; b <= hi[i]; b++) cnt[b]++;
  at[0] = 0;
  for (int b = 0; b < GM_NB; b++) at[b + 1] = at[b] + cnt[b] > max ? max : at[b] + cnt[b];
  uint16_t fill[GM_NB] = {};
  for (int i = 0; i < n; i++)  // (in order: the layers and sets stay in drawing order inside every band)
    for (int b = lo[i]; b <= hi[i]; b++) {
      const int k = at[b] + fill[b];
      if (k < at[b + 1]) out[k] = i, fill[b]++;
    }
}

// The roads by class, the small ones first, with their boxes (PSRAM): a piece asks each once (it went over all of them in
// flash five times, once a class)
struct ClsEdge { int16_t x0, y0, x1, y1; uint16_t e; uint8_t cls; };
static ClsEdge *by_cls;
static bool build_classes() {
  by_cls = ps<ClsEdge>(MAP_EDGES);
  if (!by_cls) return false;
  int n = 0;
  for (int cls = 4; cls >= 0; cls--)
    for (int i = 0; i < MAP_EDGES; i++) {
      const MapEdge &e = map_edges[i];
      if (e.cls == cls) by_cls[n++] = {e.x0, e.y0, e.x1, e.y1, (uint16_t)i, (uint8_t)cls};
    }
  return n == MAP_EDGES;
}

// the map itself — areas, then roads — inside the world rect (map units)
// (the lines' width past 1.25 × — the two close zooms: a little wider still, the glow inside the pieces' 24 px margin)
static float zoom_w(float z) { return z > 1.61f ? 1.25f * powf(z / 1.6f, 0.3f) : 1.25f; }
// A road's half-width (its glow's) at a zoom: Neon's lines are the same at any zoom, asphalt is as wide as the street (m)
static const float WID_M[5] = {10.5f, 8.7f, 6.2f, 4.7f, 3.1f};
static void road_w(int cls, float z, float &rc, float &rg) {
  float zw = sqrtf(z);
  zw = zw < 0.75f ? 0.75f : zw > 1.25f ? zoom_w(z) : zw;
  float w = WID[cls] * zw * (PT_TILT ? 2 : 1);
  if (PT_WIDE > 1.5f && !PT_TILT) {
    const float m = WID_M[cls] * PT_WIDE * (0.62f) * z;
    w = m > w * 0.8f ? m : w * 0.8f;
  } else if (!PT_TILT) w *= PT_WIDE;
  rc = w * 0.5f;
  rg = !PT_GLOW ? rc : (PT_TILT ? w + 6 * zw : w * 2.6f + 4 * zw) * 0.5f;
}
static float pad_at(float z) {  // (… at one zoom: 22 Dec 2026, all of them looked as far as the closest asks — 46 px in GTA, where 22 do)
  float rc, rg;
  road_w(0, z, rc, rg);
  return rg + (PT_EDGE ? 5 : 3);
}
// (in: how much less than the roads the areas ask for — a road is drawn wide of its middle, a house is where it is: the
// houses round a piece that never reach it were half of the job's work in GTA, 22 Dec 2026)
static void build_static(int16_t qx0, int16_t qy0, int16_t qx1, int16_t qy1, int16_t in) {
  qx0 += in, qy0 += in, qx1 -= in, qy1 -= in;
  auto vis = [&](int16_t x0, int16_t y0, int16_t x1, int16_t y1) { return x1 >= qx0 && x0 <= qx1 && y1 >= qy0 && y0 <= qy1; };
  // areas: parks, water, buildings (drawing order)
  for (int i = 0; i < MAP_PARK; i++) {
    const MapPoly &p = map_park[i];
    if (vis(p.x0, p.y0, p.x1, p.y1)) add_poly(map_park_pts + p.off * 2, p.n, S_PARK);
  }
  for (int i = 0; i < MAP_WATER; i++) {
    const MapPoly &p = map_water[i];
    if (vis(p.x0, p.y0, p.x1, p.y1)) add_poly(map_water_pts + p.off * 2, p.n, S_WATER);
  }
  if (C->v_z > 0.45f) {  // the cells in view and g_pad around (a building sits in the cell of its centre)
    const int gx0 = gcell(qx0) - g_pad, gx1 = gcell(qx1) + g_pad, gy0 = gcell(qy0) - g_pad, gy1 = gcell(qy1) + g_pad;
    for (int gy = gy0 < 0 ? 0 : gy0; gy <= gy1 && gy < GM_GN; gy++)
      for (int gx = gx0 < 0 ? 0 : gx0; gx <= gx1 && gx < GM_GN; gx++)
        for (uint32_t k = g_at[gy * GM_GN + gx]; k < g_at[gy * GM_GN + gx + 1]; k++) {
          const MapPoly &p = bld[g_list[k]];
          if (vis(p.x0, p.y0, p.x1, p.y1)) add_poly(bld_pts + p.off * 2, p.n, S_BLD);
        }
  }
  qx0 -= in, qy0 -= in, qx1 += in, qy1 += in;
  // roads, small classes first (an edge: every road's edge under all of them, or it would cross the streets it meets)
  for (int pass = PT_EDGE ? 0 : 1; pass < 2; pass++)
    for (int cls = 4, at = 0; cls >= 0; cls--) {
      float rc, rg;
      road_w(cls, C->v_z, rc, rg);
      if (!pass) rc = rg = rc + 1.3f;
      for (; at < MAP_EDGES && by_cls[at].cls == cls; at++) {
        const ClsEdge &b = by_cls[at];
        if (!vis(b.x0, b.y0, b.x1, b.y1)) continue;
        const MapEdge &e = map_edges[b.e];
        const int16_t *p = map_epts + e.off * 2;
        float ax, ay, bx, by;
        to_screen(p[0] * INV_U, p[1] * INV_U, ax, ay);
        for (int k = 1; k < e.n; k++) {
          to_screen(p[2 * k] * INV_U, p[2 * k + 1] * INV_U, bx, by);
          add_cap(ax, ay, bx, by, rc, rg, pass ? cls : L_CASE);
          ax = bx, ay = by;
        }
      }
    }
}

// The rider's arrow, its corners round (22 Dec 2026, the user: "the arrow a touch softer, not so sharp, at the corners
// too"): three round corners — a centre and five directions each — and the notch, softened as well; its black outline is
// the same with a bigger radius. [0] the arrow, [1] Tilt's triangle (no notch). Units — the arrow's before its size
struct CarSh { float c[3][2], u[3][5][2], nt[3][2], no; bool notch; };
static CarSh *car_sh = nullptr;
struct CarWk { float P[18][2]; struct { float x, k; int r0, r1; } e[18]; };  // (while it is drawn: the frames' stack is short)
static CarWk *car_wk = nullptr;
// Its picture: how much of each pixel it covers (0–32), drawn anew only when it turns or changes (on a straight street it
// does not) — four rows to a pixel's one, so the edge is smooth down as it is across. [0] the outline, [1] the arrow
struct CarM { uint8_t *m; int cap, x, y, w, h; };
static CarM car_m[2];
#define CAR_R 2.2f  // the corners' radius (1.5 — nearly sharp, 3 — a drop already)
#define CAR_O 2.6f  // the outline's width
static void car_make() {
  if (!(car_wk = ps<CarWk>(1)) || !(car_sh = ps<CarSh>(2))) return;
  for (int m = 0; m < 2; m++) {
    CarSh &S = car_sh[m];
    const float w = m ? 12.9f : 13.6f, b = m ? 12.7f : 13.6f;
    const float P[4][2] = {{0, m ? -18.2f : -18.6f}, {w, b}, {0, m ? b : 6.2f}, {-w, b}};
    S.notch = !m;
    for (int i = 0; i < 4; i++) {
      const float *p = P[i], *q = P[(i + 3) & 3], *n = P[(i + 1) & 3];
      float ax = q[0] - p[0], ay = q[1] - p[1], bx = n[0] - p[0], by = n[1] - p[1];
      const float la = 1 / sqrtf(ax * ax + ay * ay), lb = 1 / sqrtf(bx * bx + by * by);
      ax *= la, ay *= la, bx *= lb, by *= lb;
      const float h = acosf(fmaxf(-1, fminf(1, ax * bx + ay * by))) / 2, sh = sinf(h);
      if (i == 2 && m) continue;  // (a flat back)
      const float mx = ax + bx, my = ay + by, lm = CAR_R / sh / sqrtf(mx * mx + my * my), tn = CAR_R * cosf(h) / sh;
      const float cx = p[0] + mx * lm, cy = p[1] + my * lm;
      const float a0 = atan2f(p[1] + ay * tn - cy, p[0] + ax * tn - cx), d = wrap(atan2f(p[1] + by * tn - cy, p[0] + bx * tn - cx) - a0);
      if (i == 2) {
        for (int j = 0; j < 3; j++) S.nt[j][0] = cx + CAR_R * cosf(a0 + d * j / 2), S.nt[j][1] = cy + CAR_R * sinf(a0 + d * j / 2);
        S.no = p[1] + CAR_O / sh;
      } else {
        const int c = i > 2 ? 2 : i;
        S.c[c][0] = cx, S.c[c][1] = cy;
        for (int j = 0; j < 5; j++) S.u[c][j][0] = cosf(a0 + d * j / 4), S.u[c][j][1] = sinf(a0 + d * j / 4);
      }
    }
  }
}
static __attribute__((optimize("O2"))) void car_draw(CarM &M, int n) {
  const auto &P = car_wk->P;
  auto &e = car_wk->e;
  float x0 = P[0][0], x1 = x0, y0 = P[0][1], y1 = y0;
  for (int i = 1; i < n; i++) x0 = fminf(x0, P[i][0]), x1 = fmaxf(x1, P[i][0]), y0 = fminf(y0, P[i][1]), y1 = fmaxf(y1, P[i][1]);
  M.w = M.h = 0;
  if (x0 < -500 || y0 < -500 || x1 > 1500 || y1 > 1500 || x1 - x0 > 250 || y1 - y0 > 250) return;
  M.x = iceil(x0) - 1, M.y = iceil(y0) - 1;
  const int w = iceil(x1) - M.x + 1, h = iceil(y1) - M.y, sz = w * h;
  if (sz > M.cap) {
    free(M.m), M.cap = 0;
    if (!(M.m = ps<uint8_t>(sz + sz / 4))) return;  // (askew it is a bit wider: room for that at once)
    M.cap = sz + sz / 4;
  }
  int ne = 0;  // (the sides, their rows in quarters: x at row r0's middle, + k a row)
  for (int i = 0; i < n; i++) {
    const int j = i + 1 < n ? i + 1 : 0;
    float ax = P[i][0] - M.x, ay = (P[i][1] - M.y) * 4, bx = P[j][0] - M.x, by = (P[j][1] - M.y) * 4;
    if (ay > by) { float q = ax; ax = bx, bx = q; q = ay; ay = by, by = q; }
    const int r0 = iceil(ay - 0.5f), r1 = iceil(by - 0.5f) - 1;
    if (r1 < r0) continue;
    const float k = (bx - ax) / (by - ay) * 16;
    e[ne].x = ax * 16 + (r0 + 0.5f - ay) * k + 0.5f, e[ne].k = k, e[ne].r0 = r0, e[ne++].r1 = r1;
  }
  for (int y = 0; y < h; y++) {
    uint8_t *cv = M.m + y * w;
    memset(cv, 0, w);
    for (int r = y * 4; r < y * 4 + 4; r++) {
      int x[4], c = 0;  // (the notch: in and out twice at the most)
      for (int i = 0; i < ne && c < 4; i++) {
        if (r < e[i].r0 || r > e[i].r1) continue;
        const int v = (int)(e[i].x + (r - e[i].r0) * e[i].k);
        int q = c++;
        while (q > 0 && x[q - 1] > v) x[q] = x[q - 1], q--;
        x[q] = v;
      }
      for (int i = 0; i + 1 < c; i += 2) {
        const int a = x[i], b = x[i + 1], l = a >> 4, g = b >> 4;
        if (l == g) { cv[l] += b - a; continue; }
        cv[l] += 16 - (a & 15);
        for (int u = l + 1; u < g; u++) cv[u] += 16;
        if (b & 15) cv[g] += b & 15;
      }
    }
    for (int u = 0; u < w; u++) cv[u] = (cv[u] + 1) >> 1;
  }
  M.w = w, M.h = h;
}
static void road_arrow();
// what moves: the route ahead and the car (screen)
static __attribute__((optimize("O2"))) void build_live() {
  Ctx &X = *C;
  float zw = sqrtf(X.v_z);
  zw = zw < 0.75f ? 0.75f : zw > 1.25f ? zoom_w(X.v_z) : zw;
  const PartV &pr = pt[GMP_ROUTE];  // (its width, its glow: the studio's part Route)
  const bool route = !opt_noroute && !roam && pr.on;
  const float pg = pr.v >= 0 ? pr.v * 0.01f : 1;
  if (route && look == LK_TILT) {  // Tilt: the route laid on the leaning map, thinner with the distance
    const float rc = 5 * zw * pr.k, rg = TH.rim ? rc + 2.5f : fminf(fmaxf(rc, (5 + 6 * pg) * zw * pr.k), 30);
    float x, y, fx0, fy0, fx1, fy1, ax = 0, ay = 0, ak = 1, bx, by, bk;
    rat(v_s, x, y), to_screen(x, y, fx0, fy0);
    bool have = tilt_pt(fx0, fy0, ax, ay, ak);
    const int i0 = ridx(v_s), i1 = ridx(v_s + 1800) + 1, last = i1 < rt.n - 1 ? i1 : rt.n - 1;
    for (int i = i0 + 1; i <= last; i++) {
      to_screen(rt.x[i], rt.y[i], fx1, fy1);
      if (fy0 < tl_cary - tl_dmax - 200 && fy1 < tl_cary - tl_dmax - 200) { fx0 = fx1, fy0 = fy1, have = false; continue; }  // (both far beyond)
      const float L = sqrtf((fx1 - fx0) * (fx1 - fx0) + (fy1 - fy0) * (fy1 - fy0));
      int n = (int)(L * (1.0f / 48)) + 1;  // (a long stretch in pieces: its width follows the distance)
      n = n > 16 ? 16 : n;
      for (int j = 1; j <= n; j++) {
        const float t = (float)j / n;
        if (!tilt_pt(fx0 + (fx1 - fx0) * t, fy0 + (fy1 - fy0) * t, bx, by, bk)) { have = false; continue; }
        if (!have) { ax = bx, ay = by, ak = bk, have = true; continue; }
        if (!(i == last && j == n) && (bx - ax) * (bx - ax) + (by - ay) * (by - ay) < 64) continue;
        const float k = (ak + bk) * 0.5f, r = rc * k;
        add_cap(ax, ay, bx, by, r < 1 ? 1 : r, rg * k, L_ROUTE);
        ax = bx, ay = by, ak = bk;
      }
      fx0 = fx1, fy0 = fy1;
    }
  } else if (route) {  // the route ahead (2.4 km)
    const float rc = 2.5f * zw * pr.k * TH.route_w, rg = TH.rim ? rc + 2.5f : fminf(fmaxf(rc, (2.5f + 5.5f * pg) * zw * pr.k), 24);
    float x, y, ax, ay, bx, by;
    // (NFS, the user: "it must not eat the route — the route stays behind the arrow": from 900 m back, more than the
    // glass shows at the far zoom)
    float s0 = look == LK_NFS ? (v_s > 900 ? v_s - 900 : 0) : v_s;
    rat(s0, x, y);
    to_screen(x, y, ax, ay);
    float mx[NMELT + 1], my[NMELT + 1];
    int nm = 0;
    if (TH.melt && look != LK_NFS)  // (GTA: nothing under the rider's disc, the whole route 105 px on: its edge here, its middle after the rest of the route — each step's round end would ring the next)
      for (int i = 0; i <= NMELT; i++) {
        const float s1 = fminf(v_s + (24 + i * (81.0f / NMELT)) / X.v_z, rt.len);
        if (s1 <= s0 && i) break;
        rat(s1, x, y), to_screen(x, y, bx, by);
        if (i) add_cap(ax, ay, bx, by, rg, rg, L_MELTR + i - 1);
        mx[nm] = bx, my[nm++] = by;
        ax = bx, ay = by, s0 = s1;
      }
    const int i0 = ridx(s0), i1 = ridx(v_s + 2400) + 1;
    // (a rounded corner's points are ~2 m apart: one capsule per 10 px of screen, or each glow overlapping the next
    // costs the bands ~3 ms a frame and overflows the internal capsule list)
    const int last = i1 < rt.n - 1 ? i1 : rt.n - 1;
    for (int i = i0 + 1; i <= last; i++) {
      to_screen(rt.x[i], rt.y[i], bx, by);
      if (i < last && (bx - ax) * (bx - ax) + (by - ay) * (by - ay) < 100) continue;
      add_cap(ax, ay, bx, by, rc, rg, L_ROUTE);
      ax = bx, ay = by;
    }
    for (int i = 1; i < nm; i++) add_cap(mx[i - 1], my[i - 1], mx[i], my[i], rc, rc, L_MELT + i - 1);
  }
  road_arrow();
  // The car: the arrow with a black outline, no round glow behind it (18 Dec 2026, the user: "like the arrows on those
  // racing minimaps — no round rim, a black edging; and some 10 % bigger, no more"). The outline — the arrow's shape
  // CAR_O px out, drawn first; the arrow itself was 22 × 26, now × 1.1, its corners round (car_make)
  X.car = false;
  const PartV &pc = pt[GMP_CAR];  // (the arrow alone moved: the map and the route stay)
  const float cox = X.v_ox + pc.dx * gm_vs, coy = X.v_cary + pc.dy * gm_vs;
  const bool disc = TH.disc && look != LK_TILT;
  X.disc = disc && pc.on ? 15.5f * pc.k : 0, X.disc_x = cox, X.disc_y = coy;
  const float ck = disc ? pc.k * 0.62f : pc.k;
  X.car_y0 = (int)(coy - X.disc) - 1, X.car_y1 = (int)(coy + X.disc) + 1;
  if (!car_sh) car_make();
  if (!pc.on || !car_sh) return;
  // (Tilt: a plain triangle lying on the ground — bigger, squashed as the ground is)
  const bool lies = look == LK_TILT;
  const CarSh &S = car_sh[lies];
  const float a = (int)((v_rot + v_h + PI_F / 2) * 256 + 512) * (1.0f / 256) - 2;  // (by 0.2°: 0.05 px at its tip)
  X.car = true;
  static float was[4];
  static int was_m = -1;
  if (was_m != lies + 2 * disc || was[0] != a || was[1] != cox || was[2] != coy || was[3] != ck) {
    was_m = lies + 2 * disc, was[0] = a, was[1] = cox, was[2] = coy, was[3] = ck;
    const float k = lies ? ck * 1.9f : ck, c = cosf(a) * k, s = sinf(a) * k, sq = lies ? 0.74f : 1;
    car_m[0].w = car_m[0].h = 0;
#ifdef __EMSCRIPTEN__
    const int p0 = 0;  // (the page: the outline's box either way — the part's frame)
#else
    const int p0 = disc;  // (the disc in the outline's place)
#endif
    for (int pass = p0; pass < 2; pass++) {  // its outline, then itself
      auto &P = car_wk->P;
      int n = 0;
      const float r = pass ? CAR_R : CAR_R + CAR_O;
      const auto put = [&](float x, float y) { P[n][0] = cox + c * x - s * y, P[n++][1] = coy + (s * x + c * y) * sq; };
      for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 5; j++) put(S.c[i][0] + r * S.u[i][j][0], S.c[i][1] + r * S.u[i][j][1]);
        if (i != 1 || !S.notch) continue;
        if (!pass) put(0, S.no);
        else for (int j = 0; j < 3; j++) put(S.nt[j][0], S.nt[j][1]);
      }
      car_draw(car_m[pass], n);
    }
  }
  const CarM &B = car_m[0].w ? car_m[0] : car_m[1];
  GM_BOX(GMP_CAR, B.x, B.y, B.x + B.w, B.y + B.h);
  if (B.y < X.car_y0) X.car_y0 = B.y;
  if (B.y + B.h > X.car_y1) X.car_y1 = B.y + B.h;
}
static __attribute__((optimize("O2"))) void build_finish() {
  Ctx &X = *C;
  bucket(X.ncap, X.cap_lo, X.cap_hi, X.cap_at, X.cap_b, X.cb_max);
  bucket(X.nedge, X.edge_lo, X.edge_hi, X.edge_at, X.edge_b, X.edge_in_max);
  for (int k = 0; k < X.edge_at[GM_NB]; k++) {  // packed: rows and x at a row's centre, no float compares per row
    const Edge &e = X.edges[X.edge_b[k]];
    EdgeP &o = X.edge_in[k];
    o.k = e.k, o.r0 = (int16_t)iceil(e.y0 - 0.5f), o.r1 = (int16_t)(iceil(e.y1 - 0.5f) - 1);
    o.x = e.x0 + (o.r0 + 0.5f - e.y0) * e.k, o.pid = e.pid | e.set << 14;
  }
}

// A frame's capsules (a few dozen) are read from internal RAM: in PSRAM each read missed the cache the turn keeps flooding
#define GM_ICAP (GM_RECT ? 320 : 160)
#define GM_ICB (GM_RECT ? 3072 : 1536)
static Cap *icaps, *ps_caps;
// … and each one's box on the screen (its glow in it): a row looks only at what crosses it on its core's side (22 Dec 2026:
// the turn's arrow and GTA's melting route are ~40 of them, 18 layers — asked in every row of their bands, by both cores,
// they were 2–3 ms a frame, the most of it at a turn)
struct CapBox { int16_t x0, x1, y0, y1; };
static CapBox *icbox;
static uint16_t *icb, *ps_cb;

// ---------- drawing a row ----------
static inline __attribute__((always_inline)) uint16_t blend565(uint16_t dst, uint32_t src32, int a) {  // native 565, a 0..32
  uint32_t d = spread(dst);
  d = ((d * (32 - a) + src32 * a) >> 5) & 0x07E0F81F;
  return (uint16_t)(d | (d >> 16));
}
// a horizontal interval [xl, xr) of the row: full pixels written (a = 32) or blended, the ends by their coverage
static HALO_TLS bool in_pic = false;  // (drawing a picture's piece, the job)
static void GM_HOT __attribute__((optimize("O2"))) span(uint16_t *row, float xl, float xr, int x0, int x1, uint32_t c32, uint16_t cpx, int a) {
  if (xl < x0) xl = x0;
  if (xr > x1 + 1) xr = x1 + 1;
  if (xr <= xl) return;
  const int il = (int)xl, ir = (int)xr;
  if (il == ir) {
    const int cv = (int)((xr - xl) * a + 0.5f);
    if (cv > 0) row[il] = HALO_PX(blend565(HALO_PX(row[il]), c32, cv));
    return;
  }
  const int cl = (int)((il + 1 - xl) * a + 0.5f);
  if (cl > 0) row[il] = HALO_PX(blend565(HALO_PX(row[il]), c32, cl));
  if (a >= 32) {
    if (ir - 1 >= il + 1) halo_span(row, il + 1, ir - 1, cpx);
  } else {
    for (int x = il + 1; x < ir; x++) row[x] = HALO_PX(blend565(HALO_PX(row[x]), c32, a));
  }
  if (ir <= x1) {
    const int cr = (int)((xr - ir) * a + 0.5f);
    if (cr > 0) row[ir] = HALO_PX(blend565(HALO_PX(row[ir]), c32, cr));
  }
}
// a capsule's interval on the row through yc
static inline bool GM_HOT cap_span(const Cap &c, float yc, float r, float &xl, float &xr) {
  // (rows the capsule doesn't reach: out at once — most of a band's capsules miss most of its rows, 15 Dec 2026)
  if (yc < (c.ay < c.by ? c.ay : c.by) - r || yc > (c.ay > c.by ? c.ay : c.by) + r) return false;
  float lo = -1e9f, hi = 1e9f;
  const float dy = yc - c.ay;
  bool body = c.L > 0;
  if (body) {
    if (c.iuy != 0) {  // the strip |distance to the line| ≤ r
      const float xm = c.ax + dy * c.ux * c.iuy, hw = r * fabsf(c.iuy);
      lo = xm - hw, hi = xm + hw;
    } else if (fabsf(dy) > r) body = false;
    if (body) {  // the slab 0 ≤ along ≤ L
      if (c.iux != 0) {
        float t0 = c.ax - dy * c.uy * c.iux, t1 = t0 + c.L * c.iux;
        if (t0 > t1) { const float t = t0; t0 = t1, t1 = t; }
        lo = lo > t0 ? lo : t0, hi = hi < t1 ? hi : t1;
      } else {
        const float g = dy * c.uy;
        if (g < 0 || g > c.L) body = false;
      }
    }
    if (body && lo > hi) body = false;
  }
  bool any = body;
  float a = lo, b = hi;
  const float r2 = r * r;
  const float da = yc - c.ay, db = yc - c.by;
  if (da * da < r2) {
    const float h = fsqrt(r2 - da * da);
    a = any ? (a < c.ax - h ? a : c.ax - h) : c.ax - h, b = any ? (b > c.ax + h ? b : c.ax + h) : c.ax + h, any = true;
  }
  if (c.L > 0 && db * db < r2) {
    const float h = fsqrt(r2 - db * db);
    a = any ? (a < c.bx - h ? a : c.bx - h) : c.bx - h, b = any ? (b > c.bx + h ? b : c.bx + h) : c.bx + h, any = true;
  }
  xl = a, xr = b;
  return any;
}

// The areas of rows ya..yb (one band of the buckets; a picture's piece): one area at a time — its edges lie together —
// over all its rows at once, a few crossings a row, even-odd
static void GM_HOT areas_band(int ya, int yb) {
  Ctx &X = *C;
  const int x0 = hb.x0, x1 = hb.x1, b = ya / HALO_ROWS;
  float CX8[HALO_ROWS][8];
  uint8_t CN[HALO_ROWS];
  int k = X.edge_at[b];
  const int ke = X.edge_at[b + 1];
  while (k < ke) {
    const uint16_t pid = X.edge_in[k].pid;
    int ra = 1 << 14, rb = -1;
    memset(CN, 0, HALO_ROWS);
    for (; k < ke && X.edge_in[k].pid == pid; k++) {
      const EdgeP &e = X.edge_in[k];
      const int r0 = e.r0 > ya ? e.r0 : ya, r1 = e.r1 < yb ? e.r1 : yb;
      if (r0 > r1) continue;
      ra = r0 < ra ? r0 : ra, rb = r1 > rb ? r1 : rb;
      float x = e.x + (r0 - e.r0) * e.k;
      for (int y = r0; y <= r1; y++, x += e.k) {
        float *Xs = CX8[y - ya];
        int i = CN[y - ya];
        if (i >= 8) continue;
        CN[y - ya] = i + 1;
        while (i > 0 && Xs[i - 1] > x) Xs[i] = Xs[i - 1], i--;
        Xs[i] = x;
      }
    }
    if (rb < 0) continue;
    const uint16_t cpx = set_col[pid >> 14];
    for (int y = ra; y <= rb; y++) {
      const float *Xs = CX8[y - ya];
      const int n = CN[y - ya];
      uint16_t *row = gm_row(y);
      for (int i = 0; i + 1 < n; i += 2)
        if (Xs[i + 1] > x0 && Xs[i] < x1 + 1) {  // whole pixels whose centre is inside (no blending: dark areas)
          int l = (int)(Xs[i] + 0.5f), r = (int)(Xs[i + 1] + 0.5f) - 1;
          l = l < x0 ? x0 : l, r = r > x1 ? x1 : r;
          halo_span(row, l, r, cpx);
        }
    }
  }
}

// The fade done by the turn as it writes the map: the route and the car on such a row then take colours already faded
static HALO_TLS bool fade_done = false;
static inline uint32_t fade32(uint32_t c, int fk) { return (c * (uint32_t)(fk >> 3) >> 5) & 0x07E0F81F; }
static inline uint16_t px32(uint32_t c) { return HALO_PX((uint16_t)(c | (c >> 16))); }
// The roads of the map's picture, by each pixel's distance d to the capsule's axis (drawn once, in core 0's spare time: a
// sqrt a pixel is affordable there). The core: covered by r_core + ½ − d, an edge one pixel soft at any angle; the glow
// fading out as (r_glow − d) / (r_glow − r_core). Per pixel the layer's capsules take the max (they overlap at every
// joint), then the glow and the core are blended once
#define GM_CVB 32   // a piece of a picture drawn at a time: rows …
#define GM_CVW 256  // … and at most this many columns
// The job's own buffers (one piece at a time): internal RAM; with the phone's link (FN_WXBLE) in PSRAM — init (with the
// shade on the screen too only 8 KB of internal RAM were left during a visit and a request was refused, 15 Dec 2026)
#if FN_WXBLE
#define GM_JOBBUF(T, n, own) static T *n = nullptr;
#else
static float pc_GA_[GM_CVW + 2], pc_CA_[GM_CVW + 2];
static uint32_t sp_col_[GM_CVW + 2], sp_sr_[3][GM_CVW + 2];
static uint16_t sp_tl_[(GM_CVW / 8) * 64];
#define GM_JOBBUF(T, n, own) static T *n = own;
#endif
GM_JOBBUF(float, pc_GA, pc_GA_)
GM_JOBBUF(float, pc_CA, pc_CA_)
GM_JOBBUF(uint32_t, sp_col, sp_col_)
GM_JOBBUF(uint32_t, sp_sr, sp_sr_[0])
GM_JOBBUF(uint16_t, sp_tl, sp_tl_)
// The road's own middle — where the core covers the whole pixel — is known by the row's interval alone: kept as runs and
// written with one colour after the edges (22 Dec 2026: GTA's streets are 38–87 px wide, and a square root for each of
// their pixels kept the job drawing without an end, its writes throwing the frame's lines out of the cache)
static void GM_HOT __attribute__((optimize("O2"))) pic_caps(uint16_t *row, int k, int k1, float yc, int x0, int x1, uint32_t g32, int ga, uint32_t c32) {
  float *GA = pc_GA, *CA = pc_CA;  // (only the picture's rows: one at a time — the job)
  Ctx &X = *C;
  if (x1 >= GM_CVW + 2) return;
  int lo = x1 + 1, hi = x0 - 1;
  int16_t SL[24], SR[24];
  int ns = 0;
  for (int i = k; i < k1; i++) {
    const Cap &c = X.caps[X.cap_b[i]];
    float xl, xr;
    if (!cap_span(c, yc, c.rg, xl, xr) || xr <= x0 || xl >= x1 + 1) continue;
    int xa = (int)xl, xb = (int)xr;
    xa = xa < x0 ? x0 : xa, xb = xb > x1 ? x1 : xb;
    // (the whole pixels: every centre from the first to the last at most r_core − ½ from the axis)
    int sa = xb + 1, sb = xb;
    float il, ir;
    if (c.rc > 1 && cap_span(c, yc, c.rc * 0.997f - 0.52f, il, ir)) {
      sa = (int)(il + 0.5f), sb = (int)(ir + 0.5f) - 1;
      if (sa + 0.5f < il) sa++;
      if (sb + 0.5f > ir) sb--;
      sa = sa < x0 ? x0 : sa, sb = sb > x1 ? x1 : sb;
      if (sb - sa < 3) sa = xb + 1, sb = xb;
      else {
        int m = -1;  // (joined to a run it meets: a street is a chain of capsules)
        for (int q = ns - 1; q >= 0 && m < 0; q--)
          if (sa <= SR[q] + 1 && sb >= SL[q] - 1) m = q;
        if (m >= 0) SL[m] = sa < SL[m] ? sa : SL[m], SR[m] = sb > SR[m] ? sb : SR[m];
        else if (ns < 24) SL[ns] = (int16_t)sa, SR[ns++] = (int16_t)sb;
        else sa = xb + 1, sb = xb;  // (no room: pixel by pixel)
      }
    }
    if (lo > hi) {
      for (int x = xa; x <= xb; x++) GA[x] = CA[x] = 0;
      lo = xa, hi = xb;
    } else {
      for (; lo > xa; ) lo--, GA[lo] = CA[lo] = 0;
      for (; hi < xb; ) hi++, GA[hi] = CA[hi] = 0;
    }
    const float py = yc - c.ay, rg2 = c.rg * c.rg, ig = c.rg > c.rc ? 1 / (c.rg - c.rc) : 0;
    for (int x = xa; x <= xb; x++) {
      if (x == sa && (x = sb + 1) > xb) break;
      const float px = x + 0.5f - c.ax;
      float t = px * c.ux + py * c.uy;
      t = t < 0 ? 0 : t > c.L ? c.L : t;
      const float dx = px - c.ux * t, dy = py - c.uy * t, d2 = dx * dx + dy * dy;
      if (d2 >= rg2) continue;
      const float d = sqrtf(d2);
      float g = (c.rg - d) * ig;
      g = g > 1 ? 1 : g;
      float cv = c.rc + 0.5f - d;
      cv = cv < 0 ? 0 : cv > 1 ? 1 : cv;
      if (g > GA[x]) GA[x] = g;
      if (cv > CA[x]) CA[x] = cv;
    }
  }
  const float gpeak = ga * 2.6f;  // (the flat band's alpha × 2.6: a bit more light over the band than it had)
  const uint16_t cpx = px32(c32);
  for (int q = 0; q < ns; q++) halo_span(row, SL[q], SR[q], cpx);
  for (int x = lo; x <= hi; x++) {
    for (int q = 0; q < ns; q++)
      if (x >= SL[q] && x <= SR[q]) x = SR[q] + 1, q = -1;
    if (x > hi) break;
    uint16_t px = HALO_PX(row[x]);
    const int a = (int)(GA[x] * gpeak + 0.5f), b = (int)(CA[x] * 32 + 0.5f);
    if (a > 0) px = blend565(px, g32, a > 32 ? 32 : a);
    if (b > 0) px = blend565(px, c32, b);
    row[x] = HALO_PX(px);
  }
}
static bool car_top = false;  // this frame: home's mark is by the rider's arrow — the arrow is drawn after it, over it (draw_band)
// one row of the arrow's picture, or of its outline's
static void GM_HOT __attribute__((optimize("O2"), noinline)) car_fill(uint16_t *row, int y, const CarM &M, int x0, int x1, uint32_t c32) {
  if ((unsigned)(y - M.y) >= (unsigned)M.h) return;
  const uint8_t *m = M.m + (y - M.y) * M.w - M.x;
  const uint16_t cpx = px32(c32);
  if (x0 < M.x) x0 = M.x;
  if (x1 > M.x + M.w - 1) x1 = M.x + M.w - 1;
  for (int x = x0; x <= x1; x++) {
    const int c = m[x];
    if (c >= 32) row[x] = cpx;
    else if (c) row[x] = HALO_PX(blend565(HALO_PX(row[x]), c32, c));
  }
}
// the car on top of the route: its black outline (GTA: a black disc), then the arrow
static void GM_HOT __attribute__((optimize("O2"))) car_row(const Ctx &X, uint16_t *row, int y, int x0, int x1, int fkr) {
  if (y < X.car_y0 || y > X.car_y1 || !X.car) return;
  const float dy = y + 0.5f - X.disc_y;
  if (X.disc <= 0) car_fill(row, y, car_m[0], x0, x1, car_rim);
  else if (dy * dy < X.disc * X.disc) {
    const float h = fsqrt(X.disc * X.disc - dy * dy);
    span(row, X.disc_x - h, X.disc_x + h, x0, x1, car_rim, px32(car_rim), 32);
  }
  const uint32_t c32 = spread(HALO_PX(set_col[S_CAR]));
  car_fill(row, y, car_m[1], x0, x1, fkr < 256 ? fade32(c32, fkr) : c32);
}
// The frame's row — the route, the turn's arrow (draw_row: the same for a list that stayed in PSRAM, and the pictures'
// rows): the capsules that cross it here, layer by layer — the glow's union, then the cores
static bool opt_live = true;  // (gmap rows 0|1: A/B)
static float GL[2][256], GR[2][256];  // [core]: a row's intervals of one layer (not on the stack: 6 KB)
static void GM_HOT __attribute__((optimize("O2"))) live_row(int y) {
  Ctx &X = *C;
  const int fkr = fade_done && X.g_fade ? fade_k[y] : 256;
  if (!fkr) return;
  uint16_t *row = gm_row(y);
  const int x0 = hb.x0, x1 = hb.x1, b = y / HALO_ROWS;
  const float yc = y + 0.5f;
  uint16_t at[GM_ICAP];
  int n = 0;
  for (const uint16_t *q = X.cap_b + X.cap_at[b], *qe = X.cap_b + X.cap_at[b + 1]; q < qe; q++) {
    const CapBox &B = icbox[*q];
    if (y >= B.y0 && y <= B.y1 && x0 <= B.x1 && x1 >= B.x0) at[n++] = *q;
  }
  const int core = xPortGetCoreID() & 1;
  float *A = GL[core], *Z = GR[core];
  for (int k = 0; k < n;) {
    const uint8_t layer = X.caps[at[k]].layer;
    const int ga = lay_ga[layer];
    int m = 0, h = 0, k1 = k;
    float xl, xr;
    for (; k1 < n && X.caps[at[k1]].layer == layer; k1++) {  // (at[k …]: those that meet the row — the core pass asks only them)
      if (!cap_span(X.caps[at[k1]], yc, X.caps[at[k1]].rg, xl, xr) || xr <= x0 || xl >= x1 + 1) continue;
      at[k + h++] = at[k1];
      int j = m++;
      while (j > 0 && A[j - 1] > xl) A[j] = A[j - 1], Z[j] = Z[j - 1], j--;
      A[j] = xl, Z[j] = xr;
    }
    const uint32_t g32 = fkr < 256 ? fade32(lay_glow[layer], fkr) : lay_glow[layer], c32 = fkr < 256 ? fade32(lay_core[layer], fkr) : lay_core[layer];
    const uint16_t cpx = px32(c32);
    for (int i = 0; i < m;) {
      float l = A[i], r = Z[i++];
      while (i < m && A[i] <= r) r = Z[i] > r ? Z[i] : r, i++;
      if (ga) span(row, l, r, x0, x1, g32, ga >= 32 ? px32(g32) : 0, ga);
      else span(row, l, r, x0, x1, c32, cpx, 32);
    }
    for (int i = 0; ga && i < h; i++) {
      const Cap &c = X.caps[at[k + i]];
      if (c.rc > 0 && cap_span(c, yc, c.rc, xl, xr) && xr > x0 && xl < x1 + 1) span(row, xl, xr, x0, x1, c32, cpx, 32);
    }
    k = k1;
  }
  if (!car_top) car_row(X, row, y, x0, x1, fkr);
}
static void GM_HOT __attribute__((optimize("O2"))) draw_row(int y) {
  Ctx &X = *C;
  const int fkr = fade_done && X.g_fade ? fade_k[y] : 256;  // (< 256: the map here is faded, fade what goes on it)
  if (!fkr) return;  // (black: nothing to see)
  const int core = xPortGetCoreID() & 1;
  uint16_t *row = gm_row(y);
  const int x0 = hb.x0, x1 = hb.x1;
  const float yc = y + 0.5f;
  const int b = y / HALO_ROWS;
  {  // capsules: per layer the glow pass, then the core pass
    int k = X.cap_at[b];
    const int ke = X.cap_at[b + 1];
    while (k < ke) {
      const uint8_t layer = X.caps[X.cap_b[k]].layer;
      int k1 = k;
      while (k1 < ke && X.caps[X.cap_b[k1]].layer == layer) k1++;
      float xl, xr;
      const uint32_t g32 = fkr < 256 ? fade32(lay_glow[layer], fkr) : lay_glow[layer];
      const int ga = lay_ga[layer];
      if (in_pic) {  // the picture's roads by each pixel's distance, see pic_caps
        pic_caps(row, k, k1, yc, x0, x1, g32, ga, lay_core[layer]);
        k = k1;
        continue;
      }
      // (the core pass only over the capsules whose glow met this row and these columns: the core lies inside the glow)
      uint8_t hit[64];
      int nh = 0;
      {  // the glow: the union of the layer's intervals, blended once (capsules overlap at every joint)
        float *A = GL[core], *B = GR[core];
        int n = 0;
        for (int i = k; i < k1; i++) {
          const Cap &c = X.caps[X.cap_b[i]];
          if (!cap_span(c, yc, c.rg, xl, xr) || xr <= x0 || xl >= x1 + 1 || n >= 256) continue;
          if (nh < 64 && i - k < 256) hit[nh++] = (uint8_t)(i - k);
          else nh = 65;  // (too many: the core pass over all)
          int j = n++;
          while (j > 0 && A[j - 1] > xl) A[j] = A[j - 1], B[j] = B[j - 1], j--;
          A[j] = xl, B[j] = xr;
        }
        // (ga 0: a layer with no glow — the arrow on the road, its core as wide: the union is the core itself, once)
        const uint32_t k32 = ga ? g32 : fkr < 256 ? fade32(lay_core[layer], fkr) : lay_core[layer];
        for (int i = 0; i < n;) {
          float l = A[i], r = B[i++];
          while (i < n && A[i] <= r) r = B[i] > r ? B[i] : r, i++;
          if (ga) span(row, l, r, x0, x1, g32, ga >= 32 ? px32(g32) : 0, ga);
          else span(row, l, r, x0, x1, k32, px32(k32), 32);
        }
        if (!ga) nh = 0;
      }
      const uint32_t c32 = fkr < 256 ? fade32(lay_core[layer], fkr) : lay_core[layer];
      const uint16_t cpx = px32(c32);
      if (nh <= 64)
        for (int h = 0; h < nh; h++) {
          const Cap &c = X.caps[X.cap_b[k + hit[h]]];
          if (c.rc > 0 && cap_span(c, yc, c.rc, xl, xr) && xr > x0 && xl < x1 + 1) span(row, xl, xr, x0, x1, c32, cpx, 32);
        }
      else
        for (int i = k; i < k1; i++) {
          const Cap &c = X.caps[X.cap_b[i]];
          if (c.rc > 0 && cap_span(c, yc, c.rc, xl, xr) && xr > x0 && xl < x1 + 1) span(row, xl, xr, x0, x1, c32, cpx, 32);
        }
      k = k1;
    }
  }
  if (!car_top) car_row(X, row, y, x0, x1, fkr);
}

// ---------- the map drawn into a picture (north up), each frame turned onto the screen ----------
// The picture is a ring (15 Dec 2026): pixel (gu, gv) of the world's own grid at its zoom — g = (x + GM_GOFF) · z —
// lives at (gu & 1023, gv & 1023). What it holds is a rectangle V of that grid, at most 1024 a side; as the car goes,
// the job draws the strip ahead into the cells the strip behind gave up — nothing copied (the two pictures and their
// copying moved 8.3 M pixels for every 1.5 M drawn). The second picture is only for a new zoom (or a jump).
// Three rings, one a zoom, all kept drawn round the rider (18 Dec 2026, the user: "no blur at all when I switch the
// zoom, even two taps in a row"): a tap only changes which one the frame reads — nothing to wait for. To fit three,
// a ring holds 896, not 1024: cell g lives at g mod 896 (the job's own sum, a piece at a time); the frame's turn still
// reads through tables of 1024 with & 1023 — filled each layout for what V holds (V is at most 896 wide, so g & 1023
// names one cell of it)
#if GM_RECT  // (the 7-inch: 32 MB of PSRAM — three rings of 5.6 MB)
#define GM_CVS 1664
#define GM_RING 2048
#define GM_OVS 1024
#define GM_GOFF 3200.0f
#else
#define GM_CVS 896   // a ring: CVS × CVS, RGB565, PSRAM (1.7 MB each, three; the overview 1 MB)
#define GM_RING 1024 // the span of the frame's tables
#define GM_OVS 704   // the overview: the whole district at ~0.3 px a metre
#define GM_GOFF 2400.0f  // m: the world's grid starts this far west/north of the centre (every g ≥ 0: the map's edge, the
                         // look whose middle is 235 m ahead of the rider, half a ring at × 0.6 — 2000 was 50 m short)
#endif
#define GM_NR 3
#define GM_AHEAD 96  // px: how far ahead of the screen's middle a ring is aimed (448 − 96 − 31 the snap = 321 behind:
                     // the circle, 236, and a third more — a ring is read at up to × 1.36 while the zoom is on its way)
// The zooms, px a metre — three, as many as the rings the PSRAM holds, a ring each for ever (23 Dec 2026, the user: "two or
// three modes, but always switched ideally smooth"): a tap only changes which ring the frame reads, nothing is drawn for
// it. (21–23 Dec there were five, 1 and 2.4 too: the rings moved from zoom to zoom, and a fast tap showed a stretched one)
#define GM_NZ GM_NR
static const float GM_ZOOMS[GM_NZ] = {0.6f, 1.6f, 3.6f};
#define GM_RZ GM_ZOOMS  // (each ring's zoom)
static int zoom_at(float z) {  // the nearest of them
  int b = 0;
  for (int i = 1; i < GM_NZ; i++)
    if (fabsf(GM_ZOOMS[i] - z) < fabsf(GM_ZOOMS[b] - z)) b = i;
  return b;
}
static Pic pic_r[GM_NR], pic_ov;
static Pic *volatile front = &pic_r[1];      // the wanted zoom's ring
static const Pic *shown = &pic_r[1];         // what this frame's bands read (a ring — at rest the front; or the overview)
static volatile bool rg_ok[GM_NR];           // the ring holds a picture (false — to be drawn anew, whole)
static volatile bool rg_urgent[GM_NR];       // the circle is near its edge
static uint32_t *cv_roff;
PW_COLD(uint32_t, ov_roff, [GM_OVS]);   // (cv_: a ring's cells, PSRAM — the job's; ov_, fr_: the turn's, internal)
static uint16_t *cv_coff;
PW_COLD(uint16_t, ov_coff, [GM_OVS]);
static uint32_t fr_ro[GM_RING];              // the shown ring's cells by g & 1023, for what V holds (the layout fills)
static uint16_t fr_co[GM_RING];
static const int gm_pad = 2;  // (another one: blk_w's directions go with it)
static bool pic_init(Pic &p, int S, uint32_t *ro, uint16_t *co) {
  // A row of tiles GM_PAD tiles longer than the picture: the data cache (32 KB, 8 ways, 32-byte lines) is 32 groups of
  // 128 bytes — a tile — so a step of b tile rows and a tiles lands in group (b·PAD + a) mod 32. PAD 1 (till 15 Dec 2026)
  // fixed 90° but put the diagonal (a = −1, b = 1) in group 0: every tile of it in the same sets — the turn at 45° took
  // 51 ms a screen against 22 at 0–30°. PAD 5 (till 22 Dec 2026) did the same to b = 3, a = 1: at 18.4° off the axes, one
  // way round, the screen took 40 ms instead of 14 — five or six long frames in the middle of a turn. No PAD is good for
  // every angle (32 groups: the nearest step back into group 0 is at most ~5.8 tiles away, a screen's row is 58), so the
  // turn also reads a band in blocks of columns (blk_w): a part of a row fits the 8 ways. PAD 2: its poor angles are
  // narrow, 1–3°, and none is a direction the streets it is tried on run (3 has 11°, 4 has 50° — a whole straight street
  // at 54 frames a second); and it is 129 KB less than 5. `gmap spin` measures every angle
  const int tr = (S >> 3) + gm_pad;
  p.S = S, p.size = (uint32_t)(S >> 3) * tr * 64, p.ro = ro, p.co = co, p.ring = S == GM_CVS;
  p.px = (uint16_t *)heap_caps_aligned_calloc(GM_RECT ? 128 : 64, p.size, 2, MALLOC_CAP_SPIRAM);  // (a tile — whole cache lines: the P4's are 128 bytes, a tile each)
  if (!p.px) return false;
  for (int i = 0; i < S; i++) p.ro[i] = (uint32_t)(((i >> 3) * tr) << 6 | (i & 7) << 3), p.co[i] = (uint16_t)((i >> 3) << 6 | (i & 7));
  p.vu0 = p.vu1 = p.vv0 = p.vv1 = 0;
  return true;
}
static inline int cell(const Pic *P, int g) { return P->ring ? g % GM_CVS : g; }  // (g ≥ 0: GM_GOFF)
static inline int floor32(float v) { const int i = (int)(v + 65536) - 65536; return i & ~31; }
// The rectangle the frame may read (V as the layout saw it, for the shown picture) and the layouts counted: the job
// gives cells up (V made smaller), then waits two layouts before drawing into them — no band reads them after that
static int fv_u0, fv_u1, fv_v0, fv_v1;
static volatile uint32_t fv_seq = 0;
#if GM_ASIDE
static Pic pic_nx;  // the picture drawn aside; its memory changes places with a ring's
static bool nx_on = false, nx_ready = false, nx_pal = false;  // (it is being drawn; it is whole; the job's colours are the next theme's)
static int nx_key = 0, nx_i = 0, nx_try = 0;  // (its theme and tilt, its ring)
static int nx_far = -1;                       // (Tilt: the far rows' ring, drawn ahead too, where it lies)
static volatile bool jb_easy = false;         // (nothing on the screen waits for the picture being drawn: rests between its pieces)
static int jb_qu = 0, jb_qv = 0;             // (a quick picture's sides when it is not GM_QK square)
#endif
static uint16_t *cv_strip;  // one piece with a pixel of margin all round, drawn as the screen is, then smoothed in
static bool cv_ok = false, ov_ok = false, cv_had = false;  // (cv_had: a picture was shown since the start)
static uint16_t cv_bg;
// The job: a whole picture (the overview; a new zoom's ring — its middle first when quick): rows jb_ra..jb_rb,
// columns jb_ua..jb_ub of its grid
static Pic *jb_pic = nullptr;
static int jb_next = -1, jb_u = 0, jb_ra = 0, jb_rb = 0, jb_ua = 0, jb_ub = 0;

// The smoothing, [1 2 1] × [1 2 1] / 16: every edge two pixels soft (a hard one's stairs crawl as the map turns)
#define GM_SPR(px) ({ const uint32_t c_ = HALO_PX(px); (c_ | (c_ << 16)) & 0x07E0F81F; })
static void GM_HOT __attribute__((optimize("O2"))) smooth_piece(Pic *P, int c0, int u0, int w, int SW) {
  uint32_t *col = sp_col, (*sr)[GM_CVW + 2] = (uint32_t (*)[GM_CVW + 2])sp_sr;  // (one piece at a time)
  uint16_t *tl = sp_tl;
  for (int k = 0; k < 2; k++)
    for (int j = 0; j < SW; j++) sr[k][j] = GM_SPR(cv_strip[(size_t)k * SW + j]);
  for (int r8 = 0; r8 < GM_CVB; r8 += 8) {
    for (int r = r8; r < r8 + 8; r++) {
      uint32_t *a = sr[r % 3], *b = sr[(r + 1) % 3], *c = sr[(r + 2) % 3];
      const uint16_t *src = cv_strip + (size_t)(r + 2) * SW;
      for (int j = 0; j < SW; j++) {
        const uint32_t v = GM_SPR(src[j]);
        c[j] = v, col[j] = a[j] + 2 * b[j] + v;
      }
      uint16_t *o = tl + (r & 7) * 8;
      for (int i = 0; i < w; i++) {
        uint32_t t = col[i] + 2 * col[i + 1] + col[i + 2];
        t = (t >> 4) & 0x07E0F81F;
        o[(i >> 3) << 6 | (i & 7)] = HALO_PX((uint16_t)(t | (t >> 16)));
      }
    }
    uint16_t *d = P->px + P->ro[c0 + r8] + P->co[u0];
    for (int t = 0; t < (w >> 3); t++) memcpy(d + t * 64, tl + t * 64, 128);
  }
}
// One piece (grid rows gv0 .. gv0+CVB−1, columns gu0 .. gu0+w−1; never across an 896 line of the ring) of picture P:
// the screen's own code aimed at the piece (C — the job's context)
static uint64_t jb_cyc[6];  // (measure, the job: static, finish, areas, rows, smoothing, -)
static uint32_t jb_rpx, jb_strips;  // (pixels drawn; the ring's strips)
static volatile uint32_t jb_pieces = 0;  // (pieces drawn: did the job draw during a frame)
static void render_piece(Pic *P, int gv0, int gu0, int w) {
  Ctx &X = *C;
  uint32_t q0 = GM_CC0(), q1;
  jb_rpx += (uint32_t)w * GM_CVB, jb_pieces = jb_pieces + 1;
  const HaloBand s_hb = hb;
  const int SW = w + 2, H = GM_CVB + 2;  // (the margin: the smoothing reads every pixel's neighbours)
  const float z = P->z;
  X.v_px = P->ox, X.v_py = P->oy, X.v_cr = 1, X.v_sr = 0, X.v_z = z, X.v_ox = -(float)(gu0 - 1), X.VW = SW, X.VH = H;
  X.g_fade = false, X.car = false, X.disc = 0, X.v_cary = -(float)(gv0 - 1);
  in_pic = true;
  const float m = pad_at(z) / z, in = (pad_at(z) - 2) / z, wx0 = P->ox + (gu0 - 1) / z, wx1 = P->ox + (gu0 + w + 1) / z;
  const float wy0 = P->oy + (gv0 - 1) / z, wy1 = P->oy + (gv0 + GM_CVB + 1) / z;
  X.ncap = X.nedge = 0;
#if GM_TILES
  if (tl_on) tl_ring = P->ring ? (int8_t)(P - pic_r) : -1, tl_build(wx0 - m, wy0 - m, wx1 + m, wy1 + m, in);
  else
#endif
    build_static((int16_t)((wx0 - m) * MAP_UNIT), (int16_t)((wy0 - m) * MAP_UNIT), (int16_t)((wx1 + m) * MAP_UNIT),
                 (int16_t)((wy1 + m) * MAP_UNIT), (int16_t)(in * MAP_UNIT));
  q1 = GM_CC0(), jb_cyc[0] += q1 - q0, q0 = q1;
  build_finish();
  q1 = GM_CC0(), jb_cyc[1] += q1 - q0, q0 = q1;
  for (int b = 0; b * HALO_ROWS < H; b++) {
    const int rows = H - b * HALO_ROWS < HALO_ROWS ? H - b * HALO_ROWS : HALO_ROWS;
    hb.buf = cv_strip + (size_t)b * HALO_ROWS * SW, hb.y = b * HALO_ROWS, hb.rows = rows;
    hb.x0 = 0, hb.x1 = SW - 1, hb.bx = 0, hb.w = SW;
    for (int y = hb.y; y < hb.y + rows; y++) halo_span(gm_row(y), 0, SW - 1, PT_BG);
    areas_band(hb.y, hb.y + rows - 1);
    q1 = GM_CC0(), jb_cyc[2] += q1 - q0, q0 = q1;
    for (int y = hb.y; y < hb.y + rows; y++) draw_row(y);
    q1 = GM_CC0(), jb_cyc[3] += q1 - q0, q0 = q1;
  }
  smooth_piece(P, cell(P, gv0), cell(P, gu0), w, SW);
  jb_cyc[4] += GM_CC0() - q0;
  in_pic = false;
  hb = s_hb;
}
// Columns gu0 .. gu1−1 of the 32 rows from gv0: pieces of at most CVW, cut at the ring's 1024 lines
static void render_run(Pic *P, int gv0, int gu0, int gu1) {
  while (gu0 < gu1) {
    int w = gu1 - gu0 < GM_CVW ? gu1 - gu0 : GM_CVW;
    if (P->ring) {
      const int to_line = GM_CVS - gu0 % GM_CVS;
      if (w > to_line) w = to_line;
    }
    render_piece(P, gv0, gu0, w);
    gu0 += w;
  }
}
// The job's next piece; true — the job is done (V is the whole of it then)
static bool job_step() {
  const int w = jb_ub - jb_u < GM_CVW ? jb_ub - jb_u : GM_CVW;
  render_run(jb_pic, jb_next, jb_u, jb_u + w);
  if ((jb_u += w) >= jb_ub) jb_u = jb_ua, jb_next += GM_CVB;
  if (jb_next < jb_rb) return false;
  jb_pic->vv0 = jb_ra, jb_pic->vv1 = jb_rb, jb_pic->vu0 = jb_ua, jb_pic->vu1 = jb_ub;
  return true;
}
// The ring grown toward its target T (tu0, tv0: CVS a side), a strip at a time, the side most behind first. A strip:
// the far side's cells given up (V smaller), two layouts waited, the strip drawn piece by piece, then V takes it
static volatile bool tor_run = false;  // (the rings are grown: the job's loop, below)
static int ts_axis = 0, ts_side = 0, ts_a = 0, ts_w = 0, ts_r = 0, ts_c = 0;  // (0 — none, 1 — columns, 2 — rows)
static uint32_t ts_seq = 0;
// A strip waits till it is 128 wide (a piece's build reads its margin too: a 32-wide strip cost 3× its pixels) — the
// circle is ~400 px inside the ring's leading side, so it may lag that much; urgent (the circle near V's edge) — any
// Which ring: the front first, then the others (theirs at most 128 wide — the front never waits long behind them);
// only_front — while a whole picture is being drawn: just the front's urgent strips, between its pieces
static Pic *ts_pic = nullptr;
static int tor_step(bool only_front) {  // 0 — nothing to do, 1 — a piece drawn, 2 — waiting for the layouts
  Pic *const F = front;
  if (!ts_axis) {
    int k = -1, best = 0;
    bool urgent = false;
    Pic *P = nullptr;
    for (int n = 0; n < (only_front ? 1 : GM_NR) && k < 0; n++) {
      P = n == 0 ? F : &pic_r[(int)(F - pic_r) >= n ? n - 1 : n];
#if GM_ASIDE
      if (only_front && !rg_ok[F - pic_r]) {  // (the wanted zoom's is being drawn: the one on the screen meanwhile must not run out)
        const int si = (int)(shown - pic_r);
        if (si < 0 || si >= GM_NR) return 0;
        P = &pic_r[si];
      }
#endif
      const int ri = (int)(P - pic_r);
      if (!rg_ok[ri]) continue;
      urgent = rg_urgent[ri];
      if (only_front && !urgent) return 0;
      const int S = P->S, tu0 = P->tu0, tv0 = P->tv0;
      const int d[4] = {P->vu0 - tu0, tu0 + S - P->vu1, P->vv0 - tv0, tv0 + S - P->vv1};  // west, east, north, south
      best = urgent ? 31 : 127;
      for (int i = 0; i < 4; i++)
        if (d[i] > best) best = d[i], k = i;
    }
    if (k < 0) return 0;
    ts_pic = P;
    const int S = P->S;
    // (urgent — at most 96: V takes a strip only when all of it is drawn, and a 256 one, ~0.8 s, came after the circle
    // had left the ring — a new route the other way, half a second of the overview)
    const int wmax = urgent ? 96 : P == F ? 256 : 128;
    ts_w = (best & ~31) < wmax ? best & ~31 : wmax;
    ts_axis = k < 2 ? 1 : 2, ts_side = k & 1 ? 1 : -1, ts_seq = 0;
    volatile int &lo = ts_axis == 1 ? P->vu0 : P->vv0, &hi = ts_axis == 1 ? P->vu1 : P->vv1;
    ts_a = ts_side > 0 ? hi : lo - ts_w;
    if (hi - lo + ts_w > S) {  // give up the far side's cells (one number changed: the frame reads it whole)
      if (ts_side > 0) lo = hi + ts_w - S;
      else hi = lo - ts_w + S;
      __sync_synchronize();
      ts_seq = fv_seq + 2;
    }
    ts_r = ts_axis == 1 ? P->vv0 : ts_a, ts_c = P->vu0;
  }
  Pic *const P = ts_pic;
  if (only_front && P != F && !(GM_ASIDE && P == shown)) return 0;  // (another ring's strip: it waits)
  if (ts_seq && (int32_t)(fv_seq - ts_seq) < 0) return 2;
  if (ts_axis == 1) {
    if (ts_r < P->vv1) render_run(P, ts_r, ts_a, ts_a + ts_w), ts_r += GM_CVB;
    if (ts_r < P->vv1) return 1;
    if (ts_side > 0) P->vu1 = P->vu1 + ts_w;
    else P->vu0 = P->vu0 - ts_w;
  } else {
    const int e = ts_c + GM_CVW < P->vu1 ? ts_c + GM_CVW : P->vu1;
    if (ts_c < e) render_run(P, ts_r, ts_c, e);
    if ((ts_c = e) >= P->vu1) ts_c = P->vu0, ts_r += GM_CVB;
    if (ts_r < ts_a + ts_w) return 1;
    if (ts_side > 0) P->vv1 = P->vv1 + ts_w;
    else P->vv0 = P->vv0 - ts_w;
  }
  ts_axis = 0, jb_strips++;
  return 1;
}

#if GM_TILES
static void canvas_stop();
static void job_go();
static float home_x, home_y;
// (the tiles' world moved under the rider by whole steps: everything that is a place in it moves along — the frame's
// task, the job stopped. The rings: by whole numbers of their cells, so what they hold stays where it lies)
static void tl_shift_world(float dx, float dy) {
  for (int i = 0; i < rt.n; i++) rt.x[i] += dx, rt.y[i] += dy;
  sn_x += dx, sn_y += dy;
  nv_fx += dx, nv_fy += dy, fr_x += dx, fr_y += dy, gps.fx += dx, gps.fy += dy, home_x += dx, home_y += dy;
  portENTER_CRITICAL(&nav_mux);
  if (ex)
    for (int i = 0; i < ex->n; i++) ex->x[i] += dx, ex->y[i] += dy;
  portEXIT_CRITICAL(&nav_mux);
  for (int i = 0; i < GM_NR; i++) {
    Pic &P = pic_r[i];
    const int du = (int)lroundf(dx * GM_RZ[i]), dv = (int)lroundf(dy * GM_RZ[i]);
    P.vu0 = P.vu0 + du, P.vu1 = P.vu1 + du, P.vv0 = P.vv0 + dv, P.vv1 = P.vv1 + dv, P.tu0 += du, P.tv0 += dv;
  }
#if GM_ASIDE
  nx_on = nx_ready = false;  // (the one drawn aside: anew, it is of the old place)
#endif
}
#include "gpsmap_tiles.h"
#endif
// Pictures are drawn on core 0 in its spare time: a task below the engine's helper (which draws core 0's half of every
// band and takes the core whenever it needs it), with its own Ctx; in the page — in the layout, a few ms a frame.
// jb_state: 0 — no picture (the ring grown, if tor_run), 1 — drawing one, 2 — done, the layout takes it (between
// frames: nothing reads the pictures then)
static volatile int jb_state = 0;
static volatile int pw_st = 0;  // an outline made ahead (rd_ahead): the same three
static volatile int st_st = 0;  // the street's name along the rim (rd_street): 0 — nothing, 1 — asked, 2 — made: the layout takes it
static volatile bool jb_cancel = false, jb_busy = false;
// The ring gives way: while the car is far from its edge ahead, the job rests after each piece as long as the piece
// took — its picture writes evict the lines the frame's turn reads
static volatile bool jb_pace = false;
static bool opt_pace = true;  // (gmap pace 0|1: A/B)
static volatile bool opt_nojob = false;  // (gmap job 0|1: A/B — the job stands still)
#if GM_ASIDE
static const Theme &theme_of(int n, bool tilt);
static void pic_theme(const Theme &p, bool tilt);
// (the old map must not run out while the next theme's picture is drawn: its strips go between that one's pieces, in its own colours)
static inline bool aside_on() { return nx_pal; }
static int strip_step(bool only_front) {
  if (!nx_pal) return tor_step(only_front);
  pic_theme(TH, tilt_on);
  const int did = tor_step(only_front);
  pic_theme(theme_of(nx_key & 255, nx_key > 255), nx_key > 255);
  return did;
}
#else
#define strip_step tor_step
static inline bool aside_on() { return false; }
#endif
#ifndef __EMSCRIPTEN__
static TaskHandle_t jb_task = nullptr;
static void st_make();  // (the street along the rim, asked for by the layout: below)
static void pw_make();  // (… a letter's outline)
static volatile bool chk_req = false;
static void chk_run() {  // (debug, gmap check: on the job's core and stack, the rows as the job draws them)
  Pic *P = front;
  const int u0 = P->vu0, u1 = P->vu1, CW = u1 - u0;
  uint16_t *keep = ps<uint16_t>(GM_CVB * CW);
  if (!keep) return;
  int bad = 0, all = 0, shown = 0;
  for (int v = P->vv0; v < P->vv1; v += GM_CVB) {
    for (int r = 0; r < GM_CVB; r++)
      for (int c = 0; c < CW; c++) keep[r * CW + c] = P->px[P->ro[cell(P, v + r)] + P->co[cell(P, u0 + c)]];
    for (int u = u0; u < u1; u += GM_CVW) render_run(P, v, u, u + GM_CVW < u1 ? u + GM_CVW : u1);
    for (int c0 = 0; c0 < CW; c0 += 32) {
      int diff = 0;
      for (int r = 0; r < GM_CVB; r++)
        for (int c = c0; c < c0 + 32; c++) diff += keep[r * CW + c] != P->px[P->ro[cell(P, v + r)] + P->co[cell(P, u0 + c)]];
      all++;
      if (diff) {
        bad++;
        if (shown++ < 30) LOG("gmap check: u %d v %d — %d px\n", u0 + c0, v, diff);
      }
    }
    vTaskDelay(1);
  }
  free(keep);
  LOG("gmap check: %d of %d cells differed (V %d..%d × %d..%d, T %d × %d), drawn anew\n", bad, all, P->vu0, P->vu1, P->vv0,
      P->vv1, P->tu0, P->tv0);
}
static void job_task(void *) {
  C = &ctx_job;
  uint32_t yielded = millis();
  for (;;) {
    if (opt_nojob) {
      vTaskDelay(20), yielded = millis();
      continue;
    }
    jb_busy = true;
    const uint32_t t0 = millis();
    int did = 0;
    if (jb_state == 1 || st_st == 1 || pw_st == 1) halo_fast(200);  // (a picture being made while the screen may be still)
    if (st_st == 1) st_make();
    else if (pw_st == 1) pw_make();
    if (chk_req && jb_state != 1) {
      chk_run(), chk_req = false;
      continue;
    }
    if (jb_state == 1) {
#if GM_ASIDE
      if (jb_cancel) jb_cancel = false, jb_state = 0, did = 1;  // (told while it rested)
      else
#endif
      if (!jb_cancel && tor_run && strip_step(true) == 1) did = 1;  // (the front's edge is near: its strip first)
      else {
        const bool done = job_step();
        if (jb_cancel) jb_cancel = false, jb_state = 0;
        else if (done) jb_state = 2;
        did = 1;
#if GM_ASIDE
        if (jb_easy && jb_state == 1) {
          const uint32_t d = millis() - t0;
          jb_busy = false;
          ulTaskNotifyTake(pdTRUE, d < 1 ? 1 : d > 20 ? 20 : d), yielded = millis();  // (canvas_stop wakes it)
          continue;
        }
#endif
      }
    } else if (jb_state == 0 && tor_run) {
      did = strip_step(false);
#if GM_TILES
      if (did == 0 && !(GM_ASIDE && aside_on())) did = tl_repair();  // (a tile came after its place was drawn)
#endif
      if (did == 1 && jb_pace) {
        const uint32_t d = millis() - t0;
        jb_busy = false;
        vTaskDelay(d < 1 ? 1 : d > 20 ? 20 : d), yielded = millis();
        continue;
      }
    }
    jb_busy = false;
    if (did == 0) {
      ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(100));  // (asleep until a job: no wake a tick)
      yielded = millis();
    } else if (did == 2 || millis() - yielded > 40) vTaskDelay(1), yielded = millis();  // (core 0's idle task: the watchdog)
  }
}
#endif
static void job_go() {
#ifndef __EMSCRIPTEN__
  if (jb_task) xTaskNotifyGive(jb_task);
#endif
}
static bool st_away() {
#ifndef __EMSCRIPTEN__
  return jb_task && !opt_nojob;
#else
  return false;
#endif
}

static uint32_t st_t0 = 0, st_last = 0, st_max = 0, st_pics = 0, st_frames = 0, st_ovf = 0, st_soft = 0;  // (gmap stat: the pictures)
static uint32_t zm_all = 0, zm_worst = 0, fr_most = 0;  // (the ride log, navlink.h: ms with no map and the longest — since the start; the longest frame — since the last line)
static uint32_t zm_none = 0, zm_run = 0, zm_most = 0, zm_soft = 0, zm_sharp = 0;  // (gmap zooms: ms with no map on the screen — all, now, the longest; the longest till a zoom is sharp)
static uint32_t ms_n[2][3][2], ms_miss[2][3][2];  // [turning][angle: 0–7°, –23°, –45°][job drawing]
static void canvas_take() {  // (the layout, jb_state 2: the job rests)
  if (jb_pic == &pic_ov) ov_ok = true;
  else {
    st_last = millis() - st_t0, st_max = st_last > st_max ? st_last : st_max, st_pics++;
    rg_ok[jb_pic - pic_r] = true, cv_ok = true;
  }
  jb_next = -1, jb_state = 0;
}
// Stop the job (it ends its piece) — the pictures are the layout's now
static void canvas_stop() {
  tor_run = false;
#ifndef __EMSCRIPTEN__
  if (jb_state == 1) jb_cancel = true;
#if GM_ASIDE
  if (jb_state == 1 && jb_task) xTaskNotifyGive(jb_task);  // (it may be resting)
#endif
  while (jb_state == 1 || jb_busy) vTaskDelay(1);
#else
  if (jb_state == 1) jb_state = 0;
#endif
  jb_cancel = false, ts_axis = 0;
}
#if GM_ASIDE
// Half the box of the turned screen (px of the screen): a street along the grid asks 512 × 300, not the corners' circle
static inline void screen_box(float cr, float sr, float &hu, float &hv) {
  cr = fabsf(cr), sr = fabsf(sr), hu = cr * CX + sr * CY, hv = sr * CX + cr * CY;
}
#endif
// Is there a picture that holds the screen's circle at the camera's zoom z (the middle (mx, my) px from the rider)
static bool zoom_held(float z, float px, float py, float mx, float my) {
#if GM_ASIDE
  if (look == LK_TILT) {  // (each row takes whichever picture there is: the wanted ring is enough)
    int w = 0;
    for (int i = 1; i < GM_NR; i++)
      if (fabsf(GM_RZ[i] - opt_zoom) < fabsf(GM_RZ[w] - opt_zoom)) w = i;
    return rg_ok[w];
  }
#endif
  z *= gm_vs;
  for (int i = 0; i < GM_NR; i++) {
    const Pic &P = pic_r[i];
    if (!rg_ok[i]) continue;
#if GM_ASIDE
    float hu, hv;
    screen_box(ctx_frame.v_cr, ctx_frame.v_sr, hu, hv);
    const float cu = P.z * (px + mx / z - P.ox), cv = P.z * (py + my / z - P.oy);
    hu = hu * P.z / z + 12, hv = hv * P.z / z + 12;  // (12: the frame's own turn, not known here yet)
    if (cu - hu >= P.vu0 && cu + hu <= P.vu1 && cv - hv >= P.vv0 && cv + hv <= P.vv1) return true;
#else
    const float rad = (float)GM_R * P.z / z + 2, cu = P.z * (px + mx / z - P.ox), cv = P.z * (py + my / z - P.oy);
    if (cu - rad >= P.vu0 && cu + rad <= P.vu1 && cv - rad >= P.vv0 && cv + rad <= P.vv1) return true;
#endif
  }
  return false;
}
// A ring's target: CVS a side round (cx, cy), on the grid's 32s
static void pic_target(Pic *P, float cx, float cy) {
  P->tu0 = floor32((cx + GM_GOFF) * P->z - GM_CVS / 2), P->tv0 = floor32((cy + GM_GOFF) * P->z - GM_CVS / 2);
#if GM_ASIDE
  if (P->tu0 < 0) P->tu0 = 0;  // (the grid's own edge: a cell below 0 is outside the picture's memory)
  if (P->tv0 < 0) P->tv0 = 0;
#endif
}
// quick (a new zoom, a jump): only what the screen's circle needs first — GM_QK a side round (qx, qy), where the circle
// will be when it is drawn, kept inside the target; the ring's strips grow the rest (18 Dec 2026: was the middle 768 of
// the target, 1.6–2.7 s of a stretched picture or the overview after every tap)
#if GM_RECT
#define GM_QK 1280
#else
#define GM_QK 576  // (the circle 472 + 52 a side: 16 the snap, 36 the ride while it is drawn)
#endif
static void canvas_start(Pic *P, float cx, float cy, float z, bool quick, float qx = 0, float qy = 0) {
  P->z = z, st_t0 = millis();
  P->vu0 = P->vu1 = P->vv0 = P->vv1 = 0;  // (holds nothing till it is done)
  int u0, v0, n;
  if (P->ring) {
    P->ox = P->oy = -GM_GOFF;
    pic_target(P, cx, cy);
    u0 = P->tu0, v0 = P->tv0, n = GM_CVS;
    if (quick) {
      n = GM_QK;
#if GM_ASIDE
      if (jb_qu) {
        u0 = floor32((qx + GM_GOFF) * z - jb_qu / 2 + 16), v0 = floor32((qy + GM_GOFF) * z - jb_qv / 2 + 16);
        if (u0 < 0) u0 = 0;  // (Tilt's far box at the world's edge: 24 Dec 2026, a crash)
        if (v0 < 0) v0 = 0;
        jb_pic = P, jb_ra = jb_next = v0, jb_rb = v0 + jb_qv, jb_ua = jb_u = u0, jb_ub = u0 + jb_qu;
        jb_state = 1;
        return;
      }
#endif
      u0 = floor32((qx + GM_GOFF) * z - GM_QK / 2 + 16), v0 = floor32((qy + GM_GOFF) * z - GM_QK / 2 + 16);
      u0 = u0 < P->tu0 ? P->tu0 : u0 > P->tu0 + GM_CVS - n ? P->tu0 + GM_CVS - n : u0;
      v0 = v0 < P->tv0 ? P->tv0 : v0 > P->tv0 + GM_CVS - n ? P->tv0 + GM_CVS - n : v0;
    }
  } else P->ox = cx - P->S / (2 * z), P->oy = cy - P->S / (2 * z), u0 = v0 = 0, n = P->S;
  jb_pic = P, jb_ra = jb_next = v0, jb_rb = v0 + n, jb_ua = jb_u = u0, jb_ub = u0 + n;
  jb_state = 1;
}
// The first picture, at once: drawn by the job on core 0 while the frame waits (~1 s, as when it was drawn here). Drawn
// here, in the frame task, it came out wrong in ~800 of its 1024 cells, every time (15 Dec 2026: `gmap first` +
// `gmap check`; the user saw blurred, sheared blocks round home after each start); the job draws the same cells right
// quick (20 Dec 2026: a theme's change) — only what the circle needs: the standstill 0.65 s → ~0.3; the strips grow the rest
static void canvas_now(Pic *P, float cx, float cy, float z, bool quick = false, float qx = 0, float qy = 0) {
  canvas_stop();
#ifndef __EMSCRIPTEN__
  if (jb_task) {
    canvas_start(P, cx, cy, z, quick, qx, qy), job_go();
    while (jb_state == 1) vTaskDelay(1);
    if (jb_state == 2) canvas_take();
    return;
  }
#endif
  Ctx *was = C;
  C = &ctx_job;  // (the job's lists: the task is stopped)
  canvas_start(P, cx, cy, z, quick, qx, qy);
  while (!job_step()) {}
  C = was;
  jb_state = 2, canvas_take();
}

// The band from a picture: the inverse of the screen's turn, nearest pixel, 16.16 fixed point, the fade on the way.
// U, V — the grid's own (the ring: & 1023, one extui as the >> 16 was); only what V held at the layout is read
// The turn's inner runs, apart (15 Dec 2026): inside the band's loop the compiler ran out of registers and loaded the
// three tables' addresses from the stack for every pixel
template <uint32_t MK>
static void GM_HOT __attribute__((optimize("O2"), noinline)) run_plain(uint16_t *o, int n, int32_t U, int32_t V, int32_t dU,
                                                                       int32_t dV, const uint16_t *pic, const uint32_t *RO,
                                                                       const uint16_t *CO) {
#ifdef CONFIG_IDF_TARGET_ESP32P4
  // (four at a time: each step of the four together, so no load waits for the one before it; two pixels a store. The very
  // same pixels: 24 Dec 2026)
  if (n > 0 && ((uintptr_t)o & 2)) *o++ = pic[RO[((uint32_t)V >> 16) & MK] + CO[((uint32_t)U >> 16) & MK]], U += dU, V += dV, n--;
  const uint8_t *ro = (const uint8_t *)RO, *co = (const uint8_t *)CO;
  constexpr uint32_t MR = (uint32_t)MK << 2, MC = (uint32_t)MK << 1;
  const int32_t dU2 = 2 * dU, dV2 = 2 * dV, dU3 = 3 * dU, dV3 = 3 * dV, dU4 = 4 * dU, dV4 = 4 * dV;
  uint32_t *w = (uint32_t *)o;
  for (; n >= 4; n -= 4, w += 2, U += dU4, V += dV4) {
    const uint32_t r0 = *(const uint32_t *)(ro + ((uint32_t)V >> 14 & MR)), r1 = *(const uint32_t *)(ro + ((uint32_t)(V + dV) >> 14 & MR));
    const uint32_t r2 = *(const uint32_t *)(ro + ((uint32_t)(V + dV2) >> 14 & MR)), r3 = *(const uint32_t *)(ro + ((uint32_t)(V + dV3) >> 14 & MR));
    const uint32_t c0 = *(const uint16_t *)(co + ((uint32_t)U >> 15 & MC)), c1 = *(const uint16_t *)(co + ((uint32_t)(U + dU) >> 15 & MC));
    const uint32_t c2 = *(const uint16_t *)(co + ((uint32_t)(U + dU2) >> 15 & MC)), c3 = *(const uint16_t *)(co + ((uint32_t)(U + dU3) >> 15 & MC));
    const uint32_t p0 = pic[r0 + c0], p1 = pic[r1 + c1], p2 = pic[r2 + c2], p3 = pic[r3 + c3];
    w[0] = p0 | p1 << 16, w[1] = p2 | p3 << 16;
  }
  o = (uint16_t *)w;
#endif
  for (int j = 0; j < n; j++, U += dU, V += dV) o[j] = pic[RO[((uint32_t)V >> 16) & MK] + CO[((uint32_t)U >> 16) & MK]];
}
#if (defined(CONFIG_IDF_TARGET_ESP32S3) || defined(CONFIG_IDF_TARGET_ESP32P4)) && !defined(__EMSCRIPTEN__)
// The same run by the S3's vector unit, eight pixels at a time (22 Dec 2026, the user: "GTA by day lags, the turns most of
// all" — the turn's 14 instructions a pixel were 5 ms of each core's frame; here ~7). The cells' addresses are worked out,
// not looked up: a pixel (u, v) of a picture lies at tile (v >> 3) · tr + (u >> 3), row v & 7, column u & 7 (pic_init); the
// ring's own cells — so a run is cut where it crosses the ring's edge (run_pic). U and V stay the 16.16 of the plain run:
// the very same pixels (`gmap simd` compares them)
#define GM_SIMD 1
struct alignas(16) VRun {
  int32_t U[4], V[4];
  uint16_t m7[8];
  int32_t dU0[4], dV1[4], dU1[4], dV2[4];  // (four pixels' steps, in the order the loop reads them)
  uint16_t kh[8], kl[8];
  int32_t base[4], dU2[4];
};
static void GM_HOT vrun_set(VRun &K, const uint16_t *pic, int tr, int32_t dU, int32_t dV) {
  for (int i = 0; i < 8; i++) K.m7[i] = 7, K.kh[i] = i < 4 ? 1 : tr, K.kl[i] = i < 4 ? 1024 : 8192;
  for (int i = 0; i < 4; i++) K.dU0[i] = K.dU1[i] = K.dU2[i] = 4 * dU, K.dV1[i] = K.dV2[i] = 4 * dV, K.base[i] = (int32_t)(uintptr_t)pic;
}
#ifdef CONFIG_IDF_TARGET_ESP32P4
// The P4's (24 Dec 2026): the S3's loop below, step for step, in its own vector commands. Tiles are unsigned here: a ring
// of 1664 has more than 32767 of them. PIE takes only a0–a5 and s0–s1; the shifts wait in registers
static void GM_HOT __attribute__((noinline)) vrun(uint16_t *o, int n8, const VRun *K) {
  register const void *k __asm__("a0") = K;
  register uint32_t a __asm__("a1"), b __asm__("a2"), c __asm__("a3"), d __asm__("a4");
  register uint32_t s3 __asm__("a5") = 3, s0 __asm__("s0") = 0, s9 __asm__("s1") = 9;
  __asm__ volatile(
      "esp.vld.128.ip q0, a0, 16\n"
      "esp.vld.128.ip q1, a0, 16\n"
      "esp.vld.128.ip q7, a0, 16\n"
      "esp.vld.128.ip q6, a0, 16\n"
      "1:\n"
      "esp.orq q2, q0, q0\n"
      "esp.orq q3, q1, q1\n"
      "esp.vadd.s32.ld.incp q6, a0, q0, q0, q6\n"
      "esp.vunzip.16 q2, q3\n"
      "esp.vadd.s32.ld.incp q6, a0, q1, q1, q6\n"
      "esp.orq q4, q0, q0\n"
      "esp.orq q5, q1, q1\n"
      "esp.vadd.s32.ld.incp q6, a0, q0, q0, q6\n"
      "esp.vunzip.16 q4, q5\n"
      "esp.vadd.s32.ld.incp q6, a0, q1, q1, q6\n"
      "esp.andq q2, q3, q7\n"
      "esp.andq q4, q5, q7\n"
      "esp.xorq q3, q3, q2\n"
      "esp.xorq q5, q5, q4\n"
      "esp.movx.w.sar a5\n"
      "esp.vmul.u16 q3, q3, q6\n"
      "esp.vmul.u16.ld.incp q6, a0, q5, q5, q6\n"
      "esp.movx.w.sar s0\n"
      "esp.vmul.u16 q2, q2, q6\n"
      "esp.vmul.u16.ld.incp q6, a0, q4, q4, q6\n"
      "esp.vzip.16 q2, q3\n"
      "esp.vzip.16 q4, q5\n"
      "esp.vadd.u32 q2, q2, q3\n"
      "esp.vadd.u32 q4, q4, q5\n"
      "esp.movx.w.sar s1\n"
      "esp.vsr.u32 q2, q2\n"
      "esp.vsr.u32 q4, q4\n"
      "esp.vadd.u32 q2, q2, q6\n"
      "esp.vadd.u32.ld.incp q6, a0, q4, q4, q6\n"
      "addi a0, a0, -112\n"
      "esp.movi.32.a q2, a1, 0\n"
      "esp.movi.32.a q2, a2, 1\n"
      "esp.movi.32.a q2, a3, 2\n"
      "esp.movi.32.a q2, a4, 3\n"
      "lhu a1, 0(a1)\n"
      "lhu a2, 0(a2)\n"
      "lhu a3, 0(a3)\n"
      "lhu a4, 0(a4)\n"
      "sh a1, 0(%[o])\n"
      "sh a2, 2(%[o])\n"
      "sh a3, 4(%[o])\n"
      "sh a4, 6(%[o])\n"
      "esp.movi.32.a q4, a1, 0\n"
      "esp.movi.32.a q4, a2, 1\n"
      "esp.movi.32.a q4, a3, 2\n"
      "esp.movi.32.a q4, a4, 3\n"
      "lhu a1, 0(a1)\n"
      "lhu a2, 0(a2)\n"
      "lhu a3, 0(a3)\n"
      "lhu a4, 0(a4)\n"
      "addi %[n], %[n], -1\n"
      "sh a1, 8(%[o])\n"
      "sh a2, 10(%[o])\n"
      "sh a3, 12(%[o])\n"
      "sh a4, 14(%[o])\n"
      "addi %[o], %[o], 16\n"
      "bnez %[n], 1b\n"
      : [o] "+r"(o), [n] "+r"(n8), "+r"(k), "=&r"(a), "=&r"(b), "=&r"(c), "=&r"(d)
      : "r"(s3), "r"(s0), "r"(s9)
      : "memory");
}
#else
static void GM_HOT __attribute__((noinline)) vrun(uint16_t *o, int n8, const VRun *K) {
  uint32_t a, b, c, d;
  const void *k = K;
  asm volatile(
      "ee.vld.128.ip q0, %[k], 16\n"  // U of pixels 0–3
      "ee.vld.128.ip q1, %[k], 16\n"  // V
      "ee.vld.128.ip q7, %[k], 16\n"  // 7 in each half
      "ee.vld.128.ip q6, %[k], 16\n"  // 4 dU
      "loopnez %[n], 1f\n"
      "mv.qr q2, q0\n"
      "mv.qr q3, q1\n"
      "ee.vadds.s32.ld.incp q6, %[k], q0, q0, q6\n"
      "ee.vunzip.16 q2, q3\n"         // q3: the whole parts u0–3, v0–3
      "ee.vadds.s32.ld.incp q6, %[k], q1, q1, q6\n"
      "mv.qr q4, q0\n"
      "mv.qr q5, q1\n"
      "ee.vadds.s32.ld.incp q6, %[k], q0, q0, q6\n"
      "ee.vunzip.16 q4, q5\n"         // q5: u4–7, v4–7
      "ee.vadds.s32.ld.incp q6, %[k], q1, q1, q6\n"
      "ee.andq q2, q3, q7\n"          // inside the tile
      "ee.andq q4, q5, q7\n"
      "ee.xorq q3, q3, q2\n"          // the tile
      "ee.xorq q5, q5, q4\n"
      "ssai 3\n"
      "ee.vmul.u16 q3, q3, q6\n"      // u >> 3 and (v >> 3) · tr: in tiles
      "ee.vmul.u16.ld.incp q6, %[k], q5, q5, q6\n"
      "ssai 0\n"
      "ee.vmul.u16 q2, q2, q6\n"      // (u & 7) << 10, (v & 7) << 13
      "ee.vmul.u16.ld.incp q6, %[k], q4, q4, q6\n"
      "ee.vzip.16 q2, q3\n"           // tiles << 16 | inside: u's half, v's half
      "ee.vzip.16 q4, q5\n"
      "ee.vadds.s32 q2, q2, q3\n"
      "ee.vadds.s32 q4, q4, q5\n"
      "ssai 9\n"
      "ee.vsr.32 q2, q2\n"            // bytes from the picture's start
      "ee.vsr.32 q4, q4\n"
      "ee.vadds.s32 q2, q2, q6\n"
      "ee.vadds.s32.ld.incp q6, %[k], q4, q4, q6\n"
      "addi %[k], %[k], -112\n"
      "ee.movi.32.a q2, %[a], 0\n"
      "ee.movi.32.a q2, %[b], 1\n"
      "ee.movi.32.a q2, %[c], 2\n"
      "ee.movi.32.a q2, %[d], 3\n"
      "l16ui %[a], %[a], 0\n"
      "l16ui %[b], %[b], 0\n"
      "l16ui %[c], %[c], 0\n"
      "l16ui %[d], %[d], 0\n"
      "s16i %[a], %[o], 0\n"
      "s16i %[b], %[o], 2\n"
      "s16i %[c], %[o], 4\n"
      "s16i %[d], %[o], 6\n"
      "ee.movi.32.a q4, %[a], 0\n"
      "ee.movi.32.a q4, %[b], 1\n"
      "ee.movi.32.a q4, %[c], 2\n"
      "ee.movi.32.a q4, %[d], 3\n"
      "l16ui %[a], %[a], 0\n"
      "l16ui %[b], %[b], 0\n"
      "l16ui %[c], %[c], 0\n"
      "l16ui %[d], %[d], 0\n"
      "s16i %[a], %[o], 8\n"
      "s16i %[b], %[o], 10\n"
      "s16i %[c], %[o], 12\n"
      "s16i %[d], %[o], 14\n"
      "addi %[o], %[o], 16\n"
      "1:\n"
      : [o] "+r"(o), [k] "+r"(k), [a] "=&r"(a), [b] "=&r"(b), [c] "=&r"(c), [d] "=&r"(d)
      : [n] "r"(n8)
      : "memory");
}
#endif
// A row's run: U, V — 16.16 from (u_0, v_0) of the picture's grid; ring — its cells are the grid's modulo GM_CVS
static void GM_HOT __attribute__((optimize("O2"))) run_pic(uint16_t *o, int n, int32_t U, int32_t V, int32_t dU, int32_t dV, const uint16_t *pic,
                                                          int tr, bool ring, int u_0, int v_0, VRun &K) {
  constexpr int32_t edge = GM_CVS << 16;
  while (n > 0) {
    int m = n;
    int32_t u = U, v = V;
    if (ring) {
      const int gu = (U >> 16) + u_0, gv = (V >> 16) + v_0;
      u = (gu % GM_CVS) << 16 | (U & 0xFFFF), v = (gv % GM_CVS) << 16 | (V & 0xFFFF);
      int32_t e = u + (m - 1) * dU;
      if (e >= edge) m = (edge - 1 - u) / dU + 1;
      else if (e < 0) m = u / -dU + 1;
      e = v + (m - 1) * dV;
      if (e >= edge) m = (edge - 1 - v) / dV + 1;
      else if (e < 0) m = v / -dV + 1;
    }
    U += m * dU, V += m * dV, n -= m;
    if (const int n8 = m >> 3) {
      K.U[0] = u, K.U[1] = u + dU, K.U[2] = u + 2 * dU, K.U[3] = u + 3 * dU;
      K.V[0] = v, K.V[1] = v + dV, K.V[2] = v + 2 * dV, K.V[3] = v + 3 * dV;
      vrun(o, n8, &K);
      const int q = n8 * 8;
      o += q, u += q * dU, v += q * dV, m -= q;
    }
    for (; m > 0; m--, u += dU, v += dV) {
      const int a = u >> 16, b = v >> 16;
      *o++ = pic[((b >> 3) * tr + (a >> 3)) * 64 + (b & 7) * 8 + (a & 7)];
    }
  }
}
#else
#define GM_SIMD 0
#endif
static bool opt_simd = true;  // (gmap simd 0|1: A/B)
static int opt_blk = 0;       // (gmap blk N: A/B; 0 — as it is)
// The turn's blocks (gm_pad's story): alike, at most `wide` columns; 80 where a row runs along a step that comes back to
// the same lines soon — (2, −1), (2, 7) and (6, 5) tiles for PAD 2, within 2–3.5°. The flat map: 160, half of what a core
// draws; Tilt: whole rows (its rows lie apart, the blocks only cost it). cu, sv: a row's direction, 16.16
static inline int blk_w(int x0, int x1, int32_t cu, int32_t sv, int wide = 160) {
#ifdef CONFIG_IDF_TARGET_ESP32P4
  // (each run's start is dear here: 160 took 22.5 ms a screen, 256 — 21, whole rows — 20; but whole rows at 60.5° put both
  // cores' lines in the same sets of the cache — 50 ms a frame instead of 20, a jerk in a turn. 256: 24 at most. 24 Dec 2026)
  if (!opt_blk) {
    const int w = x1 - x0 + 1, n = wide >= HALO_W ? 1 : (w + 255) / 256;  // (Tilt: whole rows — each has a scale of its own)
    return n < 2 ? w : ((w + n - 1) / n + 7) & ~7;
  }
#endif
  const auto by = [](int32_t c, int32_t most) { return c < most && c > -most; };
  const bool poor = by(cu + 2 * sv, 8800) || by(7 * cu - 2 * sv, 16700) || by(5 * cu - 6 * sv, 17900);
  const int most = opt_blk ? opt_blk : poor ? 80 : wide, w = x1 - x0 + 1, n = (w + most - 1) / most;
  return n < 2 ? w : ((w + n - 1) / n + 7) & ~7;  // (whole eights: the vector run's step)
}
// The fade, K/32 a channel. On the panel's byte order (bswap of 565: G 2..0 · B | R · G 5..3) it is done as it lies —
// c | c << 16 holds R at 3–7, the whole G at 13–18 and B at 24–28, each with room for its product; the same numbers as
// through 565, without the two swaps. The dither goes into the rounding of the product itself (T: 1/32 of a level for
// each channel, four pixels'): the map's dark blue is 7–8 levels in all, and with only K dithered whole rows changed the
// level at once — a staircase (22 Dec 2026, the user's eye)
#define GM_FT (HALO_PX((uint16_t)0x00FF) == 0xFF00 ? 1u | 1u << 10 | 1u << 21 : 1u | 1u << 11 | 1u << 21)
static const uint8_t B16[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
static const uint8_t BK[4] = {1, 5, 3, 7};  // (K between its own 32 steps: by rows)
static inline int GM_HOT fade_row(int fk, int y, int x, uint32_t T[4]) {  // a row's K; T — from the column x on
  for (int i = 0; i < 4; i++) T[i] = (B16[y & 3][(x + i) & 3] * 2u + 1) * GM_FT;
  return (fk + BK[y & 3]) >> 3;
}
// (one pixel: the fields apart, × K, the dither, together again — one mask for both ways)
static inline __attribute__((always_inline)) uint32_t fade_in(uint32_t c) {
  if constexpr (HALO_PX((uint16_t)0x00FF) == 0xFF00) return ((c | c << 16) & 0x1F07E0F8u) >> 3;
  else return (c | c << 16) & 0x07E0F81Fu;
}
static inline __attribute__((always_inline)) uint16_t fade_out(uint32_t z) {
  if constexpr (HALO_PX((uint16_t)0x00FF) == 0xFF00) z = z >> 2 & 0x1F07E0F8u;
  else z = z >> 5 & 0x07E0F81Fu;
  return (uint16_t)(z | z >> 16);
}
static inline __attribute__((always_inline)) uint16_t fade_px(uint32_t c, uint32_t K, uint32_t t) { return fade_out(fade_in(c) * K + t); }
#define GM_AT pic[RO[((uint32_t)V >> 16) & MK] + CO[((uint32_t)U >> 16) & MK]]
template <uint32_t MK>
static void GM_HOT __attribute__((optimize("O2"), noinline)) run_fade(uint16_t *o, int n, int32_t U, int32_t V, int32_t dU,
                                                                      int32_t dV, const uint16_t *pic, const uint32_t *RO,
                                                                      const uint16_t *CO, uint32_t K, const uint32_t *T) {
  for (; n >= 4; n -= 4, o += 4) {
    o[0] = fade_px(GM_AT, K, T[0]), U += dU, V += dV;
    o[1] = fade_px(GM_AT, K, T[1]), U += dU, V += dV;
    o[2] = fade_px(GM_AT, K, T[2]), U += dU, V += dV;
    o[3] = fade_px(GM_AT, K, T[3]), U += dU, V += dV;
  }
  for (int j = 0; j < n; j++, U += dU, V += dV) o[j] = fade_px(GM_AT, K, T[j]);
}
#undef GM_AT
// (a row already drawn, faded where it lies)
static void GM_HOT fade_done_row(uint16_t *row, int xa, int xb, int fk, int y) {
  uint32_t T[4];
  const uint32_t K = fade_row(fk, y, xa, T);
#ifdef CONFIG_IDF_TARGET_ESP32P4
  // (two pixels at once: a word holds R and B of the one and G of the other; turned by half — the other way round. The map
  // coming up out of the dark took 32 ms a frame for its turn, pixel by pixel; this way 20: 24 Dec 2026)
  while (xa <= xb && ((uintptr_t)(row + xa) & 2)) row[xa] = fade_px(row[xa], K, T[0]), xa++;
  uint32_t *w = (uint32_t *)(row + xa), *const e = w + (xb - xa + 1) / 2;
  const uint32_t t0 = T[0], t1 = T[1], t2 = T[2], t3 = T[3];
  const auto two = [K](uint32_t p, uint32_t a, uint32_t b) __attribute__((always_inline)) {
    const uint32_t q = (((p >> 16 | p << 16) & 0x07E0F81Fu) * K + b) >> 5 & 0x07E0F81Fu;
    return (((p & 0x07E0F81Fu) * K + a) >> 5 & 0x07E0F81Fu) | q >> 16 | q << 16;
  };
  for (; w + 1 < e; w += 2) {
    const uint32_t p = w[0], q = w[1];
    w[0] = two(p, t0, t1), w[1] = two(q, t2, t3);
  }
  if (w < e) *w = two(*w, t0, t1), w++;
  if ((uint16_t *)w <= row + xb) *(uint16_t *)w = fade_px(*(uint16_t *)w, K, t2);
  return;
#endif
  for (int x = xa; x <= xb; x++) {
    const uint32_t c = HALO_PX(row[x]);
    const uint32_t t = T[(x - xa) & 3] & 31, d = (((c | c << 16) & 0x07E0F81Fu) * K + t * (1u | 1u << 11 | 1u << 21)) >> 5 & 0x07E0F81Fu;
    row[x] = HALO_PX((uint16_t)(d | d >> 16));
  }
}
#if GM_SIMD
#define GM_VRUN_SET VRun VK; const int v_tr = (P->S >> 3) + gm_pad; vrun_set(VK, pic, v_tr, dU, dV);
#define GM_VRUN_OR if (opt_simd) run_pic(row + xa, n + 1, U, V, dU, dV, pic, v_tr, P->ring, u_0, v_0, VK); else
#ifdef CONFIG_IDF_TARGET_ESP32P4
#define GM_VRUN_FADE if (opt_simd) run_pic(row + xa, n + 1, U, V, dU, dV, pic, v_tr, P->ring, u_0, v_0, VK), fade_done_row(row, xa, xb, fk, y); else
#else
#define GM_VRUN_FADE
#endif
#else
#define GM_VRUN_SET
#define GM_VRUN_OR
#define GM_VRUN_FADE
#endif
#define GM_BLIT_BODY(RO, CO, MK)                                                                                       \
  const Ctx &X = ctx_frame;                                                                                            \
  const int X0 = hb.x0, X1 = hb.x1, bw = blk_w(X0, X1, (int32_t)(X.v_cr * 65536), (int32_t)(-X.v_sr * 65536));         \
  const float k = P->z / X.v_z;                                                                                        \
  /* (16.16 holds 32767: a close zoom far from the world's middle counts from a whole 1024 of its grid) */               \
  const int u_0 = fv_u1 > 30000 ? fv_u0 & ~(GM_RING - 1) : 0, v_0 = fv_v1 > 30000 ? fv_v0 & ~(GM_RING - 1) : 0;                          \
  const int lu = fv_u0 - u_0, hu = fv_u1 - u_0, lv = fv_v0 - v_0, hv = fv_v1 - v_0;                                    \
  const int32_t dU = (int32_t)(k * X.v_cr * 65536), dV = (int32_t)(-k * X.v_sr * 65536);                              \
  const uint16_t bg = cv_bg;                                                                                           \
  const uint16_t *pic = P->px;                                                                                         \
  const float bu = P->z * (X.v_px - P->ox) - u_0, bv = P->z * (X.v_py - P->oy) - v_0;                                  \
  GM_VRUN_SET                                                                                                          \
  int32_t U0[HALO_ROWS], V0[HALO_ROWS]; /* (each row from its own start, once: the blocks go on from there) */         \
  for (int y = ya; y <= yb; y++) {                                                                                     \
    const float sx = (X0 > mp_xa[y] ? X0 : mp_xa[y]) + 0.5f - X.v_ox, sy = y + 0.5f - X.v_cary;                        \
    U0[y - ya] = (int32_t)((bu + k * (X.v_cr * sx + X.v_sr * sy)) * 65536);                                            \
    V0[y - ya] = (int32_t)((bv + k * (-X.v_sr * sx + X.v_cr * sy)) * 65536);                                           \
  }                                                                                                                    \
  for (int x0 = X0; x0 <= X1; x0 += bw)                                                                                \
  for (int y = ya, x1 = x0 + bw - 1 < X1 ? x0 + bw - 1 : X1; y <= yb; y++) {                                           \
    uint16_t *row = gm_row(y);                                                                                         \
    const int xa = x0 > mp_xa[y] ? x0 : mp_xa[y], xb = x1 < mp_xb[y] ? x1 : mp_xb[y];                                  \
    if (xa > xb) continue;                                                                                             \
    if (!fade_k[y]) {                                                                                                  \
      memset(row + xa, 0, (xb - xa + 1) * 2);                                                                          \
      continue;                                                                                                        \
    }                                                                                                                  \
    const int in = xa - (X0 > mp_xa[y] ? X0 : mp_xa[y]);                                                               \
    int32_t U = U0[y - ya] + in * dU, V = V0[y - ya] + in * dV;                                                        \
    const int n = xb - xa;                                                                                             \
    const int ue = (U + n * dU) >> 16, ve = (V + n * dV) >> 16, us = U >> 16, vs = V >> 16;                            \
    if (us >= lu && us < hu && vs >= lv && vs < hv && ue >= lu && ue < hu && ve >= lv && ve < hv) {                    \
      const int fk = fade_k[y];                                                                                        \
      if (fk >= 256) GM_VRUN_OR run_plain<MK>(row + xa, n + 1, U, V, dU, dV, pic, RO, CO);                              \
      else GM_VRUN_FADE {                                                                                              \
        uint32_t T[4];                                                                                                 \
        const uint32_t K = fade_row(fk, y, xa, T);                                                                     \
        run_fade<MK>(row + xa, n + 1, U, V, dU, dV, pic, RO, CO, K, T);                                                \
      }                                                                                                                \
    } else {                                                                                                           \
      for (int x = xa; x <= xb; x++, U += dU, V += dV) {                                                               \
        const int ui = U >> 16, vi = V >> 16;                                                                          \
        row[x] = ui >= lu && ui < hu && vi >= lv && vi < hv ? pic[RO[(uint32_t)vi & MK] + CO[(uint32_t)ui & MK]] : bg;  \
      }                                                                                                                \
      const int fk = fade_k[y];                                                                                        \
      if (fk < 256) fade_done_row(row, xa, xb, fk, y);                                                                 \
    }                                                                                                                  \
  }
static void GM_HOT __attribute__((optimize("O2"))) blit_big(const Pic *P, int ya, int yb) { GM_BLIT_BODY(fr_ro, fr_co, GM_RING - 1) }
static void GM_HOT __attribute__((optimize("O2"))) blit_ov(const Pic *P, int ya, int yb) { GM_BLIT_BODY(ov_roff, ov_coff, 0xFFFFu) }
// Tilt's turn: every row its own line of the flat map and its own step; the source — the picture nearest to the row's
// scale that holds the row whole (tl_src: the overview and the rings, by zoom, as the layout saw them). The same inner
// runs as the flat turn's
struct TSrc { const uint16_t *px; const uint32_t *ro; const uint16_t *co; float z, ox, oy; int u0, u1, v0, v1; bool ring; uint8_t id; int gu0, gv0; };  // (gu0, gv0: the grid's cell its U and V count from)
static TSrc tl_src[GM_NR + 1];
static int tl_nsrc = 0;
static uint32_t *t2_ro[GM_NR];  // each ring's cells by g & 1023 (PSRAM: the far rows; the nearest ring's are fr_ro, internal)
static uint16_t *t2_co[GM_NR];
static uint32_t tl_rows[GM_NR + 2];  // (measure: rows read from the overview, each ring, nothing)
#ifdef CONFIG_IDF_TARGET_ESP32P4
// The steps i0..i1 − 1 of a run (U + i · dU, 16.16) that stand on lo..hi − 1
static void GM_HOT clip_run(int32_t U, int32_t dU, int lo, int hi, int &i0, int &i1) {
  const int64_t a = ((int64_t)lo << 16) - U, b = ((int64_t)hi << 16) - 1 - U;  // a ≤ i · dU ≤ b
  if (a > b) i1 = 0;
  else if (!dU) {
    if (a > 0 || b < 0) i1 = 0;
  } else {
    const int64_t p = dU > 0 ? a : -b, q = dU > 0 ? b : -a, d = dU > 0 ? dU : -(int64_t)dU;  // p ≤ i · d ≤ q
    if (q < 0) return (void)(i1 = 0);
    if (p > 0 && (p + d - 1) / d > i0) i0 = (p + d - 1) / d > i1 ? i1 : (int)((p + d - 1) / d);
    if (q / d + 1 < i1) i1 = (int)(q / d + 1);
  }
}
#endif
static void GM_HOT __attribute__((optimize("O2"))) blit_tilt(int ya, int yb) {
  const Ctx &X = ctx_frame;
  const int x0 = hb.x0, x1 = hb.x1, bw = blk_w(x0, x1, (int32_t)(X.v_cr * 65536), (int32_t)(-X.v_sr * 65536), HALO_W);
  const uint16_t bg = cv_bg;
  const int ns = tl_nsrc;
  for (int bx = x0; bx <= x1; bx += bw)  // (blocks: gm_pad's story; what a row reads is picked for the whole of it)
  for (int y = ya; y <= yb; y++) {
    uint16_t *row = gm_row(y);
    const int xa = x0 > mp_xa[y] ? x0 : mp_xa[y], xb = x1 < mp_xb[y] ? x1 : mp_xb[y];
    if (xa > xb) continue;
    const float inv = tl_inv[y], sx = (xa + 0.5f - X.v_ox) * inv, sy = tl_fy[y];
    const float fx = X.v_cr * sx + X.v_sr * sy, fy = -X.v_sr * sx + X.v_cr * sy;  // the row's first pixel, flat, from the rider
    const float need = X.v_z * tl_need[y];
    const int n = xb - xa, fk = fade_k[y];
    int first = 0;
    while (first < ns - 1 && tl_src[first].z < need) first++;
    bool done = false;
    int32_t U = 0, V = 0, dU = 0, dV = 0;
    const TSrc *S = nullptr;
    for (int t = 0; t < ns && !done; t++) {  // the wanted one, then the finer ones, then the coarser
      S = &tl_src[first + t < ns ? first + t : ns - 1 - t];
      const float k = S->z / X.v_z, ki = k * inv;
      U = (int32_t)((S->z * (X.v_px - S->ox) + k * fx) * 65536), V = (int32_t)((S->z * (X.v_py - S->oy) + k * fy) * 65536);
      dU = (int32_t)(ki * X.v_cr * 65536), dV = (int32_t)(-ki * X.v_sr * 65536);
      const int ue = (U + n * dU) >> 16, ve = (V + n * dV) >> 16, us = U >> 16, vs = V >> 16;
      done = us >= S->u0 && us < S->u1 && vs >= S->v0 && vs < S->v1 && ue >= S->u0 && ue < S->u1 && ve >= S->v0 && ve < S->v1;
    }
    if (done) {
      const int ca = xa > bx ? xa : bx, cb = xb < bx + bw - 1 ? xb : bx + bw - 1, n = cb - ca;
      if (n < 0) continue;
      uint16_t *o = row + ca;
      U += (ca - xa) * dU, V += (ca - xa) * dV;
#ifdef CONFIG_IDF_TARGET_ESP32P4
      if (fk >= 256 || opt_simd) {
#else
      if (fk >= 256) {
#endif
#if GM_SIMD
        if (opt_simd) {
          VRun VK;
          const int tr = ((S->ring ? GM_CVS : GM_OVS) >> 3) + gm_pad;
          vrun_set(VK, S->px, tr, dU, dV);
          run_pic(o, n + 1, U, V, dU, dV, S->px, tr, S->ring, S->gu0, S->gv0, VK);
          if (fk < 256) fade_done_row(row, ca, cb, fk, y);
        } else
#endif
        if (S->ring) run_plain<GM_RING - 1>(o, n + 1, U, V, dU, dV, S->px, S->ro, S->co);
        else run_plain<0xFFFFu>(o, n + 1, U, V, dU, dV, S->px, S->ro, S->co);
      } else {
        uint32_t T[4];
        const int K = fade_row(fk, y, ca, T);
        if (S->ring) run_fade<GM_RING - 1>(o, n + 1, U, V, dU, dV, S->px, S->ro, S->co, K, T);
        else run_fade<0xFFFFu>(o, n + 1, U, V, dU, dV, S->px, S->ro, S->co, K, T);
      }
    } else if (bx == x0) {  // no picture holds the row whole: the coarsest one pixel by pixel, the ground's colour beyond it
      S = ns ? &tl_src[0] : nullptr;
      if (S) {
        const float k = S->z / X.v_z, ki = k * inv;
        U = (int32_t)((S->z * (X.v_px - S->ox) + k * fx) * 65536), V = (int32_t)((S->z * (X.v_py - S->oy) + k * fy) * 65536);
        dU = (int32_t)(ki * X.v_cr * 65536), dV = (int32_t)(-ki * X.v_sr * 65536);
#if GM_SIMD && defined(CONFIG_IDF_TARGET_ESP32P4)
        // (where the picture is — by its own columns at once: pixel by pixel these rows made 28 ms of the turn for the two
        // seconds after a look's change, till the ring reached the far end)
        int i0 = 0, i1 = n + 1;
        clip_run(U, dU, S->u0, S->u1, i0, i1), clip_run(V, dV, S->v0, S->v1, i0, i1);
        if (i0 >= i1) i0 = i1 = n + 1;
        if (i0 > 0) halo_span(row, xa, xa + i0 - 1, bg);
        if (i1 <= n) halo_span(row, xa + i1, xb, bg);
        if (i0 < i1) {
          VRun VK;
          const int tr = ((S->ring ? GM_CVS : GM_OVS) >> 3) + gm_pad;
          vrun_set(VK, S->px, tr, dU, dV);
          run_pic(row + xa + i0, i1 - i0, U + i0 * dU, V + i0 * dV, dU, dV, S->px, tr, S->ring, S->gu0, S->gv0, VK);
        }
#else
        const uint32_t mk = S->ring ? GM_RING - 1 : 0xFFFFu;
        for (int x = xa; x <= xb; x++, U += dU, V += dV) {
          const int ui = U >> 16, vi = V >> 16;
          row[x] = ui >= S->u0 && ui < S->u1 && vi >= S->v0 && vi < S->v1 ? S->px[S->ro[(uint32_t)vi & mk] + S->co[(uint32_t)ui & mk]] : bg;
        }
#endif
      } else
        for (int x = xa; x <= xb; x++) row[x] = bg;
      if (fk < 256) fade_done_row(row, xa, xb, fk, y);
    }
    if (x0 < (int)CX) tl_rows[done ? S->id : GM_NR + 1]++;  // (the left half's core)
  }
}
#ifndef __EMSCRIPTEN__
// (gmap tb: the turn measured alone — the same loop reading a 64×64 picture in internal RAM: what is the PSRAM's)
static uint32_t *tb_ro;
static uint16_t *tb_co;
#undef GM_VRUN_SET
#undef GM_VRUN_OR
#undef GM_VRUN_FADE
#define GM_VRUN_SET
#define GM_VRUN_OR
#define GM_VRUN_FADE
#ifndef GM_BENCH
#define GM_BENCH !PW_LEAN  // (its loop and its table: 2 KB of internal memory for a desk's measurement — 1 to have it)
#endif
#if GM_BENCH
static void GM_HOT __attribute__((optimize("O2"))) blit_tb(const Pic *P, int ya, int yb) { GM_BLIT_BODY(tb_ro, tb_co, GM_RING - 1) }
#endif
#if GM_SIMD
// (gmap simd: the vector run against the plain one — random runs over what the front ring holds, the pixels compared;
// then the cycles a pixel of each, the picture's lines in the cache)
static void simd_check() {
  static uint16_t *A = nullptr, *B;
  if (!A) A = (uint16_t *)heap_caps_malloc(480 * 4, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT), B = A + 480;
  uint32_t *ro = ps<uint32_t>(GM_RING);
  uint16_t *co = ps<uint16_t>(GM_RING);
  if (!A || !ro || !co) return free(ro), free(co);
  const Pic &P = *front;
  const int u0 = P.vu0, u1 = P.vu1, v0 = P.vv0, v1 = P.vv1;
  for (int g = u0; g < u1; g++) co[g & (GM_RING - 1)] = P.co[g % GM_CVS];
  for (int g = v0; g < v1; g++) ro[g & (GM_RING - 1)] = P.ro[g % GM_CVS];
  VRun K;
  int bad = 0, runs = 0, px = 0;
  uint32_t r = 12345;
  auto rnd = [&](int n) { r ^= r << 13, r ^= r >> 17, r ^= r << 5; return (int)(r % n); };
  uint32_t cp = 0, cv = 0;
  const UBaseType_t s_prio = uxTaskPriorityGet(nullptr);
  for (int i = 0; i < 4000; i++) {
    const float a = rnd(6283) * 0.001f, k = i & 1 ? 1 : 0.6f + rnd(1000) * 0.001f;
    const int32_t dU = (int32_t)(k * cosf(a) * 65536), dV = (int32_t)(k * sinf(a) * 65536);
    const int n = 1 + rnd(466), u_0 = u0 & ~(GM_RING - 1), v_0 = v0 & ~(GM_RING - 1);
    const int32_t U = (u0 - u_0 + rnd(u1 - u0)) << 16 | rnd(65536), V = (v0 - v_0 + rnd(v1 - v0)) << 16 | rnd(65536);
    const int ue = (U + (n - 1) * dU) >> 16, ve = (V + (n - 1) * dV) >> 16;
    if (ue < u0 - u_0 || ue >= u1 - u_0 || ve < v0 - v_0 || ve >= v1 - v_0) continue;
    vrun_set(K, P.px, (P.S >> 3) + gm_pad, dU, dV);
    run_plain<GM_RING - 1>(A, n, U, V, dU, dV, P.px, ro, co);
    vTaskPrioritySet(nullptr, configMAX_PRIORITIES - 1);  // (this row alone: nothing in between)
    uint32_t c0 = esp_cpu_get_cycle_count();
    run_plain<GM_RING - 1>(A, n, U, V, dU, dV, P.px, ro, co);
    uint32_t c1 = esp_cpu_get_cycle_count();
    B[n] = 0x5A5A;
    run_pic(B, n, U, V, dU, dV, P.px, (P.S >> 3) + gm_pad, true, u_0, v_0, K);
    uint32_t c2 = esp_cpu_get_cycle_count();
    vTaskPrioritySet(nullptr, s_prio);
    cp += c1 - c0, cv += c2 - c1, px += n, runs++;
    if (memcmp(A, B, n * 2) || B[n] != 0x5A5A) bad++;
  }
  LOG("gmap simd: %d runs, %d px, %d differ; cycles a pixel: plain %.1f, vector %.1f\n", runs, px, bad, (float)cp / px, (float)cv / px);
  free(ro), free(co);
}
#endif
#if GM_BENCH
static void turn_bench() {
  canvas_stop();
  const UBaseType_t s_prio = uxTaskPriorityGet(nullptr);
  vTaskPrioritySet(nullptr, configMAX_PRIORITIES - 1);  // (the screen waits: a second or two)
  const HaloBand s_hb = hb;
  Ctx &X = ctx_frame;
  const float s_px = X.v_px, s_py = X.v_py, s_cr = X.v_cr, s_sr = X.v_sr, s_z = X.v_z;
  const int s_f[4] = {fv_u0, fv_u1, fv_v0, fv_v1};
  static uint16_t s_fade[HALO_H];
  memcpy(s_fade, fade_k, sizeof fade_k);
  uint16_t *buf = (uint16_t *)heap_caps_malloc(HALO_W * HALO_ROWS * 2, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  uint16_t *ip = (uint16_t *)heap_caps_malloc(64 * 64 * 2, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  tb_ro = (uint32_t *)heap_caps_malloc(GM_RING * 4, MALLOC_CAP_INTERNAL);
  tb_co = (uint16_t *)heap_caps_malloc(GM_RING * 2, MALLOC_CAP_INTERNAL);
  if (buf && ip && tb_ro && tb_co) {
    for (int i = 0; i < GM_RING; i++) tb_ro[i] = (i & 63) * 64, tb_co[i] = i & 63;
    for (int i = 0; i < 64 * 64; i++) ip[i] = (uint16_t)(i * 2654435761u >> 16);
    Pic &F = *front;
    Pic fake = F;
    fake.px = ip;
    fv_u0 = F.vu0, fv_u1 = F.vu1, fv_v0 = F.vv0, fv_v1 = F.vv1;
    X.v_z = F.z, X.v_px = F.ox + (F.vu0 + F.vu1) / 2.0f / F.z, X.v_py = F.oy + (F.vv0 + F.vv1) / 2.0f / F.z - CAR_DY / F.z;
    LOG("gmap tb: V %d×%d, z %.2f; whole screen on core %d, ms (best of 3)\n", F.vu1 - F.vu0, F.vv1 - F.vv0, F.z, xPortGetCoreID());
    auto screen = [&](bool tb) {
      const uint32_t c0 = esp_cpu_get_cycle_count();
      for (int y = 0; y < HALO_H; y += HALO_ROWS) {
        hb.buf = buf, hb.y = y, hb.rows = HALO_ROWS, hb.x0 = 0, hb.x1 = HALO_W - 1, hb.bx = 0, hb.w = HALO_W;
        const int yb = y + HALO_ROWS - 1 < HALO_H - 1 ? y + HALO_ROWS - 1 : HALO_H - 1;
        if (tb) blit_tb(&fake, y, yb);
        else blit_big(&F, y, yb);
      }
      return (esp_cpu_get_cycle_count() - c0) / (HALO_CPU_MHZ * 1000.0f);
    };
    char line[420];
    int n = 0, cnt = 0;
    float worst = 0, sum = 0;
    for (int ad = -90; ad < 90; ad += 3) {
      const float ang = ad * PI_F / 180;
      X.v_cr = cosf(ang), X.v_sr = sinf(ang);
      const float ms = screen(false);
      worst = ms > worst ? ms : worst, sum += ms, cnt++;
      if (ms > 24) n += snprintf(line + n, sizeof line - n, " %d:%.0f", ad, ms);
    }
    line[n] = 0;
    LOG("gmap tb pad %d: mean %.1f, worst %.1f ms; over 24:%s\n", gm_pad, sum / cnt, worst, line);
    X.v_cr = 1, X.v_sr = 0;
    for (int y = 0; y < GM_RING; y++) tb_ro[y] = (y & 63) * 64, tb_co[y] = y & 63;
    float r[4];
    for (int m = 0; m < 4; m++) {
      if (m & 1) for (int y = 0; y < HALO_H; y++) fade_k[y] = 256;
      else memcpy(fade_k, s_fade, sizeof fade_k);
      r[m] = 1e9f;
      for (int k = 0; k < 3; k++) { const float t = screen(m & 2); r[m] = t < r[m] ? t : r[m]; }
    }
    LOG("gmap tb 0°: picture %.1f (no fade %.1f), internal 64² %.1f (no fade %.1f)\n", r[0], r[1], r[2], r[3]);
  }
  memcpy(fade_k, s_fade, sizeof fade_k);
  free(buf), free(ip), free(tb_ro), free(tb_co), tb_ro = nullptr, tb_co = nullptr;
  hb = s_hb, X.v_px = s_px, X.v_py = s_py, X.v_cr = s_cr, X.v_sr = s_sr, X.v_z = s_z;
  fv_u0 = s_f[0], fv_u1 = s_f[1], fv_v0 = s_f[2], fv_v1 = s_f[3];
  vTaskPrioritySet(nullptr, s_prio);
}
#else
static void turn_bench() { LOG("gmap tb: not in this firmware (GM_BENCH)\n"); }
#endif
#endif

// ---------- the HUD ----------
static const HaloMask *turn_icon(const Man &m) {
  if (m.kind == M_ARRIVE) return &gm_ic_finish;  // (home too: 22 Dec 2026, the user's word — the house is the mark on the map alone)
  const float a = m.a;  // + right (y down: a positive turn is clockwise)
  if (fabsf(a) < 0.3f) return &gm_ic_straight;
  if (a > 0) return a > 2.2f ? &gm_ic_hright : a > 0.9f ? &gm_ic_right : &gm_ic_sright;
  return a < -2.2f ? &gm_ic_hleft : a < -0.9f ? &gm_ic_left : &gm_ic_sleft;
}
// (the words of every frame are written by hand: snprintf took ~20 µs each, five a frame — 22 Dec 2026)
static char *put_int(char *o, int v) {  // (its end; 0..999999)
  char b[8];
  int n = 0;
  v = v < 0 ? 0 : v > 999999 ? 999999 : v;
  do b[n++] = (char)('0' + v % 10), v /= 10;
  while (v);
  while (n) *o++ = b[--n];
  *o = 0;
  return o;
}
static void put_str(char *o, int n, const char *s) {
  while (--n > 0 && *s) *o++ = *s++;
  *o = 0;
}
static bool put_dist(char *o, float d) {  // metres or kilometres (true), as they are said: 5 m apart, 10 from 100 on (at most 8 letters)
  if (d >= 995) {
    d = d < 1000 ? 1000 : d > 9999000 ? 9999000 : d;
    o = put_int(o, (int)(d / 1000)), *o++ = '.', put_int(o, (int)(d / 100) % 10);
    return true;
  }
  put_int(o, d >= 100 ? (int)(d / 10 + 0.5f) * 10 : d < 0 ? 0 : (int)(d / 5 + 0.5f) * 5);
  return false;
}
static void fmt_dist(char *o, float d) {  // (o: 12 at least)
  const bool km = put_dist(o, d);
  strcat(o, km ? " km" : " m");
}
static void fmt_split(char *num, char *unit, float d) {  // the number and its unit apart (a cell: the unit small)
  const bool km = put_dist(num, d);
  unit[0] = km ? 'k' : 'm', unit[1] = km ? 'm' : 0, unit[2] = 0;
}

static inline uint32_t part_col(int p, int i, uint32_t own);
// ---------- the look Road (22 Dec 2026, the user's pick of the round navigation mockups: 9a, "the metres by the arrow" —
// web/mockups/navround2.html) ----------
// The street he rides on along the glass's rim, the map under all of it, the speed at the bottom. The turn: while it is
// far (above the rows the map is seen in) — its icon and the metres in a row at the top; once it is on the screen — a
// white arrow lying on the road itself, along the route's real shape, and the metres beside it, on the side he does not
// turn to. The two never at once: one fades into the other. Worked out once a frame by the layout (road_frame) into a
// short list, back to front; the bands only draw what crosses them (road_draw)
enum : uint8_t { RI_TEXT, RI_MASK, RI_RRECT };
struct RoadIt {
  uint8_t kind;
  const void *p;            // the font, the mask
  const char *s;
  float x, y, x1, y1, r, k, a;
  uint32_t c;
  float y0, y2;             // the rows it is in
};
static RoadIt rd_it[GM_RECT ? 40 : 24];
static int rd_n = 0;
// The 7-inch's Road: the turn's row at the top left (with the street it is onto), the speed at the bottom left, his street
// under him; the letters are 1.55 × the round one's (studio.py RECT_APP_FONTS), RD_U — what is measured by them
#if GM_RECT
#define RD_U 1.55f
#define RD_SU 2.0f      // (the speed's letters: 132 px to 66)
#define RD_HOME 1.5f    // (home's mark: its size over the look's)
#define RD_BY 44        // (the metres by the arrow: from the turn's middle)
#define RD_SPX 134.0f   // the speed's middle, its line, km/h's
#define RD_SPY 536.0f
#define RD_KMY 570.0f
#define RD_ROWX 36.0f   // the row's left end
#define RD_ROWY 84.0f   // its icon's middle, the metres' line
#define RD_ROWB 104.0f
#define RD_IC 118.0f    // the icon's cell
#define RD_RIM_IN 34.0f
#define RD_RIM_R 24.0f
#else
#define RD_U 1.0f
#define RD_SU 1.0f
#define RD_HOME 1.18f
#define RD_BY 30
#define RD_SPX CX
#define RD_SPY 428
#define RD_KMY 449
#define RD_ROWY 95
#define RD_ROWB 114
#define RD_IC 72.0f
#define RD_RIM_IN 22.0f  // GTA's marks on the rim — N and home, one size, one circle: their middle from the glass's edge, their radius
#define RD_RIM_R 16.0f
#endif
static float rd_up = 0, rd_near = 0, rd_ms = 0;  // the row's and the arrow's share (0..1); where on the route the arrow's turn is
static bool rd_fake = false, rd_lost = false, rd_off = false;
static float rd_hold = -1e9f; // where on the route the last turn is really behind him: the row waits for it
static bool rd_seen = false;  // the next turn is on the map (its arrow and metres tell it: the row is away)
static char rd_num[12], rd_unit[4];
static HaloMask rd_arc = {};                      // the street bent along the rim
static float rd_ax = 0, rd_ay = 0;
static inline RoadIt *rd_add(uint8_t kind, float y0, float y2, uint32_t c, float a) {
  if (rd_n >= (int)(sizeof rd_it / sizeof rd_it[0]) || a <= 0.01f) return nullptr;
  RoadIt &q = rd_it[rd_n++];
  q.kind = kind, q.y0 = y0, q.y2 = y2, q.c = c, q.a = a;
  return &q;
}
static bool rd_picked(int p) {  // (the editor: the part picked is shown, whatever the ride is at)
#ifdef __EMSCRIPTEN__
  return pt_sel == p && pt[p].on;
#else
  return (void)p, false;
#endif
}
static void rd_text(const HaloFont &f, const char *s, float x, float base, float k, uint32_t c, float a) {
  RoadIt *q = rd_add(RI_TEXT, base - f.ascent * k - 2, base + (f.line - f.ascent) * k + 2, c, a);
  if (q) q->p = &f, q->s = s, q->x = x, q->y = base - f.ascent * k, q->k = k;
}
static void GM_HOT rd_mask(const HaloMask &m, float cx, float cy, float k, uint32_t c, float a) {
  RoadIt *q = rd_add(RI_MASK, cy - m.h * k / 2 - 2, cy + m.h * k / 2 + 2, c, a);
  if (q) q->p = &m, q->x = cx - m.w * k / 2, q->y = cy - m.h * k / 2, q->k = k;
}
static void rd_rrect(float x0, float y0, float x1, float y1, float r, uint32_t c, float a) {
  RoadIt *q = rd_add(RI_RRECT, y0 - 1, y1 + 1, c, a);
  if (q) q->x = x0, q->y = y0, q->x1 = x1, q->y1 = y1, q->r = r;
}
// ---------- the outline (22 Dec 2026, the user: "no shades — an outline, as the arrow on the road has, round everything") ----------
// Every letter of the look, the turn's icon and the street — grown by the part Outline's Thickness (4 px), one dark
// colour. A shape is grown once (a glyph at its size, an icon, the street's arc) and kept as runs — x, how many, how
// dense — so a frame only writes them; a new number is the same digits again. All the outlines lie under all the letters
struct RimRun { int16_t x; uint8_t n, v; };  // (v 1..15)
struct RdRim {
  const HaloMask *src;      // what it is round (nullptr — a free place), its bits, its scale
  const uint8_t *bits;
  float k;
  uint32_t used;            // the frame it was last asked for
  int16_t h;                // rows (0 — nothing there); the first row and column are o px before the shape's
  uint16_t *at;             // a row's first run (h + 1 of them), then the runs, one block
  RimRun *run;
};
#define RD_RIMS (GM_RECT ? 255 : 80)  // (the 7-inch: the streets' letters one by one — no arc is baked there)
static RdRim *rd_rim = nullptr;
static int pw_i = 0;              // the outlines made ahead (rd_ahead): the next letter; −1 — all of them there
static int rd_rim_o = 0;          // the thickness they are made for
static uint32_t rd_rim_t = 0;
struct RimIt { const RdRim *q; int16_t x, y; float a; };
#define RD_RN (GM_RECT ? 128 : 48)
static RimIt rd_ri[RD_RN];
static int rd_rn = 0;
static void rd_rims_free() {
  for (int i = 0; rd_rim && i < RD_RIMS; i++) free(rd_rim[i].at), rd_rim[i] = {};
  rd_rn = 0, pw_i = 0;
}
// A mask made anew in its own place (the street's arc): its old outline goes — by the address alone it cannot be told, the new
// letters may land where the last ones were (22 Dec 2026, the user's photo: "Ave U" in the outline of the street before it)
static void rd_rim_drop(const HaloMask &m) {
  for (int i = 0; rd_rim && i < RD_RIMS; i++)
    if (rd_rim[i].src == &m) free(rd_rim[i].at), rd_rim[i] = {};
}
static bool rd_rim_make(RdRim *to, const HaloMask &m, float k, int o) {  // (to: empty)
  const int gw = (int)(m.w * k + 0.5f), gh = (int)(m.h * k + 0.5f), w = gw + 2 * o, h = gh + 2 * o, st = (m.w + 1) / 2;
  uint8_t *B = (uint8_t *)heap_caps_calloc(w * h, 1, MALLOC_CAP_SPIRAM);
  if (!B) return false;
  // the shape's rows, run by run, each spread by a disc's half-widths: four discs, a quarter of a pixel apart — a soft rim
  int8_t dw[4][16];
  for (int l = 0; l < 4; l++)
    for (int d = 0; d <= o; d++) {
      const float R = o - 0.25f * l - 0.1f, z = R * R - d * d;
      dw[l][d] = z < 0 ? -1 : (int8_t)sqrtf(z);
    }
  const int32_t st16 = (int32_t)(65536 / k);
  for (int l = 0; l < 4; l++)
    for (int y = 0; y < gh; y++) {
      int v = (y * st16 + st16 / 2) >> 16;
      if (v >= m.h) v = m.h - 1;
      const uint8_t *b = m.bits + v * st;
      auto ink = [&](int x) {
        const int u = (x * st16 + st16 / 2) >> 16;
        return u < m.w && ((u & 1) ? b[u >> 1] & 15 : b[u >> 1] >> 4) > 7;
      };
      for (int x = 0; x < gw;) {
        if (!ink(x)) { x++; continue; }
        const int x0 = x;
        while (x < gw && ink(x)) x++;
        for (int d = -o; d <= o; d++) {
          const int e = dw[l][d < 0 ? -d : d];
          if (e >= 0) memset(B + (y + o + d) * w + x0 + o - e, l == 3 ? 15 : 4 * (l + 1), x - x0 + 2 * e);
        }
      }
    }
  int n = 0;
  for (int p = 0; p < 2; p++) {  // counted, then written
    if (p && !(to->at = (uint16_t *)heap_caps_malloc(((h + 2) & ~1) * 2 + n * sizeof(RimRun), MALLOC_CAP_SPIRAM))) break;
    if (p) to->run = (RimRun *)(to->at + ((h + 2) & ~1)), n = 0;
    for (int y = 0; y < h; y++) {
      const uint8_t *b = B + y * w;
      if (p) to->at[y] = (uint16_t)n;
      for (int x = 0; x < w;) {
        const int x0 = x, v = b[x];
        while (x < w && b[x] == v && x - x0 < 255) x++;
        if (!v) continue;
        if (p) to->run[n] = {(int16_t)x0, (uint8_t)(x - x0), (uint8_t)v};
        n++;
      }
    }
  }
  free(B);
  if (!to->at) return false;
  to->at[h] = (uint16_t)n, to->src = &m, to->bits = m.bits, to->k = k, to->used = rd_rim_t, to->h = (int16_t)(n ? h : 0);
  return true;
}
static RdRim *rd_rim_free() {  // (a place in the table: a free one, else the one longest out of the screen)
  if (!rd_rim && !(rd_rim = ps<RdRim>(RD_RIMS))) return nullptr;
  RdRim *to = nullptr;
  for (int i = 0; i < RD_RIMS; i++) {
    RdRim &q = rd_rim[i];
    if (q.src && q.used == rd_rim_t) continue;  // (on the screen now)
    if (!to || !q.src || (to->src && q.used < to->used)) to = &q;
  }
  if (to) free(to->at), *to = {};
  return to;
}
static __attribute__((optimize("O2"))) const RdRim *rd_rim_of(const HaloMask &m, float k) {
  static uint8_t last[RD_RN];  // (a frame asks for the same letters in the same order: where each was found the last time)
  uint8_t &l = last[rd_rn < RD_RN ? rd_rn : RD_RN - 1];
  if (rd_rim) {
    RdRim &q = rd_rim[l];
    if (q.src == &m && q.bits == m.bits && q.k == k) return q.used = rd_rim_t, &q;
  }
  for (int i = 0; rd_rim && i < RD_RIMS; i++) {
    RdRim &q = rd_rim[i];
    if (q.src == &m && q.bits == m.bits && q.k == k) return q.used = rd_rim_t, l = (uint8_t)i, &q;
  }
  RdRim *to = rd_rim_free();
  return to && rd_rim_make(to, m, k, rd_rim_o) ? to : nullptr;
}
// The outlines of the letters to come — the metres', the speed's, home's — made ahead by the job, one after another: a new
// number's at the turn's end took 8 ms of one frame (22 Dec 2026)
#ifndef __EMSCRIPTEN__
#if GM_RECT
#define RD_ABC "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz"
#endif
static struct { const HaloMask *m; float k; int o; RdRim rim; } pw = {};
static void pw_make() {
  pw.rim = {};
  if (!rd_rim_make(&pw.rim, *pw.m, pw.k, pw.o)) free(pw.rim.at), pw.rim = {};
  __sync_synchronize();
  pw_st = 2;
}
static void rd_ahead() {  // (each frame; one step)
  if (pw_st == 1 || !rd_rim_o || !st_away()) return;
  if (pw_st == 2) {
    bool there = !pw.rim.at || pw.o != rd_rim_o;
    for (int i = 0; rd_rim && i < RD_RIMS && !there; i++) there = rd_rim[i].src == pw.m && rd_rim[i].k == pw.k;
    RdRim *to = there ? nullptr : rd_rim_free();
    if (to) *to = pw.rim, to->used = rd_rim_t;
    else free(pw.rim.at);
    pw.rim = {}, pw_st = 0;
  }
  if (pw_i < 0) return;
  const PartV &U = pt[GMP_DIST], &V = pt[GMP_SPEED], &D = pt[GMP_HDIST];
  const struct { bool on; const HaloFont *f; float k; const char *s; } L[] = {
      {U.on, U.f1 ? U.f1 : &gm_d54, U.f1 ? 1 : U.k, "0123456789.NowHer"}, {V.on, V.f1 ? V.f1 : &gm_d66, V.f1 ? 1 : V.k, "0123456789"},
      {U.on, U.f2 ? U.f2 : &gm_n26, U.f2 ? 1 : U.k, "km"}, {D.on, D.f1 ? D.f1 : &gm_t22, D.f1 ? 1 : D.k, "0123456789.km"},
#if GM_RECT
      {pt[GMP_STREET].on, pt[GMP_STREET].f1 ? pt[GMP_STREET].f1 : &gm_t28, pt[GMP_STREET].f1 ? 1 : pt[GMP_STREET].k, RD_ABC},
      {U.on, &gm_t28, 1, RD_ABC},  // (the street the turn is onto)
#endif
  };
  int i = pw_i++;
  for (const auto &q : L) {
    const int n = strlen(q.s);
    if (i >= n) { i -= n; continue; }
    const HaloMask *g = q.on ? halo_glyph(*q.f, (uint8_t)q.s[i]) : nullptr;
    if (!g || (g->w <= 1 && g->h <= 1)) return;
    for (int j = 0; rd_rim && j < RD_RIMS; j++)
      if (rd_rim[j].src == g && rd_rim[j].k == q.k) return;  // (it has been on the screen already)
    pw.m = g, pw.k = q.k, pw.o = rd_rim_o;
    __sync_synchronize();
    pw_st = 1, job_go();
    return;
  }
  pw_i = -1;
}
#endif
static __attribute__((optimize("O2"))) void rd_rim_put(const HaloMask &m, float x, float y, float k, float a) {  // x, y — where the shape itself is drawn
  if (!rd_rim_o || a <= 0.01f || rd_rn >= (int)(sizeof rd_ri / sizeof rd_ri[0]) || (m.w <= 1 && m.h <= 1)) return;
  const RdRim *q = rd_rim_of(m, k);
  if (q && q->h) rd_ri[rd_rn++] = {q, (int16_t)(floorf(x + 0.5f) - rd_rim_o), (int16_t)(floorf(y + 0.5f) - rd_rim_o), a};
}
static __attribute__((optimize("O2"))) void rd_rim_text(const HaloFont &f, const char *s, float x, float base, float k, float a) {  // (each letter where halo_text puts it)
  const bool one = fabsf(k - 1) < 0.002f;
  const float y = base - f.ascent * k, X = one ? floorf(x + 0.5f) : x, Y = one ? floorf(y + 0.5f) : y;
  int pen = 0;
  while (*s) {
    const HaloMask *g = halo_glyph(f, halo_utf8_next(s));
    if (!g) continue;
    rd_rim_put(*g, X + (pen + g->ox) * k, Y + g->oy * k, k, a);
    pen += g->adv;
  }
}
static void GM_HOT __attribute__((optimize("O2"))) rd_rims_draw(int ya, int yb, float A) {
  if (!rd_rn) return;
  const uint16_t c565 = rgb565(part_col(GMP_RIM, 0, C_OUT)), c = HALO_PX(c565);
  const uint32_t c32 = spread(c565);
  for (int i = 0; i < rd_rn; i++) {
    const RimIt &I = rd_ri[i];
    const RdRim &q = *I.q;
    const int a = (int)(I.a * A * 32 + 0.5f), X = I.x;
    for (int y = ya > I.y ? ya : I.y, e = yb < I.y + q.h - 1 ? yb : I.y + q.h - 1; y <= e; y++) {
      uint16_t *row = gm_row(y);
      for (const RimRun *r = q.run + q.at[y - I.y], *re = q.run + q.at[y - I.y + 1]; r < re; r++) {
        int x = X + r->x, n = r->n;
        if (x < hb.x0) n -= hb.x0 - x, x = hb.x0;
        if (x + n - 1 > hb.x1) n = hb.x1 - x + 1;
        const int v = r->v == 15 ? a : r->v * a >> 4;
        uint16_t *o = row + x;
        if (v >= 32) for (; n > 0; n--) *o++ = c;
        else for (; n > 0; n--, o++) *o = HALO_PX(blend565(HALO_PX(*o), c32, v));
      }
    }
  }
}
// A number and its unit in one line (a part of it): x — its left end, its right one or its middle (align 0, 2, 1)
struct RdNum { const HaloFont *fn, *fu; float kn, ku, wn, gap, w; };
static RdNum rd_line(int p, const HaloFont &f0, const HaloFont &f1) {
  const PartV &q = pt[p];
  RdNum n;
  n.fn = q.f1 ? q.f1 : &f0, n.fu = q.f2 ? q.f2 : &f1, n.kn = q.f1 ? 1 : q.k, n.ku = q.f2 ? 1 : q.k;
  n.wn = halo_text_width(*n.fn, rd_num) * n.kn, n.gap = rd_unit[0] ? 5 * RD_U * q.k : 0;
  n.w = n.wn + n.gap + (rd_unit[0] ? halo_text_width(*n.fu, rd_unit) * n.ku : 0);
  return n;
}
static void rd_put(int p, const RdNum &n, float xl, float base, uint32_t c, float a) {
  const PartV &q = pt[p];
  xl += q.dx, base += q.dy + (q.k - 1) * (19 * RD_U);
  GM_BOX(p, xl, base - 41 * RD_U * q.k, xl + n.w, base + 3 * RD_U * q.k);
  rd_rim_text(*n.fn, rd_num, xl, base, n.kn, a);
  if (rd_unit[0]) rd_rim_text(*n.fu, rd_unit, xl + n.wn + n.gap, base, n.ku, a);
  rd_text(*n.fn, rd_num, xl, base, n.kn, c, a);
  if (rd_unit[0]) rd_text(*n.fu, rd_unit, xl + n.wn + n.gap, base, n.ku, c, a);
}
// Where a part on the rim stands: its place on the arc moved by dx, dy → an angle and a radius (dragged, it goes along the
// glass; toward the middle — the arc gets smaller). The lower half: the letters the other way up (bot)
static void rd_rim_at(float r, float dx, float dy, float &a, float &rr, bool &bot) {
  const float x = dx, y = dy - r, d = sqrtf(x * x + y * y);
  rr = d < 70 ? 70 : d > 226 ? 226 : d, a = d > 1 ? atan2f(x, -y) : 0;
  bot = fabsf(a) > 1.75f;
}
// A long name grows away from the speed (22 Dec 2026, the user): its end by the speed and km/h stops RD_CLEAR px from them
// and the whole of it goes round the glass the other way; a short one stays where it is put, by its middle
#define RD_CLEAR 32
static char st_hand[48] = "";  // (gmap street: a name to try)
// How far inside the glass a point is, px (− — outside it)
static inline float gm_inside(float x, float y) {
#if GM_RECT
  return fminf(fminf(x, HALO_W - x), fminf(y, HALO_H - y));
#else
  return CX - sqrtf((x - CX) * (x - CX) + (y - CY) * (y - CY));
#endif
}
#if GM_RECT
// The rectangle's rim: the glass m px in, its corners round — N and home roll along it as they do along the round one. A point
// outside it — brought to it toward the screen's middle; → how far out it was, − the way still left to the rim
#define RD_EDGE_R 70.0f
static float rd_edge(float &x, float &y, float m) {
  const float hw = CX - m, hh = CY - m, dx = x - CX, dy = y - CY, ax = fabsf(dx), ay = fabsf(dy), d = sqrtf(ax * ax + ay * ay);
  if (d < 1) return -hh;
  const float ux = ax / d, uy = ay / d;
  float t = fminf(ux > 1e-4f ? hw / ux : 1e9f, uy > 1e-4f ? hh / uy : 1e9f);
  const float cx = hw - RD_EDGE_R, cy = hh - RD_EDGE_R;
  if (t * ux > cx && t * uy > cy) {  // (its corner: |t·u − c| = R)
    const float b = ux * cx + uy * cy, q = b * b - (cx * cx + cy * cy - RD_EDGE_R * RD_EDGE_R);
    if (q > 0) t = b + sqrtf(q);
  }
  if (d > t) x = CX + dx * t / d, y = CY + dy * t / d;
  return d - t;
}
#endif
static float rd_street_off(float ang, float rad, float half, float h) {
  struct { float x0, y0, x1, y1; } b[2];
  int n = 0;
  const PartV &V = pt[GMP_SPEED], &K = pt[GMP_KMH];
  if (V.on) {
    const HaloFont &f = V.f1 ? *V.f1 : gm_d66;
    const float w = halo_text_width(f, "88") * (V.f1 ? 1 : V.k), y = 428 + V.dy + (V.k - 1) * 24, x = CX + V.dx;
    b[n++] = {x - w / 2, y - 49 * V.k, x + w / 2, y};
  }
  if (K.on) {
    const HaloFont &f = K.f1 ? *K.f1 : gm_t18;
    const float w = halo_text_width(f, "km/h") * (K.f1 ? 1 : K.k), y = 449 + K.dy + (K.k - 1) * 6, x = CX + K.dx;
    b[n++] = {x - w / 2, y - 14 * K.k, x + w / 2, y + 3 * K.k};
  }
  const auto near = [&](float a) {  // (how close the letters at that angle come to them)
    float m = 1e9f;
    for (int i = 0; i < n; i++)
      for (int j = -1; j <= 1; j++) {
        const float q = rad + j * h / 2, x = CX + q * sinf(a), y = CY - q * cosf(a);
        const float dx = fmaxf(fmaxf(b[i].x0 - x, x - b[i].x1), 0), dy = fmaxf(fmaxf(b[i].y0 - y, y - b[i].y1), 0);
        m = fminf(m, sqrtf(dx * dx + dy * dy));
      }
    return m;
  };
  if (!n || fminf(near(ang - half), near(ang + half)) >= RD_CLEAR) return ang;
  const float way = near(ang - half) < near(ang + half) ? 0.01f : -0.01f;
  float a = ang;
  for (int i = 0; i < 120; i++, a += way)
    if (near(way > 0 ? a - half : a + half) >= RD_CLEAR) return a;
  return ang;  // (nowhere clear: where it was put)
}
// The arc and its outline are made by the job, not in the frame (22 Dec 2026: ~20 ms there — one long frame at every corner,
// just as the road turned): asked for here, the name before it stays till the new one is ready, a few frames
struct StBake {
  const HaloFont *f;
  char t[52];
  float rad, ang, ax, ay;
  bool bot, ok;
  int o;         // the outline's thickness it was made with
  HaloMask m;
  RdRim rim;
};
static StBake st_b = {};
static bool st_old = false;      // the arc there is of a name long gone: not shown
static void st_make() {  // (the job; the page, a job that stands still — the layout)
  StBake &b = st_b;
  b.m = {}, b.rim = {};
  b.ok = halo_text_arc(b.m, *b.f, b.t, halo_text_mid(*b.f, "H"), b.rad, b.ang, b.bot, 0, &b.ax, &b.ay);
  if (b.ok && b.o) rd_rim_make(&b.rim, b.m, 1, b.o);
  __sync_synchronize();
  st_st = 2;
}
static void st_drop() {  // (what was made and not taken)
  free((void *)st_b.m.bits), free((void *)st_b.m.ext), free(st_b.rim.at);
  st_b.m = {}, st_b.rim = {}, st_st = 0;
}
#if GM_RECT  // (a straight line under the rider, cut to its longest)
static float rd_sx0 = 0, rd_sx1 = -1, rd_sy = 0;  // (where it is: home's metres fade out there)
static void rd_fit(char *t, int cap, const HaloFont &f, float k, float room) {
  int n = strlen(t);
  if (halo_text_width(f, t) * k <= room) return;
  while (n > 1 && halo_text_width(f, t) * k > room) {
    while (n > 1 && (t[n - 1] & 0xC0) == 0x80) n--;
    n--;
    while (n > 1 && t[n - 1] == ' ') n--;
    snprintf(t + n, cap - n, "\xE2\x80\xA6");
  }
}
static void rd_street(const char *street) {
  const PartV &S = pt[GMP_STREET];
  rd_sx1 = rd_sx0 - 1;
  if (!street[0] || !S.on) return;
  static char was[48], t[52];
  static const HaloFont *was_f = nullptr;
  static float was_k = 0, w = 0;
  static int was_v = 0;
  const HaloFont &f = S.f1 ? *S.f1 : gm_t28;
  const float k = S.f1 ? 1 : S.k;
  if (strcmp(was, street) || was_f != &f || was_k != k || was_v != S.v) {
    snprintf(was, sizeof was, "%s", street), snprintf(t, sizeof t, "%s", street), was_f = &f, was_k = k, was_v = S.v;
    rd_fit(t, sizeof t, f, k, S.v >= 0 ? S.v : 520), w = halo_text_width(f, t) * k;
  }
  const float x = CX + S.dx - w / 2, b = 566 + S.dy + (S.k - 1) * 14;
  rd_sx0 = x, rd_sx1 = x + w, rd_sy = b;
  rd_rim_text(f, t, x, b, k, 1);
  rd_text(f, t, x, b, k, part_col(GMP_STREET, 1, rd_lost ? C_DIM : C_STREET), 1);
  GM_BOX(GMP_STREET, x, b - 32 * S.k, x + w, b + 8 * S.k);
}
#else
static void rd_street(const char *street) {
  const PartV &S = pt[GMP_STREET];
  if (!street[0] || !S.on) {
    st_old = true;
    return;
  }
  static char was[48];
  static float was_dx = 1e9f, was_dy, was_k;
  static int was_v;
  static const HaloFont *was_f = nullptr;
  static float ang = 0, rad = 198, was_sp = 1e9f;
  const PartV &V = pt[GMP_SPEED], &K = pt[GMP_KMH];
  const float sp = V.dx + V.dy * 7 + V.k * 31 + V.on * 5003 + K.dx * 3 + K.dy * 13 + K.k * 37 + K.on * 9001 + (V.f1 ? 0.25f : 0) + (K.f1 ? 0.125f : 0);  // (they moved — its place anew)
  static bool bot = false;
  const float room = S.v >= 0 ? S.v : 296;
  if (st_st != 1 && (strcmp(was, street) || was_dx != S.dx || was_dy != S.dy || was_k != S.k || was_v != S.v || was_f != S.f1 || was_sp != sp || (!rd_arc.bits && !st_st))) {
    if (st_st) st_drop();
    snprintf(was, sizeof was, "%s", street), was_sp = sp, was_dx = S.dx, was_dy = S.dy, was_k = S.k, was_v = S.v, was_f = S.f1;
    // (baked at the size of its font: the studio's fonts are at it already; one still on its way — as the look's)
    const HaloFont *f = S.f1 ? S.f1 : &gm_t28;
    if (halo_text_width(*f, street) > room) f = S.f2 ? S.f2 : &gm_t22;  // (smaller first, then cut)
    char t[52];
    snprintf(t, sizeof t, "%s", street);
    int n = strlen(t);
    while (n > 1 && halo_text_width(*f, t) > room) {
      while (n > 1 && (t[n - 1] & 0xC0) == 0x80) n--;
      n--;
      while (n > 1 && t[n - 1] == ' ') n--;
      snprintf(t + n, sizeof t - n, "\xE2\x80\xA6");
    }
    rd_rim_at(207, S.dx, S.dy, ang, rad, bot);
    ang = rd_street_off(ang, rad, halo_text_width(*f, t) / 2 / rad, f->size * 0.75f);
    st_b.f = f, st_b.rad = rad, st_b.ang = ang, st_b.bot = bot, st_b.o = rd_rim_o, memcpy(st_b.t, t, sizeof t);
    __sync_synchronize();
    st_st = 1;
    if (st_away()) job_go();
    else st_make();
  }
  if (st_st == 2) {
    rd_rim_drop(rd_arc);  // (the new one first, then the old one goes: its address is another)
    free((void *)rd_arc.bits), free((void *)rd_arc.ext), rd_arc = st_b.m, st_b.m = {};
    if (st_b.ok) {
      RdRim *to = st_b.rim.at && st_b.o == rd_rim_o ? rd_rim_free() : nullptr;
      if (to) *to = st_b.rim, to->src = &rd_arc, to->used = rd_rim_t, st_b.rim = {};
      rd_ax = st_b.ax, rd_ay = st_b.ay, st_old = false;
    } else was[0] = 0;
    st_drop();
  } else if (!st_st) st_old = false;
  if (rd_arc.bits && !st_old) {
    rd_rim_put(rd_arc, rd_ax, rd_ay, 1, 1);
    rd_mask(rd_arc, rd_ax + rd_arc.w / 2.0f, rd_ay + rd_arc.h / 2.0f, 1, part_col(GMP_STREET, 1, rd_lost ? C_DIM : C_STREET), 1);
    GM_BOX(GMP_STREET, rd_ax, rd_ay, rd_ax + rd_arc.w, rd_ay + rd_arc.h);
  }
}
#endif
// Home: its mark where it is on the map; farther than the rim — on the rim, in its direction: one even circle, out of
// nobody's way (22 Dec 2026, the user: "it teleports round them — let it calmly roll along the circle"): it lies over
// everything — the street, the speed (draw_band draws it last). Its metres are under them (road_frame's order):
// they stand — toward the middle from it, whatever the side: they go round with it, and fade in as it comes to the rim
static void rd_home(float hm, bool vis) {
  const PartV &H = pt[GMP_HOME], &D = pt[GMP_HDIST];
  const float dx = home_sx - CX, dy = home_sy - CY, d = sqrtf(dx * dx + dy * dy);
#if GM_RECT
  const float out = rd_edge(home_sx, home_sy, TH.north ? RD_RIM_IN : H.v >= 0 ? H.v : 44);
#else
  const float rr = CX - (TH.north ? RD_RIM_IN : H.v >= 0 ? H.v : 30), out = d - rr;
  if (d > rr) home_sx = CX + dx * rr / d, home_sy = CY + dy * rr / d;
#endif
  float a = fmaxf(0, fminf(1, (out + 40) / 30));
  if (rd_picked(GMP_HDIST)) a = 1;
  if (!vis || !D.on || a <= 0) return;
  static int was_m = -1;  // (the words anew only as the metres change: snprintf is dear in every frame)
  static char hd[16];
  if ((int)hm != was_m) was_m = (int)hm, fmt_dist(hd, was_m);
  const HaloFont &f = D.f1 ? *D.f1 : gm_t22;
  const float k = D.f1 ? 1 : D.k, w = halo_text_width(f, hd) * k, h = 23 * RD_U * D.k;
  const float ux = d > 1 ? -dx / d : 0, uy = d > 1 ? -dy / d : -1;
  const float off = 20 * RD_HOME * H.k + 4 + fmaxf(w + 12 - h, 0) / 2 * fabsf(ux) + h / 2;  // (the mark, a gap, the plate's reach that way)
  const float cx = home_sx + ux * off + D.dx, cy = home_sy + uy * off + D.dy, x = cx - w / 2, base = cy + 6.5f * RD_U * D.k;
  // (the mark goes over the speed, the row, the street — its metres would only blur their letters: they fade out there)
  const auto clear = [&](float mx, float my, float hw, float hh) {
    const float g = fmaxf(fabsf(cx - mx) - hw - w / 2 - 4, fabsf(cy - my) - hh - h / 2);
    return fmaxf(0, fminf(1, g / 14 + 0.3f));
  };
  if (!rd_picked(GMP_HDIST)) {
    const PartV &V = pt[GMP_SPEED], &U = pt[GMP_DIST], &S = pt[GMP_STREET];
#if GM_RECT
    if (V.on) a *= clear(RD_SPX + V.dx, RD_SPY - 30 + V.dy, 110 * V.k, 70 * V.k);
    if (U.on && rd_up > 0) a *= 1 - rd_up * (1 - clear(RD_ROWX + 190 + U.dx, 84 + U.dy, 200 * U.k, 70 * U.k));
    if (S.on && rd_sx1 > rd_sx0) a *= clear((rd_sx0 + rd_sx1) / 2, rd_sy - 12, (rd_sx1 - rd_sx0) / 2, 22 * S.k);
#else
    if (V.on) a *= clear(CX + V.dx, 416 + V.dy, 40 * V.k, 34 * V.k);
    if (U.on && rd_up > 0) a *= 1 - rd_up * (1 - clear(CX + U.dx, 95 + U.dy, 88 * U.k, 22 * U.k));
    if (S.on && s_street[0] && rd_arc.bits) a *= clear(rd_ax + rd_arc.w / 2.0f, rd_ay + rd_arc.h / 2.0f, rd_arc.w / 2.0f, rd_arc.h / 2.0f);
#endif
    if (a <= 0) return;
  }
  GM_BOX(GMP_HDIST, x, base - 16 * RD_U * D.k, x + w, base + 2);
  rd_rim_text(f, hd, x, base, k, a);
  rd_text(f, hd, x, base, k, part_col(GMP_HDIST, 0, C_HOME), a);
}
static __attribute__((optimize("O2"))) void road_frame(float s, float dt, float hm, bool home_on_map) {
  rd_n = rd_rn = 0, rd_rim_t++;
  const PartV &B = pt[GMP_RIM];
  const int o = !B.on ? 0 : B.v >= 0 ? (B.v > 12 ? 12 : B.v) : 4;
  if (o != rd_rim_o || rd_rim_new) rd_rims_free(), rd_rim_o = o, rd_rim_new = false;
#ifndef __EMSCRIPTEN__
  rd_ahead();
#endif
  const bool live = nv_mode == NV_LIVE;
  rd_lost = live && (!nv_fix || halo_ms() - nv_fix_ms > 5000);
  rd_off = live && !rd_lost && (nv_out_state() == 7 || nv_t - nv_reroute_t < 2);
  set_col[S_CAR] = HALO_PX(rgb565(part_col(GMP_CAR, 0, rd_lost ? 0x8B95A3 : C_CAR)));
  // which of the two: the turn on the screen or still ahead of it
  const bool man = v_man >= 0;
  const Man *M = man ? &rt.man[v_man] : nullptr;
  const Ctx &F = *C;
  float tx = LD.car_x, ty = -1e4f, d = man ? M->s - s : 0;
  bool next = false;
  if (man) {
    float x, y;
    next = fabsf(rd_ms - M->s) > 0.5f;
    if (next) rd_hold = rd_seen ? rd_ms + 8 : -1e9f;  // (v_man goes on 3 m before the turn: he is still in it)
    rd_ms = M->s, rat(M->s, x, y), to_screen(x, y, tx, ty);
    if (next) rd_near = gm_inside(tx, ty) > 0 ? 0 : 1;  // (in sight already as it becomes the next: its metres fade in)
  }
  // The arrow and its metres are there before the turn comes into sight, and ride in with the road (22 Dec 2026, the
  // user: "no appearing at the crossing — let it be there beyond the edge and just move")
  const float step = dt / 0.22f;
  const bool on = man && !rd_off, near = on && M->kind == M_TURN && !rd_lost;
  const bool fake = (rd_picked(GMP_ROAD) || rd_picked(GMP_NEAR)) && !(near && ty > 60 && ty < F.v_cary);
  if (fake) rd_ms = fminf(s + 95 / F.v_z, rt.len), tx = F.v_ox, ty = F.v_cary - 95;  // (picked with no turn near: the arrow on the road ahead)
  rd_fake = fake;
  rd_near = fake ? 1 : fmaxf(0, fminf(1, rd_near + (near ? step : -step)));
  // The row over them: while the turn is beyond the glass. In sight — it goes softly, the arrow and its metres tell the
  // turn; the turn behind him — the row is back with the next one, unless that one is in sight already (22 Dec 2026,
  // the user, trying it). Out of sight again only well past the edge: a road that winds there would blink it
  const float in = gm_inside(tx, ty);
  rd_seen = near && !fake && pt[GMP_ROAD].on && pt[GMP_NEAR].on && in > (rd_seen && !next ? -24 : 14);
  if (s < rd_hold - 30) rd_hold = -1e9f;  // (another route: it began anew)
  const bool row = on && ((!rd_seen && s >= rd_hold) || rd_picked(GMP_TURN) || rd_picked(GMP_DIST));
  rd_up = !man ? 0 : fmaxf(0, fminf(1, rd_up + (row ? dt : -dt) / 0.35f));
  // the words
  if (man && d < 15) snprintf(rd_num, sizeof rd_num, M->kind == M_ARRIVE ? "Here" : "Now"), rd_unit[0] = 0;
  else if (man) fmt_split(rd_num, rd_unit, d);
  else rd_num[0] = rd_unit[0] = 0;
  auto ink = [&](int p) {  // white, green close to the turn, dim far from it (the part's own colours: its two)
    if (rd_lost) return C_DIM;
    return d < 80 ? part_col(p, 1, C_NEAR) : part_col(p, 0, d > 300 ? C_DIM : C_INK);
  };
  const int side = man && M->kind == M_TURN && M->a < 0 ? -1 : 1;
  rd_home(hm, home_on_map);  // (first: its metres under the street, the row, the speed)
  rd_street(st_hand[0] ? st_hand : s_street);
  const PartV &T = pt[GMP_TURN], &U = pt[GMP_DIST], &N = pt[GMP_NEAR];
  float row_x = 0, row_u = 0, row_w = 0;
  if (man && rd_up > 0) {  // the icon and the metres in a row, the pair in the middle
    const RdNum n = rd_line(GMP_DIST, gm_d54, gm_n26);
    const float iw = T.on ? 54 / 72.0f * RD_IC * T.k : 0, gap = T.on && U.on ? 10 * RD_U : 0, w = iw + gap + (U.on ? n.w : 0);
#if GM_RECT
    const float x0 = RD_ROWX;
    (void)w;
    if (U.on && M->kind == M_TURN && !tl_on && map_names[M->name][0]) {  // (the room is there: the street the turn is onto)
      static char nt[52], ntw[48];
      if (strcmp(ntw, map_names[M->name])) snprintf(ntw, sizeof ntw, "%s", map_names[M->name]), snprintf(nt, sizeof nt, "%s", ntw), rd_fit(nt, sizeof nt, gm_t28, 1, 420);
      const float nx = x0 + iw + gap + U.dx, nb = RD_ROWB + 48 + U.dy + (U.k - 1) * 30;
      rd_rim_text(gm_t28, nt, nx, nb, 1, rd_up), rd_text(gm_t28, nt, nx, nb, 1, C_STREET, rd_up);
    }
#else
    float x0 = CX - w / 2;
    if (TH.north && (T.on || U.on)) {  // (GTA: N over the arrow's head hid which way — the row steps aside as N comes, back as it goes)
      const HaloMask *ic = turn_icon(*M);
      const float hw = ic->w * 36.0f / 84 * T.k, nx = CX + (CX - RD_RIM_IN) * F.v_sr, nq = CY - (CX - RD_RIM_IN) * F.v_cr;
      const float l = T.on ? x0 + iw / 2 + T.dx - hw : x0 + U.dx, r = U.on ? x0 + iw + gap + U.dx + n.w : x0 + iw / 2 + T.dx + hw;
      const float mid = (l + r) / 2, q = RD_RIM_R + 5, b = fmaxf(T.on ? 95 + T.dy + 36 * T.k : 0, U.on ? 114 + U.dy : 0);
      const float by = fminf(fminf(nx < mid ? nx + q - l : r - nx + q, 30), fabsf(mid - nx) / 2);
      x0 += (nx < mid ? 1 : -1) * fmaxf(by, 0) * fmaxf(0, fminf(1, (b + q - nq) / 30));
    }
#endif
    row_x = x0, row_u = x0 + iw + gap, row_w = n.w;
    if (T.on) {
      const HaloMask *ic = turn_icon(*M);
      const float k = RD_IC / 84 * T.k, cx = x0 + iw / 2 + T.dx, cy = RD_ROWY + T.dy;
      GM_BOX(GMP_TURN, cx - ic->w * k / 2, cy - ic->h * k / 2, cx + ic->w * k / 2, cy + ic->h * k / 2);
      const float ix = floorf(cx - ic->w * k / 2 + 0.5f), iy = floorf(cy - ic->h * k / 2 + 0.5f);  // (on whole pixels, as its outline)
      rd_rim_put(*ic, ix, iy, k, rd_up);
      rd_mask(*ic, ix + ic->w * k / 2, iy + ic->h * k / 2, k, ink(GMP_TURN), rd_up);
    }
    if (U.on) rd_put(GMP_DIST, n, x0 + iw + gap, RD_ROWB, ink(GMP_DIST), rd_up);
  }
  if ((man || fake) && rd_near > 0 && N.on) {  // the metres beside the arrow, on the side he does not turn to
    const RdNum n = rd_line(GMP_NEAR, gm_d54, gm_n26);
    // (inside the glass: at the top it waits beside the road, as low as three digits need — the same for two, or it
    // would jump at 100 m — until the turn has come down to it. GTA: clear of the circle N and home roll on, where the
    // side has the room)
    const float w3 = fmaxf(n.w, halo_text_width(*n.fn, "000") * n.kn + n.w - n.wn), x0 = side > 0 ? tx - RD_BY - w3 : tx + RD_BY;
#if GM_RECT
    (void)x0;
    const float ny = fminf(fmaxf(ty - 16, 76), F.v_cary - 80);
    const float x = side > 0 ? fmaxf(tx - RD_BY - n.w, 20) : fminf(tx + RD_BY, HALO_W - 20 - n.w);
#else
    const float ext = fmaxf(fabsf(x0 - CX), fabsf(x0 + w3 - CX));
    const float R = TH.north ? fmaxf(CX - RD_RIM_IN - RD_RIM_R - 3, fminf(226, ext + 40)) : 226, far = fminf(ext, R - 22);
    const float ny = fminf(fmaxf(ty - 16, CY + 42 - sqrtf(R * R - far * far)), F.v_cary - 54);
    const float yy = fabsf(ny - 20 - CY) + 22, half = sqrtf(fmaxf(R * R - yy * yy, 1));
    const float x = side > 0 ? fmaxf(tx - 30 - n.w, CX - half) : fminf(tx + 30, CX + half - n.w);
#endif
    // (they come out from under the row and the speed: two numbers one over the other cannot be read; and with the turn
    // itself, as it comes in over the edge of the glass)
    float a = rd_near;
    if (!fake) {
      const float nx0 = x + N.dx, nx1 = nx0 + n.w, nb = ny + N.dy + (N.k - 1) * (19 * RD_U), nt = nb - 41 * RD_U * N.k;
      const auto clear = [&](float x0, float y0, float x1, float y1, float by = 1) {  // (by — how much of it is there)
        const float g = fmaxf(fmaxf(x0 - nx1, nx0 - x1), fmaxf(y0 - nb, nt - y1));
        a *= 1 - by * (1 - fmaxf(0, fminf(1, (g - 4) / 20)));
      };
      if (rd_up > 0) {
        if (T.on) clear(row_x + T.dx, RD_ROWY + T.dy - RD_IC / 2 * T.k, row_x + 54 / 72.0f * RD_IC * T.k + T.dx, RD_ROWY + T.dy + RD_IC / 2 * T.k, rd_up);
        if (U.on) clear(row_u + U.dx, RD_ROWB + U.dy + (U.k - 1) * (19 * RD_U) - 41 * RD_U * U.k, row_u + row_w + U.dx, RD_ROWB + (GM_RECT ? 56 : 0) + U.dy + (U.k - 1) * (19 * RD_U), rd_up);
      }
      const PartV &V = pt[GMP_SPEED];
      if (V.on) clear(RD_SPX + V.dx - 38 * RD_SU * V.k, RD_SPY + V.dy + (V.k - 1) * (24 * RD_SU) - 49 * RD_SU * V.k, RD_SPX + V.dx + 38 * RD_SU * V.k, RD_SPY + 22 + V.dy + (V.k - 1) * (24 * RD_SU));
      a *= fmaxf(0, fminf(1, in / 20));
    }
    if (a > 0.01f) rd_put(GMP_NEAR, n, x, ny, ink(GMP_NEAR), a);
  }
  const PartV &V = pt[GMP_SPEED], &K = pt[GMP_KMH], &O = pt[GMP_NOTE];
  if (V.on) {
    const HaloFont &f = V.f1 ? *V.f1 : gm_d66;
    if (rd_lost) snprintf(s_speed, sizeof s_speed, "\xE2\x80\x93");
    const float k = V.f1 ? 1 : V.k, w = halo_text_width(f, s_speed) * k, b = RD_SPY + V.dy + (V.k - 1) * (24 * RD_SU), x = RD_SPX + V.dx - w / 2;
    GM_BOX(GMP_SPEED, x, b - 49 * RD_SU * V.k, x + w, b + 2);
    rd_rim_text(f, s_speed, x, b, k, 1);
    rd_text(f, s_speed, x, b, k, part_col(GMP_SPEED, 0, rd_lost ? C_DIM : C_INK), 1);
  }
  if (K.on) {
    const HaloFont &f = K.f1 ? *K.f1 : gm_t18;
    const float k = K.f1 ? 1 : K.k, w = halo_text_width(f, "km/h") * k, b = RD_KMY + K.dy + (K.k - 1) * (6 * RD_U), x = RD_SPX + K.dx - w / 2;
    GM_BOX(GMP_KMH, x, b - 14 * RD_U * K.k, x + w, b + 3 * RD_U * K.k);
    rd_rim_text(f, "km/h", x, b, k, 1);
    rd_text(f, "km/h", x, b, k, part_col(GMP_KMH, 0, C_DIM), 1);
  }
  if (O.on && (rd_lost || rd_off || rd_picked(GMP_NOTE))) {
    const char *t = rd_off ? "New route" : "No GPS";
    const HaloFont &f = O.f1 ? *O.f1 : gm_t28;
    const float k = O.f1 ? 1 : O.k, w = halo_text_width(f, t) * k + 40 * O.k, h = 46 * RD_U * O.k, cx = F.v_ox + O.dx, cy = F.v_cary - 62 + O.dy;
    const uint32_t c = part_col(GMP_NOTE, 0, C_HOME);
    GM_BOX(GMP_NOTE, cx - w / 2, cy - h / 2, cx + w / 2, cy + h / 2);
    rd_rrect(cx - w / 2, cy - h / 2, cx + w / 2, cy + h / 2, h / 2, c, 1);
    rd_rrect(cx - w / 2 + 2.5f, cy - h / 2 + 2.5f, cx + w / 2 - 2.5f, cy + h / 2 - 2.5f, h / 2 - 2.5f, part_col(GMP_NOTE, 1, C_PANEL), 1);
    rd_text(f, t, cx - (w - 40 * O.k) / 2, cy + 9.5f * RD_U * O.k, k, c, 1);
  }
}
// The arrow on the road (build_live: over the route, under the rider): the route's own piece from 53 px before the turn —
// or from him — to 60 after it, a head at its end. Every turn in sight has its own (22 Dec 2026): it comes in with the
// road from beyond the edge, and goes only under the rider. Two close together share the way between them
static void road_arrow_at(float ms, float before, float after, bool box);
static __attribute__((optimize("O2"))) void road_arrow() {
  const PartV &R = pt[GMP_ROAD];
  if (look != LK_ROAD || !R.on || rd_off || rd_lost || roam) return;
  const float z = C->v_z > 0.1f ? C->v_z : 0.1f, fwd = R.v >= 0 ? R.v : 60;
  if (rd_fake) return road_arrow_at(rd_ms, 53, fwd, true);
  float was = -1e9f;
  for (int k = 0; k < rt.nman; k++) {
    if (rt.man[k].kind != M_TURN) continue;
    const float ms = rt.man[k].s;
    if (ms > v_s + 480 / z) break;
    float next = 1e9f;
    for (int j = k + 1; j < rt.nman; j++)
      if (rt.man[j].kind == M_TURN) { next = rt.man[j].s; break; }
    const float back = (ms - was) * z / 2 - 12, on = (next - ms) * z / 2 - 12;
    was = ms;
    if (ms + fwd / z < v_s) continue;
    road_arrow_at(ms, fmaxf(4, fminf(53, back)), fmaxf(10, fminf(fwd, on)), k == v_man);
  }
}
static __attribute__((optimize("O2"))) void road_arrow_at(float ms, float before, float after, bool box) {
  const PartV &R = pt[GMP_ROAD];
  Ctx &X = *C;
  const float z = X.v_z > 0.1f ? X.v_z : 0.1f;
  const float a = fmaxf(ms - before / z, v_s), b = fminf(ms + after / z, rt.len);
  if (b - a < 4 / z) return;
  float P[48][2];
  int n = 0;
  float x, y;
  rat(a, x, y), to_screen(x, y, P[0][0], P[0][1]), n = 1;
  for (int i = ridx(a) + 1; i < rt.n && rt.d[i] < b && n < 46; i++) {
    to_screen(rt.x[i], rt.y[i], x, y);
    const float dx = x - P[n - 1][0], dy = y - P[n - 1][1];
    if (dx * dx + dy * dy < 30) continue;
    if (n > 1) {  // (straight on from the piece before: that one longer, not one more — each is worked out in every row)
      const float px = P[n - 1][0] - P[n - 2][0], py = P[n - 1][1] - P[n - 2][1], c = px * dy - py * dx;
      if (c * c < 0.0012f * (px * px + py * py) * (dx * dx + dy * dy) && px * dx + py * dy > 0) n--;
    }
    P[n][0] = x, P[n++][1] = y;
  }
  float ex, ey, qx, qy;
  rat(b, x, y), to_screen(x, y, ex, ey), P[n][0] = ex, P[n++][1] = ey;
  rat(b - 8 / z, x, y), to_screen(x, y, qx, qy);
  float ux = ex - qx, uy = ey - qy;
  const float L = sqrtf(ux * ux + uy * uy);
  if (L < 0.5f) return;
  ux /= L, uy /= L;
  // the head: a triangle with rounded corners — its three sides and its middle
  const float k = R.k, tl = 17 * k, bk = 4 * k, hw = 13 * k;
  const float H[4][4] = {{ex + ux * tl, ey + uy * tl, ex - ux * bk - uy * hw, ey - uy * bk + ux * hw},
                         {ex + ux * tl, ey + uy * tl, ex - ux * bk + uy * hw, ey - uy * bk - ux * hw},
                         {ex - ux * bk - uy * hw, ey - uy * bk + ux * hw, ex - ux * bk + uy * hw, ey - uy * bk - ux * hw},
                         {ex, ey, ex + ux * 6 * k, ey + uy * 6 * k}};
  for (int p = 0; p < 2; p++) {
    const uint8_t ly = p ? L_ARROW : L_ARROWB;
    const float o = p ? 0 : 3.5f, r = 7 * k + o, rh = 4 * k + o;
    for (int i = 0; i + 1 < n; i++) add_cap(P[i][0], P[i][1], P[i + 1][0], P[i + 1][1], r, r, ly);
    for (int i = 0; i < 4; i++) add_cap(H[i][0], H[i][1], H[i][2], H[i][3], i == 3 ? 6.5f * k + o : rh, i == 3 ? 6.5f * k + o : rh, ly);
  }
#ifdef __EMSCRIPTEN__
  if (!box) return;
  for (int i = 0; i < n; i++) GM_BOX(GMP_ROAD, P[i][0] - 9 * k, P[i][1] - 9 * k, P[i][0] + 9 * k, P[i][1] + 9 * k);
  GM_BOX(GMP_ROAD, ex - 17 * k, ey - 17 * k, ex + 17 * k, ey + 17 * k);
#endif
}
static void road_draw(int ya, int yb, float A) {
  rd_rims_draw(ya, yb, A);
  for (int i = 0; i < rd_n; i++) {
    const RoadIt &q = rd_it[i];
    if (q.y2 < ya || q.y0 > yb + 1) continue;
    const float a = q.a * A;
    if (q.kind == RI_TEXT) halo_text(*(const HaloFont *)q.p, q.s, q.x, q.y, q.c, a, 0, q.k);
    else if (q.kind == RI_MASK) halo_mask(*(const HaloMask *)q.p, q.x, q.y, q.c, a, q.k);
    else if (q.kind == RI_RRECT) halo_rrect(q.x, q.y, q.x1, q.y1, q.r, q.c, a);
  }
}

// ---------- the setup and the end ----------
static bool ready = false, failed = false;
static int users = 0;  // (the layers showing it)
static float cam_h = 0, cam_z = 1, gm_a = 0;
// (gm_vs, gm_vy: above) the screen's view (scale from its middle, shift): the shade's Fade moves the map
static uint32_t last_ms = 0;
static int set_p2 = -1, set_p3 = -1, set_themes = -1;  // (the layer's numbers applied last: only a change acts)

#if GM_ASIDE
static const Theme &theme_of(int n, bool tilt) { return tilt && n == TH_NIGHT ? THEME_TILT : THEME[n]; }
static uint16_t ground(const Theme &p) {  // (bg_lut's own at 60 px off the car, as cv_bg)
  const float t = (sqrtf(((60 * 60) >> 9) * 512.0f) - 20) / (233 * 1.1f - 20);
  uint32_t o = 0;
  for (int sh = 0; sh < 24; sh += 8) {
    const int a = (p.bg0 >> sh) & 255, b = (p.bg1 >> sh) & 255;
    o |= (uint32_t)(int)(a + (b - a) * t) << sh;
  }
  return HALO_PX(rgb565(o));
}
static void pic_theme(const Theme &p, bool tilt) {  // (the job stands still)
  PT = {p.wide, p.glow != 0, p.edge != 0, p.wall != 0, tilt, ground(p)};
  for (int l = 0; l < 5; l++) lay_core[l] = spread(rgb565(p.road[l])), lay_glow[l] = spread(rgb565(p.glow)), lay_ga[l] = p.glow ? 5 : 0;
  lay_core[L_CASE] = spread(rgb565(p.edge)), lay_core[L_WALL] = spread(rgb565(p.wall)), lay_ga[L_CASE] = lay_ga[L_WALL] = 0;
  set_col[S_PARK] = HALO_PX(rgb565(p.park)), set_col[S_WATER] = HALO_PX(rgb565(p.water)), set_col[S_BLD] = HALO_PX(rgb565(p.bld));
}
#endif
static void make_tables() {
  auto mix = [](uint32_t a, uint32_t b, float t) {
    const int r = ((a >> 16) & 255) + (((int)((b >> 16) & 255) - (int)((a >> 16) & 255)) * t);
    const int g = ((a >> 8) & 255) + (((int)((b >> 8) & 255) - (int)((a >> 8) & 255)) * t);
    const int bb = (a & 255) + (((int)(b & 255) - (int)(a & 255)) * t);
    return (uint32_t)(r << 16 | g << 8 | bb);
  };
  for (int i = 0; i < 1024; i++) {
    const float d = sqrtf(i * 512.0f);
    float t = (d - 20) / (233 * 1.1f - 20);
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    bg_lut[i] = HALO_PX(rgb565(mix(C_BG0, C_BG1, t)));
  }
  for (int y = 0; y < HALO_H; y++) {
#if GM_RECT
    circ_w[y] = HALO_W / 2;  // (all of the row)
    continue;
#endif
    const float dy = y - (int)CY;
    circ_w[y] = fabsf(dy + 0.5f) < CX ? (int16_t)(sqrtf(CX * CX - (dy + 0.5f) * (dy + 0.5f)) + 1) : -1;
  }
  for (int l = 0; l < 5; l++) lay_core[l] = spread(rgb565(C_ROAD[l])), lay_glow[l] = spread(rgb565(C_GLOW)), lay_ga[l] = C_GLOW ? 5 : 0;
  lay_core[L_ROUTE] = spread(rgb565(C_ROUTE)), lay_glow[L_ROUTE] = spread(rgb565(C_ROUTE_GLOW)), lay_ga[L_ROUTE] = TH.rim ? 32 : 8;
  lay_core[L_CASE] = spread(rgb565(TH.edge)), lay_core[L_WALL] = spread(rgb565(TH.wall)), lay_ga[L_CASE] = lay_ga[L_WALL] = 0;
  lay_core[L_CARGLOW] = spread(rgb565(C_CAR_GLOW)), lay_glow[L_CARGLOW] = spread(rgb565(C_CAR_GLOW)), lay_ga[L_CARGLOW] = 11;
  lay_ga[L_ARROWB] = lay_ga[L_ARROW] = 0;
  cv_bg = bg_lut[(60 * 60) >> 9];  // (as the screen's background a little off the car)
  set_col[S_PARK] = HALO_PX(rgb565(C_PARK)), set_col[S_WATER] = HALO_PX(rgb565(C_WATER));
  set_col[S_BLD] = HALO_PX(rgb565(C_BLD)), set_col[S_CAR] = HALO_PX(rgb565(C_CAR));
#if GM_ASIDE
  pic_theme(TH, tilt_on), nx_pal = false;
#endif
}
// Tilt's rows (the layout's: divisions are fine here)
static void tilt_rows() {
  const float t = GM_TL_DEG * PI_F / 180;
  tl_S = sinf(t), tl_C = cosf(t), tl_P = (tl_cary - tl_hz) * tl_S / tl_C;
  for (int y = 0; y < HALO_H; y++) {
    const float Y = tl_cary - (y < tl_y0 ? tl_y0 : y) - 0.5f;
    const float d = Y * tl_P / (tl_P * tl_C - Y * tl_S);
    tl_fy[y] = -d, tl_inv[y] = (tl_P + d * tl_S) / tl_P;
    // The picture a row asks for: near the rider one up to 1.25 × too coarse at most (crisp); far away a coarser one
    // on purpose, down to 2.5 × — a far row is a wide line of the map, rows apart from its neighbours' (each pixel
    // run a miss of the PSRAM's cache: the far third of the rows cost as much as the rest), and it is dim anyway
    const float sc = 1 / tl_inv[y];
    float f = (sc - 0.34f) / 0.46f;
    f = f < 0 ? 0 : f > 1 ? 1 : f;
    tl_need[y] = sc * (0.3f + 0.32f * f);
  }
  tl_dmax = -tl_fy[tl_y0] + 12;
}
// The look's tables: each row's darkening under the HUD and the map's columns
static inline uint32_t part_col(int p, int i, uint32_t own) { return !theme_mine || pt[p].c[i] < 0 ? own : (uint32_t)pt[p].c[i]; }
// The parts of the look on show, and the look with their moves: the rider's place, the panel's edge, the sign
static void part_place() {
  const int lk = look == LK_NFS ? look_pick : look;  // (NFS: the picked look's arrow and route, its own middle)
  pt_any = false;
  for (int p = 0; p < GMP_N; p++) {
    pt[p] = pt_tab ? pt_tab[lk * GMP_N + p] : PART0;
    pt_any |= memcmp(&pt[p], &PART0, sizeof(PartV)) != 0;
  }
  LD = LK[look], sign_new = rd_rim_new = true;
  if (look == LK_NFS) pt[GMP_MAP] = PART0, pt[GMP_CAR].dx = pt[GMP_CAR].dy = 0;
  auto lim = [](float v, float lo, float hi) { return (int)(v < lo ? lo : v > hi ? hi : v); };
  const PartV &M = pt[GMP_MAP], &N = pt[GMP_PANEL];
  LD.car_x = (int16_t)(LD.car_x + M.dx), LD.car_y = (int16_t)(LD.car_y + M.dy);
  if (look == LK_WIDE) LD.x0 = N.on ? lim((N.v >= 0 ? N.v : LD.x0) + N.dx, 0, GM_RECT ? 640 : 400) : 0;
  if (pt[GMP_STREET].v >= 0 && LD.sign_w) LD.sign_w = pt[GMP_STREET].v;
  if (look == LK_TILT) {  // (the rider's place, the horizon with it; where the map ends above)
#if GM_RECT
    tilt_cx = lim(LD.car_x, 100, HALO_W - 100), tl_cary = lim(LD.car_y, 400, HALO_H - 10), tl_hz = tl_cary - 480;
    tl_y0 = lim((N.v >= 0 ? N.v : 196) + N.dy, tl_hz + 130, tl_cary - 100);
#else
    tilt_cx = lim(LD.car_x, 60, 406), tl_cary = lim(LD.car_y, 300, 456), tl_hz = tl_cary - 222;
    tl_y0 = lim((N.v >= 0 ? N.v : 244) + N.dy, tl_hz + 75, tl_cary - 60);
#endif
    LD.car_x = tilt_cx, LD.car_y = tl_cary, LD.y0 = tl_y0;
    tilt_rows();
  }
  lay_core[L_ROUTE] = spread(rgb565(part_col(GMP_ROUTE, 0, C_ROUTE)));
  lay_glow[L_ROUTE] = spread(rgb565(part_col(GMP_ROUTE, 1, C_ROUTE_GLOW)));
  lay_core[L_ARROW] = spread(rgb565(part_col(GMP_ROAD, 0, C_ARROW))), lay_core[L_ARROWB] = spread(rgb565(part_col(GMP_ROAD, 1, C_ARROWB)));
  set_col[S_CAR] = HALO_PX(rgb565(part_col(GMP_CAR, 0, C_CAR))), car_rim = spread(rgb565(part_col(GMP_CAR, 1, C_CAROUT)));
  if (TH.melt) {  // (the route out of the asphalt: its colour and its edge's, a step at a time)
    const auto mix = [](uint32_t a, uint32_t b, int k) {  // k of 16
      uint32_t o = 0;
      for (int sh = 0; sh < 24; sh += 8) o |= ((((a >> sh) & 255) * (16 - k) + ((b >> sh) & 255) * k) >> 4) << sh;
      return o;
    };
    for (int i = 0; i < NMELT; i++) {
      const int k = (2 * i + 1) * 16 / (2 * NMELT);
      lay_core[L_MELT + i] = spread(rgb565(mix(C_ROAD[1], part_col(GMP_ROUTE, 0, C_ROUTE), k)));
      lay_core[L_MELTR + i] = spread(rgb565(mix(C_ROAD[1], part_col(GMP_ROUTE, 1, C_ROUTE_GLOW), k)));
      lay_ga[L_MELT + i] = lay_ga[L_MELTR + i] = 0;
    }
  }
}
static void apply_look() {
  part_place();
  const LookDef &D = LD;
  auto ss = [](float u) { u = u < 0 ? 0 : u > 1 ? 1 : u; return u * u * (3 - 2 * u); };  // (no corner: no Mach band)
  for (int y = 0; y < HALO_H; y++) {
    float a = 0;  // darkness 0..1
    if (look == LK_TILT) {  // the far end melts into black (every faded row costs the turn: no more of them than it takes)
      a = y < tl_y0 ? 1 : y < tl_y0 + 54 ? 1 - ss((y - tl_y0 + 10) / 64.0f) : 0;
    }
    fade_k[y] = fade_b[y] = (uint16_t)(256 * (1 - a) + 0.5f);
    const int w = circ_w[y];
    int xa = (int)CX - w, xb = (int)CX + w;
    if (xa < D.x0) xa = D.x0;
    if (xa < 0) xa = 0;
    if (xb > HALO_W - 1) xb = HALO_W - 1;
    if (w < 0 || y < D.y0 || y >= D.y1) xa = 1, xb = 0;
    mp_xa[y] = (int16_t)xa, mp_xb[y] = (int16_t)xb;
  }
  fa_was = -1;
}
// The look picked on the board (a gallery card, `gmap look`): kept over this project's look
static void set_look(int n, bool keep) {
  look_pick = (uint8_t)(n < 0 ? 0 : n >= LK_NFS ? LK_NFS - 1 : n);
#if GM_ASIDE
  if (!ready || !cv_ok)  // (else the frame takes it — at once, or with the picture drawn aside)
#endif
  look = nfs ? LK_NFS : look_pick, apply_look();
  halo_damage_all();
#ifndef __EMSCRIPTEN__
  if (keep) {
    Preferences pf;
    if (pf.begin("gmap", false)) pf.putUChar("lkproj", (uint8_t)look_proj), pf.putUChar("lk", look_pick), pf.end();
  }
#endif
}
static void look_from_project(int proj) {  // the project's look — or the one picked over this very number
  look_proj = proj;
  int n = proj;
#ifndef __EMSCRIPTEN__
  Preferences pf;
  if (pf.begin("gmap", true)) {
    if (pf.getUChar("lkproj", 255) == proj && pf.getUChar("lk", 255) < LK_NFS) n = pf.getUChar("lk", 0);  // (new names: the numbers are others since the six looks went)
    pf.end();
  }
#endif
  set_look(n, false);
}
static void set_nfs(bool on, bool keep) {
  if (on == nfs) return;
  nfs = on;
#if GM_ASIDE
  if (!ready || !cv_ok)
#endif
  look = nfs ? LK_NFS : look_pick, apply_look();
  halo_damage_all();
#ifndef __EMSCRIPTEN__
  if (keep) {
    Preferences pf;
    if (pf.begin("gmap", false)) pf.putBool("nfs", nfs), pf.end();
  }
#endif
}
static void set_roam(bool on, bool keep) {
  if (on == roam) return;
  roam = on;
  if (roam) demo_on = true, gps_on = nv_free = false;  // (the free ride is the demo's: its switch shows it)
  if (roam && nv_mode != NV_DEMO) {  // (parked or led by the phone: the random trips again, as `gmap demo`)
    float cx, cy;
    rat(sim_s, cx, cy);
    nv_mode = NV_DEMO, nv_did = 0, next_route(nearest_node(cx, cy)), gps.reset = true, nav_tell(0);
  }
  halo_damage_all();
#ifndef __EMSCRIPTEN__
  if (keep) {
    Preferences pf;
    if (pf.begin("gmap", false)) pf.putBool("roam", roam), pf.putBool("demo", demo_on), pf.end();
  }
#endif
}
// The commands' wishes that make a route (gmap roam, gmap demo): done by the frame's own task — made in loop()'s, the
// frame could read the route half built
static volatile int8_t rq_roam = -1;
static volatile bool rq_demo = false;
// Demo on: the random trips from where the car stands; off: no free ride either, the car parked at home
static void set_demo(bool on, bool keep) {
  if (on == demo_on && on == (nv_mode == NV_DEMO)) return;
  demo_on = on;
  if (on) {
    float cx, cy;
    rat(nv_mode == NV_LIVE ? gps.s_disp : sim_s, cx, cy);
    gps_on = nv_free = false;
    nv_mode = NV_DEMO, nv_did = 0, next_route(nearest_node(cx, cy)), gps.reset = true, nav_tell(0);
  } else {
    roam = false, nv_did = 0, gps_on = nv_free = false, park_home(), nav_tell(0);
  }
  halo_damage_all();
#ifndef __EMSCRIPTEN__
  if (keep) {
    Preferences pf;
    if (pf.begin("gmap", false)) pf.putBool("demo", demo_on), pf.putBool("roam", roam), pf.putBool("gps", gps_on), pf.end();
  }
#endif
}
// The phone's GPS on: no demo, the car where the phone is (till its first fix — where it stood); off: parked at home
#if GM_TILES
// The tiles on (the phone's GPS leads) or off. On: the car stays where it is shown — the tiles' world starts as the
// built-in map's, moved by TL_MID; the overview's memory is the tiles'. Off: the built-in map again
static void tl_home() {
#ifdef MAP_HOME_X
  const double la = MAP_LAT0 - MAP_HOME_Y * INV_U / 110540.0;
  const double lo = MAP_LON0 + MAP_HOME_X * INV_U / (111320.0 * cos(MAP_LAT0 * 0.017453292519943295));
  if (tl_on) tl_ll_xy(la, lo, home_x, home_y);
  else home_x = MAP_HOME_X * INV_U, home_y = MAP_HOME_Y * INV_U;
#endif
}
static void tl_set(bool on) {
  if (on == tl_on) return;
  canvas_stop();
  if (on) {
    if (!tl_begin(pic_ov.px, (size_t)GM_OVS * GM_OVS * 2)) return (void)LOG("gmap tiles: no memory — the built-in map stays\n");
    fr_x += TL_MID, fr_y += TL_MID, nv_fx += TL_MID, nv_fy += TL_MID, fr_edge = 0, free_stub();
  } else tl_end(), nv_fix = false;
  tl_home();
  cv_ok = ov_ok = false;  // (the pictures anew: the first at once)
  LOG("gmap tiles: %s\n", on ? "on — the map comes from the phone" : "off — the built-in map");
}
// A fix far from the tiles' world (another city; > 40 km): the world anew, round it
static void tl_far_fix(double lat, double lon) {
  float x, y;
  tl_ll_xy(lat, lon, x, y);
  if (fabsf(x - TL_MID) < 40000 && fabsf(y - TL_MID) < 40000) return;
  tl_origin(lat, lon);
  nv_did = 0, rt_ext = false, nv_fix = false;
  free_begin();
  fr_x = fr_y = TL_MID, free_stub();
  tl_home();
  nav_tell(0);
}
#endif
static void set_gps(bool on, bool keep) {
  if (on == gps_on) return;
  if (on) demo_on = roam = false, nv_did = 0, gps_on = true, free_begin(), nav_tell(0);
  else gps_on = nv_free = false, nv_did = 0, rt_ext = false;
#if GM_TILES
  tl_set(on);
#endif
  if (!on) park_home(), nav_tell(0);
  LOG("gmap: the phone's GPS %s\n", on ? "leads" : "off — parked at home");
  halo_damage_all();
#ifndef __EMSCRIPTEN__
  if (keep) {
    Preferences pf;
    if (pf.begin("gmap", false)) pf.putBool("gps", gps_on), pf.putBool("demo", demo_on), pf.putBool("roam", roam), pf.end();
  }
#endif
}
static volatile int8_t rq_demo_set = -1, rq_gps_set = -1;
static void requests() {
  if (rq_gps_set >= 0) {
    const bool on = rq_gps_set;
    rq_gps_set = -1, set_gps(on, true);
  }
  if (rq_demo_set >= 0) {
    const bool on = rq_demo_set;
    rq_demo_set = -1, set_demo(on, true);
  }
  if (rq_roam >= 0) {
    const bool on = rq_roam;
    rq_roam = -1, set_roam(on, true);
  }
  if (rq_demo) {
    rq_demo = false, gps_on = nv_free = false;
    float cx, cy;
    rat(nv_mode == NV_LIVE ? gps.s_disp : sim_s, cx, cy);
    nv_mode = NV_DEMO, nv_did = 0, next_route(nearest_node(cx, cy)), gps.reset = true, nav_tell(0);
  }
}
static void set_home_mark(bool on, bool keep) {
  if (on == home_on) return;
  home_on = on;
  halo_damage_all();
#ifndef __EMSCRIPTEN__
  if (keep) {
    Preferences pf;
    if (pf.begin("gmap", false)) pf.putBool("homemk", home_on), pf.end();
  }
#endif
}
// The theme of a look (gm_pick_theme, `gmap theme`): kept over the project's as long as the project's stays the same
static void set_theme(int lk, int n, bool keep) {
  if (lk < 0 || lk > 2 || n < 0 || n >= TH_N) return;
  th_pick[lk] = (uint8_t)n, theme_of_look();
  halo_damage_all();
#ifndef __EMSCRIPTEN__
  if (keep) {
    char k1[] = "thp0", k2[] = "tho0";
    k1[3] = k2[3] = (char)('0' + lk);
    Preferences pf;
    if (pf.begin("gmap", false)) pf.putUChar(k1, (uint8_t)n), pf.putUChar(k2, th_proj[lk]), pf.end();
  }
#endif
}
static void themes_from_project(int n) {  // (p3's hundreds: Road's, Tilt's, Wide's — a digit each)
  for (int lk = 0; lk < 3; lk++, n /= 10) {
    th_proj[lk] = th_pick[lk] = (uint8_t)(n % 10 < TH_N ? n % 10 : 0);
#ifndef __EMSCRIPTEN__
    char k1[] = "thp0", k2[] = "tho0";
    k1[3] = k2[3] = (char)('0' + lk);
    Preferences pf;
    if (pf.begin("gmap", true)) {
      const uint8_t t = pf.getUChar(k1, 255);
      if (t < TH_N && pf.getUChar(k2, 255) == th_proj[lk]) th_pick[lk] = t;
      pf.end();
    }
#endif
  }
  theme_of_look(), halo_damage_all();
}
static void ride_over() {
  rb.st = 0, opt_pause = false, opt_zoom = rb.was_zoom, opt_speed = rb.was_speed;
  set_theme(look_pick, rb.was_theme, false);
  if (rb.gps) set_gps(true, false);
  else if (!rb.demo) set_demo(false, false);
  else roam = rb.roam;
  LOG("gmap ride: everything as it was\n");
}
static void ride_step() {  // (each frame, before it is worked out)
  if (!rb.st) return;
  const uint32_t now = millis();
  if (rb.st == 1) {
    rb.demo = demo_on, rb.roam = roam, rb.gps = gps_on, rb.was_theme = theme_want, rb.was_zoom = opt_zoom, rb.was_speed = opt_speed;
#if GM_TILES
    if (gps_on) set_gps(false, false);
#endif
    set_demo(true, false), roam = false;
    set_theme(look_pick, rb.theme, false), opt_zoom = rb.zoom, opt_speed = rb.speed;
    rs = (uint32_t)rb.seed * 2654435761u | 1, trips = 0;
    next_route(home_node), sim_s = rb.from, sim_v = sim_a = sim_t = 0, gps.reset = true, opt_pause = true;
    rb.st = 2, rb.t0 = now;
    LOG("gmap ride: %.0f m, the turns at", rt.len);
    for (int k = 0; k < rt.nman && rt.man[k].s < 700; k++) LOG(" %.0f", rt.man[k].s);
    LOG("\n");
  } else if (rb.st == 2) {
    bool whole = cv_ok && theme == theme_want && (ov_ok || tl_on) && jb_state == 0 && now - rb.t0 > 1500;
    for (int i = 0; i < GM_NR; i++) {
      const Pic &P = pic_r[i];
      whole &= rg_ok[i] && abs(P.vu0 - P.tu0) < 128 && abs(P.vv0 - P.tv0) < 128 && P.vu1 - P.vu0 >= GM_CVS - 256 && P.vv1 - P.vv0 >= GM_CVS - 256;
    }
    if (whole || now - rb.t0 > 75000) {
      rb.st = 3, rb.t0 = now, rb.last = 0, opt_pause = false;
      memset(rb.n, 0, sizeof rb.n), memset(rb.twice, 0, sizeof rb.twice), memset(rb.more, 0, sizeof rb.more), memset(rb.sum, 0, sizeof rb.sum);
      memset(rb.gap, 0, sizeof rb.gap);
      LOG("gmap ride: go\n");
    }
  } else if (rb.st == 3 && now - rb.t0 > rb.sec * 1000) rb.st = 4, rb.t0 = now, opt_pause = true, opt_nojob = false, LOG("gmap ride: over\n");
  if (rb.stop || (rb.st == 4 && now - rb.t0 > 20000)) rb.stop = false, ride_over();
}
// (gmap spin <degrees a frame>, during a ride: the map turned on and on — the turn's cost at every angle; 0 — stop, tell)
static float spin = 0, spin_a = 0;
struct Spin { uint32_t sum[72]; uint16_t n[72], most[72]; };
static Spin *spin_t = nullptr;
static void spin_count();
static void spin_set(float deg) {
  if (deg != 0 && !spin_t) spin_t = ps<Spin>(1);
  if (deg != 0 && spin_t) memset(spin_t, 0, sizeof *spin_t);
  spin = spin_t ? deg * PI_F / 180 : 0;
  if (deg != 0 || !spin_t) return;
  uint32_t s = 0, n = 0, m = 0;
  for (int i = 0; i < 72; i++) s += spin_t->sum[i], n += spin_t->n[i], m = spin_t->most[i] > m ? spin_t->most[i] : m;
  LOG("gmap spin: %u frames, the turn %.2f ms a core at the mean, %.2f at most; by 5°, the most:", (unsigned)n, n ? s / 1000.0f / n : 0, m / 1000.0f);
  for (int i = 0; i < 72; i++) LOG("%s%.1f", i % 18 ? " " : "\ngmap spin: ", spin_t->most[i] / 1000.0f);
  LOG("\ngmap spin end\n");
  free(spin_t), spin_t = nullptr, spin_a = 0;
}
static void ride_count(bool turning) {
  if (spin_t && spin != 0) spin_count();
  if (rb.st != 3) return;
  const uint32_t now = micros(), g = rb.last ? now - rb.last : 0;
  rb.last = now;
  if (!g) return;
  rb.n[turning]++, rb.sum[turning] += g, rb.twice[turning] += g > 25000, rb.more[turning] += g > 42000;
  int k = 0;
  for (int i = 1; i < 6; i++)
    if (rb.gap[i] < rb.gap[k]) k = i;
  if (g > rb.gap[k]) rb.gap[k] = g, rb.gap_s[k] = sim_s;
}
static bool ctx_alloc(Ctx &X, int cap_max, int edge_max) {
  X.cap_max = X.cb_max = cap_max, X.edge_max = X.edge_in_max = edge_max;
  X.caps = ps<Cap>(cap_max), X.cap_b = ps<uint16_t>(cap_max), X.cap_lo = ps<uint8_t>(cap_max), X.cap_hi = ps<uint8_t>(cap_max);
  X.edges = ps<Edge>(edge_max), X.edge_b = ps<uint16_t>(edge_max), X.edge_in = ps<EdgeP>(edge_max);
  X.edge_lo = ps<uint8_t>(edge_max), X.edge_hi = ps<uint8_t>(edge_max);
  return X.caps && X.cap_b && X.cap_lo && X.cap_hi && X.edges && X.edge_b && X.edge_in && X.edge_lo && X.edge_hi;
}
static void ctx_free(Ctx &X) {
  free(X.caps), free(X.cap_b), free(X.cap_lo), free(X.cap_hi), free(X.edges), free(X.edge_b), free(X.edge_in);
  free(X.edge_lo), free(X.edge_hi);
  X.caps = nullptr, X.cap_b = nullptr, X.cap_lo = X.cap_hi = nullptr, X.edges = nullptr, X.edge_b = nullptr;
  X.edge_in = nullptr, X.edge_lo = X.edge_hi = nullptr, X.ncap = X.nedge = 0, X.car = false;
  memset(X.cap_at, 0, sizeof X.cap_at), memset(X.edge_at, 0, sizeof X.edge_at);
}
static void release() {
  canvas_stop();
#if GM_TILES
  tl_end();
#endif
  jb_state = 0, jb_next = -1, jb_pic = nullptr;
  if (ps_caps) ctx_frame.caps = ps_caps, ctx_frame.cap_b = ps_cb, ps_caps = nullptr, ps_cb = nullptr;
  ctx_free(ctx_frame), ctx_free(ctx_job);
  for (Pic *p : {&pic_r[0], &pic_r[1], &pic_r[2], &pic_ov}) heap_caps_free(p->px), p->px = nullptr;
#if GM_ASIDE
  heap_caps_free(pic_nx.px), pic_nx.px = nullptr, nx_on = nx_ready = nx_pal = false;
#endif
  free(cv_roff), free(cv_coff), cv_roff = nullptr, cv_coff = nullptr;
  free(cv_strip), free(icaps), free(icb), free(icbox), free(adj), free(elen), free(rw), free(bld), free(bld_pts), free(g_at), free(g_list), free(by_cls), by_cls = nullptr;
  free(inner), free(rt.x), free(rt.y), free(rt.d), free(rt.vl), free(rt.e), free((void *)rd_arc.bits), free((void *)rd_arc.ext);
  if (st_st) st_drop();
#ifndef __EMSCRIPTEN__
  free(pw.rim.at), pw.rim = {}, pw_st = 0;
#endif
  rd_rims_free(), free(rd_rim), rd_rim = nullptr;
  rd_arc = {}, rd_n = 0;
  cv_strip = nullptr, icaps = nullptr, icb = nullptr, icbox = nullptr, adj = nullptr, elen = nullptr, rw = nullptr, bld = nullptr;
  bld_pts = nullptr, g_at = nullptr, g_list = nullptr, inner = nullptr, rt.x = rt.y = rt.d = rt.vl = nullptr, rt.e = nullptr;
  front = &pic_r[1], shown = &pic_r[1], cv_ok = ov_ok = cv_had = false, ready = false;
  for (int i = 0; i < GM_NR; i++) rg_ok[i] = false, rg_urgent[i] = false;
}
static bool init() {
  theme = theme_want, tilt_on = false, apply_theme();
  make_tables();
#ifndef __EMSCRIPTEN__
  {
    Preferences pf;
    if (pf.begin("gmap", true)) nfs = pf.getBool("nfs", false), roam = pf.getBool("roam", false), home_on = pf.getBool("homemk", true), demo_on = pf.getBool("demo", GM_DEMO_DEF), gps_on = pf.getBool("gps", false), pf.end();
  }
#endif
  look = nfs ? LK_NFS : look_pick;
  apply_look();
  rw = ps<RouteWork>(1), inner = ps<int>(MAP_NODES);
#ifdef MAP_LAT0
  ex = ps<ExtRoute>(1);  // (the agent's route as it comes: 26 KB)
#endif
  bld = ps<MapPoly>(MAP_BLD), bld_pts = ps<int16_t>(sizeof map_bld_pts / 2);
  rt.x = ps<float>(GM_RMAX), rt.y = ps<float>(GM_RMAX), rt.d = ps<float>(GM_RMAX), rt.vl = ps<float>(GM_RMAX), rt.e = ps<uint16_t>(GM_RMAX);
  if (!rw || !inner || !bld || !bld_pts || !rt.x || !rt.y || !rt.d || !rt.vl || !rt.e) return false;
  memcpy(bld, map_bld, sizeof map_bld), memcpy(bld_pts, map_bld_pts, sizeof map_bld_pts);
  if (!build_graph() || !build_grid() || !build_classes()) return false;
  cv_roff = ps<uint32_t>(GM_CVS), cv_coff = ps<uint16_t>(GM_CVS);
  if (!cv_roff || !cv_coff) return false;
  for (int i = 0; i < GM_NR; i++) {
    if (!pic_init(pic_r[i], GM_CVS, cv_roff, cv_coff)) return false;
    pic_r[i].z = GM_RZ[i], pic_r[i].ox = pic_r[i].oy = -GM_GOFF;
  }
  if (!pic_init(pic_ov, GM_OVS, ov_roff, ov_coff)) return false;
#if GM_ASIDE
  pic_init(pic_nx, GM_CVS, cv_roff, cv_coff);  // (no room: a new theme stops the frame, as it did)
#endif
#if FN_WXBLE  // (the phone's link: its Bluetooth takes ~70 KB of internal memory — with the strip there 0 KB were left,
              // 15 Dec 2026; in PSRAM the background drawing is a little slower, the frames are not)
  cv_strip = nullptr;
#else
  cv_strip = (uint16_t *)heap_caps_malloc((GM_CVW + 2) * (GM_CVB + 2) * 2, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);  // (17 KB)
#endif
  if (!cv_strip) cv_strip = ps<uint16_t>((GM_CVW + 2) * (GM_CVB + 2));
#if FN_WXBLE
  if (!pc_GA) pc_GA = ps<float>(GM_CVW + 2), pc_CA = ps<float>(GM_CVW + 2), sp_col = ps<uint32_t>(GM_CVW + 2);
  if (!sp_sr) sp_sr = ps<uint32_t>(3 * (GM_CVW + 2)), sp_tl = ps<uint16_t>((GM_CVW / 8) * 64);
  if (!pc_GA || !pc_CA || !sp_col || !sp_sr || !sp_tl) return false;
#endif
  icaps = (Cap *)heap_caps_malloc(GM_ICAP * sizeof(Cap), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  icb = (uint16_t *)heap_caps_malloc(GM_ICB * 2, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  icbox = (CapBox *)heap_caps_malloc(GM_ICAP * sizeof(CapBox), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  // the frame's: the route and the car (no areas); the job's: one piece of a picture
  if (!cv_strip || !ctx_alloc(ctx_frame, 1500, 8) || !ctx_alloc(ctx_job, 3000, 12000)) return false;
  ctx_frame.v_ox = CX, ctx_frame.VW = HALO_W, ctx_frame.VH = HALO_H, ctx_frame.g_fade = true;
  ninner = 0;
  for (int i = 0; i < MAP_NODES; i++) {
    const float x = nx(i), y = ny(i), h = MAP_HALF * INV_U * 0.8f;
    if (fabsf(x) < h && fabsf(y) < h && adj_at[i + 1] > adj_at[i]) inner[ninner++] = i;
  }
#ifdef MAP_HOME_X
  home_node = nearest_node(MAP_HOME_X * INV_U, MAP_HOME_Y * INV_U);
#if GM_TILES
  home_x = MAP_HOME_X * INV_U, home_y = MAP_HOME_Y * INV_U;
#endif
#else
  home_node = inner[0];
#endif
  keep_round_trips();
  trips = 0, sim_s = sim_v = sim_t = sim_a = 0, gps.reset = true;
  // 18 Dec 2026, the user: "the pairing with the phone doesn't work — for now just the demo trip: it drives somewhere
  // by itself, turns, as before". So the random trips from the start (as `gmap demo`); a place from the phone still
  // takes over (nav_poll) and the car parks there. Parked at home from the start — park_home() alone here.
  // 21 Dec 2026, the user: the trips by themselves only with the shade's Demo on (or the free ride); else it stands by home.
  // (The studio's page: the trips, as a picture of the map alive)
#ifdef __EMSCRIPTEN__
  demo_on = true;
#endif
  park_home();
  if (demo_on || roam) demo_on = true, gps_on = false, nv_mode = NV_DEMO, nv_did = 0, next_route(home_node), gps.reset = true;
  else if (gps_on) {  // (the phone's GPS: at home till its first fix)
    free_begin();
#if GM_TILES
    tl_set(true);
#endif
  }
  nav_tell(0);
  cam_h = rhead(0), cam_z = opt_zoom, last_ms = 0;
#ifndef __EMSCRIPTEN__
#if FN_WXBLE  // (the phone link: the job's stack in the RTC memory — internal, but nothing the DMA or Bluetooth can use,
              // ~7 KB of it lay free; the task is never deleted. 21 Dec 2026: 6 KB back for the link's Bluetooth)
#if PW_LEAN  // (23 Dec 2026: that place is the link's own task's now — wxb_task_make, 6 KB of internal memory; the job
             // writes no flash, so its stack may be in PSRAM)
  if (!jb_task && xTaskCreatePinnedToCoreWithCaps(job_task, "gmap_job", 6144, nullptr, 1, &jb_task, 0, MALLOC_CAP_SPIRAM) != pdPASS) jb_task = nullptr;
#endif
  if (!jb_task && xTaskCreatePinnedToCoreWithCaps(job_task, "gmap_job", 6144, nullptr, 1, &jb_task, 0, MALLOC_CAP_RTCRAM) != pdPASS) jb_task = nullptr;
#endif
  if (!jb_task && xTaskCreatePinnedToCore(job_task, "gmap_job", 6144, nullptr, 1, &jb_task, 0) != pdPASS) return false;
#endif
  return true;
}

static float mk_k = 1;  // (Tilt: the finish's scale on the leaning map)

// ---------- each frame (the layout, core 1) ----------
static uint64_t fr_cyc[4];  // (measure: the layout — the drive, the camera and the pictures, the capsules)
static uint32_t fr_caps, fr_ps;  // (capsules, frames whose capsules stayed in PSRAM)
#if GM_TILES
#define GM_HOME_WX home_x
#define GM_HOME_WY home_y
#else
#define GM_HOME_WX (MAP_HOME_X * INV_U)
#define GM_HOME_WY (MAP_HOME_Y * INV_U)
#endif
#if GM_ASIDE
static int ring_of(float z) {
  int w = 0;
  for (int i = 1; i < GM_NR; i++)
    if (fabsf(GM_RZ[i] - z) < fabsf(GM_RZ[w] - z)) w = i;
  return w;
}
// The screen's middle from the rider (px, the map turned by cr, sr) as a look will have it
static void look_mid(int lk, float cr, float sr, float &mx, float &my) {
  const PartV &M = pt_tab && lk != LK_NFS ? pt_tab[lk * GMP_N + GMP_MAP] : PART0;
  const float dx = CX - (LK[lk].car_x + M.dx), dy = CY - (LK[lk].car_y + M.dy);
  mx = cr * dx + sr * dy, my = -sr * dx + cr * dy;
}
// Tilt's box round the rider in a picture of zoom z (px of it): from the bottom row up to the first one that takes the far
// ring instead (far — that one's zoom; 0 — all the rows); the map turned by cr, sr
static void tilt_box(float z, float far, float cr, float sr, float &u0, float &u1, float &v0, float &v1) {
  const float t = GM_TL_DEG * PI_F / 180, ts = sinf(t), tc = cosf(t);
  const PartV &M = pt_tab ? pt_tab[LK_TILT * GMP_N + GMP_MAP] : PART0;
  const float cx = LK[LK_TILT].car_x + M.dx, cy = LK[LK_TILT].car_y + M.dy, tp = 480 * ts / tc;
  u0 = v0 = 1e9f, u1 = v1 = -1e9f;
  for (int y = HALO_H; y >= 190; y -= 5) {
    const float Y = cy - y, d = Y * tp / (tp * tc - Y * ts), inv = (tp + d * ts) / tp, sc = 1 / inv;
    float f = (sc - 0.34f) / 0.46f;
    f = f < 0 ? 0 : f > 1 ? 1 : f;
    for (int e = 0; e < 2; e++) {
      const float sx = ((e ? HALO_W : 0) - cx) * inv * (z / opt_zoom), sy = -d * (z / opt_zoom), u = cr * sx + sr * sy, v = -sr * sx + cr * sy;
      u0 = fminf(u0, u), u1 = fmaxf(u1, u), v0 = fminf(v0, v), v1 = fmaxf(v1, v);
    }
    if (far > 0 && opt_zoom * sc * (0.3f + 0.32f * f) <= far) break;
  }
}
// Does the picture drawn aside hold that look's circle now (Tilt: whole, each row takes what there is)
static bool pic_holds(const Pic &P, int lk) {
  const Ctx &F0 = ctx_frame;
  float mx, my;
  look_mid(lk, F0.v_cr, F0.v_sr, mx, my);
  const bool away = gm_a <= 0;  // (not on the screen — the pick screen over it: as it will be when it is back)
  const float z = away ? opt_zoom : cam_z * gm_vs, cu = P.z * (F0.v_px + mx / z - P.ox), cv = P.z * (F0.v_py + my / z - P.oy);
  float hu, hv;
  screen_box(F0.v_cr, F0.v_sr, hu, hv);
  hu = hu * P.z / z + 12, hv = hv * P.z / z + 12;
  return cu - hu >= P.vu0 && cu + hu <= P.vu1 && cv - hv >= P.vv0 && cv + hv <= P.vv1;
}
static bool aside_holds(int lk) {
  if (lk == LK_TILT) return true;
  const bool ok = pic_holds(pic_nx, lk), away = gm_a <= 0;
  if (!ok && (away || (cam_z == opt_zoom && gm_vs == 1))) {  // (he rode another way than guessed: anew, twice at most — then as it is)
    if (++nx_try > 2) return true;
    nx_on = nx_ready = false;
  }
  return ok;  // (the zoom on its way, the shade open: it waits)
}
#endif
static __attribute__((optimize("O2"))) void frame(float dt) {
  uint32_t fc0 = GM_CC0();
  theme_of_look();
  const bool mine = theme_want == th_proj[look_pick < 3 ? look_pick : 0];
#if GM_ASIDE
  const uint8_t lk = nfs ? LK_NFS : look_pick;
  const int key = theme_want | (lk == LK_TILT ? 256 : 0);
  bool aside = false;  // (another picture is asked for, the old one rides on)
  if (cv_ok && pic_nx.px) {
    if (theme != theme_want || tilt_on != (lk == LK_TILT)) {
      if (nx_ready && nx_key == key && nx_i == ring_of(opt_zoom) && aside_holds(lk)) {
        Pic &R = pic_r[nx_i];
        uint16_t *const px = R.px;
        canvas_stop(), jb_state = 0;
        R.px = pic_nx.px, pic_nx.px = px;
        R.vu0 = pic_nx.vu0, R.vu1 = pic_nx.vu1, R.vv0 = pic_nx.vv0, R.vv1 = pic_nx.vv1, R.tu0 = pic_nx.tu0, R.tv0 = pic_nx.tv0;
        for (int i = 0; i < GM_NR; i++) rg_ok[i] = i == nx_i;
        if (nx_far >= 0) rg_ok[nx_far] = true;
        ov_ok = nx_on = nx_ready = false;
        theme = theme_want, tilt_on = lk == LK_TILT, theme_mine = mine, look = lk;
        const bool rims = rd_rim_new;
        apply_theme(), make_tables(), apply_look();
        rd_rim_new = rims;  // (the letters are the same: their outlines stay — 20 ms)
        halo_damage_all();
      } else aside = true;
    } else {
      if (nx_pal) canvas_stop(), jb_state = 0, nx_on = nx_ready = false, pic_theme(TH, tilt_on), nx_pal = false;  // (back to what it was)
      static uint32_t lk_at = 0;  // (Road and Wide have other middles: a ring just drawn may not reach there yet — a moment, its strips come)
      if (look == lk || !lk_at) lk_at = halo_ms();
      const bool there = look == lk || pic_holds(pic_r[ring_of(opt_zoom)], lk) || halo_ms() - lk_at > 1500;
      if (there && (mine != theme_mine || look != lk)) {
        const bool rims = rd_rim_new;
        theme_mine = mine, look = lk, apply_theme(), make_tables(), apply_look(), halo_damage_all();
        rd_rim_new = rims;
      }
    }
  } else nx_on = nx_ready = false, look = lk;
  if (aside) {
  } else
#endif
  if (theme != theme_want || tilt_on != (look == LK_TILT) || mine != theme_mine) {  // a new theme (or Tilt, its own widths, coming or going): its colours, then the map's pictures anew (the first one at once — ~1 s)
    theme = theme_want, tilt_on = look == LK_TILT, theme_mine = mine;
    apply_theme(), make_tables(), apply_look();
    cv_ok = ov_ok = false;
    halo_damage_all();
  }
  if (rb.st) ride_step();
  const float sdt = opt_pause ? 0 : dt * opt_speed;
  if (!rb.st) requests();
  nav_poll();
  if (nv_mode == NV_LIVE) {  // the phone's fixes move the screen (real time: the pace is the demo's)
    step_live(dt);
  } else if (nv_mode == NV_DRIVE) {  // to the phone's place by itself, then parked
    for (int i = 0; i < 4 && !nv_arrived; i++) {
      step_sim(sdt / 4);
      if (sim_s >= rt.len - 0.5f) sim_s = rt.len, sim_v = sim_a = 0, nv_arrived = true, LOG("gmap: arrived\n");
    }
  } else {
    for (int i = 0; i < 4; i++) {
      step_sim(sdt / 4), step_gps(sdt / 4);
      if (sim_s >= rt.len - 0.5f || want_home) {
        float cx, cy;
        rat(sim_s, cx, cy);
        next_route(want_home ? nearest_node(cx, cy) : rt.end);
        gps.reset = true;
        step_gps(0);
      }
    }
  }
  if (nv_mode != NV_DEMO) {  // (what the phone shows: twice a second is plenty — navlink.h sends it when it changes)
    static uint32_t told;
    const uint8_t st = nv_out_state();
    if (gps_on && nv_mode == NV_LIVE && !nv_free && nv_arrived && st == 1) nav_tell(4), free_begin();  // (there: the car stays with the phone)
    else if ((st == 0 || st == 1 || st == 4) && halo_ms() - told > 500) told = halo_ms(), nav_tell(st == 0 ? 0 : nv_free ? st : nv_arrived ? 4 : 1);
  }
  uint32_t fc1 = GM_CC0();
  fr_cyc[0] += fc1 - fc0, fc0 = fc1;
  float px, py, hd, s, v;
  const uint8_t view = nv_mode == NV_LIVE ? 1 : nv_mode == NV_DRIVE ? 0 : opt_view;
  if (view == 2) px = gps.fx, py = gps.fy, hd = gps.fh, s = project(px, py, gps.s_disp, 80), v = gps.fv;
  else if (view == 1) s = gps.s_disp, rat(s, px, py), hd = rhead(s), v = gps.fv;
  else s = sim_s, rat(s, px, py), hd = rhead(s), v = sim_v;
  if (nv_mode == NV_LIVE && nv_out_state() == 6 && nv_fix) px = nv_fx, py = nv_fy, v = 0;  // (no route yet)
#if GM_TILES
  if (tl_on) {
    const float ox = tl_ox, oy = tl_oy;
    tl_keep_near(px, py);  // (far from the world's middle: the world moves under him)
    px += tl_ox - ox, py += tl_oy - oy;
    tl_plan(px, py, hd, v);
  }
#endif
  // Parked: the map turned to a right angle (15 Dec 2026, the user: "near home the map is all blurred, artifacts"). The
  // turn reads the nearest pixel — at a few degrees off an axis (a city's grid against north) every straight edge
  // steps every few dozen pixels, roads and houses shimmer into a staircase; moving, nobody sees it, standing, everyone
  // does. At 0/90/180/270° each picture pixel is one screen pixel: crisp. The arrow shows the street's real heading
  const bool parked = nv_mode == NV_DRIVE && nv_arrived && look != LK_NFS;  // (NFS: the arrow up always, the map as it faces)
  const float want_h = parked ? roundf(hd / (PI_F / 2)) * (PI_F / 2) : hd;
  const float dh = wrap(want_h - cam_h);
  cam_h = wrap(cam_h + (view == 2 ? dh : dh * (dt * 5 < 1 ? dt * 5 : 1)));
  const bool square = parked && fabsf(wrap(want_h - cam_h)) < 0.002f;
  if (square) cam_h = wrap(want_h);
  // The screen's zoom is the picture's, exactly: one picture pixel to one screen pixel (a zoom with the speed read the
  // picture at 0.8–1.25 a step — a fine grid crawling over the roads)
  const float zt = opt_zoom;
  static float mid_mx = 0, mid_my = 0;  // (the last frame's: the screen's middle from the rider, px)
  static float zv = 0;  // (its pace, of the zoom's logarithm: the same look near and far)
  float nz = zt;
  if (cam_z != zt) {  // (a spring without a swing, there in ~0.5 s; a tap on the way bends it, no stop. Was 1.7 s)
    const float x = logf(cam_z / zt), u = (zv + 16 * x) * dt, e = expf(-16 * dt);
    const float nx = (x + u) * e;
    zv = (zv - 16 * u) * e;
    if (fabsf(nx) < 0.002f && fabsf(zv) < 0.1f) zv = 0;
    else nz = zt * expf(nx);
  }
  // (out, and nothing drawn reaches that far yet — the far ring itself being drawn: the camera waits for it where it is)
  if (nz >= cam_z || !cv_ok || ov_ok || (!GM_ASIDE && zt < GM_ZOOMS[0]) || zoom_held(nz, px, py, mid_mx, mid_my)) cam_z = nz;
  else zv = 0;
  {  // the layer's alpha on the map itself (the turn fades by fade_k: the HUD's rows, now every row as the screen fades)
    const float fa = gm_a < 0 ? 0 : gm_a > 1 ? 1 : gm_a;
    if (fa != fa_was) {
      fa_was = fa;
      const int k = (int)(fa * 256 + 0.5f);
      for (int y = 0; y < HALO_H; y++) fade_k[y] = (uint16_t)((fade_b[y] * k + 128) >> 8);
      halo_damage_all();
    }
  }
  Ctx &F0 = ctx_frame;
  C = &ctx_frame;
  if (ps_caps) F0.caps = ps_caps, F0.cap_b = ps_cb, ps_caps = nullptr;  // (back to the PSRAM lists for building)
  F0.v_px = px, F0.v_py = py, F0.v_z = cam_z * gm_vs, v_s = s, v_h = view == 2 || parked ? hd : cam_h;
  if (spin != 0) spin_a = wrap(spin_a + spin);
  v_rot = -(cam_h + PI_F / 2) + spin_a, F0.v_cr = cosf(v_rot), F0.v_sr = sinf(v_rot);
  F0.v_cary = CY + gm_vy + (LD.car_y - CY) * gm_vs, F0.v_ox = CX + (LD.car_x - CX) * gm_vs;
  if (look == LK_TILT) F0.v_z = cam_z, F0.v_cary = tl_cary, F0.v_ox = tilt_cx;  // (its rows' tables are for this very place)
  if (square) {  // (exactly: cosf(π/2) is 4e-8, not 0 — the turn's 16.16 steps must be whole)
    const int q = ((int)roundf(v_rot / (PI_F / 2)) % 4 + 4) % 4;
    F0.v_cr = q == 0 ? 1 : q == 2 ? -1 : 0, F0.v_sr = q == 1 ? 1 : q == 3 ? -1 : 0;
  }
  // the HUD's words
  put_int(s_speed, (int)(v * 3.6f + 0.5f));
  v_man = -1;
  for (int k = 0; k < rt.nman; k++)
    if (rt.man[k].s > s + 3) { v_man = k; break; }
  if (roam) v_man = -1;  // (a free ride: no turn to tell)
  if (v_man >= 0) fmt_dist(s_dist, rt.man[v_man].s - s);
#if GM_TILES
  if (tl_on) {  // (the street under him: asked of the tiles twice a second)
    static uint32_t at = 0;
    static uint16_t nm = 0;
    if (halo_ms() - at > 450) {
      const uint16_t k = tl_street(px, py, px + cosf(hd) * 10, py + sinf(hd) * 10);
      if (k != 0xFFFF) nm = k, at = halo_ms();
    }
    put_str(s_street, sizeof s_street, tl_name(nm));
  } else
#endif
    put_str(s_street, sizeof s_street, map_names[map_edges[rt.e[ridx(s)]].name]);
  if (v_man >= 0) fmt_split(s_dnum, s_dunit, rt.man[v_man].s - s);
  if (look == LK_WIDE || look == LK_TILT) {
    static char sg_was[48];
    static uint8_t sg_look = 255;
    if (sign_new || sg_look != look || strcmp(sg_was, s_street)) {  // the sign: the street, cut to the look's width
      const HaloFont &sf = pt[GMP_STREET].f1 ? *pt[GMP_STREET].f1 : gm_t22;  // (its letters at its size, or scaled)
      const float sk = pt[GMP_STREET].f1 ? 1 : pt[GMP_STREET].k;
      sign_new = false, sg_look = look, snprintf(sg_was, sizeof sg_was, "%s", s_street), snprintf(s_sign, sizeof s_sign, "%s", s_street);
      int n = strlen(s_sign);
      const float room = LD.sign_w - 28 * pt[GMP_STREET].k;
      while (n > 1 && halo_text_width(sf, s_sign) * sk > room) {
        while (n > 1 && (s_sign[n - 1] & 0xC0) == 0x80) n--;  // (a whole letter)
        n--;
        while (n > 1 && s_sign[n - 1] == ' ') n--;
        snprintf(s_sign + n, sizeof s_sign - n, "\xE2\x80\xA6");
      }
      sign_w = s_sign[0] ? (int)(halo_text_width(sf, s_sign) * sk + 28 * pt[GMP_STREET].k + 0.5f) : 0;
    }
  }
  mk_k = 1;
  {  // marks
    float x, y;
    rat(rt.len, x, y), to_screen(x, y, dest_sx, dest_sy);
    dest_vis = pt[GMP_END].on && !roam && !rt.home && dest_sx > -20 && dest_sx < HALO_W + 20 && dest_sy > -20 && dest_sy < HALO_H + 20;
    if (look == LK_TILT) dest_vis = pt[GMP_END].on && !roam && !rt.home && tilt_pt(dest_sx, dest_sy, dest_sx, dest_sy, mk_k) && dest_sy > tl_y0 + 30;
#ifdef __EMSCRIPTEN__
    if (pt_sel == GMP_END && !dest_vis && pt[GMP_END].on) dest_vis = true, dest_sx = LD.car_x, dest_sy = LD.car_y - (look == LK_TILT ? 70 : 100), mk_k = 1;
#endif
#ifdef MAP_HOME_X
    to_screen(GM_HOME_WX, GM_HOME_WY, home_sx, home_sy);
    if (look != LK_ROAD) {  // (Road: road_frame, below) off the map's part of the screen — held on its edge, on the line
      // from the rider to home
      // Its room: the glass's circle and the look's straight sides, each 24 px in — exact numbers, not the rows'
      // tables (19 Dec 2026, the user: "on the edge it moves as if on a square grid, not along the circle — it must
      // glide along the arc": the search went in 3 px steps over whole rows — steps of several pixels where the
      // circle is steep). The room is convex and the rider is inside it: the way out along the line is the nearest
      // of the sides' crossings — one sqrt a frame, no loop
      {
        const LookDef &D = LD;
        const float ax = F0.v_ox, ay = F0.v_cary, dx = home_sx - ax, dy = home_sy - ay;
        const float HM = pt[GMP_HOME].v >= 0 ? pt[GMP_HOME].v : 24, rr = CX - HM;  // (the studio's part Home mark: Edge)
        float t = 1;  // (the line's part from the rider, 0..1: 1 — home itself)
        auto side = [&](float p, float dp, float lim, bool above) {  // p + t·dp ≥ lim (above) or ≤ lim
          if (above ? p + dp < lim : p + dp > lim) {
            const float k = dp != 0 ? (lim - p) / dp : 0;
            if (k < t) t = k;
          }
        };
        if (D.x0 > 0) side(ax, dx, D.x0 + HM, true);
        if (D.y0 > 0) side(ay, dy, D.y0 + HM, true);
        if (D.y1 < HALO_H) side(ay, dy, D.y1 - HM, false);
#if GM_RECT
        (void)rr;
        if (D.x0 <= 0) side(ax, dx, HM, true);
        if (D.y0 <= 0) side(ay, dy, HM, true);
        if (D.y1 >= HALO_H) side(ay, dy, HALO_H - HM, false);
        side(ax, dx, HALO_W - HM, false);
#else
        const float hx = home_sx - CX, hy = home_sy - CY;
        if (hx * hx + hy * hy > rr * rr) {  // |a + t·d − c| = rr, the root ahead
          const float fx = ax - CX, fy = ay - CY, qa = dx * dx + dy * dy, qb = fx * dx + fy * dy, qc = fx * fx + fy * fy - rr * rr;
          const float disc = qb * qb - qa * qc;
          const float k = qa > 1e-6f && disc > 0 ? (-qb + sqrtf(disc)) / qa : 0;
          if (k < t) t = k;
        }
#endif
        if (t < 0) t = 0;
        if (t < 1) home_sx = ax + dx * t, home_sy = ay + dy * t;
      }
      const float hx = GM_HOME_WX - px, hy = GM_HOME_WY - py, hm = sqrtf(hx * hx + hy * hy);
      fmt_dist(s_hdist, hm);
    }
    home_vis = home_on && pt[GMP_HOME].on && look != LK_NFS && look != LK_TILT;  // (NFS, Tilt: no marks but the route's end; off — the shade's button Home)
#endif
  }
  if (look == LK_ROAD) {
    float hm = 0;
#ifdef MAP_HOME_X
    const float hx = GM_HOME_WX - px, hy = GM_HOME_WY - py;
    hm = sqrtf(hx * hx + hy * hy);
#endif
    road_frame(s, dt, hm, home_vis);
  }
  {  // (the rider's arrow over home's mark: 22 Dec 2026, the user's word)
    const PartV &pc = pt[GMP_CAR];
    const float dx = F0.v_ox + pc.dx - home_sx, dy = F0.v_cary + pc.dy - home_sy, q = 30 * pc.k + 26 * pt[GMP_HOME].k;
    car_top = home_vis && pc.on && gm_a >= 0.999f && dx * dx + dy * dy < q * q;
  }
  // The pictures: a ring a zoom, each following a point on the route ahead of where the screen's middle is at its zoom
  // (the rider is off the middle in most looks: the middle's place in the world is each zoom's own) — where the car
  // will be in ~10 s, at most GM_AHEAD px off. The frame reads the ring nearest to the camera's zoom that holds the
  // whole circle: at rest the wanted one, 1 : 1; while the zoom is on its way — the next one as soon as it covers
  const float want = opt_zoom;
  int wi = 0;
  for (int i = 1; i < GM_NR; i++)
    if (fabsf(GM_RZ[i] - want) < fabsf(GM_RZ[wi] - want)) wi = i;
  front = &pic_r[wi];
  // (the world under the screen's middle: to_screen turned round)
  const float mx = F0.v_cr * (CX - F0.v_ox) + F0.v_sr * (CY - F0.v_cary), my = -F0.v_sr * (CX - F0.v_ox) + F0.v_cr * (CY - F0.v_cary);
  mid_mx = mx, mid_my = my;
  const float wcx = F0.v_px + mx / F0.v_z, wcy = F0.v_py + my / F0.v_z;
  // (the wanted one's aim every frame; the others' in turn, one a frame of four — theirs may be 0.1 s old)
  static float aim_x[GM_NR], aim_y[GM_NR], mid_x[GM_NR], mid_y[GM_NR], q_x[GM_NR], q_y[GM_NR];
  static uint32_t aim_n = 0;
  aim_n++;
  for (int i = 0; i < GM_NR; i++) {
#if GM_TILES
    if (cv_ok && rg_ok[i] && i != wi && (aim_n & 3) != (uint32_t)i && !tl_moved) continue;
#else
    if (cv_ok && rg_ok[i] && i != wi && (aim_n & 3) != (uint32_t)i) continue;
#endif
    const float z = GM_RZ[i], wz = z * gm_vs, vpx = v * opt_speed * z;
    const float ahead = (vpx * 10 < GM_AHEAD ? vpx * 10 : GM_AHEAD) / z;
    const float twx = F0.v_px + mx / wz, twy = F0.v_py + my / wz;
    float ncx = twx + cosf(hd) * ahead, ncy = twy + sinf(hd) * ahead;
    if (view != 2) {
      const float sa = s + ahead + (F0.v_cary - CY) / wz;  // (the rider below the middle: the middle is that much ahead)
      rat(sa < rt.len ? sa : rt.len, ncx, ncy);
      const float dx = ncx - twx, dy = ncy - twy, d = sqrtf(dx * dx + dy * dy);
      if (d > ahead) ncx = twx + dx * ahead / d, ncy = twy + dy * ahead / d;
    }
    // (a quick picture's middle: where the ride takes the screen's middle by the time it is drawn — as long as the last one)
    const float qt = (st_last < 600 ? 600 : st_last > 1800 ? 1800 : st_last) * 0.001f;
    const float qlead = (vpx * qt < 80 ? vpx * qt : 80) / z;
    float qx = twx + cosf(hd) * qlead, qy = twy + sinf(hd) * qlead;
    if (view != 2 && !parked) {  // along the route, the map turned as it will be there: a corner swings the middle
      // round the rider — up to ~180 px aside of a straight guess
      const float sq = s + qlead < rt.len ? s + qlead : rt.len, rq = -(rhead(sq) + PI_F / 2), cq = cosf(rq), sn = sinf(rq);
      rat(sq, qx, qy);
      qx += (cq * (CX - F0.v_ox) + sn * (CY - F0.v_cary)) / wz, qy += (-sn * (CX - F0.v_ox) + cq * (CY - F0.v_cary)) / wz;
    }
    aim_x[i] = ncx, aim_y[i] = ncy, mid_x[i] = twx, mid_y[i] = twy, q_x[i] = qx, q_y[i] = qy;
  }
#if GM_TILES
  tl_moved = false;
#endif
  if (!cv_ok) {  // the first one: the wanted zoom's, at once; the others and the overview in the background
    for (int i = 0; i < GM_NR; i++) rg_ok[i] = false;
    ov_ok = false;
    // (a zoom on its way and Tilt read more than the circle at 1 : 1 — the open shade, the map behind it a little smaller, still fits; the first picture after a start — whole, as it was)
    const bool quick = cv_had && look != LK_TILT && fabsf(cam_z - GM_RZ[wi]) < 0.02f * GM_RZ[wi] && GM_R * GM_RZ[wi] <= GM_QR * F0.v_z;
    cv_had = true;
    canvas_now(&pic_r[wi], aim_x[wi], aim_y[wi], GM_RZ[wi], quick, mid_x[wi], mid_y[wi]);
  }
#if GM_ASIDE
  if (aside && cv_ok) {
    if (rg_ok[wi]) pic_target(&pic_r[wi], aim_x[wi], aim_y[wi]);  // (the old one goes on growing ahead)
    static int nx_st = 0, nx_fu = 0, nx_fv = 0;  // (the far ring's turn; its box)
    static float nx_fx = 0, nx_fy = 0;
    if (!nx_on || nx_key != key || nx_i != wi) {
      canvas_stop(), jb_state = 0;
      if (nx_key != key || nx_i != wi || !nx_pal) nx_try = 0;
      nx_on = true, nx_ready = false, nx_pal = true, nx_key = key, nx_i = wi;
      pic_theme(theme_of(theme_want, lk == LK_TILT), lk == LK_TILT);
      // (its middle: where the ride takes that look's by the time it is drawn, the map turned as it will be there)
      const uint32_t nx_ms = 900;
      const float z = GM_RZ[wi], lead = v * opt_speed * nx_ms * 0.001f;
      float cr = F0.v_cr, sr = F0.v_sr, x = px + cosf(hd) * lead, y = py + sinf(hd) * lead, ax, ay;
      if (view != 2 && !parked) {
        const float sq = s + lead < rt.len ? s + lead : rt.len, rq = -(rhead(sq) + PI_F / 2);
        cr = cosf(rq), sr = sinf(rq), rat(sq, x, y);
      }
      const float rx = x, ry = y;
      const auto side = [](float h) { const int n = ((int)h + 2 * 72 + 31) & ~31; return n > GM_CVS ? GM_CVS : n; };
      if (lk == LK_TILT) {
        // (the far ring too — unless it is what the screen shows now: the far rows out of the near one ran at 26 frames)
        nx_far = ring_of(0);
        if (nx_far == wi || (gm_a > 0 && (look == LK_TILT || shown == &pic_r[nx_far]))) nx_far = -1;
        float u0, u1, v0, v1;
        if (nx_far >= 0) {
          tilt_box(GM_RZ[nx_far], 0, cr, sr, u0, u1, v0, v1);
          nx_fu = side(u1 - u0), nx_fv = side(v1 - v0), nx_fx = rx + (u0 + u1) / 2 / GM_RZ[nx_far], nx_fy = ry + (v0 + v1) / 2 / GM_RZ[nx_far];
        }
        tilt_box(z, nx_far >= 0 ? GM_RZ[nx_far] : 0, cr, sr, u0, u1, v0, v1);
        jb_qu = side(u1 - u0), jb_qv = side(v1 - v0), ax = (u0 + u1) / 2, ay = (v0 + v1) / 2;
      } else {
        float hu, hv;
        screen_box(cr, sr, hu, hv);
        look_mid(lk, cr, sr, ax, ay), nx_far = -1;
        jb_qu = side(2 * hu), jb_qv = side(2 * hv);
      }
      x += ax / z, y += ay / z;
      nx_st = 0, jb_easy = false;
      canvas_start(&pic_nx, x, y, z, true, x, y);
      jb_qu = jb_qv = 0, tor_run = true, job_go();
    } else if (jb_state == 2) {
      jb_state = 0, jb_next = -1;
      if (nx_far >= 0 && !nx_st) {
        nx_st = 1, rg_ok[nx_far] = false;
        jb_qu = nx_fu, jb_qv = nx_fv;
        canvas_start(&pic_r[nx_far], nx_fx, nx_fy, GM_RZ[nx_far], true, nx_fx, nx_fy);
        jb_qu = jb_qv = 0, job_go();
      } else nx_ready = true;
    }
  } else {
#endif
  if (jb_state == 2) canvas_take();
  if (!rg_ok[wi] && jb_state == 1 && jb_pic != front) canvas_stop();  // (another ring's picture: the wanted one goes first)
  {
    int need = -1;
    bool moved = false;
    int far = 0;
    for (int i = 1; i < GM_NR; i++)
      if (GM_RZ[i] < GM_RZ[far]) far = i;
    for (int n = 0; n < GM_NR; n++) {  // (the wanted one first, then the farthest)
      const int i = n == 0 ? wi : far == wi ? (wi >= n ? n - 1 : n) : n == 1 ? far : GM_NR - wi - far;
      Pic &R = pic_r[i];
      if (rg_ok[i]) {
        const int ou = R.tu0, ov = R.tv0;
        pic_target(&R, aim_x[i], aim_y[i]);
        moved |= R.tu0 != ou || R.tv0 != ov;
        const int au = R.tu0 > R.vu0 ? R.tu0 : R.vu0, bu = R.tu0 + GM_CVS < R.vu1 ? R.tu0 + GM_CVS : R.vu1;
        const int av = R.tv0 > R.vv0 ? R.tv0 : R.vv0, bv = R.tv0 + GM_CVS < R.vv1 ? R.tv0 + GM_CVS : R.vv1;
        // (half of what it holds: a quick picture is GM_QK a side till its strips grow it)
        const int hu = (R.vu1 - R.vu0) / 2 < GM_CVS / 2 ? (R.vu1 - R.vu0) / 2 : GM_CVS / 2;
        const int hv = (R.vv1 - R.vv0) / 2 < GM_CVS / 2 ? (R.vv1 - R.vv0) / 2 : GM_CVS / 2;
        if (bu - au >= hu && bv - av >= hv) continue;  // (else a jump: anew — the ring's strips would take long)
      }
      if (need < 0) need = i;
    }
    if (jb_state != 0) {  // (a whole picture is being drawn: the front's urgent strips go on between its pieces)
      if (moved) job_go();
    } else if (need >= 0) {  // a ring anew: what the circle needs first, its strips grow the rest
      canvas_stop();
      rg_ok[need] = false;
      canvas_start(&pic_r[need], aim_x[need], aim_y[need], GM_RZ[need], true, q_x[need], q_y[need]);
      tor_run = true, job_go();
    } else if (!ov_ok && !tl_on) {  // (the tiles: no overview — its memory is theirs)
      canvas_stop();
      canvas_start(&pic_ov, 0, 0, GM_OVS / (2.0f * MAP_HALF * INV_U), false);
      tor_run = true, job_go();
    } else if (moved || !tor_run) tor_run = true, job_go();
  }
#if GM_ASIDE
  }
#endif
  // What the frame reads: each ring's V as it is now (the job only ever changes one number of it at a time), the one
  // picked, then counted
  int pick = -1, pu0 = 0, pu1 = 0, pv0 = 0, pv1 = 0;
  float pcost = 1e9f, t_front = 1e9f;
#if GM_ASIDE
  int near = -1, nu0 = 0, nu1 = 0, nv0 = 0, nv1 = 0;  // (none holds the screen: the one that lacks least)
  float nsl = -1e9f;
#endif
  for (int i = 0; i < GM_NR; i++) {
    const Pic &P = pic_r[i];
    if (!rg_ok[i]) { rg_urgent[i] = false; continue; }
    const int u0 = P.vu0, u1 = P.vu1, v0 = P.vv0, v1 = P.vv1;
    const float k = P.z / (F0.v_z > 0.1f ? F0.v_z : 0.1f), rad = GM_R * k;  // the circle's radius in this picture
    const float cu = P.z * (wcx - P.ox), cvv = P.z * (wcy - P.oy);
#if GM_ASIDE
    float hu, hv;
    screen_box(F0.v_cr, F0.v_sr, hu, hv);
    hu *= k, hv *= k, (void)rad;
    const float sl = fminf(fminf(cu - hu - u0, u1 - hu - cu), fminf(cvv - hv - v0, v1 - hv - cvv));
#else
    const float sl = fminf(fminf(cu - rad - u0, u1 - rad - cu), fminf(cvv - rad - v0, v1 - rad - cvv));
#endif
    const float cost = k > 1 ? k : 1 / k;
#if GM_ASIDE
    if (sl / k > nsl && u1 > u0) nsl = sl / k, near = i, nu0 = u0, nu1 = u1, nv0 = v0, nv1 = v1;
#endif
    if (sl >= 0 && cost < pcost) pcost = cost, pick = i, pu0 = u0, pu1 = u1, pv0 = v0, pv1 = v1;
    {  // its edge: as the screen will stand at its own zoom — near (a strip at once) or over 3 s away (the job rests)
      const float ru = P.z * (mid_x[i] - P.ox), rv = P.z * (mid_y[i] - P.oy), vpx = v * opt_speed * P.z;
      const float sr = fminf(fminf(ru - GM_R - u0, u1 - GM_R - ru), fminf(rv - GM_R - v0, v1 - GM_R - rv));
      const float dx = cosf(hd), dy = sinf(hd);
      float ahead_px = 1e9f;
      if (dx > 0.01f) ahead_px = fminf(ahead_px, (u1 - GM_R - ru) / dx);
      if (dx < -0.01f) ahead_px = fminf(ahead_px, (ru - GM_R - u0) / -dx);
      if (dy > 0.01f) ahead_px = fminf(ahead_px, (v1 - GM_R - rv) / dy);
      if (dy < -0.01f) ahead_px = fminf(ahead_px, (rv - GM_R - v0) / -dy);
      const float t_edge = vpx > 1 ? ahead_px / vpx : 1e9f;
      rg_urgent[i] = sr < 100 || t_edge < 2;
      if (i == wi) t_front = t_edge;
    }
  }
  const bool lack = pick < 0;
#if GM_ASIDE
  if (lack && !ov_ok && near >= 0 && look != LK_TILT) pick = near, pu0 = nu0, pu1 = nu1, pv0 = nv0, pv1 = nv1;  // (its edge short for a moment, not the whole screen empty)
#endif
  if (pick >= 0) {
    shown = &pic_r[pick];
    fv_u0 = pu0, fv_u1 = pu1, fv_v0 = pv0, fv_v1 = pv1;
    static int tb_u0 = -1, tb_u1 = -1, tb_v0 = -1, tb_v1 = -1;
    if (pu0 != tb_u0 || pu1 != tb_u1) {  // the turn's tables: the cells of what V holds (the same for every ring)
      tb_u0 = pu0, tb_u1 = pu1;
      int m = pu0 % GM_CVS;
      for (int g = pu0; g < pu1; g++) {
        fr_co[g & (GM_RING - 1)] = cv_coff[m];
        if (++m == GM_CVS) m = 0;
      }
    }
    if (pv0 != tb_v0 || pv1 != tb_v1) {
      tb_v0 = pv0, tb_v1 = pv1;
      int m = pv0 % GM_CVS;
      for (int g = pv0; g < pv1; g++) {
        fr_ro[g & (GM_RING - 1)] = cv_roff[m];
        if (++m == GM_CVS) m = 0;
      }
    }
  } else if (ov_ok) {  // (no ring holds the circle — a jump, a theme: the overview meanwhile)
    shown = &pic_ov;
    fv_u0 = fv_v0 = 0, fv_u1 = fv_v1 = GM_OVS;
  } else shown = front, fv_u0 = fv_u1 = fv_v0 = fv_v1 = 0;  // (nothing yet: the ground's colour)
  if (look == LK_TILT) {  // Tilt: every picture there is, by zoom — each row takes its own (blit_tilt)
    if (!t2_ro[0])
      for (int i = 0; i < GM_NR; i++) t2_ro[i] = ps<uint32_t>(GM_RING), t2_co[i] = ps<uint16_t>(GM_RING);  // (in internal RAM the turn was no faster: 7.1–7.5 against 7.3–7.7 ms a core)
    int ns = 0;
    if (ov_ok) tl_src[ns++] = {pic_ov.px, ov_roff, ov_coff, pic_ov.z, pic_ov.ox, pic_ov.oy, 0, GM_OVS, 0, GM_OVS, false, 0, 0, 0};
    static int q_u0[GM_NR], q_u1[GM_NR], q_v0[GM_NR], q_v1[GM_NR];
    uint8_t ord[GM_NR] = {0, 1, 2};  // (the coarser first, whichever ring holds it)
    for (int a = 1; a < GM_NR; a++)
      for (int b = a; b > 0 && GM_RZ[ord[b]] < GM_RZ[ord[b - 1]]; b--) { const uint8_t q = ord[b]; ord[b] = ord[b - 1], ord[b - 1] = q; }
    for (int n = 0; n < GM_NR; n++) {
      const int i = ord[n];
      const Pic &P = pic_r[i];
      if (!rg_ok[i] || !t2_ro[i] || !t2_co[i]) continue;
      const int u0 = i == pick ? pu0 : (int)P.vu0, u1 = i == pick ? pu1 : (int)P.vu1, v0 = i == pick ? pv0 : (int)P.vv0, v1 = i == pick ? pv1 : (int)P.vv1;
      if (u1 <= u0 || v1 <= v0) continue;
      if (u0 != q_u0[i] || u1 != q_u1[i]) {
        q_u0[i] = u0, q_u1[i] = u1;
        int m = u0 % GM_CVS;
        for (int g = u0; g < u1; g++) {
          t2_co[i][g & (GM_RING - 1)] = cv_coff[m];
          if (++m == GM_CVS) m = 0;
        }
      }
      if (v0 != q_v0[i] || v1 != q_v1[i]) {
        q_v0[i] = v0, q_v1[i] = v1;
        int m = v0 % GM_CVS;
        for (int g = v0; g < v1; g++) {
          t2_ro[i][g & (GM_RING - 1)] = cv_roff[m];
          if (++m == GM_CVS) m = 0;
        }
      }
      const int u_0 = u1 > 30000 ? u0 & ~(GM_RING - 1) : 0, v_0 = v1 > 30000 ? v0 & ~(GM_RING - 1) : 0;  // (as blit_big's)
      tl_src[ns++] = {P.px, i == pick ? fr_ro : t2_ro[i], i == pick ? fr_co : t2_co[i], P.z, P.ox + u_0 / P.z, P.oy + v_0 / P.z,
                      u0 - u_0, u1 - u_0, v0 - v_0, v1 - v_0, true, (uint8_t)(1 + i), u_0, v_0};
    }
    tl_nsrc = ns;
  }
  __sync_synchronize();
  fv_seq = fv_seq + 1;
  jb_pace = opt_pace && pick == wi && t_front > 3;
#if GM_ASIDE
  jb_easy = !aside && jb_pace && jb_pic != front && (look != LK_TILT || (jb_pic != &pic_r[ring_of(0)] && rg_ok[ring_of(0)]));
#endif
  st_soft += pick >= 0 && pcost > 1.02f;
  st_frames++, st_ovf += shown == &pic_ov;
  {
    const uint32_t ms = (uint32_t)(dt * 1000 + 0.5f);
    fr_most = ms > fr_most ? ms : fr_most;
    if (lack && !ov_ok && !(GM_ASIDE && look == LK_TILT && tl_nsrc)) zm_all += ms, zm_none += ms, zm_run += ms, zm_most = zm_run > zm_most ? zm_run : zm_most, zm_worst = zm_run > zm_worst ? zm_run : zm_worst;
    else zm_run = 0;
    if (pick == wi && cam_z == zt) zm_soft = 0;
    else zm_soft += ms, zm_sharp = zm_soft > zm_sharp ? zm_soft : zm_sharp;
  }
  {  // (measure: frames shown twice, by turning / the angle / the job)
    static float last_rot = 0;
    const float w = dt > 0 ? fabsf(wrap(v_rot - last_rot)) / dt : 0;
    last_rot = v_rot;
    float a = fmodf(fabsf(v_rot), PI_F / 2);
    a = a > PI_F / 4 ? PI_F / 2 - a : a;  // 0 — the map axis-aligned, π/4 — diagonal
    static uint32_t last_pc = 0;
    const int turn = w > 0.15f, ang = a < 0.13f ? 0 : a < 0.4f ? 1 : 2, job = jb_pieces != last_pc;
    last_pc = jb_pieces;
    const int miss = dt > 0.025f ? (int)(dt / 0.0169f + 0.5f) - 1 : 0;
    ms_n[turn][ang][job]++, ms_miss[turn][ang][job] += miss;
    if (rb.st) ride_count(turn);
  }
#ifdef __EMSCRIPTEN__
  if (jb_cancel && jb_state == 1) jb_cancel = false, jb_state = 0;
  {  // (the page: the job here, ~8 ms a frame)
    C = &ctx_job;
    const uint32_t t0 = millis();
    while (millis() - t0 < 8) {
      if (jb_state == 1) {
        if (job_step()) jb_state = 2;
      } else if (jb_state != 0 || !tor_run || tor_step(false) != 1) break;
    }
    C = &ctx_frame;
  }
#endif
  fc1 = GM_CC0(), fr_cyc[1] += fc1 - fc0, fc0 = fc1;
  F0.ncap = F0.nedge = 0, F0.over_cap = false;
  build_live();
  build_finish();
  fr_caps += F0.ncap;
  if (icaps && icb && icbox && F0.ncap <= GM_ICAP && F0.cap_at[GM_NB] <= GM_ICB) {
    memcpy(icaps, F0.caps, F0.ncap * sizeof(Cap)), memcpy(icb, F0.cap_b, F0.cap_at[GM_NB] * sizeof(uint16_t));
    ps_caps = F0.caps, ps_cb = F0.cap_b, F0.caps = icaps, F0.cap_b = icb;
    for (int i = 0; i < F0.ncap; i++) {
      const Cap &c = icaps[i];
      const float r = (c.rg > c.rc ? c.rg : c.rc) + 1;
      const auto q = [](float v) { return (int16_t)(v < -2000 ? -2000 : v > 2000 ? 2000 : v); };
      icbox[i] = {q((c.ax < c.bx ? c.ax : c.bx) - r - 1), q((c.ax > c.bx ? c.ax : c.bx) + r), q((c.ay < c.by ? c.ay : c.by) - r - 1), q((c.ay > c.by ? c.ay : c.by) + r)};
    }
  } else fr_ps++;
  fr_cyc[2] += GM_CC0() - fc0;
}

// one band (both cores, each its half of the columns)
#ifndef __EMSCRIPTEN__
#define GM_CC() esp_cpu_get_cycle_count()
#else
#define GM_CC() 0u
#endif
// A look's panel: the circle's part that is not the map, plain; its edge to the map — a line
static inline uint16_t dim_px(uint32_t rgb, float A) {
  const int k = (int)(A * 256);
  const uint32_t r = ((rgb >> 16) & 255) * k >> 8, g = ((rgb >> 8) & 255) * k >> 8, b = (rgb & 255) * k >> 8;
  return HALO_PX(rgb565(r << 16 | g << 8 | b));
}
static void GM_HOT __attribute__((optimize("O2"))) panel_band(int ya, int yb, float A) {
  const LookDef &D = LD;
  if (D.x0 <= 0 && D.y0 <= 0 && D.y1 >= HALO_H) return;
  const bool tl = look == LK_TILT;  // (Tilt: plain black above the map — what its far end fades into; no line, no dots)
  const uint16_t pp = tl ? 0 : dim_px(part_col(GMP_PANEL, 0, C_PANEL), A), lp = dim_px(part_col(GMP_PANEL, 1, C_LINE), A);  // (the accent at 0.55 over the panel)
  const uint16_t dp = dim_px(C_DOT, A);
  for (int y = ya; y <= yb; y++) {
    const int w = circ_w[y];
    if (w < 0) continue;
    const int cl = hb.x0 > (int)CX - w ? hb.x0 : (int)CX - w, cr = hb.x1 < (int)CX + w ? hb.x1 : (int)CX + w;
    uint16_t *row = gm_row(y);
    const int a = mp_xa[y], b = mp_xb[y];
    const bool hl = !tl && ((D.y1 < HALO_H && (y == D.y1 || y == D.y1 + 1)) || (D.y0 > 0 && (y == D.y0 - 1 || y == D.y0 - 2)));
    if (a > b) {
      const uint16_t c = hl ? lp : pp;
#if GM_RECT
      halo_span(row, cl, cr, c);
#else
      for (uint16_t *o = row + cl, *e = row + cr; o <= e; o++) *o = c;
#endif
    } else {  // (the map's row: the panel to its left with the line, and whatever the circle has to its right)
      const int le = a - 3 < cr ? a - 3 : cr;
#if GM_RECT
      halo_span(row, cl, le, pp);
#else
      for (uint16_t *o = row + cl, *e = row + le; o <= e; o++) *o = pp;
#endif
      for (int x = a - 2 > cl ? a - 2 : cl; x <= cr && x < a; x++) row[x] = lp;
      for (uint16_t *o = row + (b + 1 > cl ? b + 1 : cl), *e = row + cr; o <= e; o++) *o = pp;
    }
    if (theme == TH_ROADSTER && !tl && (y & 15) == 8 && !hl)  // (Roadster: the panel's dotted ground)
      for (int x = (cl & ~15) + 8; x <= cr; x += 16)
        if (x >= cl && (a > b || x < a - 3 || x > b)) row[x] = dp;
  }
}
static void hud_look(int ya, int yb, float A) {
  const LookDef &D = LD;
  auto in = [&](float y0, float y1) { return y1 >= ya && y0 <= yb + 1; };
  const int32_t pbg = A >= 0.999f && !pt_any ? (int32_t)C_PANEL : -1;  // (on the panel: the letters' edges ready, no blending)
  // What is drawn is a part of the look (use): moved with the panel and by itself, sized from its own middle, coloured
  const PartV *q = &PART0;
  int qi = -1;
  float ox = 0, oy = 0;
  auto use = [&](int p) {
    q = &pt[qi = p], ox = q->dx + pt[GMP_PANEL].dx, oy = q->dy + pt[GMP_PANEL].dy;
    return q->on;
  };
  auto col = [&](int i, uint32_t own) { return qi < 0 ? own : part_col(qi, i, own); };
  // base — the part's main line, f0 — its font as drawn (cap — its size: digits stand 0.72 of it over the line);
  // drop — this line lower than the main one; second — the part's second font (a unit)
  auto txt2 = [&](const HaloFont &f0, const char *t, float x, float base, float cap, float drop, bool second, uint32_t c, int align, int32_t bg) {
    const HaloFont *f = second ? q->f2 : q->f1;
    const float s = f ? 1 : q->k;
    if (!f) f = &f0;
    const float b = base + oy + (q->k - 1) * 0.36f * cap + drop * q->k;
    if (qi >= 0) {
      const float w = halo_text_width(*f, t) * s, xl = x + ox - (align == 1 ? w / 2 : align == 2 ? w : 0);
      GM_BOX(qi, xl, b - 0.76f * f0.size * q->k, xl + w, b + 0.06f * f0.size * q->k), (void)xl;
    }
    if (in(b - f->ascent * s - 2, b + (f->line - f->ascent) * s + 2)) halo_text(*f, t, x + ox, b - f->ascent * s, c, A, align, s, 0, bg);
  };
  auto txt = [&](const HaloFont &f, const char *t, float x, float base, uint32_t c, int align, int32_t bg) { txt2(f, t, x, base, f.size, 0, false, c, align, bg); };
  auto ico = [&](const HaloMask &m, float cx, float cy, float k, uint32_t c) {
    k *= q->k, cx += ox, cy += oy;
    if (qi >= 0) GM_BOX(qi, cx - m.w * k / 2, cy - m.h * k / 2, cx + m.w * k / 2, cy + m.h * k / 2);
    if (in(cy - m.h * k / 2 - 2, cy + m.h * k / 2 + 2)) halo_mask(m, cx - m.w * k / 2, cy - m.h * k / 2, c, A, k);
  };
  const bool man = v_man >= 0;
  const HaloMask *tic = man ? turn_icon(rt.man[v_man]) : nullptr;
  // The turn's icon by its height on the glass: the arrows and the flag are drawn in different sizes
  auto turn = [&](float cx, float cy, int h, uint32_t c) { ico(*tic, cx, cy, h * (1.0f / 84), c); };  // (h: the icon's cell; the arrow fills about two thirds of it)
  // The parts most looks have, each at its place (grown past the small house's size — the big one brought down to it)
  auto home_i = [&](float x, float y, float k) {
    if (!use(GMP_HICON)) return;
    if (k * q->k > 1.001f) ico(gm_ic_homeb, x, y, k * gm_ic_home.w / gm_ic_homeb.w, col(0, C_HOME));
    else ico(gm_ic_home, x, y, k, col(0, C_HOME));
  };
  auto home_d = [&](float x, float base, int align) { if (use(GMP_HDIST)) txt(gm_n26, s_hdist, x, base, col(0, C_HOME), align, pbg); };
  auto speed = [&](const HaloFont &f, float x, float base) { if (use(GMP_SPEED)) txt(f, s_speed, x, base, col(0, C_INK), 1, pbg); };
  auto kmh = [&](float x, float base) { if (use(GMP_KMH)) txt(gm_t15, "km/h", x, base, col(0, C_DIM), 1, pbg); };
  auto turn_i = [&](float x, float y, int h, uint32_t own) { if (man && use(GMP_TURN)) turn(x, y, h, col(0, own)); };
  auto turn_d = [&](float x, float base, int align) { if (man && use(GMP_DIST)) txt(gm_n26, s_dist, x, base, col(0, C_INK), align, pbg); };
  switch (look) {
    case LK_TILT: {  // the turn's arrow on the left, the metres to it and the street in the middle (no speed: the user)
      const int32_t kbg = A >= 0.999f && !pt_any ? 0 : -1;  // (on the black above the map)
#if GM_RECT
#define TL_X 560
#define TL_B 104
      turn_i(330, 92, 150, C_INK);
#else
#define TL_X 252
#define TL_B 144
      turn_i(100, 128, 124, C_INK);
#endif
      if (man && use(GMP_DIST)) {
        const HaloFont &fn = q->f1 ? *q->f1 : gm_d56, &fu = q->f2 ? *q->f2 : gm_n26;
        const float wn = halo_text_width(fn, s_dnum) * (q->f1 ? 1 : q->k), wu = halo_text_width(fu, s_dunit) * (q->f2 ? 1 : q->k), gap = 8 * q->k,
                    xl = TL_X - (wn + gap + wu) / 2;
        txt(gm_d56, s_dnum, xl, TL_B, col(0, C_INK), 0, kbg);
        txt2(gm_n26, s_dunit, xl + wn + gap, TL_B, gm_d56.size, 0, true, col(1, C_INK), 0, kbg);
      }
      if (s_sign[0] && use(GMP_STREET)) txt(gm_t22, s_sign, man ? TL_X : CX, man ? TL_B + (GM_RECT ? 46 : 34) : TL_B + 2, col(1, C_DIM), 1, kbg);
      break;
    }
    case LK_WIDE:  // a wide strip: the speed huge
#if GM_RECT
      turn_i(92, 96, 132, C_ROUTE), turn_d(160, 112, 0);
      speed(gm_c132, 168, 372);
      kmh(168, 416);
      home_i(84, 530, 1);
      home_d(120, 544, 0);
      break;
#endif
      turn_i(72, 132, 82, C_ROUTE), turn_d(106, 144, 0);
      speed(gm_c132, 104, 292);
      kmh(104, 318);
      home_i(72, 362, 0.8f);
      home_d(92, 372, 0);
      break;
  }
  const PartV &S = pt[GMP_STREET];
  if (D.sign_w && sign_w && look != LK_TILT && S.on) {  // the street's sign (Tilt: plain letters, above)
    const float sx = D.sign_x + S.dx, sy = D.sign_y + S.dy, hw = sign_w / 2.0f, hh = 18 * (GM_RECT ? 1.45f : 1) * S.k;
    GM_BOX(GMP_STREET, sx - hw, sy - hh, sx + hw, sy + hh);
    if (!in(sy - hh - 1, sy + hh + 1)) return;
    if (theme == TH_ROADSTER) {  // (Roadster: a dark plate in a thin red outline, the street in red)
      halo_rrect(sx - hw, sy - hh, sx + hw, sy + hh, 3, C_ACCENT, A);
      halo_rrect(sx - hw + 1.5f, sy - hh + 1.5f, sx + hw - 1.5f, sy + hh - 1.5f, 1.5f, C_DARK, A);
    } else halo_rrect(sx - hw, sy - hh, sx + hw, sy + hh, hh, part_col(GMP_STREET, 0, C_ACCENT), A);
    const HaloFont &sf = S.f1 ? *S.f1 : gm_t22;
    const float sk = S.f1 ? 1 : S.k;
    halo_text(sf, s_sign, sx, sy - sf.line * sk / 2.0f, part_col(GMP_STREET, 1, C_SIGN_INK), A, 1, sk);
  }
}

// Fallout: an old monitor's lines — every fourth row at three quarters
static void GM_HOT __attribute__((optimize("O2"))) scan_band(int ya, int yb) {
  for (int y = (ya + 3) & ~3; y <= yb; y += 4) {
    const int w = circ_w[y];
    if (w < 0) continue;
    const int cl = hb.x0 > (int)CX - w ? hb.x0 : (int)CX - w, cr = hb.x1 < (int)CX + w ? hb.x1 : (int)CX + w;
    uint16_t *o = gm_row(y) + cl, *e = gm_row(y) + cr;
    const auto one = [](uint16_t *q) {
      const uint16_t p = HALO_PX(*q);
      *q = HALO_PX((uint16_t)(p - ((p >> 2) & 0x39E7)));
    };
    if (o <= e && ((uintptr_t)o & 2)) one(o++);
    const bool sw = HALO_PX(0x0001) != 0x0001;  // (the panel's byte order: known at the build)
    for (; o < e; o += 2) {  // (two at once: one at a time was 1.3 ms a frame on each core)
      uint32_t p = *(uint32_t *)o;
      if (sw) p = (p & 0x00FF00FF) << 8 | (p >> 8 & 0x00FF00FF);
      p -= p >> 2 & 0x39E739E7;
      if (sw) p = (p & 0x00FF00FF) << 8 | (p >> 8 & 0x00FF00FF);
      *(uint32_t *)o = p;
    }
    if (o == e) one(o);
  }
}
static uint64_t pf_cyc[2][9];  // [core][turn, rows, dest+home, N, card, speed, street, -]
#define GM_PF(k) (c1 = GM_CC(), pf_cyc[core][k] += c1 - c0, c0 = c1)  // (measure: cycles per core — the turn, the rows, the HUD; gmap stat)
static void spin_count() {  // (each layout: the frame just drawn, by the angle it stood at)
  static float was = 0;
  static uint64_t c[2];
  const int b = ((int)floorf(was * 36 / PI_F) % 72 + 72) % 72;  // (v_rot: over one turn either way)
  const uint32_t us = (uint32_t)((pf_cyc[0][0] - c[0] + pf_cyc[1][0] - c[1]) / (2 * HALO_CPU_MHZ));
  if (us < 60000) spin_t->sum[b] += us, spin_t->n[b]++, spin_t->most[b] = us > spin_t->most[b] ? us : spin_t->most[b];
  c[0] = pf_cyc[0][0], c[1] = pf_cyc[1][0], was = v_rot;
}
static void draw_band() {
  const int ya = hb.y, yb = hb.y + hb.rows - 1;
  const int core = xPortGetCoreID() & 1;
  uint32_t c0 = GM_CC();
  Ctx *was = C;
  C = &ctx_frame;
  if (!pt[GMP_MAP].on) {  // (the map hidden in the studio: the ground alone)
    for (int y = ya; y <= yb; y++)
      for (int x = hb.x0 > mp_xa[y] ? hb.x0 : mp_xa[y], xe = hb.x1 < mp_xb[y] ? hb.x1 : mp_xb[y]; x <= xe; x++) gm_row(y)[x] = 0;
  } else if (look == LK_TILT) blit_tilt(ya, yb);
  else if (shown->S == GM_OVS) blit_ov(shown, ya, yb);
  else blit_big(shown, ya, yb);
  uint32_t c1 = GM_CC();
  pf_cyc[core][0] += c1 - c0;
  fade_done = true;
  if (C->caps == icaps && opt_live) for (int y = ya; y <= yb; y++) live_row(y);
  else for (int y = ya; y <= yb; y++) draw_row(y);
  fade_done = false;
  C = was;
  c0 = GM_CC(), pf_cyc[core][1] += c0 - c1;
  // The HUD: each part only in the bands it crosses (15 Dec 2026: called in every band — the text's measuring, the
  // card's corners — 2.1–2.5 ms a frame on each core, more than the frame was over its budget)
  const float A = gm_a;
  auto in = [&](float y0, float y1) { return y1 >= ya && y0 <= yb + 1; };
  const PartV &pe = pt[GMP_END];
  PartV ph = pt[GMP_HOME];
  const bool gta = look == LK_ROAD && TH.north;  // (N and home: two discs of one size on one circle)
  if (gta) ph.k *= RD_RIM_R / 19;
  else if (look == LK_ROAD) ph.k *= RD_HOME;
  else if (GM_RECT) ph.k *= RD_HOME;
  if (dest_vis) GM_BOX(GMP_END, dest_sx - 9 * pe.k, dest_sy - 9 * pe.k, dest_sx + 9 * pe.k, dest_sy + 9 * pe.k);
  if (dest_vis && in(dest_sy - 10 * pe.k, dest_sy + 10 * pe.k)) {
    const uint32_t c0 = part_col(GMP_END, 0, C_ROUTE), c1 = part_col(GMP_END, 1, look == LK_ROAD ? C_ROUTE : C_BG1);
    if (theme == TH_ROADSTER) halo_rrect(dest_sx - 9 * pe.k, dest_sy - 9 * pe.k, dest_sx + 9 * pe.k, dest_sy + 9 * pe.k, 2, c0, A), halo_rrect(dest_sx - 5 * pe.k, dest_sy - 5 * pe.k, dest_sx + 5 * pe.k, dest_sy + 5 * pe.k, 1, c1, A);
    else halo_circle(dest_sx, dest_sy, 9 * pe.k * (mk_k < 0.6f ? 0.6f : mk_k), c0, A), halo_circle(dest_sx, dest_sy, 4 * pe.k * (mk_k < 0.6f ? 0.6f : mk_k), c1, A);
  }
  if (home_vis) GM_BOX(GMP_HOME, home_sx - 19 * ph.k, home_sy - 19 * ph.k, home_sx + 19 * ph.k, home_sy + 19 * ph.k);
  const auto home_mark = [&] {
    if (!home_vis || !in(home_sy - 20 * ph.k, home_sy + 20 * ph.k)) return;
    const float hk = ph.k;
    // (bigger than the small house is drawn: the big one brought down to it, or its edges are soft)
    const auto house = [&](float w, uint32_t col) {
      const HaloMask &m = w > gm_ic_home.w ? gm_ic_homeb : gm_ic_home;
      const float q = w / m.w;
      halo_mask(m, home_sx - m.w * q / 2, home_sy - m.h * q / 2, col, A, q);
    };
    {  // (home is orange everywhere — the mark and its distance)
      if (theme == TH_ROADSTER) {  // (Roadster: a dark square in a red outline, the house white-hot)
        halo_rrect(home_sx - 19 * hk, home_sy - 19 * hk, home_sx + 19 * hk, home_sy + 19 * hk, 3, C_ACCENT, A);
        halo_rrect(home_sx - 17.5f * hk, home_sy - 17.5f * hk, home_sx + 17.5f * hk, home_sy + 17.5f * hk, 1.5f, C_DARK, A);
        house(gm_ic_home.w * 0.8f * hk, C_HOME);
      } else if (TH.cut) {  // (Cyberpunk: a square, its two corners cut)
        for (int pass = 0; pass < 2; pass++) {
          const float r = 17 * hk + (pass ? 0 : 3), c = 7.5f * hk + (pass ? 0 : 1.2f);
          const uint16_t cpx = dim_px(pass ? part_col(GMP_HOME, 0, C_HOME) : C_HOMERING, A);
          for (int y = ya; y <= yb; y++) {
            const float t = y + 0.5f - home_sy + r;  // (from its top)
            if (t < 0 || t > 2 * r) continue;
            span(gm_row(y), home_sx - r + (t < c ? c - t : 0), home_sx + r - (t > 2 * r - c ? t - (2 * r - c) : 0), hb.x0, hb.x1, spread(HALO_PX(cpx)), cpx, 32);
          }
        }
        house(gm_ic_home.w * 0.8f * hk, part_col(GMP_HOME, 1, C_HOME_INK));
      } else if (gta) {  // (as N, but pink)
        halo_circle(home_sx, home_sy, 19 * hk, part_col(GMP_HOME, 0, C_HOME), A);
        house(gm_ic_home.w * 1.05f * hk, part_col(GMP_HOME, 1, C_HOME_INK));
      } else {
        halo_circle(home_sx, home_sy, 17 * hk + (theme == TH_NEON ? 2 : 2.5f), C_HOMERING, A), halo_circle(home_sx, home_sy, 17 * hk, part_col(GMP_HOME, 0, C_HOME), A);
        house(gm_ic_home.w * 0.8f * hk, part_col(GMP_HOME, 1, C_HOME_INK));
      }
    }
  };
  const auto north_mark = [&] {  // (GTA: N rolls along the rim over everything, as home does — never away: 22 Dec 2026, the user)
#if GM_RECT
    float nx = CX + 2000 * ctx_frame.v_sr, ny = CY - 2000 * ctx_frame.v_cr;
    rd_edge(nx, ny, RD_RIM_IN);
#else
    const float nx = CX + (CX - RD_RIM_IN) * ctx_frame.v_sr, ny = CY - (CX - RD_RIM_IN) * ctx_frame.v_cr;
#endif
    if (!in(ny - RD_RIM_R - 1, ny + RD_RIM_R + 1)) return;
    const float k = 0.86f, w = halo_text_width(gm_t22, "N") * k;
    halo_circle(nx, ny, RD_RIM_R, 0x0A0A0C, A);
    halo_text(gm_t22, "N", nx - w / 2, ny + 6.7f * (GM_RECT ? 1.4f : 1) - gm_t22.ascent * k, 0xFFFFFF, A, 0, k);
  };
  const auto car_over = [&] {
    if (!car_top) return;
    for (int y = ya; y <= yb; y++)
      if (const int f = ctx_frame.g_fade ? fade_k[y] : 256) car_row(ctx_frame, gm_row(y), y, hb.x0, hb.x1, f);
  };
  if (look != LK_ROAD) home_mark(), car_over();  // (Road: over everything, below)
  panel_band(ya, yb, A);
  GM_PF(2);
  if (gta) road_draw(ya, yb, A), north_mark(), home_mark(), car_over();
  else if (look == LK_ROAD) road_draw(ya, yb, A), home_mark(), car_over();  // (the mark over the speed, km/h and the street: 22 Dec 2026, the user's word)
  else if (look != LK_NFS) hud_look(ya, yb, A);
  if (TH.scan) scan_band(ya, yb);
  GM_PF(5);
}

// The parts as the studio writes them (studio.py map_parts, state.js mapPartsText): "part,look,dx,dy,size %,colour,
// colour 2,number,shown,font,font 2;" a part of a look, whole numbers, −1 — the look's own; font — by its number in what
// font() gives. Only what differs from the look is there
static void set_parts(const char *t, const HaloFont *(*font)(int)) {
  if (!pt_tab && !*t) return;
  if (!pt_tab) pt_tab = ps<PartV>(LK_N * GMP_N);
  if (!pt_tab) return;
  for (int i = 0; i < LK_N * GMP_N; i++) memcpy(&pt_tab[i], &PART0, sizeof(PartV));  // (its padding too: part_place compares)
  while (*t) {
    long n[11] = {-1, -1, 0, 0, 100, -1, -1, -1, 1, -1, -1};
    for (int i = 0; i < 11 && *t && *t != ';'; i++) {
      char *e;
      n[i] = strtol(t, &e, 10);
      if (e == t) break;
      t = *e == ',' ? e + 1 : e;
    }
    while (*t && *t != ';') t++;
    if (*t) t++;
    if (n[0] < 0 || n[0] >= GMP_N || n[1] < 0 || n[1] >= LK_N) continue;
    PartV &p = pt_tab[n[1] * GMP_N + n[0]];
    p.dx = n[2], p.dy = n[3], p.k = constrain(n[4], 10L, 400L) * 0.01f, p.c[0] = n[5], p.c[1] = n[6], p.v = (int16_t)n[7], p.on = n[8] != 0;
    p.f1 = n[9] >= 0 && font ? font(n[9]) : nullptr, p.f2 = n[10] >= 0 && font ? font(n[10]) : nullptr;
  }
  if (ready) apply_look(), halo_damage_all();
}

static void command(const char *a) {
  char w[12] = {};
  float v = 0;
  sscanf(a, "%11s %f", w, &v);
#ifdef MAP_LAT0
  if (ext_command(w, a)) return;  // rb · rp · rm · re · where: a ready route (take_ext)
#endif
  if (!strcmp(w, "zoom")) opt_zoom = constrain(v, 0.3f, 3.6f);
  else if (!strcmp(w, "look")) {  // gmap look <0..6 | name>: as a gallery card does
    char nm[12] = {};
    sscanf(a, "%*s %11s", nm);
    int n = (int)v;
    for (int i = 0; i < LK_N; i++)
      if (!strcmp(nm, LK_NAME[i])) n = i;
    set_nfs(n == LK_NFS, true);  // (a look picked: the classic mode with it)
    if (n != LK_NFS) set_look(n, true);
    LOG("gmap look: %d %s\n", look, LK_NAME[look]);
  }
  else if (!strcmp(w, "nfs")) {  // gmap nfs [0 | 1]: the mode, as the shade's button (none — the other one)
    int on = -1;
    sscanf(a, "%*s %d", &on);
    set_nfs(on < 0 ? !nfs : on != 0, true);
    LOG("gmap nfs: %d (look %s)\n", nfs, LK_NAME[look]);
  }
  else if (!strcmp(w, "roam")) {  // gmap roam [0 | 1]: the free ride, as the shade's button (none — the other one)
    int on = -1;
    sscanf(a, "%*s %d", &on);
    rq_roam = on < 0 ? !roam : on != 0;
    LOG("gmap roam: %d\n", rq_roam);
  }
  else if (!strcmp(w, "theme")) {  // gmap theme [0–7]: the look's theme (none — the next one), as the screen Theme picks it
    int n = -1;
    sscanf(a, "%*s %d", &n);
    set_theme(look_pick, n < 0 ? (theme_want + 1) % TH_N : n, true);
    LOG("gmap theme: %d %s (%s)\n", theme_want, THEME[theme_want].name, LK_NAME[look_pick]);
  }
  else if (!strcmp(w, "mark")) {  // gmap mark [0 | 1]: home's mark on the map, as the shade's button
    int on = -1;
    sscanf(a, "%*s %d", &on);
    set_home_mark(on < 0 ? !home_on : on != 0, true);
    LOG("gmap mark: %d, at %.1f %.1f\n", home_on, home_sx, home_sy);
  }
  else if (!strcmp(w, "speed")) opt_speed = constrain(v, 0.0f, 10.0f);
  else if (!strcmp(w, "street")) {  // (debug) gmap street E 149th Street Bridge: that name instead of the real one (none — the real one)
    const char *q = strchr(a, ' ');
    snprintf(st_hand, sizeof st_hand, "%s", q ? q + 1 : "");
  }
  else if (!strcmp(w, "turn")) {  // (debug) gmap turn 60: the demo's car 60 m before its next turn; a third word 1 — before the route's end
    int end = 0;
    sscanf(a, "%*s %*f %d", &end);
    for (int k = 0; k < rt.nman; k++)
      if (end ? k == rt.nman - 1 : rt.man[k].s - v > sim_s) { sim_s = fmaxf(rt.man[k].s - v, 0), gps.reset = true; break; }
  }
  else if (!strcmp(w, "ride")) {  // (measure: ride_step)
    float s = 0, z = 1.6f, sp = 1, fr = 0;
    int th = theme_want, sd = 1;
    sscanf(a, "%*s %f %d %f %d %f %f", &s, &th, &z, &sd, &sp, &fr);
    if (s <= 0) { if (rb.st) rb.stop = true; }
    else if (!rb.st) rb.sec = fminf(s, 120), rb.theme = constrain(th, 0, TH_N - 1), rb.zoom = z, rb.seed = sd, rb.speed = sp, rb.from = fr, rb.stop = false, rb.st = 1;
  }
  else if (!strcmp(w, "pause")) opt_pause = true;
  else if (!strcmp(w, "go")) opt_pause = false;
  else if (!strcmp(w, "home")) {  // home, as the phone's Home does
    portENTER_CRITICAL(&nav_mux);
    nav_in.dflags = 3, nav_in.did++, nav_in.dest_seq++;
    portEXIT_CRITICAL(&nav_mux);
  } else if (!strcmp(w, "first")) {  // (debug) the first picture again, as after a start
    cv_ok = false;
  } else if (!strcmp(w, "check")) {  // (debug) the front picture drawn again by the job, row by row: which cells differed
#ifndef __EMSCRIPTEN__
    chk_req = true, job_go();
#endif
  } else if (!strcmp(w, "demo")) {  // the random trips: gmap demo — on, as before; gmap demo 0 — off, parked at home
    int on = 1;
    sscanf(a, "%*s %d", &on);
    rq_demo_set = on != 0;
    LOG("gmap demo: %d\n", (int)rq_demo_set);
  } else if (!strcmp(w, "live")) {  // the phone's GPS leads: gmap live — on; gmap live 0 — off, parked at home
    int on = 1;
    sscanf(a, "%*s %d", &on);
    rq_gps_set = on != 0;
    LOG("gmap live: %d\n", (int)rq_gps_set);
  }
#if GM_TILES
  else if (!strcmp(w, "tiles")) tl_command();
  else if (!strcmp(w, "tb") && strchr(a + 3, ' ')) tl_hand(w, a);  // (gmap tb alone: the turn's bench, below)
  else if (!strcmp(w, "td")) tl_hand(w, a);
#endif
  else if (!strcmp(w, "zooms")) {  // (since the last asking: was the map ever gone while the zoom changed)
    LOG("gmap zooms: no map %u ms, the longest %u ms; sharp again in %u ms at most; zoom %.1f, rings %.1f%s %.1f%s %.1f%s\n", (unsigned)zm_none, (unsigned)zm_most,
        (unsigned)zm_sharp, opt_zoom, GM_RZ[0], rg_ok[0] ? "" : "-", GM_RZ[1], rg_ok[1] ? "" : "-", GM_RZ[2], rg_ok[2] ? "" : "-");
    zm_none = zm_most = zm_run = zm_sharp = zm_soft = 0;
  }
  else if (!strcmp(w, "car")) opt_view = 0;
  else if (!strcmp(w, "gps")) opt_view = 1;
  else if (!strcmp(w, "raw")) opt_view = 2;
  else if (!strcmp(w, "to") || !strcmp(w, "at") || !strcmp(w, "stop")) {  // the phone's messages by hand (navlink.h)
    // (gmap at <lat> <lon> [m/s] [course, degrees from north]: a ride at the desk; gmap hand 1 — the phone's own fixes are not taken meanwhile)
    double la = 0, lo = 0;
    int f = 0;
    float sp = -1, cr = -1;
    sscanf(a, "%*s %lf %lf %d", &la, &lo, &f);
    sscanf(a, "%*s %*f %*f %f %f", &sp, &cr);
    portENTER_CRITICAL(&nav_mux);
    if (w[0] == 't') nav_in.dlat = la, nav_in.dlon = lo, nav_in.dflags = f, nav_in.did++, nav_in.dest_seq++;
    else if (w[0] == 'a') nav_in.lat = la, nav_in.lon = lo, nav_in.acc = 5, nav_in.spd = sp, nav_in.crs = cr < 0 ? -1 : cr * 0.017453293f, nav_in.pos_seq++;
    else nav_in.stop = true;
    portEXIT_CRITICAL(&nav_mux);
  }
  else if (!strcmp(w, "hand")) opt_hand = v != 0;
  else if (!strcmp(w, "noroute")) opt_noroute = v != 0;
  else if (!strcmp(w, "pace")) opt_pace = v != 0;
  else if (!strcmp(w, "job")) opt_nojob = v == 0;
#if GM_SIMD
  else if (!strcmp(w, "rows")) opt_live = v != 0;
  else if (!strcmp(w, "spin")) spin_set((float)v);
  else if (!strcmp(w, "blk")) opt_blk = (int)v;
  else if (!strcmp(w, "simd")) {  // gmap simd — compare; gmap simd 0|1 — the turn by the plain run or by the vector one
    if (strchr(a, ' ')) opt_simd = v != 0;
    else if (ready && cv_ok) simd_check();
  }
#endif
  else if (!strcmp(w, "tb")) {
#ifndef __EMSCRIPTEN__
    if (ready && cv_ok) turn_bench();
#endif
  }
  else {
    LOG("gmap: %s; look %d %s; route %.0f m, at %.0f, %.1f km/h, %.2f m/s², zoom %.2f, speed %.0f; psram free %u KB, internal %u KB\n",
        ready ? "on" : failed ? "NO MEMORY" : "off", look, LK_NAME[look], rt.len, sim_s, sim_v * 3.6f, sim_a, opt_zoom, opt_speed,
        (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024), (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024));
    LOG("gmap road: %s, %u fixes looked up, %u with no road near\n", sn_on ? "the arrow is on a road" : "the arrow is at the fix", (unsigned)sn_n, (unsigned)sn_miss);
    LOG("gmap nav: %s, state %u, place %u; fix %s (%.0f, %.0f m, %.1f m/s), along %.0f of %.0f m\n",
        nv_mode == NV_LIVE ? nv_free ? "live, no place" : "live" : nv_mode == NV_DRIVE ? "drive" : "demo", nv_out_state(), nv_did,
        nv_fix ? "on the map" : "none", nv_fx, nv_fy, nv_fv, nv_mode == NV_LIVE ? gps.s_disp : sim_s, rt.len);
    LOG("gmap pictures: %u drawn, last %u ms, max %u ms; the overview shown %u frames of %u; scaled %u; rings %d%d%d\n", (unsigned)st_pics,
        (unsigned)st_last, (unsigned)st_max, (unsigned)st_ovf, (unsigned)st_frames, (unsigned)st_soft, rg_ok[0], rg_ok[1], rg_ok[2]);
    if (look == LK_TILT)
      LOG("gmap tilt rows: overview %u, rings %u %u %u, none %u\n", (unsigned)tl_rows[0], (unsigned)tl_rows[1], (unsigned)tl_rows[2],
          (unsigned)tl_rows[3], (unsigned)tl_rows[4]), memset(tl_rows, 0, sizeof tl_rows);
    if (look == LK_TILT)
      for (int i = 0; i < tl_nsrc; i++)
        LOG("gmap tilt src %d: id %d z %.2f, V %d..%d x %d..%d; camera z %.2f, need at rows 240/300/372/440: %.2f %.2f %.2f %.2f\n", i, tl_src[i].id,
            tl_src[i].z, tl_src[i].u0, tl_src[i].u1, tl_src[i].v0, tl_src[i].v1, ctx_frame.v_z, ctx_frame.v_z * tl_need[240],
            ctx_frame.v_z * tl_need[300], ctx_frame.v_z * tl_need[372], ctx_frame.v_z * tl_need[440]);
    for (int t = 0; t < 2; t++)
      for (int g = 0; g < 3; g++)
        LOG("gmap frames %s, angle %s: job off %u (missed %u), job on %u (missed %u)\n", t ? "turning" : "straight",
            g == 0 ? "0-7" : g == 1 ? "7-23" : "23-45", (unsigned)ms_n[t][g][0], (unsigned)ms_miss[t][g][0],
            (unsigned)ms_n[t][g][1], (unsigned)ms_miss[t][g][1]);
    memset(ms_n, 0, sizeof ms_n), memset(ms_miss, 0, sizeof ms_miss);
    {
      const float f = st_frames ? (float)HALO_CPU_MHZ * st_frames : 1;  // (cycles → µs a frame)
      for (int c = 1; c >= 0; c--)
        LOG("gmap band µs a frame, core %d: turn %.0f, rows %.0f, marks %.0f, N %.0f, plate %.0f, icon %.0f, dist (after icon) %.0f, speed %.0f, street %.0f\n", c,
            pf_cyc[c][0] / f, pf_cyc[c][1] / f, pf_cyc[c][2] / f, pf_cyc[c][3] / f, pf_cyc[c][4] / f, pf_cyc[c][7] / f, pf_cyc[c][8] / f, pf_cyc[c][5] / f, pf_cyc[c][6] / f);
      memset(pf_cyc, 0, sizeof pf_cyc);
      LOG("gmap layout µs a frame: drive %.0f, camera+pictures %.0f, capsules %.0f; %.0f capsules a frame, %u frames with them in PSRAM\n",
          fr_cyc[0] / f, fr_cyc[1] / f, fr_cyc[2] / f, fr_caps * (float)HALO_CPU_MHZ / f, (unsigned)fr_ps);
      memset(fr_cyc, 0, sizeof fr_cyc), fr_caps = fr_ps = 0;
      LOG("gmap job ms (in %.1f s): static %.0f, finish %.0f, areas %.0f, roads %.0f, smoothing %.0f; drawn %u Kpx, ring strips %u; V %d..%d × %d..%d, T %d × %d\n",
          st_frames / 59.0f, jb_cyc[0] / (HALO_CPU_MHZ * 1000.0f), jb_cyc[1] / (HALO_CPU_MHZ * 1000.0f), jb_cyc[2] / (HALO_CPU_MHZ * 1000.0f), jb_cyc[3] / (HALO_CPU_MHZ * 1000.0f),
          jb_cyc[4] / (HALO_CPU_MHZ * 1000.0f), (unsigned)(jb_rpx / 1000), (unsigned)jb_strips, front->vu0, front->vu1, front->vv0,
          front->vv1, front->tu0, front->tv0);
      memset(jb_cyc, 0, sizeof jb_cyc), jb_rpx = jb_strips = 0;
    }
    {
      const float f = st_frames ? (float)HALO_CPU_MHZ * st_frames : 1;
    }
    for (int t = 0; t < 2 && rb.st; t++)
      LOG("gmap ride %s: %u frames, %.2f ms each, %u shown twice, %u longer\n", t ? "turning" : "straight", (unsigned)rb.n[t],
          rb.n[t] ? rb.sum[t] * 0.001f / rb.n[t] : 0.0f, (unsigned)rb.twice[t], (unsigned)rb.more[t]);
    for (int k = 0; k < 6 && rb.st; k++) LOG("gmap ride gap %.1f ms at %.0f m\n", rb.gap[k] * 0.001f, rb.gap_s[k]);
    LOG("gmap end\n");
    st_max = st_ovf = st_frames = st_soft = 0;
  }
}

}  // namespace gm

#undef GM_HOT
#undef GM_SPR
#undef GM_BLIT_BODY
#undef GM_VRUN_SET
#undef GM_VRUN_OR

// ---------- the layer ----------
static void gm_layer_free(FaceRun &R) {
  if (!R.gm) return;
  R.gm = false;
  if (--gm::users <= 0) gm::users = 0, gm::failed = false, gm::release();  // (no memory once — tried again the next time)
}
static void gm_layer_build(const FaceScreen &S, int i) {
  FaceRun &R = S.run[i];
  if (R.gm) return;
  R.gm = true, gm::users++;
  if (gm::ready || gm::failed) return;
#ifdef GPSMAP_PARTS  // (config.h: the studio's parts, their fonts)
  {
    static const HaloFont *const fonts[] = {GPSMAP_PART_FONTS nullptr};
    static const HaloFont *const *const fp = fonts;
    gm::set_parts(GPSMAP_PARTS, [](int i) -> const HaloFont * { return i < (int)(sizeof(fonts) / sizeof(fonts[0])) ? fp[i] : nullptr; });
  }
#endif
  gm::ready = gm::init();
  if (!gm::ready) gm::failed = true, gm::release(), LOG("gmap: no memory for the map\n");
  gm::set_p2 = gm::set_p3 = gm::set_themes = -1;
}
// The look picked on the board (mappick.h)
static void gm_pick_look(int n) {
  if (gm::ready) gm::set_nfs(false, true), gm::set_look(n, true);  // (a look picked: the classic mode with it)
}
// The look or the theme picked is still being drawn aside (the pick screen waits for it)
static bool gm_aside_busy() {
#if GM_ASIDE
  using namespace gm;
  const auto busy = []() { return ready && cv_ok && pic_nx.px && (theme != theme_want || tilt_on != (!nfs && look_pick == LK_TILT)); };
  theme_of_look();
  if (!busy()) return false;
  const uint32_t now = halo_ms();  // (nobody lays the map out under that screen: its frames from here till the picture is there)
  if (last_ms == now) return true;
  const uint32_t d = last_ms ? now - last_ms : 0;
  gm_a = 0, gm_vs = 1, gm_vy = 0, last_ms = now, frame(d > 50 ? 0.05f : d * 0.001f);
  return busy();
#else
  return false;
#endif
}
// The shade's two buttons, Classic and NFS (shade_watch.h SI_MAPC, SI_NFS): the mode — the one that is on is lit
static bool gm_nfs_is_on() { return gm::nfs; }
static void gm_nfs_set(bool on) {
  if (gm::ready) gm::set_nfs(on, true);
}
// The shade's button Demo (SI_MAPDEMO): the random trips by itself on / off (off — parked at home)
static bool gm_demo_is_on() { return gm::nv_mode == gm::NV_DEMO; }
static void gm_demo_toggle() {
  if (gm::ready) gm::set_demo(gm::nv_mode != gm::NV_DEMO, true);
}
// The shade's button GPS (SI_MAPGPS): the phone's own position leads on / off (off — parked at home)
static bool gm_gps_is_on() { return gm::gps_on; }
static void gm_gps_toggle() {
  if (gm::ready) gm::set_gps(!gm::gps_on, true);
}
// The shade's button Home (SI_MAPHOME): home's mark on the map on / off
static bool gm_homemark_is_on() { return gm::home_on; }
static void gm_homemark_toggle() {
  if (gm::ready) gm::set_home_mark(!gm::home_on, true);
}
// The theme of the look on show, picked on the board (mappick.h)
static void gm_pick_theme(int n) {
  if (gm::ready) gm::set_theme(gm::look_pick, n, true);
}
// The shade's button Free (SI_ROAM): the free ride on / off
static bool gm_roam_is_on() { return gm::roam; }
static void gm_roam_toggle() {
  if (gm::ready) gm::set_roam(!gm::roam, true);
}
#ifdef __EMSCRIPTEN__
// The page: each part layer's box — where the last frame drew it: the editor picks and drags it by that. The map — its
// part of the glass (its anchor: the rider), the panel — the rest; the route — around the rider (it is all over the map)
static void gm_part_boxes(const FaceScreen &S) {
  using namespace gm;
  const LookDef &D = LD;
  if (pt[GMP_MAP].on) pt_grow(GMP_MAP, D.x0, look == LK_TILT ? tl_y0 : D.y0, HALO_W - 1, (D.y1 < HALO_H ? D.y1 : HALO_H) - 1);
  if (pt[GMP_PANEL].on) {
    if (D.y1 < HALO_H) pt_grow(GMP_PANEL, 0, D.y1, HALO_W - 1, HALO_H - 1);
    else if (D.y0 > 0) pt_grow(GMP_PANEL, 0, 0, HALO_W - 1, D.y0 - 1);
    else if (D.x0 > 0) pt_grow(GMP_PANEL, 0, 0, D.x0 - 1, HALO_H - 1);
  }
  for (int j = 0; j < S.n; j++) {
    const FaceLayer &Q = S.layers[j];
    if (Q.kind != FL_MPART) continue;
    FaceRun &R = S.run[j];
    const int p = (int)(Q.p2 + 0.5f);
    if (p < 0 || p >= GMP_N) continue;
    const float *b = pt_box[p];
    const bool none = b[2] < b[0] || p == GMP_ROUTE;
    if (none) R.box[0] = R.box[1] = 0, R.box[2] = R.box[3] = -1, R.ax = CX + Q.dx, R.ay = CY + Q.dy;
    else {
      R.box[0] = fmaxf(b[0], 0), R.box[1] = fmaxf(b[1], 0), R.box[2] = fminf(b[2], HALO_W - 1), R.box[3] = fminf(b[3], HALO_H - 1);
      R.ax = p == GMP_MAP ? (float)D.car_x : roundf((b[0] + b[2]) * 0.5f), R.ay = p == GMP_MAP ? (float)D.car_y : roundf((b[1] + b[3]) * 0.5f);
      if (p == GMP_PANEL && D.y1 < HALO_H) R.ax = CX + Q.dx, R.ay = D.y1;  // (the panel — its edge: the middle goes half as far)
      else if (p == GMP_PANEL && D.y0 > 0) R.ax = CX + Q.dx, R.ay = D.y0;
      else if (p == GMP_PANEL) R.ax = D.x0, R.ay = CY + Q.dy;
    }
  }
  for (int p = 0; p < GMP_N; p++) pt_box[p][0] = pt_box[p][1] = 0, pt_box[p][2] = pt_box[p][3] = -1;
}
#endif
// The project's look and each look's theme (p3's tens; the hundreds and up)
static void gm_picks(const FaceLayer &L) {
  const int pl = (int)L.p3 / 10 % 10, pt = (int)L.p3 / 100;
  if (pt != gm::set_themes) gm::set_themes = pt, gm::themes_from_project(pt);
  if (pl != gm::look_proj) gm::look_from_project(pl);
}
static void gm_layout(const FaceScreen &S, int i, float a, const HaloView &v) {
  const FaceLayer &L = S.layers[i];
  FaceRun &R = S.run[i];
  gm::gm_a = a * v.a, gm::gm_vs = v.s, gm::gm_vy = v.y;
#ifndef __EMSCRIPTEN__
  gm::nav_seen_ms = millis();  // (shown: the phone's link stands — navlink.h; millis, not halo_ms — the frames' own clock)
#endif
  if (!gm::ready || gm::gm_a <= 0) {
    R.box[0] = R.box[1] = 0, R.box[2] = R.box[3] = -1;
    return;
  }
  R.box[0] = R.box[1] = 0, R.box[2] = HALO_W, R.box[3] = HALO_H, R.ax = CX, R.ay = CY;
  const int p2 = (int)L.p2, p3 = (int)L.p3 % 10;  // (the panel's numbers: only a change acts — a tap's zoom stays)
  if (p2 != gm::set_p2) gm::set_p2 = p2, gm::opt_zoom = gm::GM_ZOOMS[p2 < 0 ? 0 : p2 > GM_NZ - 1 ? GM_NZ - 1 : p2];
  if (p3 != gm::set_p3) gm::set_p3 = p3, gm::opt_speed = p3 > 1 ? p3 : 1;
  gm_picks(L);
  if (halo_finger.tap && !halo_finger.owner && gm::gm_a >= 1 && !gm::rb.st)  // a tap: the next zoom
    gm::opt_zoom = gm::GM_ZOOMS[(gm::zoom_at(gm::opt_zoom) + 1) % GM_NZ];
  const uint32_t now = halo_ms();
  float dt = gm::last_ms ? (now - gm::last_ms) / 1000.0f : 0;
  dt = dt < 0 ? 0 : dt > 0.05f ? 0.05f : dt;
  if (gm::last_ms != now) gm::last_ms = now, gm::frame(dt);  // (once a frame, however many screens lay it out)
#ifdef __EMSCRIPTEN__
  gm_part_boxes(S);
#endif
#if defined(CONFIG_IDF_TARGET_ESP32P4) && !defined(__EMSCRIPTEN__)
  // (every pixel is the map's or its panel's: the engine need not black the bands first — 1.5 ms of each core)
  halo_p4_covered = R.gm && gm::cv_ok && gm::gm_a >= 1 && gm::gm_vs == 1 && gm::gm_vy == 0 && gm::look != gm::LK_TILT;
  halo_p4_pace = 2;  // (even 30 a second, whatever the look and the street: 24 Dec 2026, the user's word)
#endif
  halo_damage_all();
}
static void gm_draw(const FaceScreen &S, int i) {
  if (!S.run[i].gm || !gm::ready || gm::gm_a <= 0 || !gm::cv_ok) return;
  gm::draw_band();
}
#if HAS_MAPPICK
#ifdef HALO_ROUND
#include "mappick.h"  // the look and the theme picked on the board: two carousels
#else
#include "mappick_rect.h"  // the same on the 7-inch: one screen
#endif
#endif
