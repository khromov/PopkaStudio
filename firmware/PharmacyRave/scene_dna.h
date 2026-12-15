// scene_dna.h — DNA: an endless double helix turning (keyframes: models_dna.h, from tools/rave_model_dna.py) whose
// base-pair rungs ARE the spectrum: 17 rungs at fixed heights, the bass at the bottom, each lit from its middle out to
// the backbones as far as its bands are loud (a peak that falls back), in its band's hue, its beads with it. Its spin
// follows the loudness and kicks forward on each beat; each kick glows the backbones and runs a wave of light up the
// ladder; the shared background runs behind it, dimmed in a corridor; the helix goes through the warp. A drop UNZIPS
// it: the fork runs down, every rung bursts into plus-sign sparks, the two strands spring apart, each keeping its half
// of the bases, lit bare, and it zips itself back up from the bottom (sparks at the fork) spinning the other way.
// Silence: it turns slowly, a read head scans up the rungs.
//
// The turn: the frames cover one rung step (11 make a turn); a step more is the same picture 4 rows down, so the board
// samples rows modulo the pitch, offset by 4 rows a step — the rungs stay at their heights, crisp two-row bars.
#pragma once
#include "models_dna.h"

#define DNA_NS 17       // rung slots on the panel: slot n at my = 4·(n − 8), top to bottom (a rung every 4 rows)
#define DNA_NP 160      // sparks
#define DNA_GAP 10.0f   // how far each strand springs out when it unzips

struct DnaSpark {
  float x, y, vx, vy, life, fade;
  uint8_t hue, big;
};
static DnaSpark *dna_sp;  // (rave_alloc'd: DNA_NP)
static KfPair dna_p, dna_p0, dna_p1;  // the whole helix; each strand alone (where it has unzipped)
static float dna_rho, dna_spin, dna_dir = 1, dna_yo, dna_iz = 1, dna_bb, dna_punch;
static float dna_zt = -1, dna_fork, dna_gap, dna_scan;
static float dna_lit[DNA_NS], dna_pk[DNA_NS], dna_rg[DNA_NS], dna_bg[DNA_NS], dna_wv[DNA_NS];
static float dna_wpos = 99, dna_wstr;  // the kick's wave of light up the ladder: where (slots from the bottom), how strong
static uint8_t dna_rh[DNA_NS], dna_sh0, dna_sh1;
static float dna_cw[LG];  // each column's share of the background: dim in a corridor behind the helix, full outside
static uint32_t dna_burst;  // slots that have burst during this unzip (a bit each)

static int dna_spn;  // the next spark to (re)use: round the ring, the oldest first
static void dna_spark(float x, float y, float vx, float vy, float life, uint8_t hue, uint8_t big) {
  dna_sp[dna_spn] = {x, y, vx, vy, 1, 1 / life, hue, big};
  dna_spn = (dna_spn + 1) % DNA_NP;
}
// Slot n's rung on the panel now (LED units from the middle, as the turn and the zoom have it): its two ends' x
static void dna_rung(int n, float &x0, float &x1) {
  const float a = (dna_rho + 8 - n) * (2 * RPI / DNA_KF_NBP);
  x0 = DNA_KF_R * sinf(a) / dna_iz, x1 = DNA_KF_R * sinf(a - DNA_KF_GROOVE) / dna_iz;
}
static void dna_burst_slot(int n) {  // a rung bursts into sparks along its length, flying out from the axis
  float x0, x1;
  dna_rung(n, x0, x1);
  const float y = 4 * (n - 8) / dna_iz;
  for (int s = 0; s < 9; s++) {
    const float t = (s + rrandf()) / 9, x = x0 + (x1 - x0) * t, dirx = x < 0 ? -1 : 1;
    dna_spark(x, y + rrandf() * 2 - 1, dirx * (12 + 45 * rrandf()), (rrandf() - 0.6f) * 40, 0.8f + 0.8f * rrandf(),
              dna_rh[n] + (t > 0.5f ? 24 : 0), s % 3 != 2);
  }
}

static void dna_enter() {
  if (!dna_sp) dna_sp = (DnaSpark *)rave_alloc(DNA_NP * sizeof(DnaSpark));
  for (int n = 0; n < DNA_NP; n++) dna_sp[n].life = 0;
  dna_spin = 8, dna_zt = -1, dna_gap = 0, dna_punch = 0;
}
static void dna_step(float dt) {
  // The spin (rung steps a second: 11 make a turn): the loudness, a kick forward on each beat, a whirl on a drop
  // A drop unzips it (not again while it is still zipping back)
  const bool drop = A.drop && (dna_zt < 0 || dna_zt > 1.2f);
  if (A.beat) dna_spin += 5 * A.beat_str, dna_wpos = -2, dna_wstr = A.beat_str;
  dna_wpos += dt * 75;
  if (drop) dna_spin += 30, dna_dir = -dna_dir, dna_zt = 0, dna_burst = 0, dna_punch = 1;
  dna_spin *= expf(-dt / 0.25f);
  dna_rho += dna_dir * (0.5f + 4.5f * A.E + dna_spin) * dt;
  if (dna_rho > 1e4f || dna_rho < -1e4f) dna_rho = fmodf(dna_rho, DNA_KF_NBP);
  const int m = (int)floorf(dna_rho);
  dna_p = kf_pair(KF_DNA, (dna_rho - m) * DNA_KF_K);
  if (dna_zt >= 0)
    dna_p0 = kf_pair(KF_DNA_S0, (dna_rho - m) * DNA_KF_K), dna_p1 = kf_pair(KF_DNA_S1, (dna_rho - m) * DNA_KF_K);
  dna_yo = DNA_KF_CY - 4 * (((m % DNA_KF_NBP) + DNA_KF_NBP) % DNA_KF_NBP);  // a step more: the picture 4 rows down
  if (dna_yo < 0) dna_yo += DNA_KF_PITCH;
  dna_punch *= expf(-dt / 0.35f);
  const float zoom = 1 + 0.16f * A.K + 0.2f * dna_punch;
  dna_iz = 1 / zoom;
  dna_bb = 1.1f + 0.3f * A.E + 1.2f * A.K + 0.8f * dna_punch;  // the backbones: glow with the kick
  dna_sh0 = (uint8_t)(150 + 30 * A.K), dna_sh1 = (uint8_t)(dna_sh0 + 64);
  // The rungs: the 15 slots well on the glass (1..15) over the 32 bands, the bass at the bottom (0 and 16, at the
  // glass's edge, repeat their neighbours); how far each is lit, its peak, its hue
  const float idle = rclamp01(1 - 3 * A.E);  // (quiet: a read head scans up the rungs)
  dna_scan += dt * (0.6f + 1.5f * A.TREB);
  for (int n = 0; n < DNA_NS; n++) {
    const int c = 15 - (n < 1 ? 1 : n > 15 ? 15 : n), b0 = c * NB / 15, b1 = (c + 1) * NB / 15;
    float l = 0;
    for (int b = b0; b < b1 || b == b0; b++) l = rmax(l, A.lvl[b]);
    const float ph = rfrac(dna_scan - (DNA_NS - 1 - n) * 0.07f), head = ph < 0.25f ? 1 - ph * 4 : 0;
    const float wd = (dna_wpos - (DNA_NS - 1 - n)) * 0.4f, wv = wd > -1 && wd < 1 ? dna_wstr * (1 - wd * wd) : 0;
    l = rmax(rmax(l * 1.2f, idle * 0.7f * head), wv);
    dna_wv[n] = wv;
    dna_lit[n] = rclamp01(l);
    dna_pk[n] = rmax(dna_lit[n], dna_pk[n] - 0.7f * dt);
    dna_rg[n] = 0.75f + 0.65f * l + 0.4f * A.K + 0.6f * wv;
    dna_bg[n] = 0.45f + 0.9f * l + 0.8f * wv;
    dna_rh[n] = (uint8_t)((DNA_NS - 1 - n) * 11 + 40 * l);
  }
  // A drop: the fork runs down (0.2 s), the strands hold apart (while the warp's whirl settles), then it zips back up
  // from the bottom (1.4 s)
  if (dna_zt >= 0) {
    dna_zt += dt;
    const float zt = dna_zt;
    if (zt < 0.2f) dna_fork = -44 + zt / 0.2f * 98, dna_gap = DNA_GAP * rmin(1, zt / 0.08f);
    else if (zt < 0.75f) dna_fork = 54, dna_gap = DNA_GAP;
    else if (zt < 2.15f) dna_fork = 54 - (zt - 0.75f) / 1.4f * 98, dna_gap = DNA_GAP;
    else dna_zt = -1, dna_gap = 0;
    for (int n = 0; n < DNA_NS; n++)
      if (!(dna_burst >> n & 1) && dna_fork > 4 * (n - 8) + 3) dna_burst |= 1u << n, dna_burst_slot(n);
    if (zt > 0.75f && dna_zt >= 0)  // the zipper's pull: sparks at the fork
      for (int s = 0; s < 2; s++)
        dna_spark((rrandf() - 0.5f) * 3, (dna_fork + 4) / dna_iz, (rrandf() - 0.5f) * 40, -10 - 30 * rrandf(),
                  0.3f + 0.25f * rrandf(), (uint8_t)rrand(), s == 0);
  }
  // The background's corridor: as wide as the helix (and its strands, sprung apart)
  for (int i = 0; i < LG; i++) dna_cw[i] = 0.25f + 0.6f * rclamp01((fabsf(i + 0.5f - LMID) - (16 + dna_gap) * zoom) * 0.15f);
  // A strong beat: the loudest rungs throw sparks off their ends
  if (A.beat && A.beat_str > 0.45f && dna_zt < 0) {
    for (int c = 0; c < 3; c++) {
      const int n = 1 + rrand() % (DNA_NS - 2);
      if (dna_lit[n] < 0.5f) continue;
      float x0, x1;
      dna_rung(n, x0, x1);
      const float y = 4 * (n - 8) / dna_iz;
      dna_spark(x0, y, (x0 < 0 ? -1 : 1) * (30 + 40 * rrandf()), (rrandf() - 0.5f) * 20, 0.5f, dna_rh[n], 1);
      dna_spark(x1, y, (x1 < 0 ? -1 : 1) * (30 + 40 * rrandf()), (rrandf() - 0.5f) * 20, 0.5f, dna_rh[n] + 24, 1);
    }
  }
  const float drag = expf(-dt / 0.6f);
  for (int n = 0; n < DNA_NP; n++) {
    DnaSpark &s = dna_sp[n];
    if (s.life <= 0) continue;
    s.x += s.vx * dt, s.y += s.vy * dt, s.vx *= drag, s.vy = s.vy * drag + 30 * dt, s.life -= s.fade * dt;
    if (s.x * s.x + s.y * s.y > 34 * 34) s.life = 0;
  }
}

static void dna_render(uint8_t *v, uint8_t *h, int j0, int j1) {
  const float iz = dna_iz, yo = dna_yo, gap = dna_gap, fork = dna_fork, split = W.split, bb = dna_bb;
  for (int j = j0; j <= j1; j++)
    for (int i = row_i0[j]; i <= row_i1[j]; i++) {
      const int k = j * LG + i;
      const float u = i + 0.5f - LMID, w = j + 0.5f - LMID;
      float bv, su, sw;
      int bh;
      bg_at(k, i, j, bv, bh);
      bv *= dna_cw[i];
      warp_uv(k, j, u, w, su, sw);
      const float mx = su * iz;
      const float my = sw * iz;
      float open = 0;
      int mv = 0, mt = 0, gv = 0, gt = 0, gs = 0;
      float Y = my + yo - 0.5f;
      Y = Y - DNA_KF_PITCH * rfloor(Y * (1.0f / DNA_KF_PITCH)) + 0.5f;  // (rows modulo the pitch)
      const float g = gap > 0.05f ? gap * rclamp01((fork - my) * 0.1f) : 0;
      if (g > 0.01f) {  // unzipped above the fork: strand 0 (with its bases) pulled left, strand 1 right
        int a1, t1;
        open = g * (1 / DNA_GAP);
        kf_at(dna_p0, mx + g + DNA_KF_CX, Y, mv, mt);
        kf_at(dna_p1, mx - g + DNA_KF_CX, Y, a1, t1);
        if (a1 > mv) mv = a1, mt = t1;
      } else kf_at(dna_p, mx + DNA_KF_CX, Y, mv, mt);
      if (split > 0.4f && mv < 40 && g <= 0.01f) {  // the kick's ghosts
        int a, t;
        kf_at(dna_p, mx - split + DNA_KF_CX, Y, a, t);
        if (a > 30) gv = a, gt = t, gs = -1;
        else {
          kf_at(dna_p, mx + split + DNA_KF_CX, Y, a, t);
          if (a > 30) gv = a, gt = t, gs = 1;
        }
      }
      float fv = 0;
      int fh = 0;
      const int cls = mt >> 6, sub = (mt >> 5) & 1, lo = mt & 31;
      int n = rfloor(my * 0.25f + 8.5f);
      n = n < 0 ? 0 : n >= DNA_NS ? DNA_NS - 1 : n;
      if (cls == 2) {  // a rung: lit from its middle out as far as its bands are loud, its peak, dim beyond
        const float q = lo * (1 / 31.0f), l = dna_lit[n], dp = q - dna_pk[n];
        float rg = q <= l ? dna_rg[n] : 0.38f;
        if (dp < 0.08f && dp > -0.08f && dna_pk[n] > 0.1f) rg = rmax(rg, 1.3f);
        fv = mv * (rg + (1.1f - rg) * open), fh = dna_rh[n] + sub * 24;  // (unzipped: the bases bare, lit)
      } else if (cls == 1) {  // a backbone: the back fades, the kick makes it glow
        fv = mv * (0.5f + lo * (0.5f / 31)) * (bb + dna_wv[n]), fh = (sub ? dna_sh1 : dna_sh0) + (31 - lo);
      } else if (cls == 3) {  // a bead: as bright as its rung
        fv = mv * (0.35f + lo * (0.65f / 31)) * dna_bg[n] * (0.7f + 0.3f * bb), fh = dna_rh[n] + 128;
      }
      if (gv && fv < 30) fv = gv * 0.7f, fh = (gt >> 6 == 2 ? dna_rh[n] : dna_sh0) + gs * 70;
      put(v, h, k, bv, bh, fv, fh);
    }
  // The sparks: little plus signs (a pharmacy's), then dots
  for (int s = 0; s < DNA_NP; s++) {
    const DnaSpark &p = dna_sp[s];
    if (p.life <= 0) continue;
    const int ci = rfloor(p.x + LMID), cj = rfloor(p.y + LMID);
    const float b = 255 * rmin(1, p.life * 1.4f);
    for (int d = 0; d < (p.big && p.life > 0.4f ? 5 : 1); d++) {
      const int ii = ci + (d == 1) - (d == 2), jj = cj + (d == 3) - (d == 4);
      if (jj < j0 || jj > j1 || jj < 0 || jj >= LG || ii < row_i0[jj] || ii > row_i1[jj]) continue;
      const int k = jj * LG + ii;
      const float x = d ? b * 0.7f : b;
      if (x > v[k]) v[k] = clamp8(x), h[k] = p.hue;
    }
  }
}
static const Scene scene_dna = {"dna", dna_enter, dna_step, dna_render};
