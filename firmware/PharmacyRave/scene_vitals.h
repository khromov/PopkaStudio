// scene_vitals.h — VITALS: a bedside monitor laid out for the round glass — the ECG (its QRS fires on each kick), the
// pulse-ox pleth (riding the bass), a capnograph breathing with the loudness, and their numbers: HR (the tempo), SpO2 %,
// RR, the blood pressure. In a breakdown the patient arrests: the ECG flatlines, the numbers fall, the heart breaks,
// ASYSTOLE flashes with the rim; as it builds a defibrillator charges (the rim fills round the glass, the letters light
// up, the joules count up, arcs leak across the glass); on the drop — or the first strong beat after the breakdown —
// CLEAR!: a full-panel blast, lightning between the paddles, a shock wave, the traces jolt and restart racing. In silence
// the patient sleeps (a slow resting pulse, no alarm). The traces go through the warp; the shared background runs dim
// behind them (heavier after the shock).
#pragma once

#define VT_SPEED (LG / 2.6f)  // the ECG's and the pleth's sweep, columns a second (the capnograph: half; racing: up to 3×)
#define VT_ECG_B 26.0f        // each trace's baseline row and LED rows for a value of 1
#define VT_ECG_A 12.5f
#define VT_PL_B 41.0f
#define VT_PL_A 7.0f
#define VT_RS_B 51.5f
#define VT_RS_A 6.0f
#define VT_NX 45  // the pleth and the capnograph use columns below this (their numbers on the right)
enum { VT_H_ECG = 85, VT_H_PL = 140, VT_H_RS = 40, VT_H_AL = 0, VT_H_BOLT = 170, VT_H_BP = 200 };

static float vt_t, vt_quiet, vt_dead, vt_sleep, vt_charge, vt_shock = 99, vt_race, vt_head[2], vt_rph, vt_rrate, vt_es;
static float vt_bass, vt_hr, vt_spo2 = 98, vt_rr = 14, vt_jolt, vt_bolt_v, vt_bolt_tm, vt_sleep_nx, vt_art = -99;
static float vt_ival = 0.47f, vt_sys = 120, vt_dia = 80, vt_rim, vt_bgk = 0.42f, vt_fx, vt_fy, vt_fr, vt_pk;
static float vt_tr[3][2][LG];  // each trace's columns: top, bottom (rows from its baseline, up is negative)
static float vt_last[3];
static uint8_t vt_hot[2][LG];     // how hot each column was written (the kick), per sweep
static float vt_bt[4], vt_ba[4];  // the last beats (vt_t) and their sizes
static uint8_t vt_bmap[LN / 4];  // the lightning, drawn in step: 2 bits an LED (3 — its core, 2 — its glow, 1 — a dark edge)
static int vt_headi[2], vt_f, vt_shy[3], vt_shx, vt_lit, vt_rimm;  // vt_rimm: 0 kick, 1 shock, 2 charge, 3 alarm
static char vt_s_hr[6], vt_s_sp[6], vt_s_rr[6], vt_s_bot[10], vt_s_msg[10];
static bool vt_msg_on, vt_hr_on, vt_bot_on;
static uint8_t vt_msg_h, vt_bot_h;
static const uint8_t VT_HEART_BROKEN[7] = {0x36, 0x77, 0x7B, 0x77, 0x2E, 0x14, 0x08};

static inline float vt_g(float x, float m, float s) {
  const float z = (x - m) / s;
  return expf(-0.5f * z * z);
}
static float vitals_ecg(float t) {  // the ECG at time t: the complexes of the last beats, the defib's artifact, noise
  float y = 0;
  for (int n = 0; n < 4; n++) {
    const float x = t - vt_bt[n];
    if (x < 0 || x > 0.5f) continue;
    y += vt_ba[n] * (0.12f * vt_g(x, 0.02f, 0.012f) - 0.15f * vt_g(x, 0.05f, 0.006f) + 1.0f * vt_g(x, 0.068f, 0.008f) -
                     0.32f * vt_g(x, 0.086f, 0.008f) + 0.26f * vt_g(x, 0.24f, 0.04f));
  }
  const float x = t - vt_art;
  if (x >= 0 && x < 0.9f) y += x < 0.03f ? 3 : x < 0.06f ? -1.6f : 1.2f * expf(-(x - 0.06f) / 0.16f) * sinf((x - 0.06f) * 48);
  return y + (A.TREB * 0.05f + 0.01f) * (rrandf() * 2 - 1);
}
static float vitals_pl(float t) {  // the pleth: a pulse a little after each beat, as big as the bass
  float y = 0;
  for (int n = 0; n < 4; n++) {
    const float x = t - vt_bt[n] - 0.1f;
    if (x < 0 || x > 1.0f) continue;
    const float p = x < 0.11f ? (x / 0.11f) * (x / 0.11f) * (3 - 2 * x / 0.11f)
                              : expf(-(x - 0.11f) / 0.2f) + 0.3f * vt_g(x, 0.34f, 0.045f);
    y += vt_ba[n] * p;
  }
  y *= 0.35f + 0.75f * vt_bass;
  const float x = t - vt_art;
  if (x >= 0 && x < 0.6f) y += x < 0.04f ? 2.5f : 1.0f * expf(-(x - 0.04f) / 0.12f) * sinf((x - 0.04f) * 40);
  return y + 0.006f * (rrandf() * 2 - 1);
}
static float vitals_rs(float t) {  // the capnograph: flat-topped breaths, as deep as the loudness
  const float ph = vt_rph - (vt_t - t) * vt_rrate, s = sinf(ph);
  float y = rclamp01(s * 2.2f + 0.45f) * (0.3f + 1.4f * vt_es) * (0.88f + 0.12f * sinf(ph - 0.9f));
  const float x = t - vt_art;
  if (x >= 0 && x < 0.5f) y += x < 0.05f ? 2.0f : 0.8f * expf(-(x - 0.05f) / 0.1f) * sinf((x - 0.05f) * 35);
  return y;
}
static void vitals_beat(float amp) {
  memmove(vt_bt + 1, vt_bt, 3 * sizeof(float)), memmove(vt_ba + 1, vt_ba, 3 * sizeof(float));
  vt_bt[0] = vt_t, vt_ba[0] = amp, vt_pk = rmax(vt_pk, amp);
}
static inline void vt_bset(int i, int j, int lvl) {
  if ((unsigned)i >= LG || (unsigned)j >= LG) return;
  const int k = j * LG + i, s = (k & 3) * 2;
  if (lvl > (vt_bmap[k >> 2] >> s & 3)) vt_bmap[k >> 2] = (uint8_t)((vt_bmap[k >> 2] & ~(3 << s)) | lvl << s);
}
static void vitals_bolts(int n) {  // jagged lightning across the glass, paddle to paddle (some top to bottom)
  memset(vt_bmap, 0, sizeof vt_bmap);
  for (int b = 0; b < n; b++) {
    const bool vert = b == 2 || (rrand() & 3) == 0;
    float kn[17], y = LMID + (rrandf() * 2 - 1) * 16;
    for (int q = 0; q < 17; q++) kn[q] = y, y += (rrandf() * 2 - 1) * 8 + (LMID - y) * 0.1f;
    float prev = kn[0];
    for (int c = 0; c < LG; c++) {
      const float f = c * (16.0f / LG);
      const int q = (int)f;
      const float yc = kn[q] + (kn[q + 1] - kn[q]) * (f - q) + (int)(rrand() % 3) - 1;
      const int lo = rfloor(rmin(prev, yc) + 0.5f), hi = rfloor(rmax(prev, yc) + 0.5f);
      for (int s = lo - 2; s <= hi + 2; s++) {
        const int d = s < lo ? lo - s : s > hi ? s - hi : 0, lvl = 3 - d;
        if (vert) vt_bset(s, c, lvl);
        else vt_bset(c, s, lvl);
      }
      prev = yc;
    }
  }
}
// One sweep: each new column gets each of its traces' range over that column's time (a spike is never missed)
static void vitals_sweep(int hd, float speed, float dt) {
  const float h0 = vt_head[hd];
  vt_head[hd] += speed * dt;
  static const float amp[3] = {VT_ECG_A, VT_PL_A, VT_RS_A};
  const int q0 = hd ? 2 : 0, q1 = hd ? 3 : 2;
  for (int c = rfloor(h0) + 1; c <= rfloor(vt_head[hd]); c++) {
    const int x = ((c % LG) + LG) % LG;
    const float ta = vt_t - dt + ((c - 1) - h0) / speed, tb = vt_t - dt + (c - h0) / speed;
    for (int q = q0; q < q1; q++) {
      float lo = vt_last[q], hi = lo;
      for (int s = 1; s <= 6; s++) {
        const float tt = ta + (tb - ta) * s / 6, y = q == 0 ? vitals_ecg(tt) : q == 1 ? vitals_pl(tt) : vitals_rs(tt);
        lo = rmin(lo, y), hi = rmax(hi, y), vt_last[q] = y;
      }
      vt_tr[q][0][x] = -hi * amp[q] - 0.5f, vt_tr[q][1][x] = -lo * amp[q] + 0.5f;
    }
    vt_hot[hd][x] = clamp8(rmax(150 + 105 * rmax(A.K, vt_race * 0.8f), 225 * vt_dead));
  }
  while (vt_head[hd] >= LG) vt_head[hd] -= LG;
  vt_headi[hd] = (int)vt_head[hd];
}
static void vitals_enter() {
  memset(vt_tr, 0, sizeof vt_tr), memset(vt_hot, 0, sizeof vt_hot), memset(vt_last, 0, sizeof vt_last);
  for (int n = 0; n < 4; n++) vt_bt[n] = -99, vt_ba[n] = 0;
  vt_head[0] = vt_head[1] = 0, vt_quiet = 0, vt_dead = 0, vt_sleep = 0, vt_charge = 0, vt_shock = 99, vt_race = 0;
  vt_jolt = 0, vt_bolt_v = 0, vt_art = -99, vt_hr = A.bpm > 0 ? A.bpm : 120;
}
static void vitals_step(float dt) {
  vt_t += dt, vt_f++;
  if (vt_t > 1000) {  // (keep the times small: a float's precision)
    vt_t -= 1000, vt_art -= 1000;
    for (int n = 0; n < 4; n++) vt_bt[n] -= 1000;
  }
  // ---- The story: alive (beats) / arrest (sound, no beats) / asleep (silence); charging; the shock
  const float sound = rclamp01((A.loud_s + 68) / 8), rise = rclamp01((A.loud_s - A.loud_l + 3) / 6);
  vt_quiet += dt, vt_shock += dt;
  bool shock = false;
  if (A.beat) {
    if (vt_charge >= 0.5f && A.beat_str >= 0.35f) shock = true;  // the first strong beat back
    if (vt_quiet > 0.3f && vt_quiet < 1.3f) vt_ival += (vt_quiet - vt_ival) * 0.3f;
    vt_quiet = 0;
    vitals_beat(0.55f + 0.6f * A.beat_str);
  }
  if (A.drop && vt_shock > 1.5f) shock = true;
  if (shock) {
    vt_shock = 0, vt_charge = 0, vt_dead = 0, vt_race = 1, vt_jolt = 1, vt_art = vt_t, vt_bolt_tm = 0, vt_hr = 0;
  } else if (A.drop) vt_jolt = rmax(vt_jolt, 0.6f), vitals_bolts(2), vt_bolt_v = 1;  // (a drop right after a shock)
  const float dead_to = vt_quiet > 1.2f ? sound : 0, sleep_to = vt_quiet > 1.5f ? 1 - sound : 0;
  vt_dead += (dead_to - vt_dead) * (1 - expf(-dt / (dead_to > vt_dead ? 0.35f : 0.12f)));
  vt_sleep += (sleep_to - vt_sleep) * (1 - expf(-dt / 0.6f));
  if (vt_dead > 0.8f && vt_quiet > 2.3f) vt_charge = rmin(1, vt_charge + dt * (0.45f + 0.7f * A.TREB + 0.6f * rise));
  else if (vt_dead < 0.3f) vt_charge = rmax(0, vt_charge - dt * 0.6f);  // (a weak beat back: it holds a while)
  if (vt_sleep > 0.5f && (vt_sleep_nx -= dt) <= 0) vitals_beat(0.45f), vt_sleep_nx = 1.0f;  // a resting 60 BPM
  vt_race *= expf(-dt / 1.6f), vt_jolt *= expf(-dt / 0.25f), vt_pk *= expf(-dt / 0.16f);
  for (int b = 0; b < 3; b++) vt_shy[b] = (int)rfloor((rrandf() * 2 - 1) * 4 * vt_jolt + 0.5f);
  vt_shx = (int)rfloor((rrandf() * 2 - 1) * 3 * vt_jolt + 0.5f);
  // The lightning: in the shock, re-struck every few frames; when charged, faint arcs leak across now and then
  if (vt_shock < 0.6f) {
    if ((vt_bolt_tm -= dt) <= 0) vitals_bolts(3), vt_bolt_tm = 0.05f;
    vt_bolt_v = rrandf() < 0.2f ? 0 : 1 - 0.5f * vt_shock / 0.6f;  // (flickering)
  } else {
    vt_bolt_v *= expf(-dt / 0.05f);
    if (vt_charge > 0.6f && rrandf() < dt * (1 + 6 * vt_charge * vt_charge + 8 * rise))
      vitals_bolts(1), vt_bolt_v = 0.3f + 0.4f * vt_charge * rrandf();
  }
  // ---- The signals and the sweeps
  vt_es += (A.E - vt_es) * (1 - expf(-dt / 0.5f));
  float bs = 0;
  for (int b = 0; b < 6; b++) bs += A.lvl[b];
  vt_bass += (bs / 6 - vt_bass) * (1 - expf(-dt / 0.15f));
  vt_rr += ((vt_sleep > 0.5f ? 12 : 10 + 26 * vt_es) - vt_rr) * (1 - expf(-dt / 0.8f));
  vt_rrate = vt_rr / 60 * 2 * RPI, vt_rph += vt_rrate * dt;
  if (vt_rph > 2 * RPI * 64) vt_rph -= 2 * RPI * 64;
  const float speed = VT_SPEED * (1 + 2 * vt_race);
  vitals_sweep(0, speed, dt), vitals_sweep(1, speed * 0.5f, dt);
  // The ECG's writing spot: a comet at the head that flares on each kick
  vt_fx = vt_headi[0] + 0.5f, vt_fy = VT_ECG_B + vt_shy[0] - rmax(-0.6f, rmin(1.3f, vt_last[0])) * VT_ECG_A;
  vt_fr = 1.5f + 5.5f * A.K + 3 * vt_jolt;
  // ---- The numbers
  const float bpm = A.bpm > 0 ? A.bpm : 60 / vt_ival;
  const float hr_to = vt_sleep > 0.5f ? 60 : vt_dead > 0.5f ? 0 : bpm + 90 * vt_race * vt_race;
  vt_hr += (hr_to - vt_hr) * (1 - expf(-dt / (vt_race > 0.3f ? 0.2f : 0.5f)));
  if (vt_dead > 0.5f) vt_spo2 = rmax(54, vt_spo2 - dt * (2 + 5 * vt_dead));
  else vt_spo2 += ((vt_sleep > 0.5f ? 97 : 99 - 2 * rclamp01(A.E)) - vt_spo2) * (1 - expf(-dt / 0.5f));
  vt_sys += ((vt_dead > 0.5f ? 40 : 100 + 70 * vt_bass + 40 * A.K + 50 * vt_race) - vt_sys) * (1 - expf(-dt / 0.15f));
  vt_dia += ((vt_dead > 0.5f ? 20 : 60 + 30 * A.MID + 20 * vt_race) - vt_dia) * (1 - expf(-dt / 0.25f));
  const bool blink = rfrac(vt_t * 2.5f) < 0.6f;
  if (vt_dead > 0.5f && vt_hr < 15) snprintf(vt_s_hr, sizeof vt_s_hr, "---");
  else snprintf(vt_s_hr, sizeof vt_s_hr, "%d", (int)(vt_hr + 0.5f));
  vt_hr_on = vt_dead < 0.5f || blink;
  snprintf(vt_s_sp, sizeof vt_s_sp, "%d%%", (int)(vt_spo2 + 0.5f));
  snprintf(vt_s_rr, sizeof vt_s_rr, "%d", (int)(vt_rr + 0.5f));
  vt_msg_on = false, vt_bot_on = true, vt_lit = 99;
  if (vt_shock < 0.9f) {
    snprintf(vt_s_bot, sizeof vt_s_bot, "200J"), vt_bot_h = VT_H_BOLT, vt_bot_on = rfrac(vt_t * 8) < 0.5f;
  } else if (vt_charge > 0.01f) {
    snprintf(vt_s_bot, sizeof vt_s_bot, "%dJ", (int)(vt_charge * 200 + 0.5f)), vt_bot_h = VT_H_RS;
    snprintf(vt_s_msg, sizeof vt_s_msg, vt_charge < 1 ? "CHARGING" : "CHARGED"), vt_msg_h = VT_H_RS;
    vt_msg_on = vt_charge < 1 || rfrac(vt_t * 5) < 0.6f, vt_lit = (int)(vt_charge * 8.99f);
  } else if (vt_dead > 0.5f) {
    snprintf(vt_s_bot, sizeof vt_s_bot, "--/--"), vt_bot_h = VT_H_BP;
    snprintf(vt_s_msg, sizeof vt_s_msg, "ASYSTOLE"), vt_msg_h = VT_H_AL, vt_msg_on = blink;
  } else snprintf(vt_s_bot, sizeof vt_s_bot, "%d/%d", (int)vt_sys, (int)vt_dia), vt_bot_h = VT_H_BP;
  // The rim: a kick's flash (alive), the alarm (arrest), the charge filling round the glass, crackling when full
  vt_rimm = vt_shock < 0.9f ? 1 : vt_charge > 0.01f ? 2 : vt_dead > 0.5f ? 3 : 0;
  vt_rim = vt_rimm == 1 ? 1 - vt_shock / 0.9f : vt_rimm == 3 ? (blink ? 230 : 12) : 0;
  // The background: dim behind the monitor, dimmer in the arrest, swelling with the charge, heavy after the shock
  vt_bgk = vt_shock < 0.6f ? 0.3f : 0.42f - 0.27f * vt_dead + 0.3f * vt_charge + 0.2f * vt_race;
}
static void vitals_render(uint8_t *v, uint8_t *h, int j0, int j1) {
  const float sh = vt_shock, kick = A.K, bgk = vt_bgk;
  const float glow = 1.4f + 1.6f * vt_bass + 1.5f * kick + 2 * vt_jolt, fglow = glow + 1.2f * vt_dead;
  const float iglow = 0.35f / glow, ifglow = 0.35f / fglow, tpulse = 0.72f + 0.4f * kick;
  const float blast = sh < 0.05f ? 1 : sh < 0.2f ? 1 - (sh - 0.05f) / 0.15f : 0, wave_r = sh * 90;
  const int gh = (int)(vt_t * 25), tilt = (int)(vt_race * 4), kh = (int)(40 * kick);
  const float fr2 = vt_fr * vt_fr, ifr2 = 1 / fr2;
  const float chg_a = vt_charge * 256;
  const bool crack = vt_charge >= 1, bolt = vt_bolt_v > 0.02f;
  for (int j = j0; j <= j1; j++)
    for (int i = row_i0[j]; i <= row_i1[j]; i++) {
      const int k = j * LG + i;
      float bv, su, sw;
      int bh;
      bg_at(k, i, j, bv, bh);
      bv *= bgk;
      warp_uv(k, j, i + 0.5f - LMID, j + 0.5f - LMID, su, sw);
      const int c = rfloor(su + LMID);
      const float y = sw + LMID;
      float o = 0;
      int oh = 0;
      // the traces
      if ((unsigned)c < LG) {
        int q = -1;
        float base = 0;
        if (y >= 11 && y < 31.5f) q = 0, base = VT_ECG_B + vt_shy[0];
        else if (y >= 31.5f && y < 42.5f && c < VT_NX) q = 1, base = VT_PL_B + vt_shy[1];
        else if (y >= 42.5f && y < 53 && c < VT_NX) q = 2, base = VT_RS_B + vt_shy[2];
        if (q >= 0) {
          const int hd = q == 2;
          int age = vt_headi[hd] - c;
          if (age < 0) age += LG;
          if (age < LG - 4) {
            const float yy = y - base, y0 = vt_tr[q][0][c], y1 = vt_tr[q][1][c], gl = q ? glow : fglow;
            const float dd = yy < y0 ? y0 - yy : yy > y1 ? yy - y1 : 0, a = (1 - (0.8f / LG) * age) * vt_hot[hd][c] * tpulse;
            if (dd < 0.5f) o = a;
            else if (dd < gl) o = a * (0.35f - (dd - 0.5f) * (q ? iglow : ifglow));
            if (age == 0) o = rmin(255, o * 1.4f + 60 * (dd < 2.5f));
            oh = (q == 0 ? VT_H_ECG : q == 1 ? VT_H_PL : VT_H_RS) + kh + (c * tilt >> 2) + (tilt ? gh : 0);
          }
        }
      }
      {  // the comet
        const float dx = su + LMID - vt_fx, dy = y - vt_fy, d2 = dx * dx + dy * dy;
        if (d2 < fr2) {
          const float x = 1 - d2 * ifr2, f = 255 * x * (0.6f + 0.4f * x);
          if (f > o) o = f, oh = VT_H_ECG + 60 + kh;
        }
      }
      // the background, and the monitor's dotted separators
      float back = bv;
      int backh = bh;
      if (((j == 31 || j == 42 || j == 53) && !(i & 1)) || (i == VT_NX + 1 && j > 31 && j < 53 && !(j & 1)))
        if (back < 22) back = 22, backh = j == 31 ? VT_H_ECG : j == 42 ? VT_H_PL : VT_H_RS;
      if (back > o) o = back, oh = backh;
      // the rim
      const float r = L_r[k];
      if (r > 30.4f) {
        float rv = 0;
        int rh = 0;
        if (vt_rimm == 1) rv = 255 * vt_rim * (0.55f + 0.45f * (((L_n[k] + vt_f * 37) & 255) / 255.0f)), rh = VT_H_BOLT + L_a[k];
        else if (vt_rimm == 2) {
          const float a = L_a[k];
          if (crack) rv = 110 + ((L_n[k] * 7 + vt_f * 53) & 127) + 18 * ((L_n2[k] + vt_f) & 1), rh = VT_H_RS + ((L_n2[k] + vt_f * 11) & 31);
          else if (a < chg_a) rv = 150 + 105 * rclamp01(1 - (chg_a - a) * (1 / 24.0f)), rh = VT_H_AL + (int)(a * 0.16f);
          else rv = 16, rh = VT_H_AL;
        } else if (vt_rimm == 3) rv = vt_rim, rh = VT_H_AL;
        else rv = 240 * kick * kick, rh = VT_H_ECG + (L_a[k] >> 1);
        if (rv > o) o = rv, oh = rh;
      }
      // the shock: the blast, a shock wave from the middle; the lightning
      if (sh < 0.9f) {
        if (blast > 0 && 255 * blast > o) o = 255 * blast, oh = VT_H_BOLT + 40 + (int)(r * 5);
        const float e = r - wave_r;
        if (e > -3 && e < 3) {
          const float x = (1 - (e < 0 ? -e : e) * (1 / 3.0f)) * 255 * (1 - sh / 0.9f);
          if (x > o) o = x, oh = VT_H_BOLT + 90;
        }
      }
      if (bolt) {
        const int bl = vt_bmap[k >> 2] >> ((k & 3) * 2) & 3;
        if (bl >= 2) {
          const float x = vt_bolt_v * (bl == 3 ? 255 : 130);
          if (x > o) o = x, oh = VT_H_BOLT + (3 - bl) * 12;
        } else if (bl) o *= 1 - 0.85f * vt_bolt_v;  // (a dark edge: the bolt cuts through what is behind)
      }
      v[k] = clamp8(o), h[k] = (uint8_t)oh;
    }
  // ---- The numbers and the words (not warped; they jolt with the shock)
  const int sx = vt_shx, kb = (int)(70 * kick);
  const float pk = rmax(kick, vt_pk * 0.7f);
  // top: a heart beating with the kick (broken in the arrest), HR
  const int hw = text_width(vt_s_hr), hx = 33 - (hw + 9) / 2 + sx;
  if (vt_dead > 0.5f) bits_draw(v, h, VT_HEART_BROKEN, 7, 7, hx, 4, 1, vt_hr_on ? 200 : 60, VT_H_AL, j0, j1);
  else {
    if (pk > 0.3f)  // the heart's glow
      for (int d = -1; d <= 1; d += 2) {
        bits_draw(v, h, HEART7, 7, 7, hx + d, 4, 1, clamp8(90 * pk), VT_H_AL, j0, j1);
        bits_draw(v, h, HEART7, 7, 7, hx, 4 + d, 1, clamp8(90 * pk), VT_H_AL, j0, j1);
      }
    bits_draw(v, h, HEART7, 7, 7, hx, 4, 1, clamp8(130 + 125 * pk), VT_H_AL, j0, j1);
  }
  if (vt_hr_on) text_draw(v, h, vt_s_hr, hx + 9, 4 + vt_shy[0], clamp8(185 + kb), vt_dead > 0.5f ? VT_H_AL : VT_H_ECG, j0, j1);
  // the alarm / the defib's state over the flat ECG (CHARGING lights up letter by letter)
  if (vt_msg_on) {
    const int mx = 33 - text_width(vt_s_msg) / 2 + sx;
    for (int n = 0; vt_s_msg[n]; n++) {
      const char ch[2] = {vt_s_msg[n], 0};
      text_draw(v, h, ch, mx + n * 6, 14, n < vt_lit ? 240 : 80, vt_msg_h, j0, j1);
    }
  }
  // the charging bar under it: segments filling, the full bar flickering
  if (vt_charge > 0.01f && sh >= 0.9f)
    for (int j = 22; j <= 23; j++) {
      if (j < j0 || j > j1) continue;
      const int x0 = 10 + sx, n = (int)(vt_charge * 46 + 0.5f);
      for (int x = 0; x < 46; x++) {
        if ((x & 3) == 3) continue;
        const int k = j * LG + x0 + x;
        const bool on = x < n;
        v[k] = on ? (uint8_t)(vt_charge >= 1 ? 150 + ((L_n[k] + vt_f * 29) & 105) : 160 + (x == n - 1) * 95) : 40;
        h[k] = (uint8_t)(VT_H_AL + x);
      }
    }
  // SpO2 and RR beside their traces
  if (sh >= 0.9f) text_draw(v, h, vt_s_sp, VT_NX + 3 + sx, 34 + vt_shy[1], clamp8(170 + kb), vt_dead > 0.5f ? VT_H_AL : VT_H_PL, j0, j1);
  text_draw(v, h, vt_s_rr, VT_NX + 3 + sx, 45 + vt_shy[2], clamp8(170 + kb), VT_H_RS, j0, j1);
  // the bottom: the blood pressure, or the joules
  if (vt_bot_on) text_draw(v, h, vt_s_bot, 33 - text_width(vt_s_bot) / 2 + sx, 55, clamp8(170 + kb), vt_bot_h, j0, j1);
  // CLEAR!: dark letters cut into the blast, then bright ones with a dark edge
  if (sh < 0.9f) {
    static const char word[] = "CLEAR!";
    const int x0 = 3 + sx, y0 = 26;
    const bool dark = blast > 0.5f;
    for (int n = 0; n < 6; n++) {
      const int x = x0 + (n < 5 ? n * 11 : 53);
      const uint8_t *g = font_glyph(word[n]);
      if (!dark)
        for (int d = 0; d < 4; d++)
          bits_draw(v, h, g, 7, 5, x + (d == 0 ? -1 : d == 1 ? 1 : 0), y0 + (d == 2 ? -1 : d == 3 ? 1 : 0), 2, 0, 0, j0, j1);
      bits_draw(v, h, g, 7, 5, x, y0, 2, dark ? 0 : 255, VT_H_AL, j0, j1);
    }
  }
}
static const Scene scene_vitals = {"vitals", vitals_enter, vitals_step, vitals_render};
