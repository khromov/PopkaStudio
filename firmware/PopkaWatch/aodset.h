// aodset.h — Always On's settings on the watch itself (the user, 6 Dec 2026: "all the studio's Always On buttons, to set
// it right on the watch"; web/mockups/watch206-alwayson.html, variant 4 "chips in one list", picked 6 Dec 2026).
// One sheet that scrolls up and down:
//   the pill Always On with its switch (off — the rest stays, dimmed);
//   rows "a grey label + its chips": After (5 s … 1 m), Brightness (Dim / Normal / Bright / Max), Dark if still
//   (Never / 2 m / 5 m / 15 m), Wake up (Tap / Raise / Buttons — one always stays on);
//   pills with switches: Back to face, Burn-in shift, Cover to sleep.
// What a firmware has no code for (the editor turned it off: power.h builds it only then) is not shown: Dark if still
// (PW_STILL), Raise (the motion sensor), Cover to sleep (FN_AOD_PALM). The values are power.h's own variables (the
// editor's values start them; the shade and the commands change them too) — read and set through pw_ao_get/pw_ao_set,
// defined there. Changed here — saved to flash 0.8 s later (settings_poll); another Load with other editor values wins
// again (a stamp of them, as Pomodoro's).
// A layer of a screen of its own (FL_AODSET), as Phone: the editor puts it into Gallery › Settings › Display when Always
// On is turned on. The 2.06, held wide (502 × 410) and tall (410 × 502): the same sheet, the width the screen's.
// Included from settings.h (before power.h — its functions are named here first).
#pragma once

enum { AO_ON, AO_IDLE, AO_LEVEL, AO_STILL, AO_TAP, AO_RAISE, AO_BTN, AO_HOME, AO_SHIFT, AO_PALM, AO_N };
static int pw_ao_get(int k);
static void pw_ao_set(int k, int v);
static bool pw_ao_has(int k);  // is its code in this firmware
static uint32_t pw_ao_stamp();  // the editor's values

extern const HaloFont gl_ao_ic22;  // (studio.py: WATCH_APP_FONTS["aodset"])
static const char *const AO_IC[5] = {"\xEF\x86\x86", "\xEF\x80\x97", "\xEF\x81\xBE", "\xEF\x89\x96", "\xEF\x94\xBF"};  // moon, clock, arrows, hand, palette (Theme)

#define AO_ACC 0xD7AEFB  // the mockup's Always On color
#define AO_INK 0x1B1B1F
#define AO_PILL 0x26292D
#define AO_OFF 0x5E5F64
#define AO_X 28.0f
#define AO_PILL_H 70.0f
#define AO_PILL_STEP 80.0f
#define AO_CHIP_H 56.0f
#define AO_CHIP_GAP 8.0f
#define AO_ROW_STEP 100.0f
#if defined(HALO_WATCH_WIDE)
#define AO_TITLE_X 36.0f
#define AO_TITLE_Y 42.0f
#define AO_TOP 72.0f
#else  // the 2.06 held tall: under the glass's round corners
#define AO_TITLE_X 52.0f
#define AO_TITLE_Y 80.0f
#define AO_TOP 112.0f
#endif
#define AO_DIM_A 0.35f

static const uint8_t AO_AFTER[5] = {5, 10, 15, 30, 60};
static const char *const AO_AFTER_S[5] = {"5 s", "10 s", "15 s", "30 s", "1 m"};
static const char *const AO_AFTER_RU[5] = {"5 с", "10 с", "15 с", "30 с", "1 мин"};
#ifndef HALO_AOD_NORMAL  // (the board's own Normal: board.h)
#define HALO_AOD_NORMAL 24
#endif
static const uint8_t AO_BRIGHT[4] = {13, HALO_AOD_NORMAL, 51, 89};
static const char *const AO_BRIGHT_S[4] = {"Dim", "Normal", "Bright", "Max"};
static const char *const AO_BRIGHT_RU[4] = {"Слабо", "Средне", "Ярко", "Макс"};
static const uint8_t AO_STILL_M[4] = {0, 2, 5, 15};
static const char *const AO_STILL_S[4] = {"Never", "2 m", "5 m", "15 m"};
static const char *const AO_STILL_RU[4] = {"Нет", "2 мин", "5 мин", "15 мин"};
static const char *const AO_WAKE_S[3] = {"Tap", "Raise", "Buttons"};
static const char *const AO_WAKE_RU[3] = {"Касание", "Подъём", "Кнопки"};
static const char *const AO_SW_S[3] = {"Back to face", "Burn-in shift", "Cover to sleep"};
static const char *const AO_SW_RU[3] = {"К циферблату", "Сдвиг пикселей", "Ладонь гасит"};
// The words in the screen's language (lang.h: FL_AODSET's): a list of them, English or Russian
#define AO_TR(en, ru) TR(FL_AODSET, en, ru)

// What can be tapped: laid out each frame (the sheet's own y, not the screen's), read by the next frame's finger
struct AoHit {
  float x, y, w, h;
  uint8_t key, val;  // AO_*, and for a row of chips — the value it sets
};
#define AO_HITS 24
static AoHit ao_hit0[AO_HITS];
static AoHit *ao_hit = ao_hit0;  // (themeset.h lays its own sheet out with these pills and chips: its own items and hits)
static int ao_nhit;
#define AO_IT 72
#if defined(HALO_BOARD_AMOLED206) && !defined(__EMSCRIPTEN__)
#ifndef ITEMS_PSRAM
#define ITEMS_PSRAM
#include <new>
// (the 2.06, 9 Dec 2026, the firmware's review: the items in the PSRAM, made at the first layout — the internal memory
// is the phone's visits' and the voice's. The PSRAM joins the heap in setup(): not a static array there)
template <int N> static HaloItem *items_psram() {
  HaloItem *q = (HaloItem *)heap_caps_malloc(sizeof(HaloItem) * N, MALLOC_CAP_SPIRAM);
  if (!q) abort();
  for (int i = 0; i < N; i++) new (&q[i]) HaloItem();
  return q;
}
#endif
static HaloItem *ao_it0;  // (8.4 KB)
static HaloItem *ao_it;
#else
static HaloItem ao_it0[AO_IT];
static HaloItem *ao_it = ao_it0;
#endif
static int ao_n;
static float ao_pos, ao_vel, ao_from, ao_max;  // the scroll: px down the sheet, its speed, where a drag began, how far
static bool ao_drag;
static int ao_armed = -1;  // the hit under a finger just down
static float ao_mid_title, ao_mid_24, ao_mid_20, ao_mid_ic;
#ifdef HAS_APPHEAD
static AppHead *ao_head;  // the top line of Always On (themeset.h: its own)
#endif
// Flash
static Preferences ao_prefs;
static bool ao_dirty;
static uint32_t ao_changed_ms;

static void ao_load() {  // settings_load: before power_build — the variables have their editor values already
  ao_prefs.begin("aodset", false);
  if (ao_prefs.getUInt("def", 0) != pw_ao_stamp()) {  // a Load with other editor values: those, and nothing saved
    ao_prefs.clear(), ao_prefs.putUInt("def", pw_ao_stamp());
    return;
  }
  static const char *const KEY[AO_N] = {"on", "idle", "lvl", "still", "tap", "raise", "btn", "home", "shift", "palm"};
  for (int k = 0; k < AO_N; k++)
    if (pw_ao_has(k) && ao_prefs.isKey(KEY[k])) pw_ao_set(k, ao_prefs.getInt(KEY[k], 0));
}
static void ao_save_poll() {  // settings_poll (loop): 0.8 s after the last change — all of them, as they are now
  if (!ao_dirty || millis() - ao_changed_ms < 800) return;
  ao_dirty = false;
  static const char *const KEY[AO_N] = {"on", "idle", "lvl", "still", "tap", "raise", "btn", "home", "shift", "palm"};
  for (int k = 0; k < AO_N; k++)
    if (pw_ao_has(k)) ao_prefs.putInt(KEY[k], pw_ao_get(k));
  LOG("aodset: saved (on %d, after %d s, level %d)\n", pw_ao_get(AO_ON), pw_ao_get(AO_IDLE), pw_ao_get(AO_LEVEL));
}
static void ao_change(int k, int v) {
  pw_ao_set(k, v), ao_dirty = true, ao_changed_ms = millis();
}

static void aodset_build() {
  ao_mid_title = halo_text_mid(gl_title, "Always On");
  ao_mid_24 = halo_text_mid(gl_t24, "Always On Back to face");
  ao_mid_20 = halo_text_mid(gl_t20, "After 0123456789 Normal");
  ao_mid_ic = halo_text_mid(gl_ao_ic22, AO_IC[0]);
}
static void aodset_enter() {
  ao_pos = ao_vel = 0, ao_drag = false, ao_armed = -1;
}

static int ao_hit_at(float x, float y) {  // (y: the screen's)
  y += ao_pos;
  for (int i = 0; i < ao_nhit; i++) {
    const AoHit &h = ao_hit[i];
    if (x > h.x - 4 && x < h.x + h.w + 4 && y > h.y - 4 && y < h.y + h.h + 4) return i;
  }
  return -1;
}
static void ao_tap(const AoHit &h) {
  switch (h.key) {
    case AO_ON: case AO_HOME: case AO_SHIFT: case AO_PALM: ao_change(h.key, !pw_ao_get(h.key)); break;
    case AO_TAP: case AO_RAISE: case AO_BTN: {  // one way to wake always stays on
      int on = 0;
      for (int k = AO_TAP; k <= AO_BTN; k++) on += pw_ao_has(k) && pw_ao_get(k);
      if (pw_ao_get(h.key) && on <= 1) break;
      ao_change(h.key, !pw_ao_get(h.key));
      break;
    }
    default: ao_change(h.key, h.val);
  }
}

static void aodset_update(float dt) {
  HaloFinger &f = halo_finger;
  if (f.pressed) ao_armed = f.owner ? -1 : ao_hit_at(f.x0, f.y0), ao_from = ao_pos, ao_vel = 0;
  if (f.down && f.dragging && !f.horiz && (ao_drag || f.drag_start) && halo_finger_claim(&ao_pos)) {  // the sheet follows
    ao_drag = true, ao_armed = -1;
    float p = ao_from - (f.y - f.y0);
    if (p < 0) p *= 0.4f;  // past an end: it gives less
    else if (p > ao_max) p = ao_max + (p - ao_max) * 0.4f;
    ao_pos = p;
  }
  if (f.dragging) ao_armed = -1;
  if (f.released && ao_drag) ao_drag = false, ao_vel = -f.vy;
  if (f.tap && ao_armed >= 0 && ao_armed < ao_nhit) ao_tap(ao_hit[ao_armed]);
  if (!f.down) {
    ao_armed = -1;
    if (!ao_drag) {  // let go: it glides on, slowing; past an end — back to it
      ao_pos += ao_vel * dt, ao_vel *= expf(-4.0f * dt);
      if (fabsf(ao_vel) < 20) ao_vel = 0;
      const float end = ao_pos < 0 ? 0 : ao_pos > ao_max ? ao_max : ao_pos;
      if (end != ao_pos) ao_vel *= 0.5f, ao_pos += (end - ao_pos) * fminf(1, 14 * dt);
      if (fabsf(end - ao_pos) < 0.3f) ao_pos = end;
    }
  }
}

// ---------- Drawing ----------
static HaloItem &ao_shape(int kind, float x, float y, float w, float h, float r, uint32_t c, float a, bool on_black) {
  HaloItem &it = ao_it[ao_n++];
  it.kind = kind, it.x = x, it.y = y, it.w = w, it.h = h, it.r = r, it.scale = 1, it.color = c, it.alpha = a;
  it.on_black = on_black, it.on = nullptr;
  return it;
}
static void ao_text(const HaloFont &f, const char *s, float mid, int align, float x, float y, uint32_t c, float a, const HaloItem *on) {
  HaloItem &it = ao_it[ao_n++];
  rg_text(it, f, s, mid, align, x, y, c, a, on);
  it.on_black = on == &halo_black;
}
static void ao_add_hit(float x, float y, float w, float h, int key, int val) {
  if (ao_nhit < AO_HITS) ao_hit[ao_nhit++] = {x, y, w, h, (uint8_t)key, (uint8_t)val};
}
// A pill the whole width: a dot with its icon, the words, a switch at the right (60 × 34; off — a ring)
static void ao_pill(float y, float o, const char *ic, const char *s, bool on, float a, int key) {
  const float wd = HALO_W - 2 * AO_X, my = y + AO_PILL_H / 2 - o;
  HaloItem &p = ao_shape(HI_RRECT, AO_X + wd / 2, my, wd, AO_PILL_H, AO_PILL_H / 2, AO_PILL, a, true);
  HaloItem &d = ao_shape(HI_CIRCLE, AO_X + 42, my, 0, 0, 22, on ? AO_ACC : AO_OFF, a, false);
  ao_text(gl_ao_ic22, ic, ao_mid_ic, 1, AO_X + 42, my, AO_INK, a, &d);
  ao_text(gl_t24, s, ao_mid_24, 0, AO_X + 78, my, GL_TEXT, a, &p);
  const float sx = AO_X + wd - 22 - 30;  // the switch's middle
  if (on) {
    ao_shape(HI_RRECT, sx, my, 60, 34, 17, AO_ACC, a, false);
    ao_shape(HI_CIRCLE, sx + 13, my, 0, 0, 12, AO_INK, a, false);
  } else {
    ao_shape(HI_RRECT, sx, my, 60, 34, 17, AO_OFF, a, false);
    ao_shape(HI_RRECT, sx, my, 55, 29, 14.5f, AO_PILL, a, false);
    ao_shape(HI_CIRCLE, sx - 13, my, 0, 0, 9, AO_OFF, a, false);
  }
  ao_add_hit(AO_X, y, wd, AO_PILL_H, key, 0);
}
// A grey label and a row of n chips; sel — the chip that is the value (-1 — none of them)
static void ao_chips(float &y, float o, const char *label, int n, const char *const *names, int sel, const bool *lit, int key,
                     const uint8_t *vals, float a) {
  const float wd = HALO_W - 2 * AO_X, gw = (wd - (n - 1) * AO_CHIP_GAP) / n;
  ao_text(gl_t20, label, ao_mid_20, 0, AO_X + 8, y + 12 - o, GL_DIM, a, &halo_black);
  for (int i = 0; i < n; i++) {
    const bool on = lit ? lit[i] : i == sel;
    const float x = AO_X + i * (gw + AO_CHIP_GAP), cy = y + 30 + AO_CHIP_H / 2 - o;
    HaloItem &c = ao_shape(HI_RRECT, x + gw / 2, cy, gw, AO_CHIP_H, AO_CHIP_H / 2, on ? AO_ACC : AO_PILL, a, true);
    ao_text(gl_t20, names[i], ao_mid_20, 1, x + gw / 2, cy, on ? AO_INK : GL_TEXT, a, &c);
    ao_add_hit(x, y + 30, gw, AO_CHIP_H, lit ? vals[i] : key, lit ? 0 : vals[i]);
  }
  y += AO_ROW_STEP;
}

static void aodset_layout(const HaloView &v) {
#if defined(HALO_BOARD_AMOLED206) && !defined(__EMSCRIPTEN__)
  if (!ao_it0) ao_it = ao_it0 = items_psram<AO_IT>();
#endif
  ao_n = 0, ao_nhit = 0;
  const float o = ao_pos;
  const bool on = pw_ao_get(AO_ON);
  const float a = on ? 1 : AO_DIM_A;
#ifdef HAS_APPHEAD
  static AppHead head;  // (the watch held wide: the gallery's top line — apphead.h)
  ah_layout(head, AO_TR("Always On", "Всегда вкл"), o, 1, v);
  ao_head = &head;
#else
  ao_text(gl_title, AO_TR("Always On", "Всегда вкл"), ao_mid_title, 0, AO_TITLE_X, AO_TITLE_Y - o, GL_TEXT, 1, &halo_black);
#endif
  float y = AO_TOP;
  ao_pill(y, o, AO_IC[0], AO_TR("Always On", "Всегда вкл"), on, 1, AO_ON);
  y += 84;
  int sel = -1;
  for (int i = 0; i < 5; i++) if (pw_ao_get(AO_IDLE) == AO_AFTER[i]) sel = i;
  ao_chips(y, o, AO_TR("After", "Через"), 5, AO_TR(AO_AFTER_S, AO_AFTER_RU), sel, nullptr, AO_IDLE, AO_AFTER, a);
  sel = -1;
  for (int i = 0; i < 4; i++) if (pw_ao_get(AO_LEVEL) == AO_BRIGHT[i]) sel = i;
  ao_chips(y, o, AO_TR("Brightness", "Яркость"), 4, AO_TR(AO_BRIGHT_S, AO_BRIGHT_RU), sel, nullptr, AO_LEVEL, AO_BRIGHT, a);
  if (pw_ao_has(AO_STILL)) {
    sel = -1;
    for (int i = 0; i < 4; i++) if (pw_ao_get(AO_STILL) == AO_STILL_M[i]) sel = i;
    ao_chips(y, o, AO_TR("Dark if still", "Гасить в покое"), 4, AO_TR(AO_STILL_S, AO_STILL_RU), sel, nullptr, AO_STILL, AO_STILL_M, a);
  }
  {  // Wake up: each chip its own switch
    const char *names[3];
    bool lit[3];
    uint8_t keys[3];
    int n = 0;
    for (int k = AO_TAP; k <= AO_BTN; k++)
      if (pw_ao_has(k)) names[n] = AO_TR(AO_WAKE_S, AO_WAKE_RU)[k - AO_TAP], lit[n] = pw_ao_get(k), keys[n++] = k;
    ao_chips(y, o, AO_TR("Wake up", "Пробуждение"), n, names, -1, lit, 0, keys, a);
  }
  for (int k = AO_HOME; k <= AO_PALM; k++) {
    if (!pw_ao_has(k)) continue;
    ao_pill(y, o, AO_IC[1 + k - AO_HOME], AO_TR(AO_SW_S, AO_SW_RU)[k - AO_HOME], pw_ao_get(k), a, k);
    y += AO_PILL_STEP;
  }
  ao_max = fmaxf(0, y + 6 - HALO_H);
  for (int i = ao_n; i < AO_IT; i++) {  // the rest: hidden, set afresh
    HaloItem &it = ao_it[i];
    it.kind = HI_CIRCLE, it.x = CX, it.y = CY, it.r = 0, it.scale = 1, it.alpha = 0, it.on_black = true, it.on = nullptr;
  }
  for (int i = 0; i < AO_IT; i++) {
    HaloItem &it = ao_it[i];
    if (i < ao_n && (it.y < -60 || it.y > HALO_H + 60)) it.alpha = 0;  // (off the screen: nothing to draw)
    halo_view_commit(it, v);
  }
}

static void aodset_draw() {
  for (int i = 0; i < ao_n; i++)
    if (ao_it[i].alpha > 0) halo_item_draw(ao_it[i]);
#ifdef HAS_APPHEAD
  if (ao_head) ah_draw(*ao_head);
#endif
}
