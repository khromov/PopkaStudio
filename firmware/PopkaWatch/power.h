// power.h — PopkaStudio's Functions: Always On when idle, and what the BOOT and PWR buttons do. Always On and sleep
// are projects/HaloWatch's power.h one to one (lib/Halo: halo_nav_ambient, halo_sleep; docs/halo.md, section 12); the
// lock is new: on HaloWatch it dimmed the screen and turned the touch off where it was, here it is Always On itself.
//
// Always On (FN_AOD): FN_AOD_IDLE s without touches and motion — the interface glides into Always On in one move, one
// spring (pw_amb: 0 — awake, 1 — Always On). Along it the panel dims from the awake level (pw_awake_level: Display's
// slider, settings.h; else PW_AWAKE) down to FN_AOD_BRIGHT (evenly for
// the eye) and the whole interface shrinks by 5 % around the screen center; on the face the face itself goes there,
// from any other screen it is fade through (halo_nav_ambient). Then the board sleeps and wakes once a minute for one
// frame: new digits, set without rolling, and the face a few pixels elsewhere (AMOLED burn-in: 8 places on a 7 px
// circle; FN_AOD_SHIFT — the editor's Burn-in shift, on by default; off — it stays put). A touch, a button or picking the board up — the same move back, quicker; the waking touch presses nothing.
// Off — the screen stays on. The face's animations (the stars, the pixel art: fc_calm) stop the moment the move into
// Always On starts and go on the moment the move back starts — the same both ways. Back to watch face (FN_AOD_HOME):
// once there (only the face is seen), everything over the face is closed (halo_nav_home_now) — the watch wakes on the
// face, the face itself coming out of Always On; off — on the screen where it was.
//
// The buttons (FN_BOOT, FN_PWR): FN_SCREEN_OFF — the same move to fully dark, the panel off; a touch, a button or
// picking it up — back. FN_AMBIENT — into Always On at once, as when idle (also with Always On off): the same button
// again, a touch or picking it up — back. FN_LOCK — into Always On with the touch off (a touch only wiggles the lock at the top); a long
// press of that same button — back, unlocked. Locked and asleep, a wake-up (a touch, motion, the minute) keeps the
// lock: the board stays up PW_LISTEN_S listening for the long press, then sleeps again. PWR wakes the board too: by its own
// pin on the 2.06, by a look at the power chip once a second elsewhere (its interrupt is not wired:
// boards/amoled175/hardware.md; until 25 Dec 2026 a press asleep waited for the next wake-up). On USB the board does not really sleep (Halo) — the same screens, the frames just go on.
//
// Waking up (FN_WAKE_TAP, FN_WAKE_RAISE, FN_WAKE_BTN — the editor's Always On → Wake up): what brings the screen back
// from Always On or dark — a touch, picking the watch up (the motion sensor; off — the sensor is not even started,
// unless the Steps layer needs it — then the pedometer has it and motion never wakes the board), a button (BOOT or PWR:
// in Always On and dark any press only wakes, its action is for an awake watch). A way that is off is not a way: the
// board, woken by it, goes straight back to sleep; motion with Raise off is not activity either. At least one is on
// (the editor and studio.py see to it). Locked — only the long press of the lock's button, as before, or — a watch with
// the studio's panel — a finger held on the glass (shade_watch.h qs lk N; pw_hold_ms below). The command
// wake — always.
//
// A palm over the screen (FN_AOD_PALM — the editor's Always On → Cover to sleep; only boards whose touch chip tells a
// palm: the passport's "palm"): awake — the same move as when idle, into Always On, or to dark with Always On off, but
// quick (~0.15 s: "at once", the user's word — 26 Nov 2026); the touch the palm began presses nothing, the palm wakes
// nothing (lib/Halo: halo_palm_listen); the hand's own motion (PW_PALM_HUSH_US) and its edge's touch as the palm goes
// (halo_palm_near) neither stop the move nor wake the watch (before, the palm had to be held till the calm move was
// over) — a tap right after the palm has gone wakes it. Fading,
// Always On, dark or locked — nothing. The command palm — the same without a hand.
//
// The editor writes the settings into layers.h; its page changes them on the fly (engine/studio_api.h: studio_fn).
// Commands: aod on|off, aod N (the panel in Always On, of 255), aod home on|off (Back to watch face), aod shift on|off
// (Burn-in shift), aod test [N] (an instrument: into Always On really asleep on USB too, woken at the N-th minute as by a
// touch — the wake from a real sleep seen by trace), idle N (s), sleep
// (Always On now), wake (as a touch);
// lib/Halo's boot / boot long, pwr / pwr long — the buttons.
// Included from PopkaWatch.ino after face.h.
#include <sys/time.h>

#ifndef FN_AOD  // layers.h has them when the editor wrote it
#define FN_AOD 1
#define FN_AOD_IDLE 15
#define FN_AOD_BRIGHT 24
#define FN_BOOT 1
#define FN_PWR 2
#endif
#ifndef FN_AOD_HOME
#define FN_AOD_HOME 0  // out of Always On on the face (1) or where it was (0)
#endif
#ifndef FN_AOD_SHIFT
#define FN_AOD_SHIFT 1  // Always On: a few pixels elsewhere every minute (AMOLED burn-in)
#endif
#ifndef FN_AOD_PALM
#define FN_AOD_PALM 0  // a palm over the screen: Always On (or dark)
#endif
#ifndef FN_AOD_STILL
#define FN_AOD_STILL 0  // minutes lying still, then Always On goes dark; moved — Always On again (0 — never)
#endif
// Lying still (FN_AOD_STILL — the editor's Always On → When still; 30 Nov 2026, the user: "no one looks at a watch on a
// table — the screen off, picked up — Always On"): Always On's panel costs ~2 mA whatever it shows (pbench), dark ~0.
// The motion sensor runs (wake-on-motion, ~55 µA) but only notes motion while Always On sleeps (lib/Halo:
// halo_motion_listen) — a wrist moves all the time, its every move a wake-up would cost more than it saves; the
// minute's wake-up (it draws the time anyway) looks whether the watch moved. No motion and no touch for FN_AOD_STILL
// minutes — at the next minute the screen goes dark: the panel asleep (Sleep In), no more minutes to draw, the board
// asleep until something happens. Motion then wakes it (listened to now) — Always On again, its time drawn at once (not
// the whole screen: as Always On was); a touch or a button — the whole screen, as from dark. Only motion, no more of it
// (a bump of the table) — dark again after a minute. Raise on — motion wakes the whole screen, as always. Not with the
// Steps layer: its pedometer takes the sensor (no motion events); not locked
#if FN_AOD_STILL && defined(HALO_MOTION_LISTEN) && !FN_STEPS
#define PW_STILL 1
#else
#define PW_STILL 0
#endif
#ifndef FN_WAKE_TAP
#define FN_WAKE_TAP 1
#define FN_WAKE_RAISE 1
#define FN_WAKE_BTN 1
#endif
enum { FN_NOTHING, FN_SCREEN_OFF, FN_LOCK, FN_AMBIENT };  // what a button does
#define PW_AWAKE 180        // the panel awake: HaloWatch's default brightness
#define PW_AOD_SCALE 0.95f  // Always On and dark: everything 5 % smaller
#define PW_LISTEN_S 3       // locked: awake this long after a wake-up, for the button's long press
#define PW_LOCK_Y 15.0f     // the lock's middle: where the Weather screen and the gallery show the time at the top

enum { PW_ACTIVE, PW_FADING, PW_AOD, PW_DARK };
static int pw_mode = PW_ACTIVE;
static bool pw_to_aod;        // where the fade goes: Always On or dark
static bool pw_aod_way;       // the way the spring left zero: to Always On (the brightness's curve, the face at the end)
static HaloSpring pw_amb;     // 0 — awake, 1 — Always On or dark
static HaloSpringK K_PW_OUT, K_PW_IN, K_PW_LOCK, K_PW_PALM;
static int64_t pw_active_us;  // the last touch or motion
static int64_t pw_woke_us;    // the screen came back then (the weather waits a moment after it: below)
static int64_t pw_listen_us;  // locked: stay up until then
// A palm (FN_AOD_PALM): the quick move (pw_quick — K_PW_PALM, at once to the eye); the hand that lays it moves the
// watch — till pw_hush_us that motion neither cancels the move nor wakes the watch; its touches — only while the palm
// is near (halo_palm_near: on the glass, or its edge going), so a tap right after it wakes (26 Nov 2026: a 1.5 s hush
// for touches too left the watch deaf 3–4 s to the eye)
#define PW_PALM_HUSH_US 1500000
static bool pw_quick;
static int64_t pw_hush_us;
static uint32_t pw_motion;
static int pw_sent = -1;      // the brightness last sent to the panel
static HaloView pw_view;      // the whole interface's view on the way to Always On
static bool pw_locked;
static int pw_lock_btn;       // the button that locked: 1 — BOOT, 2 — PWR (its long press unlocks)
static uint32_t pw_lock_ms;   // locked then (millis: halo_ms stands still asleep): a long press of that same press does not unlock
static HaloSpring pw_lock;    // 0 — unlocked, 1 — locked: the lock at the top fades and grows in
static uint32_t pw_shake_at;  // touched while locked then: the lock wiggles
// Locked, a finger held on the glass (4 Dec 2026, the user's 2.06 in a case — its buttons out of reach): after
// shade_unlock_s seconds — unlocked, a ring in the middle fills meanwhile (it shows after PW_HOLD_SHOW_MS: a brush of a
// sleeve lights nothing). A touch let go sooner — nothing, Always On stays. Only a touch that began locked counts
#define PW_HOLD_SHOW_MS 500
#define PW_HOLD_GAP_MS 400    // (no finger seen this long — let go: the reports after a wake-up come late)
static uint32_t pw_hold_ms, pw_hold_seen_ms;  // held since; the finger seen last
static float pw_hold_frac, pw_hold_a;         // (drawn) the ring's part, its alpha
static bool pw_hold_was, pw_holding;
static uint32_t pw_hold_sim_ms;  // (lock hold MS: as a finger down till then — a check without a hand)
static float pw_mid_lock;
static HaloItem pw_lock_ic;
static volatile bool pw_cmd_sleep, pw_cmd_wake;
static volatile int pw_test_wakes;
static int pw_wdiag, pw_wdiag_at;  // after a wake: frames left to time; the frame of the longest gap
static int64_t pw_wdiag_us, pw_wdiag_max, pw_wdiag_t0;  // (the last frame's time; the longest gap; the wake's time)  // aod test: the board really sleeps on USB too; this many minutes on — woken as by a touch
static volatile int pw_aod_on = FN_AOD, pw_idle_s = FN_AOD_IDLE, pw_aod_level = FN_AOD_BRIGHT, pw_aod_home = FN_AOD_HOME;
static volatile int pw_aod_shift = FN_AOD_SHIFT;
// The Dock (FN_DOCK — the editor's Always On → Dock, 9 Dec 2026, the user: "the same face, just repainted red; the
// strip in the middle is the battery"): in Always On with the cable's power the watch face's parts (wface.h) all turn
// the dock's colour, the panel goes to the dock's own brightness, the burn-in shift is on whatever its switch says, and
// lying still does not turn the screen dark. Only with the cable: on battery nothing of this runs (the board sleeps
// there, a frame a minute — the parts' own colours at once, no move). The battery's strip is the face's own
// (WF_DTGLYPH), read once a second. Commands: dock, dock on|off, dock RRGGBB, dock N (the panel, of 255)
#ifndef FN_DOCK
#define FN_DOCK 0
#define FN_DOCK_COLOR 0xFF453A
#define FN_DOCK_BRIGHT 60
#endif
#if HAS_WFACE && !defined(__EMSCRIPTEN__)
#define PW_DOCK 1
#define PW_DOCK_MS 1000  // awake when the cable comes: the dock this long after — if no computer answered by then
#ifdef HALO_BOARD_AMOLED206
bool hp_usb_computer();  // a computer on the cable — its frames come (halo_power.cpp)
#else
static inline bool hp_usb_computer() { return false; }
#endif
static volatile int pw_dock_on = FN_DOCK, pw_dock_level = FN_DOCK_BRIGHT;
static float pw_dock_mix;  // 0 — Always On as ever … 1 — the dock (0.6 s on the cable; off the cable — 0 at once)
static inline bool pw_docked() {
  if (!pw_dock_on) return false;
  const HaloBattery b = halo_battery();
  return b.ok && b.usb;
}
#else
#define PW_DOCK 0
static const float pw_dock_mix = 0;
static const int pw_dock_level = 0;
static inline bool pw_docked() { return false; }
#endif
#if HAS_AODSET
static volatile int pw_aod_palm = 1;  // Cover to sleep, when FN_AOD_PALM built it in: on (aodset.h — off on the watch)
#define PW_PALM_ON pw_aod_palm
#else
#define PW_PALM_ON 1
#endif
static volatile int pw_boot = FN_BOOT, pw_pwr = FN_PWR;
static int pw_boot_fn() {  // (settings.h: Display's hint)
  return pw_boot;
}
static volatile int pw_wake_tap = FN_WAKE_TAP, pw_wake_raise = FN_WAKE_RAISE, pw_wake_btn = FN_WAKE_BTN;
#if PW_STILL
static volatile int pw_still_s = FN_AOD_STILL * 60;  // lying still this long: dark (the command aod still N — in seconds)
static bool pw_still;           // dark because it lay still: motion brings Always On back, not the whole screen
static int64_t pw_moved_us;     // the last motion or touch seen
static uint32_t pw_still_seen;  // the motion count then
#endif
#define PW_WAKE_CMD 5  // woken by the command wake (the editor entering Try): always

// Does this wake-up (HALO_WAKE_*) bring the screen back — is its way on
static bool pw_wakes(uint8_t w) {
  return w == HALO_WAKE_TOUCH ? pw_wake_tap : w == HALO_WAKE_MOTION ? pw_wake_raise : w == HALO_WAKE_BOOT || w == HALO_WAKE_PWR ? pw_wake_btn : true;
}

// Asleep until something wants the board (settings_wake_ms: Pomodoro's interval ending) — or until ms, if sooner (0 — no
// timer of its own)
static void pw_sleep(uint32_t ms = 0) {
  const uint32_t want = settings_wake_ms();
  if (!ms && pw_mode == PW_DARK) ms = wxb_dark_ms();  // (dark: the phone's visits go on only with "also while dark" — wxble.h)
  halo_sleep(want && (!ms || want < ms) ? want : ms);
}

static uint32_t pw_ms_to_minute() {  // until the next minute, +30 ms to be sure it has turned
  struct timeval tv;
  gettimeofday(&tv, nullptr);
  return 60000 - (uint32_t)((tv.tv_sec % 60) * 1000 + tv.tv_usec / 1000) + 30;
}

// The panel's brightness: awake — PW_AWAKE; to Always On — down to its level, every frame the same share less (the eye
// sees brightness about as a logarithm); to dark — to zero along a square (the fade's end is the slow part)
static float pw_aod_shown(float awake) {  // Always On's level: no brighter than awake; the dock has its own
  return fminf(awake, pw_aod_level + (pw_dock_level - pw_aod_level) * pw_dock_mix);
}
static int pw_level(float awake) {
  const float k = pw_amb.x;
  if (k <= 0 || awake < 1) return (int)lroundf(awake);
  if (!pw_aod_way) return (int)lroundf(awake * (1 - k) * (1 - k));
  return (int)lroundf(awake * powf(pw_aod_shown(awake) / awake, k));
}

static void pw_fade(bool to_aod, bool quick = false) {
  if (pw_amb.x == 0) pw_aod_way = to_aod;
  pw_mode = PW_FADING, pw_to_aod = to_aod, pw_amb.target = 1, pw_quick = quick;
}

static void pw_wake(uint8_t w) {  // the screen where it was: back along the same spring
  static const char *const NAMES[] = {"button", "touch", "BOOT", "motion", "timer", "command", "taken off the charger", "PWR"};
  LOG("power: woke by %s\n", NAMES[w < 8 ? w : 0]);
  pw_wdiag = 40, pw_wdiag_max = 0, pw_wdiag_at = 0, pw_wdiag_us = pw_wdiag_t0 = esp_timer_get_time();  // (the way out: timed)
  energy_wake();  // (the hours' log: how often it was woken)
  // (aod test, woken before its minute — a touch, a button, motion: the test is over, USB stays up again. 9 Dec 2026,
  // the firmware's review: it slept for real on the cable after that, its port gone, till a restart)
  if (pw_test_wakes) pw_test_wakes = 0, halo_sleep_on_usb(false);
#if PW_STILL
  pw_still = false;
#endif
  pw_mode = PW_ACTIVE, pw_amb.target = 0, pw_active_us = pw_woke_us = esp_timer_get_time();
#if PW_STILL
  pw_moved_us = pw_active_us;  // (woken by a button: it counts from now, not from the last motion — else dark at once)
#endif
  wxb_lifted();
  wxb_woke(pw_woke_us, w != HALO_WAKE_MOTION && w != HALO_WAKE_TIMER);  // (the phone, if its visit is old; a tap or a button — even inside the wait after failures: wxble.h)
  halo_wake();  // woken by a button the chip reads or a command — lib/Halo would still take the next touch for a wake-up
  face_still(false);
  if (!halo_display_is_on()) halo_display_on(true);  // dark: the panel comes on at zero brightness
}

// A touch or BOOT that brought nothing back — why, in the log (the first tap after a long Always On woke nothing, the
// second did: 29 Nov 2026 — the chip, the board, or this)
static void pw_refused(uint8_t w, bool palm) {
  if (w != HALO_WAKE_TOUCH && w != HALO_WAKE_BOOT) return;
  LOG("power: %s brought nothing back — %s\n", w == HALO_WAKE_TOUCH ? "a touch" : "BOOT",
      pw_locked ? "locked" : !pw_wakes(w) ? "that way is off" : palm ? "a palm near (on the glass or just gone)" : "?");
}

static void pw_lock_set(bool on, int btn) {
  pw_locked = on, pw_lock_btn = btn, pw_lock.target = on, pw_lock_ms = millis();
  halo_touch_on(!on);
  LOG("%s\n", on ? "locked" : "unlocked");
}

// A button pressed (1 — BOOT, 2 — PWR; held — its long press) with what it does
static void pw_button(int btn, int fn, bool held, int64_t now) {
  if (pw_locked) {  // only the long press of the button that locked (a new press, not the one that locked): back
    if (held && btn == pw_lock_btn && millis() - pw_lock_ms > HALO_BOOT_LONG_MS + 300) pw_lock_set(false, 0), pw_wake(0);
    else if (!held) pw_shake_at = halo_ms() | 1, pw_listen_us = now + PW_LISTEN_S * 1000000ll;
    return;
  }
  if (held) return;
  if (pw_mode == PW_AOD || pw_mode == PW_DARK) {  // asleep: a press only wakes — if buttons do (Wake up)
    if (pw_wake_btn) pw_wake(0);
    return;
  }
  if (fn == FN_LOCK) {  // into Always On, locked — from anywhere (from dark too: the panel on, straight to its level)
    pw_lock_set(true, btn);
    if (!halo_display_is_on()) halo_display_on(true);
    if (pw_mode != PW_AOD) pw_aod_way = true, pw_fade(true);
  } else if (fn == FN_SCREEN_OFF) {
    if (pw_mode == PW_ACTIVE || (pw_mode == PW_FADING && pw_to_aod)) pw_fade(false);  // to dark (from anywhere on the way)
    else pw_wake(0);  // dark, Always On, or fading to dark — back
  } else if (fn == FN_AMBIENT) {
    if (pw_mode == PW_ACTIVE && (pw_amb.x == 0 || pw_aod_way)) pw_fade(true);  // into Always On, as when idle
    else pw_wake(0);  // Always On, dark, or on the way there — back
  }
}

// A palm laid on the screen (FN_AOD_PALM): awake — as when idle, into Always On (dark with Always On off)
static void pw_palm() {
  LOG("power: palm\n");
  if (pw_locked || pw_mode != PW_ACTIVE) return;  // (on the way, Always On or dark already)
  pw_hush_us = esp_timer_get_time() + PW_PALM_HUSH_US;
  pw_fade(pw_aod_on && (pw_amb.x == 0 || pw_aod_way), true);
}

#if FN_WIFI && !defined(__EMSCRIPTEN__)
// The time and the weather (HaloClock.h; every 15 minutes — wxfetch.h): on battery a scheduled sync waits for the screen
// or Always On — not dark (29 Nov 2026, the user: the face in Always On shows fresh weather without being woken; 26 Nov
// it waited for the screen alone — with no network it searched a whole minute every 10 minutes: now a join gives up in
// 15 s, and with no network the next try waits twice as long, 10 min … 4 h)
static bool pw_clock_may() {
  const HaloBattery b = halo_battery();
  return !b.ok || b.usb || pw_mode == PW_ACTIVE || pw_mode == PW_AOD;
}
// Awake on battery with a sync due: tell the clock — its wait stood still while the board slept. Not at once: the Wi-Fi
// join takes core 0 a moment and the screen's way back would lose frames (the log: 9–16 missed)
// Always On: the minute's wake-up (the board slept — the clock's wait stood still) tells it too; the sync holds the
// board up (halo_stay_awake) till the weather is in, and the face shows it the same minute
static void pw_clock_tick(int64_t now, uint8_t woke) {
  static int64_t poked;
  if (pw_mode == PW_ACTIVE && now - pw_woke_us > 1500000 && now - poked > 10000000 && halo_clock_due())
    poked = now, halo_clock_poke();
  else if (pw_mode == PW_AOD && woke && now - poked > 10000000 && halo_clock_due())
    poked = now, halo_clock_poke();
}
#else
static void pw_clock_tick(int64_t, uint8_t) {}
#endif

#if PW_STILL
static void pw_still_off(int64_t now) {  // lying still: the screen off — the panel asleep, nothing to draw
  LOG("power: lying still %d s — the screen off\n", (int)((now - pw_moved_us) / 1000000));
  pw_mode = PW_DARK, pw_still = true;
  halo_display_on(false);
  halo_motion_listen(true);
  wxb_laid(now);  // (the phone learns it lies — wxble.h; before the sleep: the visit holds the board up)
  pw_sleep();
}
static void pw_still_back(int64_t now) {  // moved: Always On again (its minute's digits at once — fc_check)
  LOG("power: moved — Always On again\n");
  pw_mode = PW_AOD, pw_still = false;
  // (only a bump — no more motion: dark again after a minute; more motion moves this on)
  pw_moved_us = now - (pw_still_s > 60 ? (pw_still_s - 60) * 1000000ll : 0);
  halo_display_on(true);
  fc_check = true;
  wxb_lifted();
  wxb_woke(now);  // (picked up after lying still: the weather, if it is old — wxble.h)
  pw_sleep(pw_ms_to_minute());
}
#endif

// Every frame, first (before the face: Always On wants its digits without rolling)
static void power_tick(float dt) {
  const HaloFinger &f = halo_finger;
  const int64_t now = esp_timer_get_time();
  if (pw_wdiag > 0) {  // the way out of Always On, timed (the journal: log): its first 40 frames — the longest gap between two
    const int64_t gap = now - pw_wdiag_us;
    if (gap > pw_wdiag_max) pw_wdiag_max = gap, pw_wdiag_at = 40 - pw_wdiag;
    pw_wdiag_us = now;
    if (--pw_wdiag == 0)
      LOG("power: the way out — 40 frames in %d ms, the longest gap %d ms (frame %d)\n", (int)((now - pw_wdiag_t0) / 1000),
          (int)(pw_wdiag_max / 1000), pw_wdiag_at);
  }
  const bool hush = now < pw_hush_us;  // (a palm just now: its hand's motion is nothing)
#if FN_AOD_PALM
  const bool palm = halo_palm_near();  // (a palm on the glass or just going: its touches are nothing)
#else
  const bool palm = false;
#endif
  const bool moved = pw_wake_raise && halo_motion_count() != pw_motion && !hush;  // (Raise off: motion is nothing)
  // touched, moved, recording or playing, a new firmware coming over Wi-Fi (ota.h) — not idle
  if (f.down || moved || settings_busy() || ota_state || ota_wanted()) pw_active_us = now;
  pw_motion = halo_motion_count();
#if PW_STILL
  if (f.down || halo_motion_count() != pw_still_seen) pw_still_seen = halo_motion_count(), pw_moved_us = now;
  halo_motion_listen(pw_wake_raise || (pw_mode == PW_DARK && pw_still));  // (asleep in Always On: motion only noted)
#endif
  uint8_t w = halo_woke();
  if (pw_cmd_wake) {  // as a touch: asleep — wake, fading out — back, awake — idle from now
    pw_cmd_wake = false, pw_active_us = now;
    if (!w && (pw_mode == PW_AOD || pw_mode == PW_DARK)) w = PW_WAKE_CMD;
    else if (pw_mode == PW_FADING && !pw_locked) pw_mode = PW_ACTIVE, pw_amb.target = 0;
  }
  if (settings_due() && (pw_mode == PW_AOD || pw_mode == PW_DARK || (pw_mode == PW_FADING && !pw_locked))) {
    // Pomodoro's interval ran out: the screen comes back for the alert (locked — the lock stays, the board stays up a
    // while for the sound); this frame's tick plays it
    if (pw_locked) pw_listen_us = now + PW_LISTEN_S * 1000000ll;
    else pw_wake(4), w = 0;
  }
  const bool boot = halo_boot_click(), boot_held = halo_boot_long();
  // (the PWR press that woke the watch: its flag comes as the button is let go — that press has done its work. Locked — it
  // may be the long one that unlocks)
  static uint32_t pwr_woke_ms;
  uint8_t pwr = halo_pwr_event();
  if (w == HALO_WAKE_PWR && !pwr && !pw_locked && pw_wake_btn) pwr_woke_ms = halo_ms() | 1;
  else if (pwr && pwr_woke_ms) pwr = halo_ms() - pwr_woke_ms < 4000 ? 0 : pwr, pwr_woke_ms = 0;
  if (halo_finger_blocked() && pw_locked) {
    pw_shake_at = halo_ms() | 1, pw_listen_us = now + PW_LISTEN_S * 1000000ll;
    pw_hold_ms = pw_hold_seen_ms = halo_ms(), pw_holding = true;
  }
#if HAS_SHADE && (defined(HALO_WATCH) || defined(HALO_WATCH_WIDE) || defined(HALO_ROUND))
  const uint32_t unlock_ms = shade_unlock_s() * 1000u;
#else
  const uint32_t unlock_ms = 0;
#endif
  // (pw_holding, not pw_hold_ms != 0: "ms | 1" as the mark put the start a millisecond ahead on even ones — the time held
  // came out as 4294967295 ms and one tap unlocked, 4 Dec 2026)
  const uint32_t ms = halo_ms(), held_ms = pw_holding ? ms - pw_hold_ms : 0;
  if (pw_holding) {
    if (halo_finger_off_down() || (pw_hold_sim_ms && (int32_t)(pw_hold_sim_ms - ms) > 0)) pw_hold_seen_ms = ms;
    if (!pw_locked || !unlock_ms || ms - pw_hold_seen_ms > PW_HOLD_GAP_MS) {
      if (pw_locked && unlock_ms && held_ms > 1000) LOG("lock: held %u ms of %u — let go\n", (unsigned)held_ms, (unsigned)unlock_ms);
      pw_holding = false;
    } else {
      pw_listen_us = now + PW_LISTEN_S * 1000000ll;  // (up while the finger is down)
      if (held_ms >= unlock_ms) {
        LOG("lock: held %u ms — ", (unsigned)held_ms);
        pw_holding = false, pw_lock_set(false, 0), pw_wake(0);
      }
    }
  }
  pw_hold_frac = pw_holding && unlock_ms ? halo_clamp01((float)held_ms / unlock_ms) : 0;
  pw_hold_a = pw_holding ? halo_clamp01(((float)held_ms - PW_HOLD_SHOW_MS) / 250.0f) : 0;
#ifdef HALO_ONE_BUTTON
#define PW_DBL_MS 300
  static uint32_t pw_click_at;
  if (pw_locked) {
    if (boot || boot_held) pw_click_at = 0, pw_button(1, pw_boot, boot_held, now);
  } else if (pw_mode == PW_AOD || pw_mode == PW_DARK) {
    if (boot || boot_held) {
      pw_click_at = 0;
      if (pw_wake_btn) pw_wake(0);
    }
  } else if (pw_mode == PW_FADING) {
    if (boot || boot_held) pw_click_at = 0, pw_mode = PW_ACTIVE, pw_amb.target = 0, pw_active_us = now;
  } else {
    if (boot_held) {
      pw_click_at = 0, pw_active_us = now;
      const int act = pw_boot != FN_NOTHING ? pw_boot : FN_SCREEN_OFF;
      pw_button(1, act, false, now);
    } else if (boot) {
      pw_active_us = now;
      if (!pw_click_at) pw_click_at = millis() | 1;
      else {
        pw_click_at = 0;
        if (!onebtn_action()) pw_fade(true);
      }
    }
    if (pw_click_at && (uint32_t)(millis() - pw_click_at) >= PW_DBL_MS) pw_click_at = 0, onebtn_next();
  }
#else
  if (boot || boot_held) pw_button(1, pw_boot, boot_held, now);
#endif
  if (pwr) pw_button(2, pw_pwr, pwr & HALO_PWR_LONG, now);
#if FN_AOD_PALM
  if (halo_touch_palm() && PW_PALM_ON) pw_palm();
#endif
#if PW_DOCK
  // The charger (USB or the back's pins: the same VBUS; the power chip's plug read every 250 ms, asleep every 3 s):
  // - put on awake: the dock in PW_DOCK_MS, not after the whole idle (10 Dec 2026, the user: "the watch knows it charges
  //   at once, the dock comes much later"); a computer that answers by then (its frames — the Mac, the studio, a flash)
  //   — no dock: the usual idle, the screen for whoever works with it; a touch since the cable came — the usual idle too
  // - taken off in Always On (the dock): the screen comes on — the hand took it (the phone's visit: wxble, "unplugged");
  //   locked — stays as it is. Taken off awake: the idle from now
  {
    static int8_t was = -1;
    static int64_t dock_at;
    const bool d = pw_docked();
    if (was == 0 && d && pw_mode == PW_ACTIVE && pw_aod_on && !pw_locked) dock_at = now + PW_DOCK_MS * 1000ll;
    if (!d || f.down || pw_mode != PW_ACTIVE) dock_at = 0;
    else if (dock_at && hp_usb_computer()) dock_at = 0, LOG("dock: a computer on the cable — no dock\n");
    else if (dock_at && now >= dock_at && pw_amb.x == 0) dock_at = 0, pw_cmd_sleep = true, LOG("dock: on the charger — the dock\n");
    if (was == 1 && !d) {
      LOG("dock: off the charger\n");
      if (pw_mode == PW_AOD && !pw_locked) w = 0, pw_wake(6);
      else if (pw_mode == PW_ACTIVE) pw_active_us = now;
    }
    was = d;
  }
#endif
  switch (pw_mode) {
    case PW_ACTIVE:
      wxb_awake(now);  // (the screen on — with Always On off for good: the phone's visits by time too, wxble.h)
      if (!pw_locked && (pw_cmd_sleep || (pw_aod_on && pw_idle_s && now - pw_active_us > pw_idle_s * 1000000ll)) &&
          (pw_amb.x == 0 || pw_aod_way))
        pw_fade(true);
      break;
    case PW_FADING:
      // Touched or picked up while fading to Always On — the screen comes back (the touch is off when locked; a button
      // pressed in a hand moves the board too — the dark fade is not cancelled by that)
      if (!pw_locked && ((f.down && pw_wake_tap && !palm) || (pw_to_aod && moved))) {
        pw_mode = PW_ACTIVE, pw_amb.target = 0, pw_active_us = now;
      } else if (pw_amb.x > 0.995f || (!pw_aod_way && pw_level(pw_awake_level) == 0)) {  // there: the rest is not seen
        halo_spring_set(pw_amb, 1);
        if (pw_to_aod) {
          pw_mode = PW_AOD;
          face_still(true);
          if (pw_aod_home) halo_nav_home_now();  // Back to watch face: only the face is seen now — close the rest
        } else {
          pw_mode = PW_DARK;
          halo_display_on(false), LOG("screen off\n");
          pw_sleep();
        }
      }
      break;
    case PW_AOD:
      if (w == HALO_WAKE_TIMER && pw_test_wakes > 0 && --pw_test_wakes == 0) {  // (aod test: the minute's wake-up as a touch)
        halo_sleep_on_usb(false), pw_wake(PW_WAKE_CMD);
      } else if (w && w != HALO_WAKE_TIMER && !pw_locked && pw_wakes(w) && !(w == HALO_WAKE_TOUCH && palm) && !(w == HALO_WAKE_MOTION && hush)) {
        pw_wake(w);
      } else {
        pw_refused(w, palm);
#if PW_STILL
        if (w && pw_still_s && !pw_locked && !pw_docked() && !pw_test_wakes && now - pw_moved_us >= pw_still_s * 1000000ll) {  // (the dock lies still: lit)
          pw_still_off(now);
          break;
        }
#endif
        if (w) fc_check = true;  // a new minute (or a wake-up that took its place — a touch of the palm): the digits
        if (w == HALO_WAKE_TIMER) wxb_minute(now);  // (the station's weather, if the face shows it and it is old)
        // locked: up a while, for the button — after a touch, motion or BOOT, not after the minute's own timer (the
        // review of 9 Dec 2026: 3 s up every minute, ~5 % of the time; PWR's long press is latched by its chip and read
        // at the next wake-up anyway, BOOT wakes the board itself)
        if (w && w != HALO_WAKE_TIMER && pw_locked) pw_listen_us = now + PW_LISTEN_S * 1000000ll;
        if (!halo_asleep() && now >= pw_listen_us) pw_sleep(pw_ms_to_minute());  // until the next minute (or sooner)
      }
      break;
    case PW_DARK:
#if PW_STILL
      if (pw_still && w == HALO_WAKE_MOTION && !pw_wake_raise) {
        pw_still_back(now);
        break;
      }
#endif
      // (a timer in the dark is the phone's visit, or the 5-s wait for it to end: the screen stays dark, asleep again.
      // 1 Dec 2026: only the visit's own timer was taken so — the wait's wake-up after it went on to pw_wake: the screen
      // on in full for ~15 s and Always On for a minute after every dark visit. Pomodoro's alert — settings_due, above)
      if (w == HALO_WAKE_TIMER) {
        wxb_dark(now);
        if (!halo_asleep()) pw_sleep();
        break;
      }
      if (w && pw_wakes(w) && !(w == HALO_WAKE_TOUCH && palm) && !(w == HALO_WAKE_MOTION && hush)) pw_wake(w);
      else if (w && !halo_asleep()) pw_refused(w, palm), pw_sleep();  // (a way that is off, or the palm's own hand)
      break;
  }
  if (ota_state && pw_mode != PW_ACTIVE && !pw_locked) pw_wake(PW_WAKE_CMD);  // (a firmware coming: its screen seen)
  ota_awake = pw_mode == PW_ACTIVE;  // (Load over Wi-Fi listens while the watch is awake: ota.h)
  pw_cmd_sleep = false;  // sent while already asleep — it must not put the board back to sleep right after it wakes
  fc_calm = pw_mode == PW_AOD || (pw_mode == PW_FADING && pw_to_aod);  // the animations: still from the move's start
#if PW_STILL
  fc_calm |= pw_still;  // (dark for lying still: Always On's face, still — it comes back as it was)
#endif
  // (the move's step: at most two frames — a frame held up (a flash write, the radio, a cold cache after a real sleep)
  // and the next one would catch the zoom up at once: it froze, then jumped to the end; 29 Nov 2026, the user's word.
  // Now after a hitch it goes on from where it stood)
  halo_spring_run(pw_amb, pw_amb.target > 0.5f ? (pw_quick ? K_PW_PALM : K_PW_IN) : K_PW_OUT, fminf(dt, 1 / 30.0f));
  halo_spring_run(pw_lock, K_PW_LOCK, dt);
#if PW_DOCK
  pw_dock_mix = pw_docked() ? fminf(1, pw_dock_mix + fminf(dt, 1 / 30.0f) * 1.7f) : 0;
  dock_k = pw_aod_way ? pw_dock_mix * halo_clamp01(pw_amb.x) : 0;  // (along the move into Always On and back)
#endif
#ifdef HALO_PANEL_IDLE
  // Always On: the panel's own scan 60 → 15 Hz (Idle) — its current ~2.5 → ~2.0 mA, the picture the same (pbench, 30 Nov
  // 2026: boards/amoled206/hardware.md); 60 again the moment the watch wakes — sent before the way out's first frame
  static bool pw_idle_sent;
#ifdef HALO_PANEL_IDLE_FROM  // (a panel that flickers at 15 Hz when dim: 60 there)
  const bool idle = pw_mode == PW_AOD && lroundf(pw_aod_shown(pw_awake_level)) >= HALO_PANEL_IDLE_FROM;
  if (idle != pw_idle_sent) pw_idle_sent = idle, halo_display_idle(idle);
#else
  if ((pw_mode == PW_AOD) != pw_idle_sent) pw_idle_sent = pw_mode == PW_AOD, halo_display_idle(pw_idle_sent);
#endif
#endif
  const int level = pw_level(pw_awake_level);
  if (level != pw_sent) halo_brightness(level), pw_sent = level;
  energy_tick(pw_mode == PW_AOD ? EN_AOD : pw_mode == PW_DARK ? EN_DARK : EN_ON);
  pw_clock_tick(now, w);
}

// After face_tick (its minute is fresh), before halo_nav_update: the whole interface's view along the spring — 5 %
// smaller, and in Always On a few pixels elsewhere every minute (where — kept while the spring moves: a minute that
// turns on the way would make the face jump)
static void power_view() {
  static const int8_t SX[8] = {0, 5, 7, 5, 0, -5, -7, -5}, SY[8] = {-7, -5, 0, 5, 7, 5, 0, -5};
  static int spot;
  if (fc_min >= 0 && (pw_mode == PW_AOD || pw_amb.x == 0)) spot = fc_min & 7;
  const float k = pw_amb.x, m = pw_aod_way && (pw_aod_shift || pw_dock_mix > 0) ? k : 0;  // (the shift: only with Burn-in shift on, or docked)
  pw_view = {SX[spot] * m, SY[spot] * m, 1 + (PW_AOD_SCALE - 1) * k, 1, false};
  halo_nav_ambient(k, pw_view, pw_aod_way);
}

// The lock over everything (laid out after halo_nav_update, drawn after halo_nav_draw), along with it into Always On:
// grows from 0.7 and fades in over the second half of the lock spring; touched while locked — a short wiggle (10 Hz,
// 0.45 s, dying away) — HaloWatch's lock icon (display.h), the gallery's icon font at 18 px
static void power_lock_layout() {
  const float a = halo_clamp01(pw_lock.x * 2 - 1), t = pw_shake_at ? (halo_ms() - pw_shake_at) / 1000.0f : 9;
  const float shake = t < 0.45f ? 5 * sinf(t * 2 * HALO_PI * 10) * (1 - t / 0.45f) : 0, s = 0.75f * (0.7f + 0.3f * a);
  gl_text_mid(pw_lock_ic, gl_ic24, "", pw_mid_lock, CX + shake, PW_LOCK_Y, s, 0xC6C6C6, a > 0.01f ? a : 0,
              &halo_black);
  pw_lock_ic.on_black = true;
  if (shake != 0) halo_subpixel = true;
  halo_view_commit(pw_lock_ic, pw_view);
  const bool hold = pw_hold_a > 0.01f;  // (the ring: its box drawn again while it is seen, and once after)
  if (hold || pw_hold_was) halo_damage_f(CX - 72, CY - 72, CX + 72, CY + 72);
  pw_hold_was = hold;
}

static void power_lock_draw() {
  halo_item_draw(pw_lock_ic);
  if (pw_hold_a > 0.01f) {
    halo_circle(CX, CY, 68, 0x000000, pw_hold_a);
    halo_ring(CX, CY, 54, 7, pw_hold_frac, 0xC6C6C6, 0x2A2A2A, pw_hold_a);
  }
}

static void power_build() {  // after halo_begin: the motion sensor is on its I2C bus
  K_PW_IN = halo_spring(0.8f, 1);   // to Always On — calm: ~0.5 s most of the way
  K_PW_OUT = halo_spring(0.5f, 1);  // awake — quicker: ~0.3 s
  K_PW_PALM = halo_spring(0.25f, 1);  // a palm — at once to the eye: ~0.15 s
  K_PW_LOCK = halo_spring(0.4f, 1);
  pw_mid_lock = halo_text_mid(gl_ic24, "");
#if FN_WAKE_RAISE || FN_STEPS || PW_STILL || defined(__EMSCRIPTEN__)
  halo_motion_begin(150);  // (Raise off, no Steps, not When still — the motion sensor stays off)
#endif
#if PW_STILL
  pw_moved_us = esp_timer_get_time();
#endif
  pw_active_us = pw_woke_us = esp_timer_get_time();
#if FN_WIFI && !defined(__EMSCRIPTEN__)
  halo_clock_gate(pw_clock_may);
#endif
#if FN_AOD_PALM
  halo_palm_listen(true);
#endif
#if PW_DOCK
  dock_col = FN_DOCK_COLOR;
  halo_command("dock", [](const char *a) {
    while (*a == ' ') a++;
    if (!strncmp(a, "on", 2)) pw_dock_on = 1;
    else if (!strncmp(a, "off", 3)) pw_dock_on = 0;
    else if (strlen(a) == 6) dock_col = strtoul(a, nullptr, 16) & 0xFFFFFF;
    else if (*a) pw_dock_level = constrain(atoi(a), 1, 255);
    const HaloBattery b = halo_battery();
    LOG("dock: %s, colour %06X, the panel %d of 255; the cable %s; now %d%% of the way (Always On %d%%)\n", pw_dock_on ? "on" : "off",
        (unsigned)dock_col, (int)pw_dock_level, b.ok && b.usb ? "in" : "out", (int)(pw_dock_mix * 100), (int)(pw_amb.x * 100));
  });
#endif
  halo_command("aod", [](const char *a) {
    if (isdigit((unsigned char)*a)) pw_aod_level = constrain(atoi(a), 1, 255), LOG("aod: brightness %d\n", pw_aod_level);
    else if (!strncmp(a, "home", 4)) pw_aod_home = !strstr(a, "off"), LOG("aod: back to face %s\n", pw_aod_home ? "on" : "off");
    else if (!strncmp(a, "shift", 5)) pw_aod_shift = !strstr(a, "off"), LOG("aod: burn-in shift %s\n", pw_aod_shift ? "on" : "off");
#if PW_STILL
    else if (!strncmp(a, "still", 5)) pw_still_s = max(0, atoi(a + 5)), LOG("aod: dark when still %d s\n", pw_still_s);
#endif
    else if (!strncmp(a, "test", 4)) {  // aod test [N]: Always On now, really asleep (USB too), N minutes on (2) — woken as a
      pw_test_wakes = max(1, atoi(a + 4) ? atoi(a + 4) : 2);  // touch would: the wake from a real sleep, with trace on
      halo_sleep_on_usb(true), pw_cmd_sleep = true;
      LOG("aod: test — asleep for real, woken at the %d-th minute\n", pw_test_wakes);
    }
    else pw_aod_on = strcmp(a, "off") != 0, LOG("aod: %s\n", pw_aod_on ? "on" : "off");
  });
  halo_command("idle", [](const char *a) { pw_idle_s = max(0, atoi(a)), LOG("idle: %d s\n", pw_idle_s); });
  halo_command("sleep", [](const char *) { pw_cmd_sleep = true; });
  // lock — as the panel's Lock; lock off; lock hold MS — as a finger laid on the locked glass for MS (checks)
  halo_command("lock", [](const char *a) {
    if (!strncmp(a, "hold", 4)) {
      if (pw_locked) pw_hold_ms = pw_hold_seen_ms = halo_ms(), pw_holding = true, pw_hold_sim_ms = halo_ms() + max(0, atoi(a + 4));
      pw_listen_us = esp_timer_get_time() + PW_LISTEN_S * 1000000ll;
      LOG("lock: %s\n", pw_locked ? "a finger laid (a check)" : "not locked");
    } else if (strstr(a, "off")) {
      if (pw_locked) pw_lock_set(false, 0), pw_wake(0);
    } else if (!pw_locked) {
      pw_lock_set(true, 1);
      if (pw_mode != PW_AOD) pw_aod_way = true, pw_fade(true);
    }
  });
  halo_command("wake", [](const char *) { pw_cmd_wake = true; });
}

#if HAS_AODSET
// Always On's own screen (aodset.h, 6 Dec 2026): the same variables the editor's values start and the commands change —
// nothing of how they work here is new. What this firmware has no code for (the editor turned it off) is not offered
static bool pw_ao_has(int k) {
  if (k == AO_STILL) return PW_STILL;
  if (k == AO_PALM) return FN_AOD_PALM;
#if (FN_WAKE_RAISE || PW_STILL) && !FN_STEPS
  if (k == AO_RAISE) return true;  // (the motion sensor runs)
#else
  if (k == AO_RAISE) return false;
#endif
  return true;
}
static int pw_ao_get(int k) {
  switch (k) {
    case AO_ON: return pw_aod_on;
    case AO_IDLE: return pw_idle_s;
    case AO_LEVEL: return pw_aod_level;
#if PW_STILL
    case AO_STILL: return pw_still_s / 60;
#endif
    case AO_TAP: return pw_wake_tap;
    case AO_RAISE: return pw_wake_raise;
    case AO_BTN: return pw_wake_btn;
    case AO_HOME: return pw_aod_home;
    case AO_SHIFT: return pw_aod_shift;
    case AO_PALM: return pw_aod_palm;
  }
  return 0;
}
static void pw_ao_set(int k, int v) {
  switch (k) {
    case AO_ON: pw_aod_on = v != 0; break;
    case AO_IDLE: pw_idle_s = constrain(v, 0, 600); break;
    case AO_LEVEL: pw_aod_level = constrain(v, 1, 255); break;
#if PW_STILL
    case AO_STILL: pw_still_s = constrain(v, 0, 60) * 60; break;
#endif
    case AO_TAP: pw_wake_tap = v != 0; break;
    case AO_RAISE:
      pw_wake_raise = v != 0;
#if defined(HALO_MOTION_LISTEN) && !PW_STILL
      halo_motion_listen(pw_wake_raise);  // (Raise off: motion no longer wakes the board for nothing; PW_STILL sets it each frame)
#endif
      break;
    case AO_BTN: pw_wake_btn = v != 0; break;
    case AO_HOME: pw_aod_home = v != 0; break;
    case AO_SHIFT: pw_aod_shift = v != 0; break;
    case AO_PALM: pw_aod_palm = v != 0; break;
  }
  LOG("aodset: %d = %d\n", k, v);
}
static uint32_t pw_ao_stamp() {  // the editor's values (another Load with other ones — they win again)
  uint32_t h = 2166136261u;
  const int ed[] = {FN_AOD, FN_AOD_IDLE, FN_AOD_BRIGHT, FN_AOD_STILL, FN_WAKE_TAP, FN_WAKE_RAISE, FN_WAKE_BTN, FN_AOD_HOME,
                    FN_AOD_SHIFT, FN_AOD_PALM};
  for (int x : ed) h = (h ^ (uint32_t)x) * 16777619u;
  return h ? h : 1;
}
#endif

#if HAS_SHADE
// The quick settings panel (shade_rect.h): Always On now, the Buttons' Lock and Screen off, Wi-Fi's "sync now"
static bool shade_aod_is_on() {
  return pw_aod_on;
}
static void shade_power(int what) {
  pw_active_us = esp_timer_get_time();
  if (what == SI_AOD) {
    pw_aod_on = !pw_aod_on, LOG("aod: %s (panel)\n", pw_aod_on ? "on" : "off");
  } else if (what == SI_LOCK) {  // as the button's Lock: Always On, the touch off; a long BOOT unlocks
    pw_lock_set(true, 1);
    if (pw_mode != PW_AOD) pw_aod_way = true, pw_fade(true);
  } else if (what == SI_OFF) {
    pw_fade(false);
  } else if (what == SI_WIFI) {
#if FN_WIFI && !defined(__EMSCRIPTEN__)
    halo_clock_now();  // (as the command ntp: the time and the weather now)
#endif
  }
}
#endif
#if HAS_FLOW
// Dot flow's panel (flow.h fw_panel, 30 Nov 2026): the Shade's own actions — 0 Wi-Fi "sync now", 2 Always On, 3 Screen
// off, 4 Lock (shade_watch.h SI_*: the same numbers)
static bool fw_hw_aod() { return pw_aod_on; }
static void fw_hw_power(int what) {
  pw_active_us = esp_timer_get_time();
  if (what == 2) {
    pw_aod_on = !pw_aod_on, LOG("aod: %s (Dot flow's panel)\n", pw_aod_on ? "on" : "off");
  } else if (what == 4) {
    pw_lock_set(true, 1);
    if (pw_mode != PW_AOD) pw_aod_way = true, pw_fade(true);
  } else if (what == 3) {
    pw_fade(false);
  } else if (what == 0) {
#if FN_WIFI && !defined(__EMSCRIPTEN__)
    halo_clock_now();
#endif
  }
}
#endif
