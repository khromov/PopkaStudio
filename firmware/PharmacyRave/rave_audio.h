// rave_audio.h — from the microphones' samples to A (rave.h): a 1024-point FFT every 256 samples (22 050 Hz) → 32 bands,
// 60 Hz … 10 kHz on a log scale, with automatic gain; the beats — the lowest bands' spectral flux over an adaptive
// threshold (330 ms apart at least); the tempo — the peak of a fading histogram of the intervals between recent beats,
// each folded into 80–160 BPM; a drop — the short loudness jumping well over the long one. The same on the board
// (samples from halo_mic_read) and in the simulator (from a WAV): audio_push the samples as they come, audio_frame once a
// frame. tools/rave_beats.py is this in Python.
#pragma once
#include "rave.h"
#ifdef ARDUINO
#include "dsps_fft2r.h"  // (Espressif's FFT: the S3's vector instructions, ~6x the plain loop below)
#endif

#define FFT_N 1024
#define HOP 256
#define F_LO 60.0f
#define F_HI 10000.0f
#define RANGE 38.0f     // dB from an empty band to a full one
#define TOP_MIN -50.0f  // the most gain: a full band is never quieter than this (dBFS) — a quiet room stays dark
#define REF_DB 140.23f  // a full-scale sine's power in a band: 10·lg(1.5 · (32768 · 1024 / 4)²)

static int au_rate = 22050;
static float fre[FFT_N], fim[FFT_N], au_win[FFT_N], tw_c[FFT_N / 2], tw_s[FFT_N / 2];
static uint16_t au_rev[FFT_N];
static int16_t au_hist[FFT_N];
static int au_at, au_fresh, au_runs;
static int b_k0[NB], b_k1[NB];
static float b_w0[NB], b_w1[NB], b_tilt[NB], bdb[NB], au_tgt[NB], au_prev[NB];
static bool au_tgt_new;
#ifdef ARDUINO
static float au_fc[2 * FFT_N] __attribute__((aligned(16)));  // (re, im) pairs for esp-dsp
static bool au_dsp;
#endif
static float au_top = TOP_MIN;
static float fl_mean, fl_var;
static uint32_t last_beat_ms;
static bool au_beat, au_drop, log_beats, au_warm;  // (au_warm: the loudness averages start from the first real value)
static uint32_t au_warm_ms, au_drop_ms;            // when the sound started; the last drop (one in 4 s at most)
static void (*rave_logf)(const char *fmt, ...);  // where "beats" logs (the board: halo_logf)
static float au_str;
#define IOI_N 48
static float ioi[IOI_N];
static uint32_t bt[6];
static int bt_n;

static void audio_init(int rate) {
  au_rate = rate;
#ifdef ARDUINO
  if (!au_dsp) au_dsp = dsps_fft2r_init_fc32(nullptr, FFT_N) == ESP_OK;
#endif
  int bits = 0;
  while ((1 << bits) < FFT_N) bits++;
  for (int i = 0; i < FFT_N; i++) {
    int r = 0;
    for (int b = 0; b < bits; b++)
      if (i >> b & 1) r |= 1 << (bits - 1 - b);
    au_rev[i] = r;
    au_win[i] = 0.5f - 0.5f * cosf(2 * RPI * i / FFT_N);
  }
  for (int i = 0; i < FFT_N / 2; i++) tw_c[i] = cosf(2 * RPI * i / FFT_N), tw_s[i] = -sinf(2 * RPI * i / FFT_N);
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
  A.loud_s = A.loud_l = -90;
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

static void onset(float flux, float loud, float dt, uint32_t now) {
  const float sd = sqrtf(fl_var);
  if (flux > fl_mean + 1.5f * sd + 0.06f && now - last_beat_ms > 330 && loud > TOP_MIN - 14) {
    const float s = rclamp01((flux - fl_mean) / (4 * sd + 0.12f));
    au_str = rmax(au_str, 0.25f + 0.75f * s), au_beat = true;
    // The tempo: this beat's intervals to the ones before it (up to 2 s back), each folded into one octave, into a
    // histogram that fades by beats; its peak is the beat's period. Kick to kick agrees with itself, an off-beat that
    // got in spreads out
    for (int b = 0; b < IOI_N; b++) ioi[b] *= 0.88f;
    for (int n = 0; n < bt_n; n++) {
      float f = (now - bt[n]) / 1000.0f;
      if (f < 0.2f || f > 2.0f) continue;
      while (f < 0.375f) f *= 2;
      while (f >= 0.75f) f *= 0.5f;
      const float x = (f - 0.375f) / 0.375f * IOI_N;
      for (int b = (int)x - 2 < 0 ? 0 : (int)x - 2; b <= ((int)x + 2 > IOI_N - 1 ? IOI_N - 1 : (int)x + 2); b++)
        ioi[b] += expf(-(b + 0.5f - x) * (b + 0.5f - x));
    }
    memmove(bt + 1, bt, 5 * sizeof(uint32_t)), bt[0] = now, bt_n = bt_n < 6 ? bt_n + 1 : 6;
    int pk = 0;
    for (int b = 1; b < IOI_N; b++)
      if (ioi[b] > ioi[pk]) pk = b;
    if (bt_n >= 4 && ioi[pk] > 0.8f) {
      const float l = pk > 0 ? ioi[pk - 1] : ioi[pk], r = pk < IOI_N - 1 ? ioi[pk + 1] : ioi[pk];
      const float den = l - 2 * ioi[pk] + r, off = den < 0 ? 0.5f * (l - r) / den : 0;
      A.bpm = 60 / (0.375f + (pk + 0.5f + off) / IOI_N * 0.375f);
    }
    // A drop is also the beat coming back strong after a breakdown (2.5 s or more without one, the music still there):
    // after a riser the loudness hardly jumps, the kick does
    if (last_beat_ms && now - last_beat_ms > 2500 && au_str >= 0.5f && A.loud_l > TOP_MIN - 12 && now - au_drop_ms > 4000)
      au_drop = true, au_drop_ms = now;
    last_beat_ms = now;
    if (log_beats && rave_logf) rave_logf("beat %.2f (flux %.2f, mean %.2f, sd %.2f) bpm %.0f\n", au_str, flux, fl_mean, sd, A.bpm);
  }
  const float a = dt / 0.8f;
  fl_mean += (flux - fl_mean) * a;
  fl_var += ((flux - fl_mean) * (flux - fl_mean) - fl_var) * a;
  if (!au_warm) A.loud_s = A.loud_l = loud, au_warm = true, au_warm_ms = now;  // (from -90 the first sound would look like a drop)
  A.loud_s += (loud - A.loud_s) * (dt / 0.3f);
  A.loud_l += (loud - A.loud_l) * (dt / 6.0f);
  if (now - au_warm_ms < 3000) A.loud_l = A.loud_s;  // (the first 3 s: the long average follows, no jump builds up)
  if (A.loud_s - A.loud_l > 7 && A.loud_s > TOP_MIN - 8 && now - au_warm_ms > 3000 && now - au_drop_ms > 4000)
    au_drop = true, au_drop_ms = now, A.loud_l = A.loud_s - 2;  // (once per jump; not while the averages settle)
  if (now - last_beat_ms > 2500 && bt_n) A.bpm = 0, bt_n = 0, memset(ioi, 0, sizeof ioi);
}

static void analyze(uint32_t now) {
  float mean = 0;
  for (int i = 0, j = au_at; i < FFT_N; i++, j = (j + 1) & (FFT_N - 1)) mean += au_hist[j];
  mean *= 1.0f / FFT_N;
#ifdef ARDUINO
  const bool dsp = au_dsp;
#else
  const bool dsp = false;
#endif
  if (dsp) {
#ifdef ARDUINO
    for (int i = 0, j = au_at; i < FFT_N; i++, j = (j + 1) & (FFT_N - 1))
      au_fc[2 * i] = (au_hist[j] - mean) * au_win[i], au_fc[2 * i + 1] = 0;
    dsps_fft2r_fc32(au_fc, FFT_N);
    dsps_bit_rev_fc32(au_fc, FFT_N);
    for (int k = 0; k <= b_k1[NB - 1]; k++) fre[k] = au_fc[2 * k], fim[k] = au_fc[2 * k + 1];
#endif
  } else {
    for (int i = 0, j = au_at; i < FFT_N; i++, j = (j + 1) & (FFT_N - 1)) {
      const int r = au_rev[i];
      fre[r] = (au_hist[j] - mean) * au_win[i], fim[r] = 0;
    }
    fft_run();
  }
  float mx = -200, tot = 0;
  for (int b = 0; b < NB; b++) {
    float p = 0;
    for (int k = b_k0[b]; k <= b_k1[b]; k++) {
      const float w = k == b_k0[b] ? b_w0[b] : k == b_k1[b] ? b_w1[b] : 1;
      p += w * (fre[k] * fre[k] + fim[k] * fim[k]);
    }
    tot += p;
    bdb[b] = 10 * log10f(p + 1e-3f) - REF_DB + b_tilt[b];
    mx = rmax(mx, bdb[b]);
  }
  const float want = rmax(TOP_MIN, mx + 3), dt = (float)HOP / au_rate;
  if (want > au_top) au_top += (want - au_top) * (1 - expf(-dt / 0.05f));
  else au_top = rmax(want, au_top - 4.0f * dt);
  const float floor_db = au_top - RANGE;
  float lv[NB], flux = 0;
  for (int b = 0; b < NB; b++) lv[b] = rclamp01((bdb[b] - floor_db) / RANGE);
  for (int b = 0; b < 6; b++) flux += rmax(0, lv[b] - au_prev[b]);  // the lowest bands (60–140 Hz): the kick
  memcpy(au_prev, lv, sizeof lv);
  onset(flux, 10 * log10f(tot + 1e-3f) - REF_DB, dt, now);
  for (int b = 0; b < NB; b++) {
    const float l = lv[b > 0 ? b - 1 : b], r = lv[b < NB - 1 ? b + 1 : b];
    const float v = 0.2f * l + 0.6f * lv[b] + 0.2f * r;
    if (!au_tgt_new || v > au_tgt[b]) au_tgt[b] = v;
  }
  au_tgt_new = true;
}

// Samples as they come (mono 16-bit, au_rate); now — ms. At most 2 spectra a frame (after a stall the rest are skipped)
static void audio_push(const int16_t *s, int n, uint32_t now) {
  for (int i = 0; i < n; i++) {
    au_hist[au_at] = s[i], au_at = (au_at + 1) & (FFT_N - 1);
    if (++au_fresh >= HOP) {
      au_fresh = 0;
      if (au_runs++ < 2) analyze(now);
    }
  }
}
// Once a frame: A from what was heard since the last one
static void audio_frame(float dt, uint32_t now) {
  au_runs = 0;
  A.t += dt;
  const float up = 1 - expf(-dt / 0.02f);
  for (int b = 0; b < NB; b++) {
    const float t = au_tgt[b];
    A.lvl[b] = t > A.lvl[b] ? A.lvl[b] + (t - A.lvl[b]) * up : rmax(t, A.lvl[b] - 1.6f * dt);
  }
  au_tgt_new = false;
  float e = 0, bs = 0, md = 0, tr = 0;
  for (int b = 0; b < NB; b++) e += A.lvl[b];
  for (int b = 0; b < 6; b++) bs += A.lvl[b];
  for (int b = 8; b < 20; b++) md += A.lvl[b];
  for (int b = 20; b < NB; b++) tr += A.lvl[b];
  const float ke = 1 - expf(-dt / 0.08f);
  A.E += (e / NB - A.E) * ke, A.BASS += (bs / 6 - A.BASS) * ke, A.MID += (md / 12 - A.MID) * ke;
  A.TREB += (tr / 12 - A.TREB) * ke;
  A.beat = au_beat, A.beat_str = au_str, A.drop = au_drop;
  au_beat = au_drop = false, au_str = 0;
  A.K *= expf(-dt / 0.16f);
  if (A.beat) A.K = rmax(A.K, A.beat_str), A.beats++;
  const int32_t since = (int32_t)(now - last_beat_ms);  // (a beat stamped by sample time can be a little after now)
  A.since_beat = since > 0 ? since / 1000.0f : 0;
}
