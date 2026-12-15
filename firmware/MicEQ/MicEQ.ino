// MicEQ — a full-screen spectrum of what the microphones hear, for the round Waveshare ESP32-S3-Touch-AMOLED-1.43C
// (466 × 466; builds for the other round Halo boards too). Built on PopkaStudio's lib/Halo: its CO5300 driver, frame
// engine and ES7210 microphones.
//
// Sound: halo_mic_read (22 050 Hz, mono) → a ring of the last 1024 samples → every 256 new samples a Hann-windowed
// 1024-point FFT → 32 bands, 60 Hz … 10 kHz, evenly on a log scale (each band the power of its bins, a bin split by
// how much of it falls inside) → dBFS → an automatic gain (the loudest band sits near the top; never more gain than
// TOP_MIN allows, so a quiet room stays dark).
// Picture: 64 radial bars, the 32 bands mirrored left and right — the bass at 6 o'clock, the treble at 12; a dot over
// each bar holds its peak and falls; the ring in the middle breathes with the bass. Tap the screen or press BOOT — the
// next of three color themes. Nothing moves — no frames: in silence the board only listens.
// Serial (115200, USB): "eq" — the bands' dB now; "theme N"; "perf" — what a frame costs; Halo's own ("shot" …).

#include <Halo.h>

#pragma GCC optimize("O3", "fast-math")  // (as Halo's own drawing: -Os made the float code 3–4× slower)

#define CX 233.0f
#define CY 233.0f
#define NB 32           // bands (each shown twice: left and right)
#define NBAR (NB * 2)
#define FFT_N 1024
#define HOP 256         // a new spectrum every HOP samples (~11.6 ms)
#define F_LO 60.0f
#define F_HI 10000.0f
#define R0 100.0f       // where the bars start
#define BAR_MAX 112.0f  // the longest bar (its end at R0 + BAR_MAX = 212)
#define HW 3.0f         // a bar's half-width (round ends: a silent bar is a dot)
#define RANGE 38.0f     // dB from an empty bar to a full one
#define TOP_MIN -50.0f  // the quietest level a full bar may stand for (dBFS): the most gain there is
#define REF_DB 140.23f  // a full-scale sine's power in a band: 10·lg(1.5 · (32768 · 1024 / 4)²), Hann's 1.5 bins
#define LUTN 128        // colors along a bar
#define LV 16           // coverage levels (the bars lie on black: color × coverage is written, nothing blended)

static int rate = 22050;
static bool mic_ok;
static uint32_t mic_retry_at;

// ---------- FFT ----------
static float fre[FFT_N], fim[FFT_N], win[FFT_N], tw_c[FFT_N / 2], tw_s[FFT_N / 2];
static uint16_t rev[FFT_N];
static int16_t hist[FFT_N];  // the last FFT_N samples, a ring; hist_at — the oldest (the next to be written)
static int hist_at, fresh;

static void fft_init() {
  int bits = 0;
  while ((1 << bits) < FFT_N) bits++;
  for (int i = 0; i < FFT_N; i++) {
    int r = 0;
    for (int b = 0; b < bits; b++)
      if (i >> b & 1) r |= 1 << (bits - 1 - b);
    rev[i] = r;
    win[i] = 0.5f - 0.5f * cosf(2 * HALO_PI * i / FFT_N);
  }
  for (int i = 0; i < FFT_N / 2; i++) tw_c[i] = cosf(2 * HALO_PI * i / FFT_N), tw_s[i] = -sinf(2 * HALO_PI * i / FFT_N);
}
static void fft_run() {  // in place, fre/fim already in bit-reversed order
  for (int len = 2; len <= FFT_N; len <<= 1) {
    const int half = len >> 1, step = FFT_N / len;
    for (int i = 0; i < FFT_N; i += len)
      for (int j = 0; j < half; j++) {
        const float wr = tw_c[j * step], wi = tw_s[j * step];
        const int a = i + j, b = a + half;
        const float xr = fre[b] * wr - fim[b] * wi, xi = fre[b] * wi + fim[b] * wr;
        fre[b] = fre[a] - xr, fim[b] = fim[a] - xi;
        fre[a] += xr, fim[a] += xi;
      }
  }
}

// ---------- Bands ----------
static int b_k0[NB], b_k1[NB];    // first and last bin
static float b_w0[NB], b_w1[NB];  // their weights (the bins between: 1)
static float b_tilt[NB];          // dB added: the treble lifted (music's spectrum falls there)
static float bdb[NB];             // the last spectrum, dBFS (with the tilt)
static float tgt[NB];             // 0..1: the loudest since the last frame
static bool tgt_new;
static float top = TOP_MIN;       // the automatic gain: dBFS of a full bar

static void bands_init() {
  const float df = (float)rate / FFT_N;
  for (int b = 0; b < NB; b++) {
    const float flo = F_LO * powf(F_HI / F_LO, (float)b / NB), fhi = F_LO * powf(F_HI / F_LO, (float)(b + 1) / NB);
    const float lo = flo / df, hi = fhi / df;
    b_k0[b] = (int)floorf(lo + 0.5f), b_k1[b] = (int)floorf(hi + 0.5f);
    if (b_k0[b] == b_k1[b]) b_w0[b] = hi - lo, b_w1[b] = 0;
    else b_w0[b] = (b_k0[b] + 0.5f) - lo, b_w1[b] = hi - (b_k1[b] - 0.5f);
    const float fc = sqrtf(flo * fhi);
    b_tilt[b] = fc > 1000 ? 3.0f * log2f(fc / 1000) : 0;
  }
}

static void analyze() {
  float mean = 0;
  for (int i = 0, j = hist_at; i < FFT_N; i++, j = (j + 1) & (FFT_N - 1)) mean += hist[j];
  mean *= 1.0f / FFT_N;
  for (int i = 0, j = hist_at; i < FFT_N; i++, j = (j + 1) & (FFT_N - 1)) {
    const int r = rev[i];
    fre[r] = (hist[j] - mean) * win[i], fim[r] = 0;
  }
  fft_run();
  float mx = -200;
  for (int b = 0; b < NB; b++) {
    float p = 0;
    for (int k = b_k0[b]; k <= b_k1[b]; k++) {
      const float w = k == b_k0[b] ? b_w0[b] : k == b_k1[b] ? b_w1[b] : 1;
      p += w * (fre[k] * fre[k] + fim[k] * fim[k]);
    }
    bdb[b] = 10 * log10f(p + 1e-3f) - REF_DB + b_tilt[b];
    mx = fmaxf(mx, bdb[b]);
  }
  // The gain: the loudest band 3 dB under the top; up at once (50 ms), back down 4 dB a second
  const float want = fmaxf(TOP_MIN, mx + 3), dt = (float)HOP / rate;
  if (want > top) top += (want - top) * (1 - expf(-dt / 0.05f));
  else top = fmaxf(want, top - 4.0f * dt);
  const float floor_db = top - RANGE;
  float lv[NB];
  for (int b = 0; b < NB; b++) lv[b] = halo_clamp01((bdb[b] - floor_db) / RANGE);
  for (int b = 0; b < NB; b++) {  // a little smoothing across neighbours (the low bands share bins)
    const float l = lv[b > 0 ? b - 1 : b], r = lv[b < NB - 1 ? b + 1 : b];
    const float v = 0.2f * l + 0.6f * lv[b] + 0.2f * r;
    if (!tgt_new || v > tgt[b]) tgt[b] = v;
  }
  tgt_new = true;
}

// ---------- Colors ----------
struct Theme {
  uint32_t c0, c1, c2, peak, core, ring;
};
static const Theme THEMES[] = {
    {0x00D2FF, 0x7B5CFF, 0xFF3D8B, 0xFFFFFF, 0x07122A, 0x38E1FF},  // Aurora: cyan → violet → pink
    {0x00E676, 0xFFEA00, 0xFF1744, 0xFFFFFF, 0x05200F, 0x3DFF9A},  // Hi-Fi: green → yellow → red
    {0xFF2D55, 0xFF8A00, 0xFFE66D, 0xFFF6D8, 0x2A0808, 0xFF6A3D},  // Ember: red → orange → gold
};
#define NTHEME (int)(sizeof(THEMES) / sizeof(THEMES[0]))
static int theme;
static uint16_t lut[LV][LUTN];  // the color at a point of a bar × coverage level / (LV − 1), display order

static uint32_t mix(uint32_t a, uint32_t b, float t) {
  uint32_t out = 0;
  for (int s = 0; s < 24; s += 8) {
    const float ca = (a >> s) & 255, cb = (b >> s) & 255;
    out |= (uint32_t)lroundf(ca + (cb - ca) * t) << s;
  }
  return out;
}
static void make_lut() {
  const Theme &T = THEMES[theme];
  for (int i = 0; i < LUTN; i++) {
    const float t = (float)i / (LUTN - 1);
    const uint32_t c = t < 0.5f ? mix(T.c0, T.c1, t * 2) : mix(T.c1, T.c2, (t - 0.5f) * 2);
    for (int l = 0; l < LV; l++) lut[l][i] = halo_565(halo_dim(c, l * 256 / (LV - 1)));
  }
}

// ---------- What is on screen (made in update, only read in draw) ----------
static float lvl[NB], pk[NB], pkv[NB], pkhold[NB], cen;
static float ux[NBAR], uy[NBAR], inx[NBAR], idx[NBAR];  // a bar's direction; 1/−uy and 1/ux (never 0: half-steps)
struct Geo {
  float x0, y0, x1, y1, len;  // the bar's axis
  float bx0, by0, bx1, by1;   // what it may touch
  int dim;                    // its brightness, 0..LV−1 (a short bar is dimmer)
  float pkx, pky;             // its peak's dot (pky < 0: none)
};
static Geo geo[NBAR];
static float drawn_len[NBAR], drawn_pk[NBAR], drawn_cen;
static bool force = true;

static void make_geo(int i, float len, float p) {  // bar i at length len, its peak's dot p px out (−1: none)
  Geo &g = geo[i];
  drawn_len[i] = len, drawn_pk[i] = p;
  g.x0 = CX + ux[i] * R0, g.y0 = CY + uy[i] * R0, g.len = len;
  g.x1 = g.x0 + ux[i] * len, g.y1 = g.y0 + uy[i] * len;
  const float E = HW + 1;
  g.bx0 = fminf(g.x0, g.x1) - E, g.by0 = fminf(g.y0, g.y1) - E, g.bx1 = fmaxf(g.x0, g.x1) + E, g.by1 = fmaxf(g.y0, g.y1) + E;
  g.dim = (int)((LV - 1) * (0.45f + 0.55f * halo_clamp01(len / 18)) + 0.5f);
  const float r = R0 + p + HW + 6;
  g.pkx = CX + ux[i] * r, g.pky = p < 0 ? -100 : CY + uy[i] * r;
}

// A row's span of the capsule of radius r around the bar's axis: the slab between the ends and the two end discs
static inline void HALO_HOT cap_span(const Geo &g, float dx, float dy, float in_x, float id_x, float r, float py,
                                     float qy, float &xa, float &xb) {
  float a = (-r - dx * qy) * in_x, b = (r - dx * qy) * in_x;  // |n·(p − p0)| ≤ r, n = (−dy, dx)
  float lo = fminf(a, b), hi = fmaxf(a, b);
  a = -dy * qy * id_x, b = (g.len - dy * qy) * id_x;  // 0 ≤ u·(p − p0) ≤ len
  lo = fmaxf(lo, fminf(a, b)), hi = fminf(hi, fmaxf(a, b));
  xa = 1e9f, xb = -1e9f;
  if (lo <= hi) xa = g.x0 + lo, xb = g.x0 + hi;
  float d = py - g.y0;
  if (d * d < r * r) {
    const float h = halo_sqrt(r * r - d * d);
    xa = fminf(xa, g.x0 - h), xb = fmaxf(xb, g.x0 + h);
  }
  d = py - g.y1;
  if (d * d < r * r) {
    const float h = halo_sqrt(r * r - d * d);
    xa = fminf(xa, g.x1 - h), xb = fmaxf(xb, g.x1 + h);
  }
}

// A bar: a capsule of half-width HW, its color by the distance from R0. A row: the inner span (full coverage) straight
// from the table, the edge pixel by pixel by its distance to the axis
static void HALO_HOT bar(int i) {
  const Geo &g = geo[i];
  if (!halo_hits(g.bx0, g.by0, g.bx1, g.by1)) return;
  const float dx = ux[i], dy = uy[i], in_x = inx[i], id_x = idx[i], k = (LUTN - 1) / BAR_MAX;
  const uint16_t *full = lut[g.dim];
  const int ya = max(hb.y, halo_floor(g.by0)), yb = min(hb.y + hb.rows - 1, halo_floor(g.by1));
  for (int y = ya; y <= yb; y++) {
    const float py = y + 0.5f, qy = py - g.y0;
    float oa, ob, ia, ib;
    cap_span(g, dx, dy, in_x, id_x, HW + 0.5f, py, qy, oa, ob);
    if (oa > ob) continue;
    cap_span(g, dx, dy, in_x, id_x, HW - 0.5f, py, qy, ia, ib);
    const int xs = max(hb.x0, (int)ceilf(oa - 0.5f)), xe = min(hb.x1, halo_floor(ob - 0.5f));
    int i0 = xe + 1, i1 = xe;  // the inner span (none: i0 > i1)
    if (ia <= ib) i0 = max(xs, (int)ceilf(ia - 0.5f)), i1 = min(xe, halo_floor(ib - 0.5f));
    uint16_t *row = halo_row(y);
    for (int x = xs; x <= xe; x++) {
      if (x == i0 && i0 <= i1) {  // inside: the color along the bar, nothing else
        float t = (x + 0.5f - g.x0) * dx + qy * dy;
        for (; x <= i1; x++, t += dx) {
          const int li = (int)(t * k);
          row[x] = full[li < 0 ? 0 : li > LUTN - 1 ? LUTN - 1 : li];
        }
        x = i1;
        continue;
      }
      const float px = x + 0.5f - g.x0;
      float t = px * dx + qy * dy;
      t = t < 0 ? 0 : t > g.len ? g.len : t;
      const float ex = px - dx * t, ey = qy - dy * t;
      const float cov = HW + 0.5f - halo_sqrt(ex * ex + ey * ey);
      if (cov <= 0) continue;
      const int l = (int)(halo_clamp01(cov) * g.dim + 0.5f);
      if (l > 0) row[x] = lut[l][min(LUTN - 1, (int)(t * k))];
    }
  }
}

// Timing (the "perf" command): what a drawn frame spends in each part, per core, and the analysis
static volatile uint32_t pf_center[2], pf_bars[2], pf_peaks[2], pf_frames, pf_an, pf_an_n, pf_upd, pf_upd_n;

static void draw() {
  const int core = xPortGetCoreID() & 1;
  uint32_t c0 = esp_cpu_get_cycle_count(), c1;
  const Theme &T = THEMES[theme];
  // The middle: a dark disc, a glow outside it and a ring at its edge — all grow with the bass
  const float rc = 54 + 28 * drawn_cen;  // (the glow's outer edge ≤ 92: clear of the bars at 96.5)
  if (halo_hits(CX - rc - 11, CY - rc - 11, CX + rc + 11, CY + rc + 11)) {
    halo_circle(CX, CY, rc, T.core);
    halo_ring(CX, CY, rc + 5, 10, 1, T.ring, 0, 0.04f + 0.10f * drawn_cen);
    halo_ring(CX, CY, rc + 2, 4, 1, T.ring, 0, 0.08f + 0.16f * drawn_cen);
    halo_ring(CX, CY, rc - 1.5f, 3, 1, mic_ok ? T.ring : 0xFF3030, 0, 0.55f + 0.45f * drawn_cen);
  }
  c1 = esp_cpu_get_cycle_count(), pf_center[core] += c1 - c0, c0 = c1;
  for (int i = 0; i < NBAR; i++) bar(i);
  c1 = esp_cpu_get_cycle_count(), pf_bars[core] += c1 - c0, c0 = c1;
  for (int i = 0; i < NBAR; i++) {  // the peaks
    const Geo &g = geo[i];
    if (g.pky < 0 || g.pky + 4 < hb.y || g.pky - 4 >= hb.y + hb.rows) continue;
    halo_circle(g.pkx, g.pky, 2.4f, T.peak, 0.9f);
  }
  pf_peaks[core] += esp_cpu_get_cycle_count() - c0;
}

static void update_body(float dt) {
  halo_finger_update();
  if (halo_finger.tap || halo_boot_click()) theme = (theme + 1) % NTHEME, make_lut(), force = true;

  // The microphones: all that came, a spectrum every HOP samples (at most 2 a frame: after a stall — skipped)
  if (!mic_ok && millis() - mic_retry_at > 2000) {
    mic_retry_at = millis();
    const int r = halo_mic_begin(22050);
    if (r > 0) mic_ok = true, rate = r, bands_init(), force = true;
  }
  int16_t buf[256];
  int got, runs = 0;
  while ((got = halo_mic_read(buf, 256)) > 0)
    for (int i = 0; i < got; i++) {
      hist[hist_at] = buf[i], hist_at = (hist_at + 1) & (FFT_N - 1);
      if (++fresh >= HOP) {
        fresh = 0;
        if (runs++ < 2) {
          const uint32_t a0 = esp_cpu_get_cycle_count();
          analyze();
          pf_an += esp_cpu_get_cycle_count() - a0, pf_an_n++;
        }
      }
    }

  // Levels: up quickly (20 ms), down 1.6 a second; the peaks hold 0.4 s, then fall faster and faster
  const float up = 1 - expf(-dt / 0.02f);
  for (int b = 0; b < NB; b++) {
    const float t = tgt[b];
    lvl[b] = t > lvl[b] ? lvl[b] + (t - lvl[b]) * up : fmaxf(t, lvl[b] - 1.6f * dt);
    if (lvl[b] >= pk[b]) pk[b] = lvl[b], pkv[b] = 0, pkhold[b] = 0.4f;
    else if ((pkhold[b] -= dt) < 0) pkv[b] += 2.4f * dt, pk[b] = fmaxf(lvl[b], pk[b] - pkv[b] * dt);
  }
  tgt_new = false;
  const float bass = (lvl[0] + lvl[1] + lvl[2] + lvl[3] + lvl[4] + lvl[5]) / 6;
  cen += (bass - cen) * (1 - expf(-dt / (bass > cen ? 0.03f : 0.18f)));

  // Redraw only when something moved by a quarter pixel or more since it was last drawn (silence: no frames at all)
  float len[NBAR], p[NBAR];
  bool moved = force || fabsf(cen - drawn_cen) * 28 > 0.25f;
  for (int i = 0; i < NBAR; i++) {
    const int b = i < NB ? i : i - NB;
    len[i] = lvl[b] * BAR_MAX, p[i] = pk[b] > 0.03f ? pk[b] * BAR_MAX : -1;
    if (fabsf(len[i] - drawn_len[i]) > 0.25f || fabsf(p[i] - drawn_pk[i]) > 0.25f) moved = true;
  }
  if (!moved) return;
  for (int i = 0; i < NBAR; i++) make_geo(i, len[i], p[i]);
  drawn_cen = cen, force = false;
  halo_damage_all();
  pf_frames++;
}
static void update(float dt) {
  const uint32_t u0 = esp_cpu_get_cycle_count();
  update_body(dt);
  pf_upd += esp_cpu_get_cycle_count() - u0, pf_upd_n++;
}

static void cmd_eq(const char *) {
  halo_logf("eq: rate %d, mic %s, level %.1f dBFS, top %.1f\n", rate, mic_ok ? "on" : "OFF", halo_mic_db(), top);
  for (int h = 0; h < 2; h++) {
    char line[200];
    int n = snprintf(line, sizeof line, "eq bands %2d-%2d:", h * 16, h * 16 + 15);
    for (int b = h * 16; b < h * 16 + 16; b++) n += snprintf(line + n, sizeof line - n, " %.0f", bdb[b]);
    halo_logf("%s\n", line);
  }
}
static void cmd_perf(const char *) {
  const float f = pf_frames ? 240000.0f * pf_frames : 1;
  halo_logf("perf %lu frames, ms/frame core1/core0: center %.2f/%.2f bars %.2f/%.2f peaks %.2f/%.2f\n",
            (unsigned long)pf_frames, pf_center[1] / f, pf_center[0] / f, pf_bars[1] / f, pf_bars[0] / f,
            pf_peaks[1] / f, pf_peaks[0] / f);
  halo_logf("perf analyze %.3f ms x %lu, update %.3f ms avg\n", pf_an_n ? pf_an / 240000.0f / pf_an_n : 0,
            (unsigned long)pf_an_n, pf_upd_n ? pf_upd / 240000.0f / pf_upd_n : 0);
  pf_center[0] = pf_center[1] = pf_bars[0] = pf_bars[1] = pf_peaks[0] = pf_peaks[1] = 0;
  pf_frames = pf_an = pf_an_n = pf_upd = pf_upd_n = 0;
}

void setup() {
  for (int i = 0; i < NBAR; i++) {  // right side: band 0 at 6 o'clock up to 12; left — the mirror
    const int b = i < NB ? i : i - NB;
    const float off = HALO_PI * (b + 0.5f) / NB, a = i < NB ? HALO_PI - off : HALO_PI + off;  // from 12, clockwise
    ux[i] = sinf(a), uy[i] = -cosf(a), inx[i] = -1 / uy[i], idx[i] = 1 / ux[i];
    make_geo(i, 0, -1);
  }
  fft_init();
  bands_init();
  make_lut();
  HaloConfig cfg;
  cfg.name = "miceq";
  cfg.brightness = 200;
  halo_begin(update, draw, cfg);
  const int r = halo_mic_begin(22050);
  mic_ok = r > 0, mic_retry_at = millis();
  if (mic_ok) rate = r, bands_init();
  halo_command("eq", cmd_eq);
  halo_command("perf", cmd_perf);
  halo_command("theme", [](const char *a) { theme = constrain(atoi(a), 0, NTHEME - 1), make_lut(), force = true; });
  halo_logf("miceq: mic %s, %d Hz, %d bands %.0f..%.0f Hz\n", mic_ok ? "on" : "FAILED", rate, NB, F_LO, F_HI);
}

void loop() {
  halo_loop();
}
