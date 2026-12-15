// scene_marquee.h — MARQUEE: a European pharmacy's LED sign at a rave. Big scrolling messages (the 5 × 7 font at 3×)
// alternate with clock-style readouts in a bold 7 × 12 digit font: the pulse (the live BPM), the temperature (it climbs
// with the energy), the beats served, the bass. The scroll is locked to the tempo (a steady glide plus a lurch on each
// kick); the bass waves the text like a demo sine-scroller and the warp sways, tears and bulges it; letters hop on the
// kicks (odd and even ones on alternate beats), stretch, split into ghosts in other hues, spin every two bars (a
// readout's digit spins like a split-flap when it changes), glitch; chasing marquee bulbs frame the sign. Items fall in
// from above with a bounce and leave by dropping their columns. A breakdown counts the remembered tempo down to the end
// of its phrase ("DROP IN 7 … 1", a ring filling, the digit shaking harder); a drop (A.drop) slams a giant word in
// (a zoom from 6×, a negative strobe), holds it, then it falls apart into a pun ("BASS DROPS DAILY").
#pragma once

// ---------- Glyphs ----------
// The readouts' clock digits: 7 × 12, bold, the left column the highest bit (build/rave/marquee/font.py)
static const uint8_t marquee_big[][12] = {
    {0x3E, 0x7F, 0x63, 0x67, 0x67, 0x6B, 0x6B, 0x73, 0x73, 0x63, 0x7F, 0x3E},  // 0
    {0x0C, 0x1C, 0x3C, 0x3C, 0x0C, 0x0C, 0x0C, 0x0C, 0x0C, 0x0C, 0x3F, 0x3F},  // 1
    {0x3E, 0x7F, 0x63, 0x03, 0x03, 0x1E, 0x3C, 0x70, 0x60, 0x60, 0x7F, 0x7F},  // 2
    {0x3E, 0x7F, 0x63, 0x03, 0x03, 0x1E, 0x1E, 0x03, 0x03, 0x63, 0x7F, 0x3E},  // 3
    {0x06, 0x0E, 0x1E, 0x36, 0x66, 0x66, 0x7F, 0x7F, 0x06, 0x06, 0x06, 0x06},  // 4
    {0x7F, 0x7F, 0x60, 0x60, 0x7E, 0x7F, 0x03, 0x03, 0x03, 0x63, 0x7F, 0x3E},  // 5
    {0x1E, 0x3E, 0x70, 0x60, 0x60, 0x7E, 0x7F, 0x63, 0x63, 0x63, 0x7F, 0x3E},  // 6
    {0x7F, 0x7F, 0x03, 0x03, 0x07, 0x06, 0x0E, 0x0C, 0x1C, 0x18, 0x18, 0x18},  // 7
    {0x3E, 0x7F, 0x63, 0x63, 0x63, 0x3E, 0x3E, 0x63, 0x63, 0x63, 0x7F, 0x3E},  // 8
    {0x3E, 0x7F, 0x63, 0x63, 0x63, 0x7F, 0x3F, 0x03, 0x03, 0x07, 0x3E, 0x3C},  // 9
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x1F, 0x1F, 0x00, 0x00, 0x00, 0x00, 0x00},  // -
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x03, 0x03},  // .
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},  // ' '
};
static const char marquee_big_ch[] = "0123456789-. ";
static const uint8_t marquee_big_w[] = {7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 5, 2, 3};
static const uint8_t marquee_cross7[7] = {0x1C, 0x1C, 0x7F, 0x7F, 0x7F, 0x1C, 0x1C};  // '#' in a message: the cross

// ---------- A line of text: laid out in step (columns of lit rows), sampled per LED in render ----------
#define MQ_NC 200  // the main line: font columns, characters
#define MQ_NCH 40
#define MQ_SC 66   // a small line (a readout's label or unit)
#define MQ_SCH 12
template <int NC, int NCH>
struct MarqueeLine {
  uint16_t mask[NC];         // each font column's lit rows (bit r — row r from the top)
  uint8_t ch[NC];            // the character it belongs to
  int n, H, nch;             // columns, rows, characters
  float x0, sx, isx, yc, wk; // its left edge (LEDs from the middle), the x-scale and 1 / it, its vertical middle,
                             // how much the wave moves it
  float yo[NCH], isy[NCH];   // each character's lift (LEDs, up −) and 1 / its y-scale (with a flip: may be negative)
  uint8_t hu[NCH], br[NCH];  // its hue and brightness
};
static MarqueeLine<MQ_NC, MQ_NCH> mq_main;
static MarqueeLine<MQ_SC, MQ_SCH> mq_lab, mq_unit;

static int marquee_glyph(char c, bool big, const uint8_t *&rows) {
  if (big) {
    const char *p = c ? strchr(marquee_big_ch, c) : nullptr;
    const int g = p ? (int)(p - marquee_big_ch) : 12;
    rows = marquee_big[g];
    return marquee_big_w[g];
  }
  if (c == '#') return rows = marquee_cross7, 7;
  if (c == '&') return rows = HEART7, 7;
  rows = font_glyph(c);
  return 5;
}
// Lay s out (big: the clock digits, else the 5 × 7 font); glitch ≥ 0: that character shows the glyph gl instead
template <class L>
static void marquee_set(L &l, const char *s, bool big, int cap_c, int cap_ch, int glitch = -1, char gl = 0) {
  l.n = 0, l.nch = 0, l.H = big ? 12 : 7;
  for (int q = 0; s[q] && l.nch < cap_ch; q++) {
    const uint8_t *rows;
    const int w = marquee_glyph(q == glitch ? gl : s[q], big, rows);
    if (l.n + w + 1 > cap_c) break;
    if (q && !(big && (s[q] == '.' || s[q - 1] == '.'))) l.mask[l.n] = 0, l.ch[l.n++] = (uint8_t)l.nch;  // (the gap)
    for (int c = 0; c < w; c++) {
      uint16_t m = 0;
      for (int r = 0; r < l.H; r++)
        if (rows[r] >> (w - 1 - c) & 1) m |= 1 << r;
      l.mask[l.n] = m, l.ch[l.n++] = (uint8_t)l.nch;
    }
    l.nch++;
  }
}
static float mq_coly[LG + 1];  // each screen column's drop: the bass's wave, the exit's fall (step writes it)
// The line at (x, y) (LEDs from the middle): its brightness (0 — nothing there) and hue. Each font column moves as a
// block (the wave and the fall at its middle), so the letters stay crisp blocks of LEDs however they wave
template <class L>
static inline float marquee_at(const L &l, float x, float y, int &hu) {
  const float fx = (x - l.x0) * l.isx;
  const int c = rfloor(fx);
  if ((unsigned)c >= (unsigned)l.n) return 0;
  const uint32_t m = l.mask[c];
  if (!m) return 0;
  const int q = l.ch[c], ci = rfloor(l.x0 + (c + 0.5f) * l.sx + LMID);
  const float fy = (y - l.yc - l.yo[q] - l.wk * mq_coly[(unsigned)ci <= LG ? ci : LG]) * l.isy[q] + l.H * 0.5f;
  const int r = rfloor(fy);
  if ((unsigned)r >= (unsigned)l.H || !(m >> r & 1)) return 0;
  hu = l.hu[q];
  // (at 3×, each font pixel a round lamp: its corner LEDs dimmer)
  if (l.sx > 2.5f && rfrac(fx + 1.0f / 6) < 1.0f / 3 && rfrac(fy + 1.0f / 6) < 1.0f / 3) return l.br[q] * 0.4f;
  return l.br[q];
}

static float mq_glitch;  // the beats' glitch slices, healing twice as fast as rave.h's (W.glitch²): a tear
                         // lasts ~0.1 s, not half of every beat
// The warp (rave.h's warp_uv) for text: the beats' glitch slices, the kick's fisheye (halved: big letters
// magnified 1.8× fill the panel), the drop's twist (a quarter: at full strength the slammed word is a whirlpool for a
// second), the strong beats' scatter (a tenth, a third at a drop: at full strength text dissolves into noise).
// Not its smooth sway of the rows — that shreds 3-LED strokes; the text waves by whole font columns instead (mq_coly)
static inline void marquee_warp(int k, int j, float u, float w, float &su, float &sw) {
  float x = u + W.slice[j] * mq_glitch, y = w;
  const float q = L_r[k] * (1 / LRAD);
  if (W.bulge > 0.01f) {
    const float f = 1 - 0.5f * W.bulge * rmax(0, 1 - q * q);
    x *= f, y *= f;
  }
  if (W.twist > 0.01f) {
    const float th = 0.25f * W.twist * rmax(0, 1 - q) * RPI, c = rcos(th), s = rsin(th), nx = x * c - y * s;
    y = x * s + y * c, x = nx;
  }
  if (W.scatter > 0.05f) {
    const float sc = W.scatter * (0.1f + 0.3f * W.drop_env) * (1.0f / 128);
    x += (L_n[k] - 128) * sc, y += (L_n2[k] - 128) * sc;
  }
  su = x, sw = y;
}

// ---------- The program: messages and readouts taking turns; a breakdown's countdown; the drop's slam ----------
enum { MQ_SCROLL, MQ_READ, MQ_SLAM, MQ_COUNT };
enum { MQ_RD_PULSE, MQ_RD_TEMP, MQ_RD_SERVED, MQ_RD_BASS, MQ_RD_N };
static const char *const MQ_MSGS[] = {"PHARMACY RAVE", "SHAKE WELL",       "# APOTHEKE #", "MAY CAUSE DANCING",
                                      "# OPEN 24H #",  "TAKE AS DIRECTED", "# FARMACIA #", "STAY HYDRATED",
                                      "# PHARMACIE #", "DANCE TWICE DAILY"};
#define MQ_MSG_N (int)(sizeof(MQ_MSGS) / sizeof(MQ_MSGS[0]))
static const char *const MQ_AFTER[] = {"BASS DROPS DAILY", "FRESH DROPS", "EAR DROPS"};  // (after a slam)
static const char *const MQ_SLAMS[] = {"DROP", "BASS", "BOOM", "RAVE"};

static int mq_kind = MQ_SCROLL, mq_next_kind = -1, mq_prog, mq_msg_i, mq_rd_i, mq_rd, mq_slam_i, mq_after_i;
static bool mq_pun;                     // after a slam: the next message is a pun on it
static const char *mq_msg = MQ_MSGS[0];
static const char *mq_word = MQ_SLAMS[0];
static float mq_t, mq_ex = -1;          // time in the item; since its exit began (< 0: not leaving)
static float mq_dy, mq_dv, mq_sq;       // the entry: a drop from above (LEDs, up −), its speed; the landing's squash
static float mq_pos, mq_lurch, mq_lurch_to;  // the scroll: the glide, the kicks' lurch
static float mq_hy[MQ_NCH], mq_hv[MQ_NCH];   // the letters' hops
static float mq_fl[MQ_NCH];             // each letter's flip: seconds into it (< 0: waiting, ≥ MQ_FLIP: none)
#define MQ_FLIP 0.32f
static float mq_bpm = 0, mq_bclk, mq_kick;  // the tempo it remembers, a beat clock on it, the clock at the last kick
static float mq_quiet = 9;              // seconds since the last kick (A.since_beat, but from this frame's beat)
static int mq_bclk_i;
static float mq_pb;                     // a phantom beat's kick (the countdown's)
static float mq_zoom_k;                 // a second drop during the slam: it punches again
static float mq_strobe;                 // the slam's negative strobe: seconds left
static int mq_sf;                       // (its frames)
static float mq_shx, mq_shy;            // the countdown's shake (it grows toward the drop)
static float mq_wph, mq_hb, mq_heat, mq_temp = 36.6f, mq_bass_d, mq_bass_t, mq_zoom = 1;
static int mq_gl = -1, mq_gl_n;         // a glitched letter, frames left
static char mq_gl_c;
static char mq_str[16], mq_prev[16];     // the readout's digits (now, last frame)
static uint8_t mq_fall_d[LG];           // the exit: each column's delay
static bool mq_sound;
// What render reads
static float mq_b0, mq_b1, mq_bg_in, mq_bg_out, mq_chase, mq_ring, mq_ring_v;
static float mq_l0, mq_l1, mq_u0, mq_u1;  // the rows the label and the unit may reach
static int mq_frame;                    // 0 none, 1 bulbs above and below, 2 a ring of bulbs, 3 the countdown's meter
static bool mq_inv;                     // the slam's negative strobe

static void marquee_start(int kind) {
  mq_kind = kind, mq_t = 0, mq_ex = -1, mq_dy = -36, mq_dv = 160, mq_pos = mq_lurch = mq_lurch_to = 0, mq_zoom = 1;
  for (int n = 0; n < MQ_NCH; n++) mq_hy[n] = mq_hv[n] = 0, mq_fl[n] = 9;
  if (kind == MQ_SCROLL) mq_msg = mq_pun ? MQ_AFTER[mq_after_i++ % 3] : MQ_MSGS[mq_msg_i++ % MQ_MSG_N], mq_pun = false;
  if (kind == MQ_SLAM) mq_word = MQ_SLAMS[mq_slam_i++ % 4], mq_dy = 0, mq_dv = 0, mq_strobe = 0.5f, mq_sf = 3;
  if (kind == MQ_COUNT) mq_dy = -30, mq_dv = 200;
  if (kind == MQ_READ) mq_rd = mq_rd_i++ % MQ_RD_N, mq_prev[0] = 0;
  mq_str[0] = 0;
}
static void marquee_next() {  // the next item (or the one asked for)
  if (mq_next_kind >= 0) {
    const int k = mq_next_kind;
    mq_next_kind = -1;
    return marquee_start(k);
  }
  if (mq_kind == MQ_SLAM) {
    mq_pun = true, mq_prog &= ~1;  // (a scroll next: a pun on the drop; then a readout)
    return marquee_start(MQ_SCROLL);
  }
  marquee_start(++mq_prog & 1 ? MQ_READ : MQ_SCROLL);
}
static void marquee_leave() {
  if (mq_ex >= 0) return;
  mq_ex = 0;
  for (int i = 0; i < LG; i++) mq_fall_d[i] = rrand() & 255;
}

static void marquee_enter() {  // (the program carries on from where it was; the beat clock picks up the music's)
  mq_next_kind = -1, mq_quiet = A.since_beat;
  if (mq_bpm > 0) mq_kick = mq_bclk - A.since_beat * mq_bpm / 60;
  marquee_start(mq_kind == MQ_SLAM || mq_kind == MQ_COUNT ? MQ_SCROLL : mq_kind);
}

// Per-letter motion shared by every kind: hops on the kicks, flips, the kick's stretch
template <class L>
static void marquee_letters(L &l, float sy, float lift_k, int hu0, int hu_step, float br) {
  const float st = sy * (1 + 0.2f * A.K) * (1 + mq_sq);
  for (int n = 0; n < l.nch; n++) {
    float c = 1;
    if (n < MQ_NCH && mq_fl[n] >= 0 && mq_fl[n] < MQ_FLIP) c = fabsf(cosf(mq_fl[n] * (2 * RPI / MQ_FLIP)));
    if (c < 0.06f) c = 0.06f;  // (a spin seen edge-on: a line)
    l.isy[n] = 1 / (st * c);
    l.yo[n] = n < MQ_NCH ? mq_hy[n] * lift_k : 0;
    l.hu[n] = (uint8_t)(hu0 + n * hu_step);
    l.br[n] = clamp8(br);
  }
}

static void marquee_step(float dt) {
  mq_t += dt;
  mq_glitch = W.glitch * W.glitch;
  // The tempo: remembered through breakdowns; a beat clock runs on it, snapped to the kicks
  if (A.bpm > 0) mq_bpm = A.bpm;
  mq_quiet = A.beat ? 0 : mq_quiet + dt;
  const bool steady = A.beats > 2 && mq_quiet < 2.5f;
  const float bps = (mq_bpm > 0 ? mq_bpm : 120) / 60;
  mq_bclk += dt * bps;
  if (A.beat) mq_bclk = mq_kick = (float)rfloor(mq_bclk + 0.5f);
  if (mq_bclk > 4096) mq_bclk -= 4000, mq_kick -= 4000, mq_bclk_i -= 4000;  // (float precision on long nights)
  mq_pb *= expf(-dt / 0.12f);
  if (rfloor(mq_bclk) != mq_bclk_i) mq_bclk_i = rfloor(mq_bclk), mq_pb = A.beat ? 0 : 1;
  mq_sound = A.loud_s > -62;

  // Events: the drop slams; a breakdown (no kick for 1.75 beats, but sound) counts the beats down to the end of its
  // phrase — eight from the last kick, where a drop usually lands — and the kick coming back without a drop ends it
  if (A.drop && !(mq_kind == MQ_SLAM && mq_t < 1.5f)) marquee_start(MQ_SLAM);
  else if (A.drop) mq_zoom_k = 1;
  else if (mq_kind != MQ_SLAM && mq_kind != MQ_COUNT && mq_bpm > 0 && A.beats >= 4 && mq_quiet > 1.75f / bps &&
           mq_quiet < 40 && mq_sound)
    mq_next_kind = MQ_COUNT, marquee_leave();
  if (mq_kind == MQ_COUNT && A.beat) marquee_leave();
  if (mq_kind == MQ_COUNT && !mq_sound) marquee_leave();

  // The scroll (3×: 18 LEDs a character): a glide of a character a beat, and half a character lurched on each kick
  const float adv = 18;
  if (steady) mq_pos += dt * adv * bps;
  else mq_pos += dt * (mq_sound ? 18 : 15);
  if (A.beat) mq_lurch_to += 0.5f * adv * (0.6f + 0.4f * A.beat_str);
  mq_lurch += (mq_lurch_to - mq_lurch) * (1 - expf(-dt / 0.06f));

  // The entry: it falls in from above and lands with a bounce (a squash on landing)
  if (mq_dy < 0 || mq_dv != 0) {
    mq_dv += 1500 * dt, mq_dy += mq_dv * dt;
    if (mq_dy >= 0) {
      if (mq_dv > 120) mq_sq = -0.22f * rmin(1, mq_dv / 300);
      mq_dy = 0, mq_dv = mq_dv > 120 ? -mq_dv * 0.3f : 0;
    }
  }
  mq_sq *= expf(-dt / 0.07f), mq_zoom_k *= expf(-dt / 0.1f);

  // The letters: hops on the kicks (odd and even ones on alternate beats), a spin wave every two bars, now and then a
  // letter glitched to another glyph for a few frames
  if (A.beat) {
    for (int n = 0; n < MQ_NCH; n++)
      mq_hv[n] = rmin(mq_hv[n], -(26 + 40 * A.beat_str) * (((n + A.beats) & 1) ? 1.0f : 0.4f));
    if ((A.beats & 7) == 0)
      for (int n = 0; n < MQ_NCH; n++) mq_fl[n] = -0.045f * n;
    if ((rrand() & 3) == 0) mq_gl = rrand() % 16, mq_gl_c = FONT_CH[1 + rrand() % (sizeof FONT_CH - 2)], mq_gl_n = 5;
  }
  for (int n = 0; n < MQ_NCH; n++) {
    mq_hv[n] += 650 * dt, mq_hy[n] += mq_hv[n] * dt;
    if (mq_hy[n] > 0) mq_hy[n] = 0, mq_hv[n] = mq_hv[n] > 50 ? -mq_hv[n] * 0.25f : 0;
    if (mq_fl[n] < MQ_FLIP) mq_fl[n] += dt;
  }
  if (mq_gl_n > 0 && --mq_gl_n == 0) mq_gl = -1;

  // Colors, the fever, the bass's held level
  mq_hb += dt * (6 + 30 * A.E) + (A.beat ? 14 * A.beat_str : 0);
  if (mq_hb > 256) mq_hb -= 256;
  const float hot = mq_sound ? rclamp01((A.E - 0.05f) * 2.2f + 0.5f * A.K) : 0;
  mq_heat += (hot - mq_heat) * (1 - expf(-dt / 2.5f));
  mq_temp = 36.5f + 4.4f * mq_heat;
  if ((mq_bass_t -= dt) <= 0) mq_bass_t = 0.25f, mq_bass_d = A.BASS;

  // The bass waves the columns (a sine-scroller); the exit drops them one by one
  mq_wph += dt * (4 + 6 * A.E);
  if (mq_wph > 2 * RPI) mq_wph -= 2 * RPI;
  const float wa = 0.4f + 2.8f * A.BASS + 2 * W.drop_env;
  for (int i = 0; i <= LG; i++) {
    float y = wa * sinf((i - LMID) * 0.12f - mq_wph);
    if (mq_ex >= 0) {
      const float d = mq_ex - mq_fall_d[i < LG ? i : 0] * (0.1f / 255);
      if (d > 0) y += 1500 * d * d;
    }
    mq_coly[i] = y;
  }
  if (mq_ex >= 0 && (mq_ex += dt) > 0.26f) marquee_next();

  // Lay the item out
  const float br = (mq_sound ? 215 : 150 + 40 * sinf(mq_t * 2.2f)) + 40 * A.K;  // (silence: it breathes)
  mq_lab.n = mq_unit.n = 0, mq_lab.nch = mq_unit.nch = 0;
  mq_inv = false, mq_ring = 0;
  mq_chase += dt * (steady ? 3 * bps : 2) + (A.beat ? 1 : 0);
  if (mq_chase > 96) mq_chase -= 96;  // (the bulbs' patterns repeat every 3, 6 and 32)
  if (mq_kind == MQ_SCROLL) {
    marquee_set(mq_main, mq_msg, false, MQ_NC, MQ_NCH, mq_gl, mq_gl_c);
    const float x0 = -15 - mq_pos - mq_lurch, sxx = 3 * (1 - 0.5f * mq_sq);
    mq_main.x0 = x0, mq_main.sx = sxx, mq_main.isx = 1 / sxx, mq_main.yc = mq_dy, mq_main.wk = 1;
    marquee_letters(mq_main, 3, 1, (int)mq_hb, 23, br);
    if (x0 + mq_main.n * 3 < 16) marquee_leave();  // (its last letters fall away)
    mq_b0 = -13.5f, mq_b1 = 13.5f, mq_bg_in = 0.12f + 0.1f * A.K, mq_bg_out = 0.5f + 0.3f * A.K, mq_frame = 1;
  } else if (mq_kind == MQ_READ || mq_kind == MQ_COUNT) {
    const char *lab = "", *unit = "";
    float bs = 2;
    if (mq_kind == MQ_COUNT) {
      const int n = (int)rmax(0, (float)(rfloor(mq_bclk - mq_kick) - 1)) % 8;  // (beats into the phrase after the kick)
      snprintf(mq_str, sizeof mq_str, "%d", 8 - n);
      lab = "DROP IN", bs = 3;
      // The tension grows: the ring fills, the digit shakes harder, the last two beats pulse in eighths
      const float ten = (n + rfrac(mq_bclk)) / 8, m = n >= 6 ? 2.0f : 1.0f;
      mq_pb = rmax(mq_pb, expf(-rfrac(mq_bclk * m) / (bps * m) / 0.09f) * (n >= 6 ? 1.0f : 0.0f));
      mq_ring = ten, mq_ring_v = 90 + 60 * ten + 105 * mq_pb;
      const float sh = 1.8f * ten * ten;
      mq_shx = (rrandf() * 2 - 1) * sh, mq_shy = (rrandf() * 2 - 1) * sh;
    } else {
      switch (mq_rd) {
        case MQ_RD_PULSE:
          if (A.bpm > 0) snprintf(mq_str, sizeof mq_str, "%d", (int)(A.bpm + 0.5f));
          else snprintf(mq_str, sizeof mq_str, "---");
          lab = "PULSE", unit = "BPM";
          break;
        case MQ_RD_TEMP:
          snprintf(mq_str, sizeof mq_str, "%.1f", mq_temp);
          lab = mq_heat > 0.42f ? "FEVER" : "TEMP", unit = "^C";
          break;
        case MQ_RD_SERVED:
          snprintf(mq_str, sizeof mq_str, "%d", A.beats % 1000);
          lab = "BEATS", unit = "SERVED";
          break;
        default:
          snprintf(mq_str, sizeof mq_str, "%d", (int)(rclamp01(mq_bass_d) * 99 + 0.5f));
          lab = "BASS", unit = "%";
          break;
      }
      // a digit that changed spins like a split-flap
      if (mq_prev[0])
        for (int n = 0; mq_str[n] && n < MQ_NCH; n++)
          if (mq_str[n] != mq_prev[n] && mq_fl[n] >= MQ_FLIP) mq_fl[n] = 0;
      if (mq_t > (steady ? 6 / bps : 2.8f) && (A.beat || !steady)) marquee_leave();
    }
    memcpy(mq_prev, mq_str, sizeof mq_prev);
    marquee_set(mq_main, mq_str, true, MQ_NC, MQ_NCH);
    const float pulse = mq_kind == MQ_COUNT ? 0.3f * mq_pb : 0.1f * A.K;
    const float z = bs * (1 + pulse) * (1 - 0.5f * mq_sq);
    const bool cnt = mq_kind == MQ_COUNT;
    mq_main.sx = z, mq_main.isx = 1 / z, mq_main.x0 = -mq_main.n * z * 0.5f + (cnt ? mq_shx : 0), mq_main.wk = 0.6f;
    mq_main.yc = (cnt ? 5 + mq_shy : 1) + mq_dy;
    marquee_letters(mq_main, bs * (1 + pulse), 0.8f, (int)mq_hb + 140, 18, br);
    marquee_set(mq_lab, lab, false, MQ_SC, MQ_SCH);
    marquee_set(mq_unit, unit, false, MQ_SC, MQ_SCH);
    mq_lab.sx = mq_unit.sx = mq_lab.isx = mq_unit.isx = 1, mq_lab.wk = mq_unit.wk = 0.35f;
    mq_lab.x0 = -mq_lab.n * 0.5f, mq_unit.x0 = -mq_unit.n * 0.5f;
    mq_lab.yc = (cnt ? -19 : -17.5f) + mq_dy, mq_unit.yc = 20.5f + mq_dy;
    marquee_letters(mq_lab, 1, 0.3f, (int)mq_hb + 60, cnt ? 40 : 0, br * (cnt ? 0.7f + 0.3f * mq_pb : 0.9f));
    marquee_letters(mq_unit, 1, 0.3f, (int)mq_hb + 60, 0, br * 0.9f);
    mq_b0 = mq_b1 = 0, mq_bg_in = mq_bg_out = cnt ? 0.2f + 0.3f * mq_ring : 0.3f + 0.3f * A.K, mq_frame = cnt ? 3 : 2;
    const float reach = 4.5f + 0.35f * (0.4f + 2.8f * A.BASS + 2 * W.drop_env) + 3;  // (the glyph, the wave, a hop)
    mq_l0 = mq_lab.yc - reach, mq_l1 = mq_lab.yc + reach, mq_u0 = mq_unit.yc - reach, mq_u1 = mq_unit.yc + reach;
  } else {  // MQ_SLAM: the word zooms in from huge, a negative strobe, held, then it shatters
    marquee_set(mq_main, mq_word, false, MQ_NC, MQ_NCH);
    mq_zoom = 1 + 5 * expf(-mq_t / 0.07f) + 0.6f * mq_zoom_k;
    const float z = 2.5f * mq_zoom * (1 + 0.1f * A.K);
    mq_main.sx = z, mq_main.isx = 1 / z, mq_main.x0 = -mq_main.n * z * 0.5f, mq_main.yc = 0, mq_main.wk = 0.5f;
    marquee_letters(mq_main, 3.6f * mq_zoom, 0.35f, (int)mq_hb, 64, 255);
    mq_strobe -= dt, mq_sf++;
    mq_inv = mq_strobe > 0 && (mq_sf / 3 & 1);
    if (mq_t > (steady ? 5 / bps : 2.2f) && (A.beat || !steady || mq_t > 3.5f)) marquee_leave();
    mq_b0 = mq_b1 = 0, mq_bg_in = mq_bg_out = mq_strobe > 0 ? 0.15f : 0.3f + 0.2f * A.K, mq_frame = 2;
  }
  if (mq_kind == MQ_SCROLL || mq_kind == MQ_SLAM) mq_l0 = mq_l1 = mq_u0 = mq_u1 = 99;
  if (mq_ex >= 0) mq_l1 += 99, mq_u1 += 99;  // (falling)
}

static void marquee_render(uint8_t *v, uint8_t *h, int j0, int j1) {
  const float split = W.split, ch = mq_chase;
  const bool ghosts = split > 1.1f;  // (the hit itself: K over ~0.4)
  const int chi = rfloor(ch);
  const uint8_t inv_h = (uint8_t)(mq_hb + 128 + (mq_sf / 6) * 85);
  for (int j = j0; j <= j1; j++) {
    const float w = j + 0.5f - LMID;
    const bool band = w > mq_b0 && w < mq_b1, lab = w > mq_l0 && w < mq_l1, unit = w > mq_u0 && w < mq_u1;
    const float bgk = band ? mq_bg_in : mq_bg_out;
    const bool bulbs = mq_frame == 1 && (fabsf(w - mq_b0) < 0.6f || fabsf(w - mq_b1) < 0.6f);
    for (int i = row_i0[j]; i <= row_i1[j]; i++) {
      const int k = j * LG + i;
      const float u = i + 0.5f - LMID;
      float bv, su, sw;
      int bh, fh = 0;
      bg_at(k, i, j, bv, bh);
      marquee_warp(k, j, u, w, su, sw);
      float fv = marquee_at(mq_main, su, sw, fh);
      if (fv == 0 && ghosts) {  // the kick's ghosts, in other hues
        int gh;
        float g = marquee_at(mq_main, su - split, sw, gh);
        if (g > 0) fv = g * 0.5f, fh = gh + 85;
        else if ((g = marquee_at(mq_main, su + split, sw, gh)) > 0) fv = g * 0.5f, fh = gh - 85;
      }
      if (fv == 0 && lab) fv = marquee_at(mq_lab, u, w, fh);
      if (fv == 0 && unit) fv = marquee_at(mq_unit, u, w, fh);
      if (fv == 0) {
        if (bulbs) {  // marquee bulbs chasing along the sign's edges
          const int b = i + 99 + (w < 0 ? chi : -chi);
          fv = (b % 3 + 3) % 3 == 0 ? 120 + 135 * A.K : 22, fh = (b / 3 & 1) * 128 + (int)mq_hb;
        } else if (L_r[k] > 30.4f) {
          if (mq_frame == 2) {
            const int b = L_a[k] + chi * 4;
            if ((b & 15) < 5) fv = 90 + 165 * A.K, fh = (b >> 4 & 1) * 128 + (int)mq_hb;
          } else if (mq_frame == 3) {
            fv = L_a[k] < mq_ring * 256 ? mq_ring_v : 18, fh = (int)mq_hb + L_a[k] / 2;
          }
        }
      }
      if (mq_inv) {  // the slam's strobe: the panel one blazing color, the word cut out of it
        v[k] = fv > 0 ? 0 : 255, h[k] = inv_h;
        continue;
      }
      put(v, h, k, bv * bgk, bh, fv, fh);
    }
  }
}
static const Scene scene_marquee = {"marquee", marquee_enter, marquee_step, marquee_render};
