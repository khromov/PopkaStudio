// PharmacyRave — a music-reactive "European pharmacy sign" for the round Waveshare ESP32-S3-Touch-AMOLED-1.43C, on
// PopkaStudio's lib/Halo. The whole round screen is an LED dot-matrix (66 × 66 dots, 7 px apart; the dark ones show as
// a faint grid, as on a real panel), the colors cycle with the music.
//
// Scenes (each reacts to the music; they change by themselves every 16 beats, on a drop, or after a while; a tap or
// BOOT — the next one; between them the LEDs dissolve):
//   CROSS    — a stepped 3D pharmacy cross spinning (keyframes rendered offline: models.h) over a tunnel of nested
//              crosses that rushes outward on the beat, or (every other time) a grid of little crosses rippling out
//   CADUCEUS — the winged caduceus spinning (keyframes), rings sent out by each beat, sparkles from the treble
//   ECG      — a heart monitor's sweep: the QRS spike fires on each kick, the trace fades like phosphor, the BPM above
// The keyframes are played by the music: the spin's speed follows the loudness and jumps on each beat, the size
// pulses with the kick, neighbouring frames are blended.
//
// Sound: halo_mic_read (22 050 Hz) → a 1024-point FFT every 256 samples → 32 bands (60 Hz … 10 kHz) with automatic
// gain → the levels; the beats — the low bands' spectral flux over an adaptive threshold; the tempo — the median of
// the last beats' intervals; a drop — the short loudness jumping well over the long one.
// Serial (115200): "scene N", "dbg" (levels, tempo, scene), "beats" (log each beat), "perf"; Halo's own ("shot" …).

#include <Halo.h>
#include "models.h"

#pragma GCC optimize("O3", "fast-math")

// ---------- The LED panel ----------
#define LG 66            // LEDs across (= KF_G)
#define LP 7             // their pitch, px
#define LOFF 2           // the first cell's left / top pixel: (466 − 66·7) / 2
#define LMID 33.0f       // the panel's middle in LED units (LED i's middle: i + 0.5)
#define LRAD 32.6f       // LEDs whose middle is this close to the middle are on the glass
static int8_t row_i0[LG], row_i1[LG];        // each LED row: the first and the last LED on the glass
static uint8_t val[LG * LG], hue[LG * LG];   // the frame: each LED's brightness and hue
static uint16_t col[LG * LG][3];             // each LED's color at the dot's three levels (dim edge, edge, middle)
static uint8_t noise_k[LG * LG];             // a fixed random number per LED (the dissolve, the sparkles)
static uint8_t hpal[256][3];                 // hue → full-saturation RGB
static uint16_t OFF_C[3];                    // a dark LED

static const uint8_t SPR[5][5] = {{0, 1, 2, 1, 0}, {1, 3, 3, 3, 1}, {2, 3, 3, 3, 2}, {1, 3, 3, 3, 1}, {0, 1, 2, 1, 0}};

static void panel_init() {
  for (int j = 0; j < LG; j++) {
    row_i0[j] = LG, row_i1[j] = -1;
    for (int i = 0; i < LG; i++) {
      const float u = i + 0.5f - LMID, w = j + 0.5f - LMID;
      if (u * u + w * w <= LRAD * LRAD) row_i0[j] = min<int>(row_i0[j], i), row_i1[j] = max<int>(row_i1[j], i);
    }
  }
  uint32_t s = 0x9E3779B9;
  for (int k = 0; k < LG * LG; k++) s ^= s << 13, s ^= s >> 17, s ^= s << 5, noise_k[k] = s >> 24;
  for (int h = 0; h < 256; h++) {
    const float x = h / 256.0f * 6;
    const int i = (int)x;
    const float f = x - i, q = 1 - f;
    float r, g, b;
    switch (i % 6) {
      case 0: r = 1, g = f, b = 0; break;
      case 1: r = q, g = 1, b = 0; break;
      case 2: r = 0, g = 1, b = f; break;
      case 3: r = 0, g = q, b = 1; break;
      case 4: r = f, g = 0, b = 1; break;
      default: r = 1, g = 0, b = q; break;
    }
    hpal[h][0] = 255 * r, hpal[h][1] = 255 * g, hpal[h][2] = 255 * b;
  }
  OFF_C[0] = 0, OFF_C[1] = halo_565(0x0A0A0A), OFF_C[2] = halo_565(0x161616);
}

// The LEDs' colors from val/hue: the cycling hue added, a white flash mixed in
static float ghue, flash;
static void compose() {
  const int gh = (int)ghue & 255, fl = (int)(flash * 256);
  for (int j = 0; j < LG; j++)
    for (int i = row_i0[j]; i <= row_i1[j]; i++) {
      const int k = j * LG + i, v = val[k];
      uint16_t *c = col[k];
      if (v < 8) {
        c[0] = OFF_C[0], c[1] = OFF_C[1], c[2] = OFF_C[2];
        continue;
      }
      const uint8_t *p = hpal[(hue[k] + gh) & 255];
      int r = p[0] * v >> 8, g = p[1] * v >> 8, b = p[2] * v >> 8;
      if (fl) r += (v - r) * fl >> 8, g += (v - g) * fl >> 8, b += (v - b) * fl >> 8;
      c[2] = halo_565((uint32_t)r << 16 | g << 8 | b);
      c[1] = halo_565((uint32_t)(r * 150 >> 8) << 16 | (g * 150 >> 8) << 8 | (b * 150 >> 8));
      c[0] = halo_565((uint32_t)(r * 60 >> 8) << 16 | (g * 60 >> 8) << 8 | (b * 60 >> 8));
    }
}

static void HALO_HOT draw() {
  for (int y = hb.y; y < hb.y + hb.rows; y++) {
    const int cy = y - LOFF;
    if (cy < 0) continue;
    const int j = cy / LP, sr = cy - j * LP - 1;
    if (j >= LG || (unsigned)sr > 4 || row_i0[j] > row_i1[j]) continue;
    const uint8_t *spr = SPR[sr];
    uint16_t *row = halo_row(y);
    const int ia = max<int>(row_i0[j], (hb.x0 - LOFF - 5) / LP), ib = min<int>(row_i1[j], (hb.x1 - LOFF - 1) / LP);
    for (int i = ia; i <= ib; i++) {
      const uint16_t *c = col[j * LG + i];
      const int x = LOFF + i * LP + 1;
      for (int q = 0; q < 5; q++) {
        const int l = spr[q], xx = x + q;
        if (l && xx >= hb.x0 && xx <= hb.x1) row[xx] = c[l - 1];
      }
    }
  }
}

// ---------- The microphones → the spectrum ----------
#define NB 32
#define FFT_N 1024
#define HOP 256
#define F_LO 60.0f
#define F_HI 10000.0f
#define RANGE 38.0f
#define TOP_MIN -50.0f
#define REF_DB 140.23f
static int rate = 22050;
static bool mic_ok;
static uint32_t mic_retry_at;
static float fre[FFT_N], fim[FFT_N], win[FFT_N], tw_c[FFT_N / 2], tw_s[FFT_N / 2];
static uint16_t rev[FFT_N];
static int16_t hist[FFT_N];
static int hist_at, fresh;
static int b_k0[NB], b_k1[NB];
static float b_w0[NB], b_w1[NB], b_tilt[NB], bdb[NB], tgt[NB], prev_lv[NB];
static bool tgt_new;
static float top = TOP_MIN;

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
static void fft_run() {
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

// ---------- Beats, tempo, drops ----------
static float fl_mean, fl_var;            // the onset function's running mean and variance (~0.8 s)
static uint32_t last_beat_ms;
static bool beat_flag;                   // a beat since the last frame
static float beat_str;                   // its strength 0..1
#define IOI_N 48                         // the tempo: intervals folded into 0.375–0.75 s (160–80 BPM), 48 bins
static float ioi[IOI_N];                 // a histogram of the intervals between each beat and the few before it
static uint32_t bt[6];                   // the last beats' times, ms
static int bt_n;
static float bpm;                        // 0 — no steady beat
static float loud_s = -90, loud_l = -90; // loudness: short (0.3 s) and long (6 s), dBFS
static bool drop_flag;
static bool log_beats;

static void onset(float flux, float loud, float dt) {
  const uint32_t now = millis();
  const float sd = sqrtf(fl_var);
  if (flux > fl_mean + 1.5f * sd + 0.06f && now - last_beat_ms > 330 && loud > TOP_MIN - 14) {
    const float s = halo_clamp01((flux - fl_mean) / (4 * sd + 0.12f));
    beat_str = fmaxf(beat_str, 0.25f + 0.75f * s), beat_flag = true;
    // The tempo: this beat's intervals to the ones before it (up to 2 s back), each folded into one octave, into a
    // histogram that fades by beats; its peak is the beat's period. Kick to kick agrees with itself, an off-beat that
    // got in spreads out
    for (int b = 0; b < IOI_N; b++) ioi[b] *= 0.88f;
    for (int n = 0; n < bt_n; n++) {
      float f = (now - bt[n]) / 1000.0f;
      if (f < 0.2f || f > 2.0f) continue;
      while (f < 0.375f) f *= 2;
      while (f >= 0.75f) f *= 0.5f;
      const float x = (f - 0.375f) / 0.375f * IOI_N, w = 1;
      for (int b = max(0, (int)x - 2); b <= min(IOI_N - 1, (int)x + 2); b++) ioi[b] += w * expf(-(b + 0.5f - x) * (b + 0.5f - x));
    }
    memmove(bt + 1, bt, 5 * sizeof(uint32_t)), bt[0] = now, bt_n = min(bt_n + 1, 6);
    int pk = 0;
    for (int b = 1; b < IOI_N; b++)
      if (ioi[b] > ioi[pk]) pk = b;
    if (bt_n >= 4 && ioi[pk] > 0.8f) {  // the peak's middle by a parabola through it and its neighbours
      const float l = pk > 0 ? ioi[pk - 1] : ioi[pk], r = pk < IOI_N - 1 ? ioi[pk + 1] : ioi[pk];
      const float den = l - 2 * ioi[pk] + r, off = den < 0 ? 0.5f * (l - r) / den : 0;
      bpm = 60 / (0.375f + (pk + 0.5f + off) / IOI_N * 0.375f);
    }
    last_beat_ms = now;
    if (log_beats) halo_logf("beat %.2f (flux %.2f, mean %.2f, sd %.2f) bpm %.0f\n", beat_str, flux, fl_mean, sd, bpm);
  }
  const float a = dt / 0.8f;
  fl_mean += (flux - fl_mean) * a;
  fl_var += ((flux - fl_mean) * (flux - fl_mean) - fl_var) * a;
  loud_s += (loud - loud_s) * (dt / 0.3f);
  loud_l += (loud - loud_l) * (dt / 6.0f);
  if (loud_s - loud_l > 7 && loud_s > TOP_MIN - 8) drop_flag = true, loud_l = loud_s - 2;  // (once per jump)
  if (now - last_beat_ms > 2500 && bt_n) bpm = 0, bt_n = 0, memset(ioi, 0, sizeof ioi);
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
  float mx = -200, tot = 0;
  for (int b = 0; b < NB; b++) {
    float p = 0;
    for (int k = b_k0[b]; k <= b_k1[b]; k++) {
      const float w = k == b_k0[b] ? b_w0[b] : k == b_k1[b] ? b_w1[b] : 1;
      p += w * (fre[k] * fre[k] + fim[k] * fim[k]);
    }
    tot += p;
    bdb[b] = 10 * log10f(p + 1e-3f) - REF_DB + b_tilt[b];
    mx = fmaxf(mx, bdb[b]);
  }
  const float want = fmaxf(TOP_MIN, mx + 3), dt = (float)HOP / rate;
  if (want > top) top += (want - top) * (1 - expf(-dt / 0.05f));
  else top = fmaxf(want, top - 4.0f * dt);
  const float floor_db = top - RANGE;
  float lv[NB], flux = 0;
  for (int b = 0; b < NB; b++) lv[b] = halo_clamp01((bdb[b] - floor_db) / RANGE);
  for (int b = 0; b < 6; b++) flux += fmaxf(0, lv[b] - prev_lv[b]);  // the lowest bands (60–140 Hz): the kick
  memcpy(prev_lv, lv, sizeof lv);
  onset(flux, 10 * log10f(tot + 1e-3f) - REF_DB, dt);
  for (int b = 0; b < NB; b++) {
    const float l = lv[b > 0 ? b - 1 : b], r = lv[b < NB - 1 ? b + 1 : b];
    const float v = 0.2f * l + 0.6f * lv[b] + 0.2f * r;
    if (!tgt_new || v > tgt[b]) tgt[b] = v;
  }
  tgt_new = true;
}

// ---------- What the music is doing, for the scenes ----------
static float lvl[NB];
static float E, BASS, TREB, K;  // the loudness, the bass, the treble (0..1, smoothed); the kick: 1 at a beat, decays

// ---------- Keyframes ----------
// A keyframe at (X, Y) (its LED units, a LED's middle at i + 0.5), frames f0 and f1 blended by bl: brightness, tone
static inline void HALO_HOT kf_at(const uint8_t *f0, const uint8_t *f1, float bl, float X, float Y, int &v, int &t) {
  const float fx = X - 0.5f, fy = Y - 0.5f;
  const int ix = halo_floor(fx), iy = halo_floor(fy);
  v = 0, t = 0;
  if (ix < -1 || iy < -1 || ix >= KF_G || iy >= KF_G) return;
  const float ax = fx - ix, ay = fy - iy;
  float s = 0, best = 0;
  for (int dy = 0; dy < 2; dy++)
    for (int dx = 0; dx < 2; dx++) {
      const int x = ix + dx, y = iy + dy;
      if ((unsigned)x >= KF_G || (unsigned)y >= KF_G) continue;
      const float w = (dx ? ax : 1 - ax) * (dy ? ay : 1 - ay);
      const int o = (y * KF_G + x) * 2;
      const float a = f0[o], b = f1[o], m = a + (b - a) * bl;
      s += w * m;
      if (w * m > best) best = w * m, t = bl < 0.5f ? f0[o + 1] : f1[o + 1];
    }
  v = (int)s;
}

// ---------- Scenes: each fills v (brightness) and h (hue) for every LED on the glass ----------
enum { SC_CROSS, SC_CAD, SC_ECG, SC_N };
static const char *const SC_NAMES[SC_N] = {"cross", "caduceus", "ecg"};

// CROSS
static float cr_phase, cr_spin, cr_tun;
static int cr_bg;
static void scene_cross(uint8_t *v, uint8_t *h, float dt, bool first, bool beat, float bs) {
  if (first) cr_bg ^= 1;
  if (beat) cr_spin += 0.5f * bs, cr_tun += 0.3f * bs;
  cr_spin *= expf(-dt / 0.5f);
  const float rps = 0.08f + 0.5f * E + cr_spin;  // turns a second (the frames cover half a turn)
  cr_phase = fmodf(cr_phase + 2 * CROSS_N * rps * dt, CROSS_N);
  cr_tun += dt * (0.3f + 1.4f * E);
  const int f0 = (int)cr_phase, f1 = (f0 + 1) % CROSS_N;
  const float bl = cr_phase - f0, zoom = 0.84f + 0.1f * E + 0.12f * K;
  const uint8_t *F0 = CROSS_KF[f0], *F1 = CROSS_KF[f1];
  const float amp = 40 + 130 * E + 70 * K, fg = 0.62f + 0.38f * halo_clamp01(E * 1.4f + K);
  for (int j = 0; j < LG; j++)
    for (int i = row_i0[j]; i <= row_i1[j]; i++) {
      const int k = j * LG + i;
      const float u = i + 0.5f - LMID, w = j + 0.5f - LMID;
      float bv;
      int bh;
      if (!cr_bg) {  // the tunnel of nested crosses: s — the half-width of the cross this LED lies on
        const float au = fabsf(u), aw = fabsf(w);
        const float s = fminf(fmaxf(au, aw * (1 / 3.0f)), fmaxf(au * (1 / 3.0f), aw));
        const float q = s * (1 / 2.6f) - cr_tun, f = q - floorf(q);
        bv = f < 0.38f ? amp * (1 - f * (1 / 0.38f)) : 0;
        bh = (int)(floorf(q) * 22 + s * 2);
      } else {  // a grid of little crosses, rippling out from the middle
        const float cu = floorf((u + 3.5f + 70) * (1 / 7.0f)), cw = floorf((w + 3.5f + 70) * (1 / 7.0f));
        const int a = (int)(u + 3.5f + 70) - (int)cu * 7 - 3, b = (int)(w + 3.5f + 70) - (int)cw * 7 - 3;
        const bool plus = (a == 0 && b >= -2 && b <= 2) || (b == 0 && a >= -2 && a <= 2);
        if (plus) {
          const float du = cu - 10, dw = cw - 10, d = halo_sqrt(du * du + dw * dw);
          const float l = 0.5f + 0.5f * sinf(d * 1.1f - cr_tun * 7);
          bv = (0.15f + 0.85f * l * l) * amp, bh = (int)(d * 20);
        } else bv = 0, bh = 0;
      }
      int kv, kt;
      kf_at(F0, F1, bl, KF_G * 0.5f + u / zoom, KF_G * 0.5f + w / zoom, kv, kt);
      const float al = halo_clamp01(kv * (1 / 40.0f)), fv = kv * fg;
      const float out = fmaxf(fv, bv * (1 - al));
      v[k] = (uint8_t)fminf(255, out);
      h[k] = al > 0.5f ? (uint8_t)(kt + 100) : (uint8_t)bh;
    }
}

// CADUCEUS
static float cd_phase, cd_spin;
struct Ring {
  float r, s;
  uint8_t h;
};
static Ring rings[6];
static uint8_t spk[LG * LG];
static void scene_cad(uint8_t *v, uint8_t *h, float dt, bool first, bool beat, float bs) {
  if (first) memset(spk, 0, sizeof spk), memset(rings, 0, sizeof rings);
  if (beat) {
    cd_spin += 0.35f * bs;
    int o = 0;
    for (int n = 1; n < 6; n++)
      if (rings[n].s < rings[o].s) o = n;
    rings[o] = {5, bs, (uint8_t)(millis() / 7)};
  }
  cd_spin *= expf(-dt / 0.6f);
  const float rps = 0.06f + 0.32f * E + cd_spin;
  cd_phase = fmodf(cd_phase + CAD_N * rps * dt, CAD_N);
  for (auto &r : rings)
    if (r.s > 0) r.r += (20 + 14 * E) * dt, r.s *= expf(-dt / 1.1f), r.s = r.r > 38 ? 0 : r.s;
  // the sparkles: fade, and new ones from the treble
  const int keep = (int)(256 * expf(-dt / 0.12f));
  for (int k = 0; k < LG * LG; k++) spk[k] = spk[k] * keep >> 8;
  static float owe;
  owe += TREB * TREB * 260 * dt;
  static uint32_t rs = 1;
  while (owe >= 1) {
    owe -= 1;
    rs ^= rs << 13, rs ^= rs >> 17, rs ^= rs << 5;
    spk[rs % (LG * LG)] = 255;
  }
  const int f0 = (int)cd_phase, f1 = (f0 + 1) % CAD_N;
  const float bl = cd_phase - f0, zoom = 0.9f + 0.06f * E + 0.09f * K;
  const uint8_t *F0 = CAD_KF[f0], *F1 = CAD_KF[f1];
  const float fg = 0.65f + 0.35f * halo_clamp01(E * 1.4f + K);
  for (int j = 0; j < LG; j++)
    for (int i = row_i0[j]; i <= row_i1[j]; i++) {
      const int k = j * LG + i;
      const float u = i + 0.5f - LMID, w = j + 0.5f - LMID, d = halo_sqrt(u * u + w * w);
      float bv = spk[k] * 0.7f;
      int bh = noise_k[k];
      for (const auto &r : rings) {
        if (r.s <= 0) continue;
        const float e = fabsf(d - r.r);
        if (e < 1.7f) {
          const float x = (1 - e * (1 / 1.7f)) * r.s * 230 * (1 - r.r * (1 / 40.0f));
          if (x > bv) bv = x, bh = r.h + (int)(d * 3);
        }
      }
      int kv, kt;
      kf_at(F0, F1, bl, KF_G * 0.5f + u / zoom, KF_G * 0.5f + w / zoom, kv, kt);
      const float al = halo_clamp01(kv * (1 / 40.0f)), fv = kv * fg;
      v[k] = (uint8_t)fminf(255, fmaxf(fv, bv * (1 - al)));
      h[k] = al > 0.5f ? (uint8_t)kt : (uint8_t)bh;
    }
}

// ECG
#define EC_BASE 6.0f   // the baseline's row from the middle (down)
#define EC_AMP 19.0f   // LED rows for an R wave of 1
static float ec_head, ec_lo[LG], ec_hi[LG], ec_last, ec_t;
static float ec_beats[3], ec_amp[3];  // the last beats' times (ec_t) and sizes
static uint32_t ec_noise = 7;
static inline float gauss(float x, float m, float s) {
  const float z = (x - m) / s;
  return expf(-0.5f * z * z);
}
static float ecg_at(float t) {  // the trace at time t (s): the complexes of the last beats, a little noise
  float y = 0;
  for (int n = 0; n < 3; n++) {
    const float x = t - ec_beats[n];
    if (x < 0 || x > 0.5f) continue;
    y += ec_amp[n] * (0.12f * gauss(x, 0.02f, 0.012f) - 0.15f * gauss(x, 0.05f, 0.006f) + 1.0f * gauss(x, 0.068f, 0.008f) -
                      0.32f * gauss(x, 0.086f, 0.008f) + 0.26f * gauss(x, 0.24f, 0.04f));
  }
  ec_noise ^= ec_noise << 13, ec_noise ^= ec_noise >> 17, ec_noise ^= ec_noise << 5;
  return y + (TREB * 0.05f + 0.006f) * ((ec_noise >> 24) / 128.0f - 1);
}
// 5 × 7 digits, '-', and a heart (7 × 7)
static const uint8_t FONT[11][7] = {
    {0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E}, {0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E},
    {0x0E, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1F}, {0x1F, 0x02, 0x04, 0x02, 0x01, 0x11, 0x0E},
    {0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02}, {0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E},
    {0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E}, {0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08},
    {0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E}, {0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C},
    {0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00}};
static const uint8_t HEART[7] = {0x36, 0x7F, 0x7F, 0x7F, 0x3E, 0x1C, 0x08};
static const uint8_t BPM_TXT[3][7] = {{0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E},
                                      {0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10},
                                      {0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11}};
static void glyph(uint8_t *v, uint8_t *h, const uint8_t *rows, int w, int x0, int y0, int bright, int hu) {
  for (int r = 0; r < 7; r++)
    for (int c = 0; c < w; c++)
      if (rows[r] >> (w - 1 - c) & 1) {
        const int x = x0 + c, y = y0 + r;
        if ((unsigned)x < LG && (unsigned)y < LG) v[y * LG + x] = bright, h[y * LG + x] = hu;
      }
}
static void scene_ecg(uint8_t *v, uint8_t *h, float dt, bool first, bool beat, float bs) {
  if (first) {
    for (int x = 0; x < LG; x++) ec_lo[x] = ec_hi[x] = 0;
    ec_head = 0, ec_last = 0;
  }
  ec_t += dt;
  if (beat) {
    memmove(ec_beats + 1, ec_beats, 2 * sizeof(float)), memmove(ec_amp + 1, ec_amp, 2 * sizeof(float));
    ec_beats[0] = ec_t, ec_amp[0] = 0.55f + 0.45f * bs;
  }
  // The sweep: LG columns in 2.4 s; each new column — the trace's range over its time (the spike is never missed)
  const float speed = LG / 2.4f, h0 = ec_head;
  ec_head += speed * dt;
  for (int c = (int)floorf(h0) + 1; c <= (int)floorf(ec_head); c++) {
    const int x = ((c % LG) + LG) % LG;
    const float ta = ec_t - dt + ((c - 1) - h0) / speed, tb = ec_t - dt + (c - h0) / speed;
    float lo = ec_last, hi = ec_last;
    for (int s = 1; s <= 8; s++) {
      const float y = ecg_at(ta + (tb - ta) * s / 8);
      lo = fminf(lo, y), hi = fmaxf(hi, y), ec_last = y;
    }
    ec_lo[x] = lo, ec_hi[x] = hi;
  }
  if (ec_head >= LG) ec_head -= LG;
  const int head = (int)ec_head;
  const int gh = (int)(ec_t * 20);
  for (int j = 0; j < LG; j++)
    for (int i = row_i0[j]; i <= row_i1[j]; i++) {
      const int k = j * LG + i;
      const float w = j + 0.5f - LMID - EC_BASE;
      const int age = ((head - i) % LG + LG) % LG;  // columns since it was written
      float out = 0;
      if (age < LG - 4) {  // (4 columns ahead of the head: erased)
        const float y0 = -ec_hi[i] * EC_AMP - 0.5f, y1 = -ec_lo[i] * EC_AMP + 0.5f;  // (up is negative)
        const float dd = w < y0 ? y0 - w : w > y1 ? w - y1 : 0;
        const float a = 1 - 0.82f * age / (float)LG;
        if (dd < 0.5f) out = 255 * a;
        else if (dd < 1.5f) out = 90 * a;
        if (age == 0) out = fminf(255, out * 1.3f + 40 * (dd < 2.5f));
      }
      const bool grid = ((i + 3) % 11 == 0) || (((int)(w + 200) + 2) % 11 == 0);
      if (out < 16 && grid) out = 16;
      v[k] = (uint8_t)out, h[k] = (uint8_t)(i * 4 + gh);
    }
  // The tempo above: a heart that beats with the kick, three digits; "BPM" under the trace
  const int top_y = 7, hv = 150 + (int)(105 * K);
  glyph(v, h, HEART, 7, 17, top_y, hv, 240);
  const int b = (int)(bpm + 0.5f);
  for (int d = 0; d < 3; d++) {
    const int dig = bpm <= 0 ? 10 : (d == 0 ? b / 100 : d == 1 ? b / 10 % 10 : b % 10);
    if (bpm > 0 && d == 0 && b < 100) continue;
    glyph(v, h, FONT[dig], 5, 27 + d * 7, top_y, 230, 200);
  }
  for (int l = 0; l < 3; l++) glyph(v, h, BPM_TXT[l], 5, 23 + l * 7, 53, 120, 200);
}

static void scene_render(int s, uint8_t *v, uint8_t *h, float dt, bool first, bool beat, float bs) {
  if (s == SC_CROSS) scene_cross(v, h, dt, first, beat, bs);
  else if (s == SC_CAD) scene_cad(v, h, dt, first, beat, bs);
  else scene_ecg(v, h, dt, first, beat, bs);
}

// ---------- The show ----------
static uint8_t va[LG * LG], ha[LG * LG], vb[LG * LG], hb2[LG * LG];
static int scene = SC_CROSS, scene_to = -1, scene_beats;
static float trans, scene_age;
static bool scene_first = true, next_first;
static volatile int cmd_scene = -1;
static volatile uint32_t pf_upd, pf_upd_n, pf_draw, pf_audio, pf_scene, pf_comp;

static void go(int s) {  // start the dissolve into scene s
  if (scene_to >= 0 || s == scene) return;
  scene_to = s, trans = 0, next_first = true;
  ghue += 70;
}

static void update(float dt) {
  const uint32_t u0 = esp_cpu_get_cycle_count();
  halo_finger_update();
  if (halo_finger.tap || halo_boot_click()) go((scene + 1) % SC_N);
  if (cmd_scene >= 0) go(cmd_scene), cmd_scene = -1;

  if (!mic_ok && millis() - mic_retry_at > 2000) {
    mic_retry_at = millis();
    const int r = halo_mic_begin(22050);
    if (r > 0) mic_ok = true, rate = r, bands_init();
  }
  int16_t buf[256];
  int got, runs = 0;
  while ((got = halo_mic_read(buf, 256)) > 0)
    for (int i = 0; i < got; i++) {
      hist[hist_at] = buf[i], hist_at = (hist_at + 1) & (FFT_N - 1);
      if (++fresh >= HOP) {
        fresh = 0;
        if (runs++ < 2) analyze();
      }
    }
  const float up = 1 - expf(-dt / 0.02f);
  for (int b = 0; b < NB; b++) {
    const float t = tgt[b];
    lvl[b] = t > lvl[b] ? lvl[b] + (t - lvl[b]) * up : fmaxf(t, lvl[b] - 1.6f * dt);
  }
  tgt_new = false;
  const uint32_t u1 = esp_cpu_get_cycle_count();
  pf_audio += u1 - u0;
  float e = 0, bs = 0, tr = 0;
  for (int b = 0; b < NB; b++) e += lvl[b];
  for (int b = 0; b < 6; b++) bs += lvl[b];
  for (int b = 20; b < NB; b++) tr += lvl[b];
  const float ke = 1 - expf(-dt / 0.08f);
  E += (e / NB - E) * ke, BASS += (bs / 6 - BASS) * ke, TREB += (tr / 12 - TREB) * ke;
  const bool beat = beat_flag;
  const float str = beat_str;
  beat_flag = false, beat_str = 0;
  K *= expf(-dt / 0.16f);
  flash *= expf(-dt / 0.07f);
  if (beat) {
    K = fmaxf(K, str), ghue += 6 * str, scene_beats++;
    if (str > 0.7f) flash = fmaxf(flash, 0.3f * (str - 0.6f) / 0.4f);
  }
  ghue += dt * (5 + 28 * E);
  if (ghue >= 256) ghue -= 256;

  // Change the scene: 16 beats (and 8 s at least), a drop (after 4 s), or 30 s without either
  scene_age += dt;
  if (scene_to < 0) {
    if ((scene_beats >= 16 && scene_age > 8) || (drop_flag && scene_age > 4) || scene_age > 30) go((scene + 1) % SC_N);
  }
  drop_flag = false;

  scene_render(scene, va, ha, dt, scene_first, beat, str);
  scene_first = false;
  if (scene_to >= 0) {
    scene_render(scene_to, vb, hb2, dt, next_first, beat, str);
    next_first = false;
    trans += dt / 0.5f;
    const int cut = (int)(trans * 256);
    for (int k = 0; k < LG * LG; k++) {
      const bool b = noise_k[k] < cut;
      val[k] = b ? vb[k] : va[k], hue[k] = b ? hb2[k] : ha[k];
    }
    if (trans >= 1) scene = scene_to, scene_to = -1, scene_age = 0, scene_beats = 0;
  } else {
    memcpy(val, va, sizeof val), memcpy(hue, ha, sizeof hue);
  }
  const uint32_t u2 = esp_cpu_get_cycle_count();
  pf_scene += u2 - u1;
  compose();
  pf_comp += esp_cpu_get_cycle_count() - u2;
  halo_damage_all();
  pf_upd += esp_cpu_get_cycle_count() - u0, pf_upd_n++;
}

void setup() {
  panel_init();
  fft_init();
  bands_init();
  HaloConfig cfg;
  cfg.name = "rave";
  cfg.brightness = 220;
  halo_begin(update, draw, cfg);
  const int r = halo_mic_begin(22050);
  mic_ok = r > 0, mic_retry_at = millis();
  if (mic_ok) rate = r, bands_init();
  halo_command("scene", [](const char *a) { cmd_scene = constrain(atoi(a), 0, SC_N - 1); });
  halo_command("beats", [](const char *) { log_beats = !log_beats; });
  halo_command("dbg", [](const char *) {
    halo_logf("rave: scene %s (%.1f s, %d beats), E %.2f bass %.2f treble %.2f, bpm %.0f, top %.1f, loud %.1f/%.1f, mic %s\n",
              SC_NAMES[scene], scene_age, scene_beats, E, BASS, TREB, bpm, top, loud_s, loud_l, mic_ok ? "on" : "OFF");
  });
  halo_command("perf", [](const char *) {
    const float n = pf_upd_n ? 240000.0f * pf_upd_n : 1;
    halo_logf("rave: update %.2f ms (audio %.2f, %s %.2f, compose %.2f) over %lu\n", pf_upd / n, pf_audio / n,
              SC_NAMES[scene], pf_scene / n, pf_comp / n, (unsigned long)pf_upd_n);
    pf_upd = pf_upd_n = pf_audio = pf_scene = pf_comp = 0;
  });
  halo_logf("rave: mic %s, %d Hz; keyframes: cross %d, caduceus %d\n", mic_ok ? "on" : "FAILED", rate, CROSS_N, CAD_N);
}

void loop() {
  halo_loop();
}
