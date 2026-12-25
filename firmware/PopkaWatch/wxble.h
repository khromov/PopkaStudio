// wxble.h — the weather and the time from the PopkaWatch app on the iPhone, over Bluetooth (the editor: System →
// App on a watch whose passport says "wxble": "client" — the 2.06; the round 1.75C/G since 2 Dec 2026, the user:
// "let the round ones connect to the phone app too" — App there too, instead of Wi-Fi, like the 2.06). 1 Dec 2026, the user: "the C6 was made to stand
// in for the iPhone — let's go to the iPhone now, the C6 out of the chain" (before it the C6 weather station was the
// server and the watch its client — 9406940). No Wi-Fi in this firmware: the time comes with the weather, the battery
// goes to the phone with each visit.
//
// The roles are the station's turned round (docs/iphone-app.md): an app in the background can't be found by others and
// the phone's address changes, so the phone keeps a pending connection to its watch and the watch is the server. A visit
// (wxb_task, core 0, the board held awake): Bluetooth on (~70 KB of internal memory, given back after) with the
// PopkaWatch service, advertising every 20–30 ms for WXB_WINDOW_S (WXB_FIRST_S after a start — the app's first pairing);
// iOS connects by itself, even with the app in the background, and the app subscribes to the report; the watch notifies
// its report — the station's request (station_proto.h: the battery, its cities, the battery run 'U'), then blocks
// [tag, length, bytes]: 'S' steps, 'V' the firmware, 'B' the shape and the board, 'D' the developer's text when the phone asked for it (the energy,
// its hours, memory, this link, the log's tail — up to WXB_DEV_MAX); the phone writes its answer — the station's (the
// time, each city's weather), then 'N' the phone's cities (the watch's from now on: kept in flash) and 'C' the
// developer's settings; the watch hangs up, Bluetooth off. Both go in pieces [index, count] + bytes.
//
// When (1 Dec 2026, the user: "looked at the watch, took the phone — the battery and the steps fresh there; not to drain
// it"). A visit costs ~2 s of Bluetooth, ~0.03 mAh: every 15 minutes ~0.7 % of the battery a day (Always On itself ~12 %).
// power.h calls wxb_woke / wxb_minute / wxb_dark:
// - after the start, a moment after the first frames (WXB_FIRST_S of advertising: time to pair);
// - woken (a tap, raised, picked up from lying still): if the last visit is WXB_WOKE_S old — looked at the watch, the
//   app is fresh by the time the phone is out;
// - Always On (worn): every WXB_AOD_MIN minutes (its minute's wake-up); the screen on (awake, or Always On off — the
//   screen never goes out then): the same, every WXB_AOD_MIN;
// - dark (lying still, the screen off): every WXB_DARK_MIN minutes — a timer wakes the board for it (pw_sleep);
// - events: plugged in or unplugged, the battery down to 20 % and 10 %, today's steps up to 10 000;
// - the 2.06 (22 Dec 2026, WXB_LYING): laid down — the screen just went dark, lying still — a visit at once, once: its
//   report says so ('M'); plugged in and unplugged — at once even inside the wait after failures;
// - the studio's Every: Never (FN_WX_EVERY 0) — no visits by time, only woken and the events;
// - the phone's developer settings ('C') replace the 15 and the 60 minutes (every N; "also while dark" — dark too);
// - no phone came (the 2.06): the watch calls it as an iBeacon for WXB_CALL_S — an app swiped away starts (WXB_CALL_S);
// - no phone came or no answer: again after 2, 5, 15, then every 45 minutes (the same moments only).
// - room first (1 Dec 2026: the agent's microphone at night took ~15 KB of internal memory for good, the morning's
//   exchange hung in BLEDevice::init — NimBLE waits for its host with no time limit — and held the board awake): a
//   visit starts only with WXB_NEED_KB of internal memory free (WXB_NEED_BLOCK_KB in one piece) — short of it, not this
//   time; a visit still busy WXB_STUCK_S after its window — the watch restarts (its log says why).
// Commands: wxble — the state; wxble sync — a visit now; wxble pair — a visit of 120 s (to pair); wxble every N — old
// after N s (trials); wxble dev on|off — the developer's text without the phone's word; wxble forget — the phone's
// cities forgotten (the editor's after a restart).
#pragma once

#if FN_WXBLE && !defined(__EMSCRIPTEN__)
// (BLEDevice::deinit deletes the server object only — its service and characteristics stay, ~2 KB of internal memory a
// visit: 96 -> 88 KB in four visits, 1 Dec 2026; PhoneLink saw it too. BLEService's destructor is private and nothing in
// the library calls it — opened here, for this file only, to give them back after each visit. The standard headers
// first: they keep their own)
#include <Arduino.h>
#include <map>
#include <string>
#define private public
#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLEService.h>
#undef private
#include <Preferences.h>
#include "station_proto.h"

#ifndef FN_WX_EVERY
#define FN_WX_EVERY 45
#endif
#ifndef FN_WX_FACE
#define FN_WX_FACE 1
#endif
#define PL_SERVICE "8b3c0101-7a1e-4b5d-9c2f-504f504b5354"
#define PL_REPORT "8b3c0102-7a1e-4b5d-9c2f-504f504b5354"  // the watch notifies
#define PL_ANSWER "8b3c0103-7a1e-4b5d-9c2f-504f504b5354"  // the phone writes
// The name in the app's Nearby list (2 Dec 2026, the user with the 2.06 and a round board side by side: "both are
// called the same, I can't tell which is which") — the round ones say their model; the 2.06 keeps its name
#if defined(HALO_BOARD_AMOLED175G)
#define PL_NAME "PopkaWatch 1.75 G"
#elif defined(HALO_ROUND)
#define PL_NAME "PopkaWatch 1.75"
#else
#define PL_NAME "PopkaWatch"
#endif
#define WXB_WINDOW_S 5        // a visit's advertising (the phone with its pending connection comes in 0.2–2.4 s)
#define WXB_WOKE_S 180        // woken: a visit if the last is older
#define WXB_AOD_MIN 15        // Always On: every 15 minutes
#define WXB_DARK_MIN 60       // dark: every hour
#define WXB_FIRST_S 90        // after a start: time to pair (the app's Find your watch)
#define WXB_NEED_KB 92        // internal memory free for Bluetooth (a visit takes ~70 KB, gives it back)
// The largest piece: measured 4 Dec 2026 (wxble pinch N) — the largest single request of a visit is 9356 bytes (the
// controller); with 11 KB in one piece a visit is whole, with 8 "Bluetooth did not start" (softly). It was 30 by guess,
// above the 28 KB the board always has — after 4 h on the wrist no visit started any more (boards/amoled206/beacon.md)
#define WXB_NEED_BLOCK_KB 12
// The call (22 Dec 2026, the user: "an iBeacon for a few seconds, then quiet again — the app would wake by itself").
// An app swiped away gets no more of the watch's visits: iOS keeps
// no pending connection for it. But iOS itself watches for an iBeacon the app asked for, and starts the app when it
// APPEARS. So only when no phone came to a usual visit, the same advertising goes on WXB_CALL_S more as an iBeacon (still
// connectable: the app, started, takes the pending connection and the visit goes on as ever); then silent again — the
// next one appears anew (iOS: "gone" after ~30 s without it). Its number is the phone's own id: nobody else's phone
// wakes. A visit that the phone came to never calls. Cost: the board held awake WXB_CALL_S more per failed visit, and
// those stand apart 2, 5, 15, 45 min. The app has to ask iOS for that iBeacon; ios/PopkaWatch does not (it needs the
// place "Always"), so in the public copy the call is off: it would only cost the battery
#ifndef WXB_CALL_S
#define WXB_CALL_S 0
#endif
#ifdef HALO_BOARD_AMOLED206
#define WXB_LYING 1  // laid down, plugged, unplugged — the phone told at once (the round ones: as before)
#else
#define WXB_LYING 0
#endif
#define WXB_STUCK_S 40        // a visit still busy this long after its window: Bluetooth stuck — the watch restarts
#define WXB_DEV_MAX 8000      // the developer's text: the energy, memory, this link and the log since the last report
#define WXB_REP_MAX (ST_REQ_MAX + 2 + 84 + 2 + 16 + 3 + 16 + 11 + WXB_DEV_MAX + (WXB_DEV_MAX / 250 + 1) * 2)
#define WXB_ANS_MAX (ST_ANS_MAX + 2 + WX_MAX * 32 + 2 + 4 + 32)

extern int halo_log_tail(char *out, int n);  // (lib/Halo, the 2.06's port: the log's last bytes from a line's start)
extern int halo_log_since(uint32_t mark, char *out, int n, uint32_t *next, uint32_t *lost);  // (the log after a mark)
// The developer's text carries the log since the last report the phone answered (9 Dec 2026, for the watch worn for
// days: the tail alone lost what came between two visits): the mark moves on only with the phone's answer
static uint32_t wxb_log_mark, wxb_log_next;
#ifdef HALO_BOARD_AMOLED206
extern int halo_audio_state();     // (the 2.06's port: 0 — never started, 1 — on, 2 — off)
#endif
// (the round G with the map since 21 Dec 2026: the map left Bluetooth ~10 KB over its need — the copy would end the visits)
#if defined(HALO_BOARD_AMOLED206) || defined(HALO_BOARD_AMOLED175G)
#define WXB_CPU_COPY 1
extern void hp_cpu_pd_release();  // (the port: the CPU's sleep copy, ~13 KB, let go — taken again at the next sleep)
#else
#define WXB_CPU_COPY 0
#endif

// old weather: asked for again when woken (and in Always On); the phone's 'C' or the command wxble every N — seconds
static int wxb_every_s = WXB_AOD_MIN * 60;  // Always On's (the phone's every N, the command wxble every N — seconds)
static int wxb_dark_s = WXB_DARK_MIN * 60;  // dark's

static volatile bool wxb_busy;
static volatile bool wxb_ready;  // wxb_begin done (the frame task runs before it)
static int64_t wxb_busy_us;           // (the visit's start)
static int wxb_need_kb = WXB_NEED_KB; // (wxble need N — for trials)
static int wxb_block_kb = WXB_NEED_BLOCK_KB;  // (wxble block N)
static int wxb_pinch_kb = 0;                  // (wxble pinch N — a trial: a visit with no free piece larger than N KB)
static volatile uint32_t wxb_nomem, wxb_nomem_n;  // an allocation that failed: its size, how many (told by wxb_tick)
static int64_t wxb_refused_us;                // no room for a visit: no forced one either before this
static void wxb_nomem_cb(size_t size, uint32_t caps, const char *) {
  if (caps & MALLOC_CAP_SPIRAM) return;
  wxb_nomem = size, wxb_nomem_n = wxb_nomem_n + 1;
}
static int wxb_window_s;              // (its advertising)
static int64_t wxb_ok_us = -1;        // the last visit that brought the weather (esp_timer µs; −1 — none since the start)
static int64_t wxb_next_us;           // no try before (after a failure)
static int wxb_fails;
static uint32_t wxb_boot_at;          // the start's visit: then (ms; 0 — done)
static uint8_t *wxb_ans;              // the answer being put together (the Bluetooth task's writes; PSRAM)
static volatile int wxb_ans_n;
static volatile bool wxb_ans_done;    // a whole answer is in
static SemaphoreHandle_t wxb_sig;
static uint32_t wxb_count, wxb_ok_n, wxb_last_ms, wxb_last_wait;  // visits; with the weather; the last's time; its wait
static char wxb_why[16];
static uint16_t wxb_ms[6];  // the last visit's steps, ms: Bluetooth on, the phone connected, subscribed, answered, apart, off
// The phone's settings ('C', the answer's flags) — kept in flash
static bool wxb_dev, wxb_dark_on;
static uint16_t wxb_every_min;  // 0 — the watch's own (FN_WX_EVERY)
// Its phone (2 Dec 2026, the user: "a Connections screen in Settings — Pair and Unpair, and it shows whether the phone
// is linked: an easy way to connect a new device" — phone.h). The app sends its id in every answer ('P', 4 bytes, its
// own random number); the watch says its side in every report ('L': the state and the id it keeps).
// - open (a watch never bound): any phone is answered, the first with an id becomes its phone;
// - paired: only its phone's answers are taken (an app without ids — any, when the watch was bound to one such);
// - unpaired (Unpair on the watch): no visits at all till Pair — 120 s of advertising, the first phone that answers
//   becomes its phone. Unpair's last short visit says goodbye ('L' 3): the app forgets the watch
enum { WXB_OPEN = 0, WXB_PAIRED = 1, WXB_UNPAIRED = 2 };
enum { WXB_USUAL = 0, WXB_PAIRING = 1, WXB_BYE = 2, WXB_VOICE = 3 };  // a visit's kind (WXB_VOICE: the Agent's question — voice.h)
#define WXB_PAIR_S 120
static uint8_t wxb_pst;
static uint32_t wxb_pid;           // its phone's id (0 — any)
static volatile uint8_t wxb_mode;  // the visit going on
static volatile bool wxb_cancel;   // Cancel on the pairing screen: the window ends now
static int wxb_report_n;        // the last report's bytes
// Bluetooth's side (the server lives one visit)
static BLEServer *wxb_srv;
static BLEService *wxb_svc;
static BLECharacteristic *wxb_rep_ch, *wxb_ans_ch;
static volatile bool wxb_linked, wxb_sub;
static volatile uint16_t wxb_conn, wxb_mtu;
static volatile uint32_t wxb_link_ms, wxb_sub_ms;
static bool wxb_pair_want;  // Pair tapped while another visit was going: the pairing starts right after it (wxb_tick)
static bool wxb_task_caps;  // the visit's task has its stack in the RTC memory (wxb_task_make)
#if HAS_TALK && !HAS_AGENT_USB  // (the Agent on the cable — agentusb.h, a project without the phone link — has its own voice)
#define HAS_VOICE 1
#include "voice.h"  // the Agent's question by voice: the microphones to the phone, the words back
#else
#define HAS_VOICE 0
#endif
#ifndef HAS_NAV
#define HAS_NAV 0
#endif
// A visit's link that stands (WXB_VOICE): the Agent's question on the air, or a screen that keeps the phone near
static inline bool wxb_talking() {
#if HAS_VOICE
  return wxv_want;
#else
  return false;
#endif
}
static inline bool wxb_stands() {
#if HAS_VOICE
  if (wxv_standby()) return true;
#endif
  return false;
}

// The cities: the studio's (8 Dec 2026, the user: "the studio owns the cities for now, a phone option later") — a city
// added in the studio didn't show: the phone's old list, kept here since 1 Dec, won over every Load. Now a kept list is
// forgotten and the phone's 'N' is not taken (wxb_answer); the app brings the weather of the watch's own cities, in
// their order (its report). The phone's list comes back with that option: wxb_keep_cities and the reading below
#define WXB_PHONE_CITIES 0
static void wxb_load() {
  Preferences p;
  if (!p.begin("wxble", false)) return;
#if !WXB_PHONE_CITIES
  if (p.getUChar("n", 0)) p.remove("n"), p.remove("c"), LOG("wxble: the phone's old list of cities forgotten — the studio's\n");
#endif
  wxb_dev = p.getBool("dev", false), wxb_dark_on = p.getBool("dark", false), wxb_every_min = p.getUShort("every", 0);
  wxb_pst = p.getUChar("pst", WXB_OPEN), wxb_pid = p.getUInt("pid", 0);
  const int n = p.getUChar("n", 0);
  struct { float lat, lon; char name[24]; } c[WX_MAX];
  if (n > 0 && n <= WX_MAX && p.getBytes("c", c, sizeof c[0] * n) == sizeof c[0] * n) {  // (the phone's cities: the watch's)
    for (int i = 0; i < n; i++)
      wx_city[i].lat = c[i].lat, wx_city[i].lon = c[i].lon, memcpy(wx_city[i].name, c[i].name, 24), wx_city[i].name[23] = 0;
    wx_pages = n;
  }
  p.end();
  if (wxb_every_min) wxb_every_s = wxb_every_min * 60;
  if (wxb_every_min && wxb_dark_on) wxb_dark_s = wxb_every_min * 60;
}

static void wxb_keep_settings() {
  Preferences p;
  if (!p.begin("wxble", false)) return;
  p.putBool("dev", wxb_dev), p.putBool("dark", wxb_dark_on), p.putUShort("every", wxb_every_min);
  p.end();
}

static void wxb_keep_phone() {
  Preferences p;
  if (!p.begin("wxble", false)) return;
  p.putUChar("pst", wxb_pst), p.putUInt("pid", wxb_pid);
  p.end();
}

static void wxb_keep_cities(const uint8_t *q, int n) {  // (n × 32 bytes: lat, lon, the name)
  Preferences p;
  if (!p.begin("wxble", false)) return;
  p.putUChar("n", n), p.putBytes("c", q, n * 32);
  p.end();
}

// ---------- the report ----------
static int wxb_dev_text(char *out, int n) {  // the developer's: its lines go to the log, the text is the log since the last
  energy_report("");                         // report — the hours one by one, each in the report after it ended
  static int hours_told = -1;
  if (hours_told < 0) hours_told = max(0, en_hist_n - 12);
  if (hours_told > en_hist_n) hours_told = 0;  // (the hours were reset)
  for (int k = hours_told; k < en_hist_n; k++) en_hist_print(en_hist[(en_hist_head - en_hist_n + k + EN_HOURS) % EN_HOURS], k + 1);
  hours_told = en_hist_n;
  LOG("dev: %s, up %.1f h, reset %d; internal %u KB free (largest %u, lowest %u), psram %u KB%s\n", POPKA_VERSION,
      esp_timer_get_time() / 3.6e9f, (int)esp_reset_reason(), (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
      (unsigned)(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) / 1024),
      (unsigned)(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL) / 1024),
      (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024),
#ifdef HALO_BOARD_AMOLED206
      halo_audio_state() == 1 ? "; audio on" : halo_audio_state() == 2 ? "; audio off (idle)" : "; audio never started"
#else
      ""
#endif
  );
  LOG("dev: visits %lu (%lu with the weather), the last %lu ms (%s), every %d min%s, fails %d\n", (unsigned long)wxb_count,
      (unsigned long)wxb_ok_n, (unsigned long)wxb_last_ms, wxb_why, wxb_every_s / 60, wxb_dark_on ? ", also dark" : "", wxb_fails);
#if HAS_WFACE
  if (fc_aod_turned) LOG("dev: Always On — %lu minutes turned, the face's parts showed %lu\n", (unsigned long)fc_aod_turned, (unsigned long)fc_aod_shown);
#endif
  uint32_t lost = 0;
  const int k = halo_log_since(wxb_log_mark, out, n, &wxb_log_next, &lost);
  if (lost) LOG("dev: %lu bytes of the log were lost before this report (more than the ring holds since the last)\n", (unsigned long)lost);
  return k;
}

#if WXB_LYING
static volatile bool wxb_lying;     // dark since it lies still (power.h: wxb_laid, wxb_lifted)
static volatile bool wxb_lay_tell;  // … and the phone is not told yet
#endif
static int wxb_report(uint8_t *buf) {
  uint8_t *p = buf;
  const HaloBattery b = halo_battery();
  st_put8(p, 'P'), st_put8(p, 'W'), st_put8(p, ST_VER);
  st_put8(p, b.ok && b.present ? b.percent : -1), st_put16(p, b.ok ? b.mv : 0);
  st_put8(p, (b.ok && b.charging ? STF_CHARGING : 0) | (b.ok && b.usb ? STF_USB : 0) | (WXD_F ? STF_FAHRENHEIT : 0));
  st_put8(p, wx_pages);
  for (int i = 0; i < wx_pages; i++) {
    st_putf(p, wx_city[i].lat), st_putf(p, wx_city[i].lon);
    char name[24] = {};
    strncpy(name, wx_city[i].name, sizeof name - 1);
    memcpy(p, name, 24), p += 24;
  }
  // the battery run (energy.h): when it was unplugged, plugged in again, its percent then
  st_put8(p, 'U'), st_put32(p, en_run_u), st_put32(p, en_run_e), st_put8(p, en_sess_us >= 0 ? en_sess_pct : -1);
#if HAS_STEPS
  // 'S': today, the goal (0 — the app's 10 000), today's 24 hours, 7 days oldest first (today last)
  st_put8(p, 'S'), st_put8(p, 84), st_put32(p, fc_steps), st_put32(p, 0);
  for (int i = 0; i < 24; i++)
#if HAS_STEPSCR
    st_put16(p, ss_today >= 0 ? ss_hour[i] : 0);
#else
    st_put16(p, 0);
#endif
  for (int k = 6; k >= 0; k--) {
    uint32_t n = k ? 0 : fc_steps;
#if HAS_STEPSCR
    if (k && ss_today >= 0 && ss_day_d[(ss_today - k) % 7] == ss_today - k) n = ss_day_n[(ss_today - k) % 7];
#endif
    st_put32(p, n);
  }
#endif
  const int vl = strlen(POPKA_VERSION);
  st_put8(p, 'V'), st_put8(p, vl), memcpy(p, POPKA_VERSION, vl), p += vl;
  // 'B': the watch's shape (1 — round: the 1.75C/G; 0 — the 2.06's rectangle) and its board, for the app's drawing
  const int bl = strlen(POPKA_BOARD);
#ifdef HALO_ROUND
  st_put8(p, 'B'), st_put8(p, 1 + bl), st_put8(p, 1);
#else
  st_put8(p, 'B'), st_put8(p, 1 + bl), st_put8(p, 0);
#endif
  memcpy(p, POPKA_BOARD, bl), p += bl;
#if HAS_VACUUM
  // 'X': the vacuum (vacuum.h — made up for now): its status (0 docked, 1 vacuuming, 2 mopping, 3 returning), the mode
  // of this run, the changes' counter, its battery, m² and minutes of the run, seconds since the last change
  st_put8(p, 'X'), st_put8(p, 9), st_put8(p, vs.st), st_put8(p, vs.mode), st_put16(p, vs.seq);
  st_put8(p, (int)vs.bat), st_put8(p, (int)min(255.0f, vs.area)), st_put8(p, (int)min(255.0f, vs.mins));
  st_put16(p, (int)min(65535.0f, vs.t));
#endif
#if WXB_LYING
  // 'M': 1 — moving (worn), 2 — lying still, the screen dark
  st_put8(p, 'M'), st_put8(p, 1), st_put8(p, wxb_lying ? 2 : 1);
#endif
  // 'L': the link's state on the watch's side (0 — open, 1 — paired, 2 — pairing now, 3 — goodbye) and its phone's id
  st_put8(p, 'L'), st_put8(p, 5);
  st_put8(p, wxb_mode == WXB_BYE ? 3 : wxb_mode == WXB_PAIRING ? 2 : wxb_pst == WXB_PAIRED ? 1 : 0), st_put32(p, wxb_pid);
  if (wxb_dev) {  // 'D': the developer's text, 250 bytes a block
    static char *text;
    if (!text) text = (char *)heap_caps_malloc(WXB_DEV_MAX + 1, MALLOC_CAP_SPIRAM);
    const int body = constrain((int)wxb_mtu - 5, 20, 254), room = 255 * body - (int)(p - buf) - 400;  // (wxb_notify: 255 pieces)
    const int cap = constrain(room - room / 125, 200, WXB_DEV_MAX);  // (2 bytes a 250-byte block)
    const int n = text ? wxb_dev_text(text, cap + 1) : 0;
    for (int i = 0; i < n; i += 250) {
      const int k = min(250, n - i);
      st_put8(p, 'D'), st_put8(p, k), memcpy(p, text + i, k), p += k;
    }
  }
  return p - buf;
}

// ---------- the answer ----------
// The time; with ST_OK the weather, for the screens; any answer — its blocks: 'N' the phone's cities, 'C' its settings.
// Returns its status (−1 — not an answer)
static int wxb_take(int &cities) {
  const uint8_t *p = wxb_ans;
  cities = 0;
  if (wxb_ans_n < ST_HEAD || p[0] != 'P' || p[1] != 'S' || p[2] != ST_VER) return -1;
  p += 3;
  const uint8_t status = st_get8(p);
  const uint32_t now = st_get32(p), got = st_get32(p);
  const int n = st_get8(p), ahead = st_get8(p), days = st_get8(p), flags = st_get8(p);
  (void)got;
  {  // whose answer: the 'P' block — the phone's id (none — an app without ids)
    const uint8_t *e = wxb_ans + wxb_ans_n, *b = wxb_ans + ST_HEAD + (status == ST_OK ? n * ST_CITY_BYTES : 0);
    bool has = false;
    uint32_t id = 0;
    for (; b + 2 <= e && b + 2 + b[1] <= e; b += 2 + b[1])
      if (b[0] == 'P' && b[1] >= 4) has = true, memcpy(&id, b + 2, 4);
    if (wxb_mode == WXB_BYE) return -1;  // (nothing is taken from a phone being left)
    if (wxb_mode != WXB_PAIRING && wxb_pst == WXB_PAIRED && wxb_pid && id != wxb_pid) {
      LOG("wxble: another phone's answer (%s) — not taken\n", has ? "its id is not ours" : "no id");
      return -1;
    }
    if (wxb_mode == WXB_PAIRING || wxb_pst != WXB_PAIRED || (!wxb_pid && id)) {
      if (wxb_pst != WXB_PAIRED || wxb_pid != id) {
        wxb_pst = WXB_PAIRED, wxb_pid = id, wxb_keep_phone();
        LOG("wxble: paired with the phone (%s)\n", id ? "its id kept" : "an app without ids");
      }
    }
  }
  if (now >= 1735689600) {  // (the phone's clock: the watch's follows it — the clock chip too, halo_rtc)
    const long d = (long)now - (long)time(nullptr);
    if (d >= 2 || d <= -2) {
      const timeval tv = {(time_t)now, 0};
      settimeofday(&tv, nullptr), halo_time_set();
      LOG("wxble: the time from the phone (%+ld s)\n", d);
    }
  }
  // The blocks after the cities: the settings first (any answer), the cities' names before their weather is taken
  const uint8_t *end = wxb_ans + wxb_ans_n, *q = wxb_ans + ST_HEAD + (status == ST_OK ? n * ST_CITY_BYTES : 0);
  const bool dev = flags & 2;
  bool set = dev != wxb_dev;
  wxb_dev = dev;
  for (; q + 2 <= end && q + 2 + q[1] <= end; q += 2 + q[1]) {
    if (q[0] == 'C' && q[1] >= 4) {
      const uint16_t every = q[2] | q[3] << 8;
      const bool dark = q[4] & 1;
      set |= every != wxb_every_min || dark != wxb_dark_on;
      wxb_every_min = every, wxb_dark_on = dark;
      wxb_every_s = (every ? every : WXB_AOD_MIN) * 60, wxb_dark_s = (every && dark ? every : WXB_DARK_MIN) * 60;
    } else if (WXB_PHONE_CITIES && q[0] == 'N' && status == ST_OK && q[1] >= 32) {  // (the phone's list: the watch's from now on)
      const int k = min(q[1] / 32, WX_MAX);
      bool changed = k != wx_pages;
      portENTER_CRITICAL(&wx_mux);
      for (int i = 0; i < k; i++) {
        const uint8_t *c = q + 2 + i * 32;
        float lat, lon;
        memcpy(&lat, c, 4), memcpy(&lon, c + 4, 4);
        changed |= lat != wx_city[i].lat || lon != wx_city[i].lon || strncmp((const char *)c + 8, wx_city[i].name, 24);
        wx_city[i].lat = lat, wx_city[i].lon = lon, memcpy(wx_city[i].name, c + 8, 24), wx_city[i].name[23] = 0;
      }
      wx_pages = k;
      portEXIT_CRITICAL(&wx_mux);
      if (changed) wxb_keep_cities(q + 2, k), LOG("wxble: %d cities from the phone (%s first)\n", k, wx_city[0].name);
    }
  }
  if (set) {
    wxb_keep_settings();
    LOG("wxble: the phone's settings — developer's text %s, every %d min worn, %d min dark\n", wxb_dev ? "on" : "off",
        wxb_every_s / 60, wxb_dark_s / 60);
  }
  if (status != ST_OK) return status;
  if (ahead != WX_AHEAD || days != WX_DAYS || (bool)(flags & 1) != (bool)WXD_F ||
      wxb_ans_n < ST_HEAD + n * ST_CITY_BYTES) {
    LOG("wxble: the answer does not fit (%d cities, %d h, %d days, %s)\n", n, ahead, days, flags & 1 ? "F" : "C");
    return ST_NOWX;
  }
  portENTER_CRITICAL(&wx_mux);
  for (int i = 0; i < n && i < wx_pages; i++) {
    wx_got[i] = wx_city[i];  // (its name and place: the phone's 'N', taken above)
    st_get_city(p, wx_got[i]);
  }
  for (int i = n; i < wx_pages; i++) wx_got[i] = wx_city[i];
  wx_fresh = true;
  portEXIT_CRITICAL(&wx_mux);
  cities = n;
  return ST_OK;
}

// ---------- Bluetooth: the server for one visit ----------
class WxbLink : public BLEServerCallbacks {
  void onConnect(BLEServer *, ble_gap_conn_desc *d) override { wxb_conn = d->conn_handle, wxb_linked = true, wxb_link_ms = millis(); }
  void onDisconnect(BLEServer *, ble_gap_conn_desc *) override { wxb_linked = false, wxb_sub = false; }
  void onMtuChanged(BLEServer *, ble_gap_conn_desc *, uint16_t m) override { wxb_mtu = m; }
};
class WxbReport : public BLECharacteristicCallbacks {
  void onSubscribe(BLECharacteristic *, ble_gap_conn_desc *, uint16_t v) override {
    if (v & 1) wxb_sub = true, wxb_sub_ms = millis();
  }
};
class WxbAnswer : public BLECharacteristicCallbacks {  // a piece of the answer: [index, count] + bytes; index 0 begins it
  void onWrite(BLECharacteristic *c) override {
    const String v = c->getValue();
    const uint8_t *d = (const uint8_t *)v.c_str();
    const int n = v.length();
    if (n < 2 || !wxb_ans) return;
    if (d[0] == 0) wxb_ans_n = 0, wxb_ans_done = false;
    const int k = min(n - 2, WXB_ANS_MAX - wxb_ans_n);
    if (k > 0) memcpy(wxb_ans + wxb_ans_n, d + 2, k), wxb_ans_n += k;
    if (d[0] + 1 >= d[1]) {
      wxb_ans_done = true;
      if (wxb_sig) xSemaphoreGive(wxb_sig);
    }
  }
};
static WxbLink wxb_cb_link;
static WxbReport wxb_cb_report;
static WxbAnswer wxb_cb_answer;

static bool wxb_ble_on() {
  if (!BLEDevice::init(PL_NAME)) return LOG("wxble: Bluetooth did not start\n"), false;
  BLEDevice::setMTU(247);
  wxb_srv = BLEDevice::createServer();
  if (!wxb_srv) return LOG("wxble: no server\n"), false;
  wxb_srv->setCallbacks(&wxb_cb_link);
  BLEService *svc = wxb_svc = wxb_srv->createService(PL_SERVICE);
  wxb_rep_ch = svc->createCharacteristic(PL_REPORT, BLECharacteristic::PROPERTY_NOTIFY);
  wxb_rep_ch->setCallbacks(&wxb_cb_report);
  wxb_ans_ch = svc->createCharacteristic(PL_ANSWER, BLECharacteristic::PROPERTY_WRITE | BLECharacteristic::PROPERTY_WRITE_NR);
  wxb_ans_ch->setCallbacks(&wxb_cb_answer);
#if HAS_VOICE
  if (wxb_mode == WXB_VOICE) wxv_ble(svc);
#endif
  svc->start();
  BLEAdvertising *adv = BLEDevice::getAdvertising();
  adv->addServiceUUID(PL_SERVICE);
  adv->setScanResponse(true);
  adv->setMinInterval(0x20), adv->setMaxInterval(0x30);  // 20–30 ms: Apple's advice for a short, quick find
  BLEDevice::startAdvertising();
  return true;
}

static void wxb_notify(const uint8_t *buf, int len) {  // the report in pieces of the link's MTU
  static uint8_t piece[256];
  const int body = constrain((int)wxb_mtu - 3 - 2, 20, (int)sizeof piece - 2);
  const int count = min(255, (len + body - 1) / body);
  for (int i = 0; i < count && wxb_linked; i++) {
    const int k = min(body, len - i * body);
    piece[0] = i, piece[1] = count;
    memcpy(piece + 2, buf + i * body, k);
    wxb_rep_ch->setValue(piece, k + 2);
    wxb_rep_ch->notify();
    vTaskDelay(pdMS_TO_TICKS(count > 4 ? 12 : 8));  // (the stack's buffers: a long report goes a little slower)
  }
}

#if WXB_CALL_S
static bool wxb_call_now;                      // (wxble call — a trial: this visit calls at once)
static uint32_t wxb_calls, wxb_calls_ok;       // calls made; those the phone came to
static bool wxb_call_on() {  // the visit's advertising becomes an iBeacon: 8B3C01BE-…, major and minor — the phone's id
  static const uint8_t ID[16] = {0x8b, 0x3c, 0x01, 0xbe, 0x7a, 0x1e, 0x4b, 0x5d, 0x9c, 0x2f, 0x50, 0x4f, 0x50, 0x4b, 0x53, 0x54};
  uint8_t m[25] = {0x4c, 0x00, 0x02, 0x15};
  memcpy(m + 4, ID, 16);
  m[20] = wxb_pid >> 24, m[21] = wxb_pid >> 16, m[22] = wxb_pid >> 8, m[23] = wxb_pid;
  m[24] = (uint8_t)-59;  // (the level at 1 m: nominal — only "near" matters)
  BLEAdvertisementData ad, more;
  ad.setFlags(0x06);
  ad.setManufacturerData(String((const char *)m, sizeof m));
  more.setCompleteServices(BLEUUID(PL_SERVICE));
  BLEAdvertising *adv = BLEDevice::getAdvertising();
  adv->stop();
  if (wxb_linked) return false;  // (the phone came just now)
  if (!adv->setAdvertisementData(ad) || !adv->setScanResponseData(more)) return LOG("wxble: the call's packet was refused\n"), false;
#if HAS_VOICE
  // (a question waits: the visit's own 20–30 ms stay — a phone with the app alive finds this packet as fast as the usual
  // one, so calling early costs it nothing)
  if (!(wxb_mode == WXB_VOICE && wxv_want))
#endif
  adv->setMinInterval(0xA0), adv->setMaxInterval(0xA0);  // 100 ms: an iBeacon's
  return adv->start();
}
static bool wxb_call_wanted() {  // (a visit of a paired watch; nobody waits for the air)
#if HAS_VOICE
  // The Agent's own visit calls too: while the finger's question waits, or the Agent is on the screen
  if (wxb_mode == WXB_VOICE)
    return wxb_pst == WXB_PAIRED && wxb_pid && !wxb_cancel && !wxb_pair_want && !wxb_linked && (wxv_want || wxv_standby());
#endif
  if (wxb_mode != WXB_USUAL || wxb_pst != WXB_PAIRED || !wxb_pid || wxb_cancel || wxb_pair_want || wxb_linked) return false;
#if HAS_VOICE
  if (wxv_pending) return false;
#endif
  return true;
}
#endif

// One visit: advertise, the phone connects and subscribes, the report, the answer (a second one if the phone was
// fetching the weather — up to 15 s), apart. True — the weather came
static bool wxb_visit() {
  uint32_t t = millis();
  auto step = [&](int i, uint32_t at) { wxb_ms[i] = (uint16_t)min<uint32_t>(65535, at - t), t = at; };
  memset(wxb_ms, 0, sizeof wxb_ms);
  wxb_linked = wxb_sub = wxb_ans_done = false, wxb_ans_n = 0, wxb_mtu = 23;
#if HAS_VOICE
  wxv_go = false, wxv_rep_ms = 0;  // (this visit's own answer first: then the voice may take the air)
#endif
  xSemaphoreTake(wxb_sig, 0);
#if WXB_CPU_COPY
  hp_cpu_pd_release();  // (the board is held up: no sleep till the visit ends — its ~13 KB to Bluetooth)
#endif
  if (wxb_srv) BLEDevice::startAdvertising();  // (on since the visit before: nav_call_again)
  else if (!wxb_ble_on()) return false;
  step(0, millis());
  LOG("wxble: Bluetooth on — internal %u KB free (largest %u KB); waiting for the phone %d s\n",
      (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
      (unsigned)(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) / 1024), wxb_window_s);
  const uint32_t t0 = millis();
  while (!(wxb_linked && wxb_sub) && !wxb_cancel && millis() - t0 < (uint32_t)wxb_window_s * 1000) {
#if WXB_CALL_S
    if (wxb_call_now) break;
#if HAS_VOICE
    if (!wxb_linked && wxv_want) {
      if (wxb_mode == WXB_VOICE && millis() - t0 >= WXV_CALL_MS) break;  // (the finger's question: called now — voice.h)
      // (a usual visit has no voice in it: nobody here yet — it makes way at once, not after its 5 s; wxv_tick starts ours)
      if (wxb_mode == WXB_USUAL && wxv_pending) break;
    }
#endif
#endif
    vTaskDelay(pdMS_TO_TICKS(10));
  }
#if WXB_CALL_S
  wxb_call_now = false;
  // (the phone is here: its usual 5 s to subscribe, ~1 s of them iOS studies the watch — also when it came at the very
  // end of the window or while the packet was being changed: before 23 Dec 2026 such a phone was hung up on)
  auto subscribes = [] {
    for (const uint32_t c1 = millis(); wxb_linked && !wxb_sub && !wxb_cancel && millis() - c1 < 5000;) vTaskDelay(pdMS_TO_TICKS(10));
  };
  if (!wxb_linked && wxb_call_wanted() && wxb_call_on()) {
    const uint32_t c0 = millis();
    wxb_busy_us = esp_timer_get_time();  // (on purpose: the stuck-visit guard counts from now)
    wxb_calls++;
    // (called off by a hold on the Agent or by Pair; once the phone is here — the usual 5 s to subscribe)
    while (!(wxb_linked && wxb_sub) && millis() - c0 < WXB_CALL_S * 1000u && (wxb_linked || wxb_call_wanted()))
      vTaskDelay(pdMS_TO_TICKS(10));
    subscribes();
    if (wxb_linked && wxb_sub) wxb_calls_ok++;
    LOG("wxble: called the phone as an iBeacon — %s in %lu ms (%lu of %lu calls answered)\n",
        wxb_linked && wxb_sub ? "it came" : "nobody", (unsigned long)(millis() - c0), (unsigned long)wxb_calls_ok, (unsigned long)wxb_calls);
  }
  subscribes();
#endif
  int status = -1, cities = 0;
  if (wxb_linked && wxb_sub) {
    step(1, wxb_link_ms), step(2, wxb_sub_ms);
    vTaskDelay(pdMS_TO_TICKS(30));  // (the phone's MTU comes with its subscription)
    static uint8_t *rep;
    if (!rep) rep = (uint8_t *)heap_caps_malloc(WXB_REP_MAX, MALLOC_CAP_SPIRAM);
    // the report, then the phone's answer: ST_FETCHING — the phone fetches the weather now, its next answer brings it
    // (up to 15 s)
    auto exchange = [&](int &cities) -> int {
      int st = -1;
      if (rep) wxb_report_n = wxb_report(rep), wxb_notify(rep, wxb_report_n);
#if HAS_VOICE
      wxv_rep_ms = millis();  // (the report is out: the voice after the phone's answer — voice.h)
#endif
      const uint32_t a0 = millis();
      if (wxb_mode == WXB_BYE) vTaskDelay(pdMS_TO_TICKS(400));  // (the goodbye is out: no answer is waited for)
      while (wxb_mode != WXB_BYE && wxb_linked && millis() - a0 < 15000) {
        if (xSemaphoreTake(wxb_sig, pdMS_TO_TICKS(200)) != pdTRUE) continue;  // (200 ms: the phone gone — seen soon)
        st = wxb_take(cities);
        if (st >= 0 && wxb_dev) wxb_log_mark = wxb_log_next;  // (the phone has the report: its log is told)
#if HAS_VOICE
        wxv_go = true;
#endif
        if (st != ST_FETCHING) break;
        wxb_ans_n = 0, wxb_ans_done = false;
      }
      if (st < 0 && wxb_ans_done) st = wxb_take(cities);  // (the last piece came with the cable gone)
      wxb_last_wait = millis() - a0;
      return st;
    };
    status = exchange(cities);
#if HAS_VOICE || HAS_NAV
    // The link stays: the Agent's question going on (till its answer — voice.h ends it, or its own time limit), or the
    // Agent on the screen (voice.h wxv_standby — the next hold finds the phone here: 7 Dec 2026, the user's B). Meanwhile
    // what a visit of its own would have told goes on this link: the vacuum's change, the weather by time; Unpair says
    // its goodbye here; Pair tapped — the link goes, the pairing after it
    uint32_t told = millis();
    while (wxb_linked && !wxb_cancel &&
           (wxb_talking() || (wxb_mode == WXB_VOICE && wxb_stands() && !wxb_pair_want))) {
      wxb_busy_us = esp_timer_get_time();  // (held on purpose: wxb_tick's stuck-visit guard counts from now)
      vTaskDelay(pdMS_TO_TICKS(20));
      if (wxb_talking()) continue;  // (no report while the voice is on the air: they crowd the stack's buffers)
      if (wxb_pst == WXB_UNPAIRED) {  // (Unpair while the link stood: the goodbye on it)
        wxb_mode = WXB_BYE;
        int c = 0;
        exchange(c);
        break;
      }
      bool again = millis() - told >= (uint32_t)wxb_every_s * 1000;
#if HAS_VACUUM
      if (vc_tell && millis() - vc_tell_ms > 700) again = true, vc_tell = false;
#endif
      if (!again) continue;
      told = millis();
      int c = 0;
      wxb_ans_n = 0, wxb_ans_done = false;
      xSemaphoreTake(wxb_sig, 0);
      const int st = exchange(c);
      if (st == ST_OK) status = st, cities = c, wxb_ok_us = esp_timer_get_time();
      LOG("wxble: told on the standing link — %s\n", st == ST_OK ? "the weather came" : st >= 0 ? "no weather" : "no answer");
    }
#endif
    step(3, millis());
    if (wxb_linked) wxb_srv->disconnect(wxb_conn);
    for (int i = 0; i < 50 && wxb_linked; i++) vTaskDelay(pdMS_TO_TICKS(10));
    step(4, millis());
  } else {
    LOG("wxble: no phone came in %d s%s%s\n", wxb_window_s, wxb_linked ? " (connected, never subscribed)" : "",
        wxb_cancel ? " (cancelled)" : "");
  }
  if (status == ST_OK) LOG("wxble: the weather of %d cities from the phone (report %d bytes, MTU %u)\n", cities, wxb_report_n, (unsigned)wxb_mtu);
  else if (status >= 0) LOG("wxble: the phone has no weather yet (%s)\n", status == ST_FETCHING ? "still fetching" : "no network");
  else if (wxb_sub_ms && wxb_linked) LOG("wxble: no answer\n");
  return status == ST_OK;
}

// The visit's task: its 6 KB stack in the RTC memory where there is room (8 Dec 2026, the 2.06: with the phone's link
// standing only 3 KB of DMA-capable memory were free — the microphones and the voice's packets had none, while ~7 KB
// of RTC memory, which is internal but not DMA-capable, lay unused; PSRAM won't do — the task writes the flash)
//
// The RTC task is not deleted after its visit, it waits for the next one (9 Dec 2026, a crash read from the core dump:
// the interrupt watchdog on core 0 in IDF's prvTaskDeleteWithCapsTask — vTaskDeleteWithCaps(self) hung in a critical
// section). Its 6 KB stay taken in the RTC memory, which nothing else uses; the plain task (no RTC room) goes as before
static TaskHandle_t wxb_th;
static void wxb_run();
static void wxb_task(void *) {
  for (;;) {
    wxb_run();
    if (!wxb_task_caps) vTaskDelete(nullptr);
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);  // (a notify given before this line is kept: the next visit runs at once)
  }
}
static bool wxb_task_make() {
#if defined(HALO_BOARD_AMOLED206) || PW_LEAN
  if (wxb_th) return xTaskNotifyGive(wxb_th), true;
  wxb_task_caps = xTaskCreatePinnedToCoreWithCaps(wxb_task, "wxble", 6144, nullptr, 2, &wxb_th, 0, MALLOC_CAP_RTCRAM) == pdPASS;
  if (wxb_task_caps) return true;
  wxb_th = nullptr;
#endif
  return xTaskCreatePinnedToCore(wxb_task, "wxble", 6144, nullptr, 2, nullptr, 0) == pdPASS;
}
static void wxb_run() {
  const uint32_t t0 = millis();
  const unsigned before = heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024;
  wxb_link_ms = wxb_sub_ms = 0;
  const bool aside = bcn_kb() > 0;
  bcn_pause();  // (the beacon steps aside: the visit's own Bluetooth — beacon.h)
  // The one piece is measured only now, the beacon's memory back. 4 Dec 2026, a night lying in Saver: from the 9th hour
  // "no visit — 116 KB free, 26 KB in one piece; needs 92 / 30" every time, the morning's cable included — the beacon's
  // controller sat in the middle of the free room, and wxb_start counted its KB but not the piece it would give back
  static void *pinch[64];
  int pinched = 0;
  if (wxb_pinch_kb) {  // (the trial: every free piece cut into ones of N KB by 16-byte pins — the sum stays)
    const size_t n = (size_t)wxb_pinch_kb * 1024;
    for (int pass = 0; pass < 2; pass++)  // (the large ones: a head of N each; then what is left over 1 KB, whole)
      for (; pinched < 64; pinched++) {
        const size_t big = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL);
        if (big <= (pass ? 1024 : n)) break;
        void *p = heap_caps_malloc(big - 16, MALLOC_CAP_INTERNAL);
        if (!p) p = heap_caps_malloc(big - big / 16, MALLOC_CAP_INTERNAL);
        if (!p) break;
        pinch[pinched] = pass ? p : heap_caps_realloc(p, n, MALLOC_CAP_INTERNAL);
      }
    for (int i = 0; i < pinched; i++) pinch[i] = heap_caps_realloc(pinch[i], 16, MALLOC_CAP_INTERNAL);
    LOG("wxble: pinched — %d pins, now %u KB in one piece of %u\n", pinched,
        (unsigned)(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) / 1024),
        (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024));
  }
  if (aside && heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) / 1024 < (unsigned)wxb_block_kb) {
    LOG("wxble: no visit (%s) — the beacon aside, still %u KB in one piece of %u; needs %d\n", wxb_why,
        (unsigned)(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) / 1024),
        (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024), wxb_block_kb);
    while (pinched) heap_caps_free(pinch[--pinched]);
    bcn_resume();
    wxb_next_us = wxb_refused_us = esp_timer_get_time() + 120000000ll;
    wxb_mode = WXB_USUAL, wxb_cancel = false, wxb_busy = false;
    halo_stay_awake(false);
    return;
  }
  bool ok = wxb_visit();
  const uint32_t t5 = millis();
  LOG("wxble: memory in the visit — internal %u KB free, %u KB in one piece, lowest ever %u\n",
      (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
      (unsigned)(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) / 1024),
      (unsigned)(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL) / 1024));
  // No link left when Bluetooth goes (9 Dec 2026, the firmware's review): deinit deletes the server first and stops
  // NimBLE after — a link still up then (a phone that connected but never subscribed, or one whose goodbye did not come
  // in 0.5 s) sends its disconnect into the deleted server: its map and its lock, freed. Nobody new comes in meanwhile,
  // and the one there is asked to go, up to 3 s. A visit that ended as ever (the phone gone) waits nothing here
  if (wxb_srv) BLEDevice::stopAdvertising();
  if (wxb_linked && wxb_srv) wxb_srv->disconnect(wxb_conn);
  for (int i = 0; i < 300 && wxb_linked; i++) vTaskDelay(pdMS_TO_TICKS(10));
  if (wxb_linked) LOG("wxble: the phone did not let go in 3 s — Bluetooth off anyway\n");
  BLEDevice::deinit(false);  // (Bluetooth off — its memory back; it starts again for the next visit)
  wxb_linked = wxb_sub = false;
  delete wxb_rep_ch, delete wxb_ans_ch, delete wxb_svc;  // (what deinit leaves — see the includes)
  wxb_srv = nullptr, wxb_svc = nullptr, wxb_rep_ch = wxb_ans_ch = nullptr;
#if HAS_VOICE
  wxv_ble_off();
#endif
  while (pinched) heap_caps_free(pinch[--pinched]);
  bcn_resume();
  wxb_ms[5] = (uint16_t)(millis() - t5);
  wxb_last_ms = millis() - t0, wxb_count++;
  const int64_t now = esp_timer_get_time();
  // (pairing or a goodbye: not a usual visit — no wait after it. The Agent's link that nobody came to waits as a usual
  // visit does — the review of 9 Dec 2026: with the Agent on screen and no phone a new try every 5 s, Bluetooth on all
  // the time; a hold on the Agent and its standing link still go at once: they are forced)
  if (wxb_mode != WXB_USUAL && (ok || wxb_mode != WXB_VOICE)) {
    if (ok) wxb_ok_us = now, wxb_ok_n++;
    wxb_fails = 0, wxb_next_us = 0;
  } else if (ok) {
    wxb_ok_us = now, wxb_fails = 0, wxb_next_us = 0, wxb_ok_n++;
  } else {
    // (never yet since the start: the phone may come a little later — soon again, by wxb_tick; else at the next moment
    // after the wait)
    static const int WAIT[2][4] = {{20, 40, 120, 300}, {120, 300, 900, 2700}};  // never yet since the start; after a visit
    // (dark — lying, nobody looks: not sooner than dark's own visit. 2 Dec 2026: the app swiped away for the night —
    // a try every 2 minutes till the morning, ~4–5 mA, as much as Always On's panel)
    const int had = wxb_ok_us >= 0 ? 1 : 0, step = wxb_fails < 3 ? wxb_fails : 3;
    int wait_s = WAIT[had][step];
    if (!strcmp(wxb_why, "dark") && wait_s < wxb_dark_s) wait_s = wxb_dark_s;
    wxb_next_us = now + wait_s * 1000000ll, wxb_fails++;
    LOG("wxble: the next try not before %d s (%d in a row%s)\n", wait_s, wxb_fails, had ? "" : ", none yet since the start");
  }
  LOG("wxble: %s (%s) in %lu ms — on %u, phone %u, subscribed %u, answer %u, apart %u, off %u; free internal %u -> %u KB\n",
      ok ? "done" : "failed", wxb_why, (unsigned long)wxb_last_ms, wxb_ms[0], wxb_ms[1], wxb_ms[2], wxb_ms[3], wxb_ms[4],
      wxb_ms[5], before, (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024));
#if HAS_VOICE
  if (wxb_mode == WXB_VOICE) wxv_visit_over(wxb_sub_ms != 0);
#endif
  wxb_mode = WXB_USUAL, wxb_cancel = false;
  wxb_busy = false;
  halo_stay_awake(false);
}

// One start at a time (9 Dec 2026, the firmware's review): wxb_start is called by loop() (wxb_tick) and by the frames'
// task (power.h: wxb_awake, wxb_woke — a higher priority on the same core), and between the test of wxb_busy and its
// set the heap is walked — the frame could come in there and start a second visit's task: two tasks on one Bluetooth,
// the second deleting the first one's characteristics. Now the way in is taken under a lock and held till busy is set
static portMUX_TYPE wxb_start_mux = portMUX_INITIALIZER_UNLOCKED;
static volatile bool wxb_starting;
static void wxb_start(const char *why, int window_s = WXB_WINDOW_S, bool force = false) {
  const int64_t now = esp_timer_get_time();
  portENTER_CRITICAL(&wxb_start_mux);
  const bool taken = wxb_busy || wxb_starting;
  if (!taken) wxb_starting = true;
  portEXIT_CRITICAL(&wxb_start_mux);
  if (taken) return;
  struct Free {
    ~Free() { wxb_starting = false; }
  } free_it;  // (every way out below lets go; busy, if set, is set before)
  if (!force && wxb_next_us && now < wxb_next_us) return;
  uint8_t mode = !strcmp(why, "pair") ? WXB_PAIRING : !strcmp(why, "bye") ? WXB_BYE
               : !strcmp(why, "voice") || !strcmp(why, "standby") ? WXB_VOICE : WXB_USUAL;
  if (mode == WXB_USUAL && wxb_stands()) mode = WXB_VOICE;  // (the Agent or the map on the screen: this visit's link stands)
  if (wxb_pst == WXB_UNPAIRED && (mode == WXB_USUAL || mode == WXB_VOICE)) return;  // (unpaired: nobody to visit)
#if WXB_CPU_COPY
  hp_cpu_pd_release();  // (the CPU's sleep copy — not needed while awake; counted free by the check below)
#endif
  const unsigned fr = heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024 + bcn_kb(),  // (the beacon's comes back)
                 big = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) / 1024;
  // (the beacon on the air: its piece is measured by the visit's task, once the beacon stepped aside)
  if (fr < (unsigned)wxb_need_kb || (!bcn_kb() && big < (unsigned)wxb_block_kb)) {  // (no room for Bluetooth now — again in 2 minutes)
    if (!force) wxb_next_us = now + 120000000ll;
    wxb_refused_us = now + 120000000ll;
    static int64_t told;
    if (!told || now - told > 600000000) told = now, LOG("wxble: no visit (%s) — internal %u KB free, %u KB in one piece; needs %d / %d\n",
                                                          why, fr, big, wxb_need_kb, wxb_block_kb);
    return;
  }
  wxb_mode = mode, wxb_cancel = false;
  wxb_busy = true, wxb_busy_us = now, wxb_window_s = window_s;
  strncpy(wxb_why, why, sizeof wxb_why - 1);
  halo_stay_awake(true);  // (the board up till the visit is over — in Always On or dark it sleeps again after)
  if (!wxb_task_make())
    wxb_busy = false, wxb_mode = WXB_USUAL, halo_stay_awake(false);
}

// ---------- the pairing screen's side (phone.h) ----------
static int wxb_pair_state() {  // 0 — no phone, 1 — looking for one, 2 — paired
  return wxb_pair_want || (wxb_busy && wxb_mode == WXB_PAIRING) ? 1 : wxb_pst == WXB_PAIRED ? 2 : 0;
}
static int wxb_pair_left_s() {  // the pairing window's seconds left
  if (!(wxb_busy && wxb_mode == WXB_PAIRING)) return WXB_PAIR_S;
  return max(0, wxb_window_s - (int)((esp_timer_get_time() - wxb_busy_us) / 1000000));
}
static int wxb_since_min() {  // minutes since the phone's last answer with the weather (−1 — none since the start)
  return wxb_ok_us < 0 ? -1 : (int)((esp_timer_get_time() - wxb_ok_us) / 60000000);
}
static int wxb_pair_fails() { return wxb_fails; }  // visits in a row nobody came to
static void wxb_pair() {
  wxb_pair_want = false;
  wxb_start("pair", WXB_PAIR_S, true);
  if (!(wxb_busy && wxb_mode == WXB_PAIRING)) wxb_pair_want = true;
}
static void wxb_pair_cancel() {
  wxb_pair_want = false;
  if (wxb_busy && wxb_mode == WXB_PAIRING) wxb_cancel = true;
}
static void wxb_unpair() {  // the goodbye first (while the phone is still ours to tell), then nobody's
  wxb_pair_want = false;
  wxb_start("bye", WXB_WINDOW_S, true);
  wxb_pst = WXB_UNPAIRED, wxb_pid = 0, wxb_keep_phone();
  LOG("wxble: unpaired — no visits till Pair\n");
}

#if FN_WX_EVERY > 0 || !defined(FN_WX_EVERY)
#define WXB_TIMED 1  // (visits by time: the studio's Every is not Never)
#else
#define WXB_TIMED 0
#endif
static bool wxb_old(int64_t now, int s) {
  return wxb_ok_us < 0 || now - wxb_ok_us >= s * 1000000ll;
}
// Woken: a tap, raised, picked up from lying still — the phone gets the battery and the steps of this moment
// own — the user's own action (a tap, a button): a try at once even inside the wait after failures, but not more often
// than WXB_WOKE_S (2 Dec 2026: back at the phone after 3 failures, a tap — and no visit for 15 minutes more)
static void wxb_woke(int64_t now, bool own = false) {
  if (wxb_old(now, WXB_WOKE_S)) wxb_start("woke", WXB_WINDOW_S, own && now - wxb_busy_us >= WXB_WOKE_S * 1000000ll);
}
#if WXB_LYING
// Laid down: power.h turned the screen off just now. Not one more for each bump of the table: while nobody answers —
// not more often than WXB_WOKE_S. A visit going on — after it (wxb_tick)
static void wxb_laid(int64_t now) {
  wxb_lying = wxb_lay_tell = true;
  if (wxb_fails && now - wxb_busy_us < WXB_WOKE_S * 1000000ll) return (void)(wxb_lay_tell = false);
  if (wxb_busy) return;
  wxb_start("lying", WXB_WINDOW_S, true);
  wxb_lay_tell = false;
}
static void wxb_lifted() { wxb_lying = wxb_lay_tell = false; }
#else
static inline void wxb_laid(int64_t) {}
static inline void wxb_lifted() {}
#endif
// Always On's minute (worn): every WXB_AOD_MIN
static void wxb_minute(int64_t now) {
  if ((WXB_TIMED || wxb_every_min) && wxb_old(now, wxb_every_s)) wxb_start("always on");
}
// Awake, the screen on (every frame): every WXB_AOD_MIN too. 2 Dec 2026, the round 1.75G with Always On off ("works,
// then after half an hour it stopped connecting"): with Always On off the screen never goes out, the board never
// sleeps — and only Always On's minute and the dark's timer made visits by time: none after the start's
static void wxb_awake(int64_t now) {
  // (not before wxb_begin's end — the frames start in setup before it; a visit then panicked the board twice and it came
  // up in its safe mode, 2 Dec 2026)
#if HAS_VOICE
  wxv_awake();  // (the standing link for the Agent: only while awake — voice.h)
#endif
  if (!wxb_ready) return;
  if ((WXB_TIMED || wxb_every_min) && !wxb_busy && !wxb_boot_at && wxb_old(now, wxb_every_s)) wxb_start("awake");  // (the start's own first: its 90 s)
}
// Dark (lying still, the screen off): ms till its next visit — pw_sleep's timer (0 — none)
static uint32_t wxb_dark_ms() {
  if (!WXB_TIMED && !(wxb_every_min && wxb_dark_on)) return 0;
  if (wxb_pst == WXB_UNPAIRED) return 0;  // (nobody to visit)
  if (wxb_busy) return 5000;  // (a visit going on: the board is held up by it anyway)
  const int64_t now = esp_timer_get_time();
  int64_t at = wxb_ok_us < 0 ? now : wxb_ok_us + wxb_dark_s * 1000000ll;
  if (wxb_next_us > at) at = wxb_next_us;
  return (uint32_t)max<int64_t>(1000, (at - now) / 1000 + 50);
}
static bool wxb_dark(int64_t now) {  // a timer's wake-up while dark: its visit (true — it was the visit's time)
  if (!wxb_dark_ms() || !wxb_old(now, wxb_dark_s) || (wxb_next_us && now < wxb_next_us)) return false;
  wxb_start("dark");
  return true;
}

static void wxb_begin() {
  heap_caps_register_failed_alloc_callback(wxb_nomem_cb);
  wxb_sig = xSemaphoreCreateBinary();
  wxb_ans = (uint8_t *)heap_caps_malloc(WXB_ANS_MAX, MALLOC_CAP_SPIRAM);
  wxb_load();
  wxb_boot_at = millis() + 2500;  // (a moment after the first frames: the panel's buffers are in internal memory)
  halo_command("wxble", [](const char *a) {
    if (!strcmp(a, "sync")) return (void)wxb_start("command", WXB_WINDOW_S, true);
    if (!strcmp(a, "pair")) return (void)wxb_pair();
#if WXB_CALL_S
    if (!strcmp(a, "call")) return (void)(wxb_call_now = !wxb_busy, wxb_start("call", WXB_WINDOW_S, true));
#endif
    if (!strcmp(a, "unpair")) return (void)wxb_unpair();
    if (!strcmp(a, "open")) return (void)(wxb_pst = WXB_OPEN, wxb_pid = 0, wxb_keep_phone(), LOG("wxble: open — any phone\n"));
    if (!strncmp(a, "block", 5)) return (void)(wxb_block_kb = max(4, atoi(a + 5)), LOG("wxble: a visit needs %d KB in one piece\n", wxb_block_kb));
    if (!strncmp(a, "pinch", 5)) return (void)(wxb_pinch_kb = atoi(a + 5), LOG("wxble: visits with no free piece over %d KB\n", wxb_pinch_kb));
    if (!strncmp(a, "need", 4)) return (void)(wxb_need_kb = max(40, atoi(a + 4)), LOG("wxble: a visit needs %d KB free\n", wxb_need_kb));
    if (!strncmp(a, "every", 5)) return (void)(wxb_every_s = wxb_dark_s = max(10, atoi(a + 5)), LOG("wxble: every %d s\n", wxb_every_s));
    if (!strncmp(a, "dev", 3)) return (void)(wxb_dev = !strstr(a, "off"), wxb_keep_settings(), LOG("wxble: developer's text %s\n", wxb_dev ? "on" : "off"));
    if (!strcmp(a, "forget")) {
      Preferences p;
      if (p.begin("wxble", false)) p.remove("n"), p.remove("c"), p.end();
      return (void)LOG("wxble: the phone's cities forgotten (the editor's after a restart)\n");
    }
    LOG("wxble: the phone — %s%s\n", wxb_pst == WXB_PAIRED ? "paired" : wxb_pst == WXB_UNPAIRED ? "unpaired (no visits till Pair)" : "open (any phone)",
        wxb_pst == WXB_PAIRED && !wxb_pid ? ", an app without ids" : "");
    const int64_t now = esp_timer_get_time();
    LOG("wxble: %s, %lu visits (%lu with the weather; the last %lu ms, waited %lu), weather %s, every %d min%s%s, fails %d; "
        "%d cities (%s first)\n",
        wxb_busy ? "busy" : "idle", (unsigned long)wxb_count, (unsigned long)wxb_ok_n, (unsigned long)wxb_last_ms,
        (unsigned long)wxb_last_wait, wxb_ok_us < 0 ? "none yet" : (String((long)((now - wxb_ok_us) / 60000000)) + " min old").c_str(),
        wxb_every_s / 60, wxb_dark_s != WXB_DARK_MIN * 60 ? ", dark too" : "", wxb_dev ? ", developer's text" : "", wxb_fails, wx_pages,
        wx_city[0].name);
  });
#if HAS_VOICE
  halo_command("voice", wxv_command);
#endif
  wxb_ready = true;
}
static void wxb_tick() {  // loop() — not while the board really sleeps
  static uint32_t nomem_told;
  if (wxb_nomem_n != nomem_told) {  // (no internal memory for somebody's request — said here, not from the allocator)
    LOG("memory: %u requests refused, the last for %u bytes; internal %u KB free, %u KB in one piece\n",
        (unsigned)(wxb_nomem_n - nomem_told), (unsigned)wxb_nomem,
        (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
        (unsigned)(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) / 1024));
    nomem_told = wxb_nomem_n;
  }
  if (wxb_busy && esp_timer_get_time() - wxb_busy_us > (wxb_window_s + 15 + WXB_STUCK_S) * 1000000ll) {  // (held awake: up)
    LOG("wxble: the visit (%s) stuck in Bluetooth — restarting the watch\n", wxb_why);
    delay(200);  // (the line out)
    esp_restart();
  }
  if (wxb_pair_want && !wxb_busy) {  // (Pair waited for a visit to end; 20 s without a start — given up)
    static uint32_t since;
    if (!since) since = millis();
    wxb_pair();
    if (!wxb_pair_want || millis() - since > 20000) wxb_pair_want = false, since = 0;
  }
#if HAS_VOICE
  wxv_tick();
#endif
  if (wxb_boot_at && (int32_t)(millis() - wxb_boot_at) >= 0) wxb_boot_at = 0, wxb_start("start", WXB_FIRST_S);
  static int8_t usb = -1;  // (plugged in or unplugged: a visit at once — once the run has its time)
  const HaloBattery b = halo_battery();
  if (b.ok) {
#if WXB_LYING
    // (told even inside the wait after failures; a visit going on — after it)
    static bool tell;
    if (usb >= 0 && (int8_t)b.usb != usb && time(nullptr) >= 1735689600) tell = true;
    if (tell && !wxb_busy && esp_timer_get_time() >= wxb_refused_us) {
      wxb_start(b.usb ? "plugged in" : "unplugged", WXB_WINDOW_S, true);
      if (wxb_busy) tell = false;
    }
    if (wxb_lay_tell && !wxb_busy) wxb_lay_tell = false, wxb_start("lying", WXB_WINDOW_S, true);
#else
    if (usb >= 0 && (int8_t)b.usb != usb && time(nullptr) >= 1735689600) wxb_start(b.usb ? "plugged in" : "unplugged");
#endif
    usb = b.usb;
  }
  if (wxb_ok_us < 0 && wxb_fails && wxb_fails < 5 && !wxb_busy && esp_timer_get_time() >= wxb_next_us) wxb_start("retry");
  // (events: the battery down to 20 % and to 10 % on battery — the app warns; today's steps up to 10 000)
  static int8_t low = 100;
  if (b.ok && b.present && !b.usb && b.percent >= 0) {
    const int8_t lv = b.percent <= 10 ? 10 : b.percent <= 20 ? 20 : 100;
    if (lv < low) low = lv, wxb_start(lv == 10 ? "battery 10%" : "battery 20%", WXB_WINDOW_S, true);
  } else if (b.ok && b.usb) {
    low = 100;
  }
#if HAS_VACUUM
  // (the vacuum's status changed — Vacuum, Mop, Dock on the watch: the phone learns it now; a visit going on — after it)
  // (with the beacon on the air — 0.7 s later: the beacon carries the new status to the room's hub first, the visit
  // takes the air after)
  if (vc_tell && !wxb_busy && esp_timer_get_time() >= wxb_refused_us && (!bcn_kb() || millis() - vc_tell_ms > 700)) {
    wxb_start("vacuum", WXB_WINDOW_S, true);
    if (wxb_busy) vc_tell = false;
  }
#endif
#if HAS_STEPS
  static uint32_t steps_was;
  if (steps_was < 10000 && fc_steps >= 10000 && steps_was) wxb_start("steps 10000", WXB_WINDOW_S, true);
  steps_was = fc_steps;
#endif
}
#else
#ifdef __EMSCRIPTEN__  // the page: Pair looks for 6 s and "finds" a phone — the screen's three states by a click
static uint32_t wxb_demo_ms;
static int wxb_demo;
static inline int wxb_pair_state() {
  if (wxb_demo == 1 && halo_ms() - wxb_demo_ms > 6000) wxb_demo = 2, wxb_demo_ms = halo_ms();
  return wxb_demo;
}
static inline int wxb_pair_left_s() { return max(0, 120 - (int)((halo_ms() - wxb_demo_ms) / 1000)); }
static inline int wxb_since_min() { return wxb_demo == 2 ? (int)((halo_ms() - wxb_demo_ms) / 60000) : -1; }
static inline int wxb_pair_fails() { return 0; }
static inline void wxb_pair() { wxb_demo = 1, wxb_demo_ms = halo_ms(); }
static inline void wxb_pair_cancel() { wxb_demo = 0; }
static inline void wxb_unpair() { wxb_demo = 0; }
#else  // a firmware without the link (the Phone layer left in a project with System → App off): nobody to pair with
static inline int wxb_pair_state() { return 0; }
static inline int wxb_pair_left_s() { return 0; }
static inline int wxb_since_min() { return -1; }
static inline int wxb_pair_fails() { return 0; }
static inline void wxb_pair() {}
static inline void wxb_pair_cancel() {}
static inline void wxb_unpair() {}
#endif
static inline void wxb_begin() {}
static inline void wxb_tick() {}
static inline void wxb_woke(int64_t, bool = false) {}
static inline void wxb_minute(int64_t) {}
static inline void wxb_laid(int64_t) {}
static inline void wxb_lifted() {}
static inline void wxb_awake(int64_t) {}
static inline uint32_t wxb_dark_ms() { return 0; }
static inline bool wxb_dark(int64_t) { return false; }
#endif
