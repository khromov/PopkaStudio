// station.h — the weather station (the editor: System → Weather on a board whose passport says "wxble": "station" —
// the ESP32-C6-LCD-1.47; 30 Nov 2026). On USB power: Wi-Fi always on — the time and the weather of its watch's cities
// every 10 minutes (wxfetch.h); Bluetooth always advertising its service (station_proto.h) every ~100 ms, so a watch
// finds it at once; the watch writes its battery and its cities, the station answers with the weather and the time.
// The watch's cities and its last battery are kept in flash (NVS "station"): switched off and on, the station fetches
// the right cities at once. Its screen, over everything: the date, the time, the weather (the watch's first city) and
// the watch — its battery, charging, when it was last here, and how long it has run on battery (1 Dec 2026).
// The battery's run: the watch sends when it was unplugged (its wall clock), when plugged in again and its percent
// then; the station counts from the unplugging itself — live, between exchanges too — and, once 1 % and half an hour
// are gone, shows what went, the rate and how long a full battery would last at it. The BOOT button resets it: pressed
// while the watch charges (at 100 % for an honest run) — the run starts when it is unplugged; pressed on battery — from
// now (its percent: the last the watch told). Kept in flash: a restart of either board loses nothing.
// Commands: station — the state; station forget — the watch's cities forgotten (the project's own again); station
// reset — as the BOOT button.
#pragma once

#if HAS_STATION
#include <BLE.h>
#include <Preferences.h>
#include "station_proto.h"

static uint32_t st_ble_at;  // Bluetooth starts after the first Wi-Fi join (ms: by then at the latest; 0 — started) —
                            // a join with Bluetooth starting in the middle of it failed (30 Nov 2026: 15 s, "no network")
static uint32_t st_retry_ms;  // no weather yet, no network: tried again every 20 s (HaloClock alone waits 10 min; the C6's
                              // first join after a start fails now and then — 15 s, "no network" — the next one takes ~3 s)
static BLEServer st_server;
static BLECharacteristic st_data;
static volatile bool st_link;               // the watch connected now
static uint8_t st_req[ST_REQ_MAX + 8];      // its request, as written (the Bluetooth task) …
static volatile int st_req_n;
static volatile bool st_req_new;            // … for st_tick (loop)
static bool st_waiting;                     // it waits for weather being fetched now (its cities changed, or none yet)
static uint32_t st_wait_ms, st_asked_utc;   // since (ms); the request's time (UTC: the weather must come after it)
static int8_t st_pct = -1;                  // the watch, as it last told: its battery …
static uint16_t st_mv;
static uint8_t st_wflags;                   // … charging, on USB (STF_*)
static uint32_t st_seen;                    // … when (UTC; 0 — never)
static uint32_t st_answers, st_requests;
// The watch's battery run, as it told (energy.h — UTC s): unplugged at, plugged in again at (0 — on battery), its percent
// when unplugged. The run the station shows (kept, NVS): from (0 — none), its percent then; reset (BOOT) — waiting for
// the watch's next run (armed), when
static uint32_t st_run_u, st_run_e;
static int8_t st_run_pct = -1;
static uint32_t ms_start, ms_reset;
static int8_t ms_pct = -1, ms_pct_reset = -1;
static bool ms_armed;
static uint32_t st_flash_ms;  // "reset" on the screen till then (0 — not at all)
static bool st_flashing() {
  if (st_flash_ms && (int32_t)(millis() - st_flash_ms) >= 0) st_flash_ms = 0;  // (over for good: 25 days later it came back)
  return st_flash_ms != 0;
}
#define ST_BOOT_PIN 9  // the C6's BOOT (to ground, pulled up)
static uint8_t st_ans[ST_ANS_MAX];

// ---------- Flash: the watch's cities and units, its last battery ----------
static void st_save_cities() {
  Preferences p;
  if (!p.begin("station", false)) return;
  p.putUChar("n", (uint8_t)wx_pages), p.putBool("f", wx_units_f);
  for (int i = 0; i < wx_pages; i++) {
    char k[4] = {'c', (char)('0' + i), 0};
    struct { float lat, lon; char name[24]; } c = {wx_city[i].lat, wx_city[i].lon, {}};
    strncpy(c.name, wx_city[i].name, sizeof c.name - 1);
    p.putBytes(k, &c, sizeof c);
  }
  p.end();
}
static void st_save_watch() {
  Preferences p;
  if (!p.begin("station", false)) return;
  p.putChar("pct", st_pct), p.putUShort("mv", st_mv), p.putUChar("wf", st_wflags), p.putUInt("seen", st_seen);
  p.putUInt("ru", st_run_u), p.putUInt("re", st_run_e), p.putChar("rp", st_run_pct);
  p.end();
}
static void st_save_run() {
  Preferences p;
  if (!p.begin("station", false)) return;
  p.putUInt("ms_s", ms_start), p.putChar("ms_p", ms_pct), p.putBool("ms_a", ms_armed), p.putUInt("ms_r", ms_reset);
  p.putChar("ms_pr", ms_pct_reset);
  p.end();
}
// The run the station shows, from the watch's: reset — the watch's first run on battery after it (unplugged after the
// reset — from then; already on battery — from the reset); else each new unplugging starts a new one
static void st_run_update() {
  const bool on_bat = !(st_wflags & STF_USB) && st_run_u && !st_run_e;
  if (!on_bat) return;
  const int8_t pct_u = st_run_pct >= 0 ? st_run_pct : st_pct;
  if (ms_armed) {
    if (st_run_u >= ms_reset) ms_start = st_run_u, ms_pct = pct_u;
    else ms_start = ms_reset, ms_pct = ms_pct_reset >= 0 ? ms_pct_reset : st_pct;
    ms_armed = false;
  } else if (st_run_u > ms_start + 30) {
    ms_start = st_run_u, ms_pct = pct_u;
  } else {
    return;
  }
  st_save_run();
  LOG("station: the watch's run from %lu (%d%%)\n", (unsigned long)ms_start, ms_pct);
}
static void st_reset() {  // BOOT
  const time_t now = time(nullptr);
  ms_reset = now >= 1735689600 ? (uint32_t)now : 0, ms_armed = true, ms_start = 0, ms_pct = -1, ms_pct_reset = st_pct;
  st_save_run();
  st_flash_ms = (millis() + 3000) | 1;
  LOG("station: the watch's run reset (%s)\n", st_wflags & STF_USB ? "it starts when the watch is unplugged" : "from now");
}
static void st_city_set(int i, float lat, float lon, const char *name) {
  WxCity &w = wx_city[i];
  w = WxCity();
  strncpy(w.name, name, sizeof w.name - 1);
  w.lat = lat, w.lon = lon, w.now = w.feels = w.hi = w.lo = WX_NONE, w.kind = WX_CLOUD;
  for (auto &t : w.ht) t = WX_NONE;
  w.pres = WX_NONE;
  for (int j = 0; j < WX_DAYS; j++) w.dhi[j] = w.dlo[j] = WX_NONE;
}
static void st_load() {
  Preferences p;
  if (!p.begin("station", true)) return;
  const int n = p.getUChar("n", 0);
  if (n > 0 && n <= WX_MAX) {
    for (int i = 0; i < n; i++) {
      char k[4] = {'c', (char)('0' + i), 0};
      struct { float lat, lon; char name[24]; } c = {};
      if (p.getBytes(k, &c, sizeof c) == sizeof c) c.name[23] = 0, st_city_set(i, c.lat, c.lon, c.name);
    }
    wx_pages = n, wx_units_f = p.getBool("f", WXD_F);
  }
  st_pct = p.getChar("pct", -1), st_mv = p.getUShort("mv", 0), st_wflags = p.getUChar("wf", 0);
  st_seen = p.getUInt("seen", 0);
  st_run_u = p.getUInt("ru", 0), st_run_e = p.getUInt("re", 0), st_run_pct = p.getChar("rp", -1);
  ms_start = p.getUInt("ms_s", 0), ms_pct = p.getChar("ms_p", -1), ms_armed = p.getBool("ms_a", false);
  ms_reset = p.getUInt("ms_r", 0), ms_pct_reset = p.getChar("ms_pr", -1);
  p.end();
  LOG("station: %d cities of the watch kept%s, the watch last here %s\n", n, n ? "" : " (none: the project's own)",
      st_seen ? "(kept)" : "never");
}

// ---------- Bluetooth ----------
static volatile uint16_t st_conn;  // the watch's connection
static void st_connected(BLEServer &, const BLEConnInfo &c) { st_conn = c.getHandle(), st_link = true; }
static void st_disconnected(BLEServer &, const BLEConnInfo &, uint8_t) {  // (the library shows the station again by itself)
  st_link = false, st_waiting = false;
}
static void st_asked(BLECharacteristic &c, const BLEConnInfo &) {
  size_t len = 0;
  const uint8_t *d = c.getValue(&len);
  const int n = min((int)len, (int)sizeof st_req);
  if (d) memcpy(st_req, d, n);
  st_req_n = n, st_req_new = true;
}

static void st_ble() {
  const unsigned before = heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024;
  if (const BTStatus st = BLE.begin(ST_NAME); !st) return LOG("station: Bluetooth did not start (%s)\n", st.toString());
  BLE.setMTU(247);
  st_server = BLE.createServer();
  st_server.onConnect(st_connected), st_server.onDisconnect(st_disconnected);
  st_server.advertiseOnDisconnect(true);
  BLEService svc = st_server.createService(ST_SERVICE);
  svc.createCharacteristic(ST_REQ, BLEProperty::Write, BLEPermission::WriteOpen).onWrite(st_asked);
  st_data = svc.createCharacteristic(ST_DATA, BLEProperty::Notify, BLEPermission::None);
  if (const BTStatus st = st_server.start(); !st) LOG("station: the service did not start (%s)\n", st.toString());
  BLEAdvertising adv = BLE.getAdvertising();
  adv.addServiceUUID(ST_SERVICE);
  adv.setScanResponse(true);
  adv.setInterval(100, 110);  // ms: the watch connects within ~0.1 s
  BLE.startAdvertising();
  LOG("station: Bluetooth on, %s, free internal %u -> %u KB\n", ST_NAME, before,
      (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024));
}

// The answer, in pieces of [index, count] + up to ST_PIECE bytes (the connection's MTU permitting)
static void st_send(uint8_t status) {
  uint8_t *p = st_ans;
  const time_t now = time(nullptr);
  st_put8(p, 'P'), st_put8(p, 'S'), st_put8(p, ST_VER), st_put8(p, status);
  st_put32(p, now >= 1735689600 ? (uint32_t)now : 0), st_put32(p, st_wx_at);
  st_put8(p, status == ST_OK ? wx_pages : 0), st_put8(p, WX_AHEAD), st_put8(p, WX_DAYS), st_put8(p, wx_units_f ? 1 : 0);
  if (status == ST_OK)
    for (int i = 0; i < wx_pages; i++) st_put_city(p, wx_city[i]);
  const int len = p - st_ans;
  uint16_t mtu = st_server.getPeerMTU(st_conn);
  const int piece = min(ST_PIECE, (int)(mtu ? mtu : 23) - 5);
  const int count = (len + piece - 1) / piece;
  static uint8_t buf[ST_PIECE + 2];
  for (int i = 0; i < count && st_link; i++) {
    const int k = min(piece, len - i * piece);
    buf[0] = (uint8_t)i, buf[1] = (uint8_t)count;
    memcpy(buf + 2, st_ans + i * piece, k);
    st_data.notify(buf, k + 2);
    delay(6);  // (the controller's queue: one connection event carries a few)
  }
  st_answers++;
  LOG("station: answered %s, %d bytes in %d pieces (MTU %u)\n",
      status == ST_OK ? "with the weather" : status == ST_FETCHING ? "fetching" : "no weather", len, count, (unsigned)mtu);
}

// The watch's request: its battery; its cities — new ones are fetched now (the next answer brings them)
static void st_take() {
  const uint8_t *p = st_req;
  if (st_req_n < 8 || p[0] != 'P' || p[1] != 'W' || p[2] != ST_VER) return (void)LOG("station: a request not ours\n");
  p += 3;
  st_pct = (int8_t)st_get8(p), st_mv = (uint16_t)st_get16(p), st_wflags = st_get8(p);
  const int n = min((int)st_get8(p), WX_MAX);
  const time_t now = time(nullptr);
  st_seen = now >= 1735689600 ? (uint32_t)now : 0, st_requests++;
  bool changed = n != wx_pages || (bool)(st_wflags & STF_FAHRENHEIT) != wx_units_f;
  float lat[WX_MAX], lon[WX_MAX];
  char name[WX_MAX][24];
  for (int i = 0; i < n && 8 + 32 * (i + 1) <= st_req_n; i++) {
    lat[i] = st_getf(p), lon[i] = st_getf(p);
    memcpy(name[i], p, 24), name[i][23] = 0, p += 24;
    if (fabsf(lat[i] - wx_city[i].lat) > 0.0005f || fabsf(lon[i] - wx_city[i].lon) > 0.0005f || strcmp(name[i], wx_city[i].name))
      changed = true;
  }
  if (p - st_req + 10 <= st_req_n && *p == 'U') {  // (the watch's battery run)
    p++;
    st_run_u = st_get32(p), st_run_e = st_get32(p), st_run_pct = (int8_t)st_get8(p);
    st_run_update();
  }
  st_save_watch();
  LOG("station: the watch — %d%%, %u mV%s, %d cities%s\n", st_pct, st_mv, st_wflags & STF_CHARGING ? ", charging" : "", n,
      changed ? " (new: fetching)" : "");
  if (changed && n > 0) {
    for (int i = 0; i < n; i++) st_city_set(i, lat[i], lon[i], name[i]);
    wx_pages = n, wx_units_f = st_wflags & STF_FAHRENHEIT;
    st_save_cities();
    st_wx_at = 0;
    halo_clock_now();  // (a sync now: the time and the weather of these cities)
  }
  if (!st_wx_at) {  // (no weather of these cities yet: the next answer brings it)
    st_waiting = true, st_wait_ms = millis(), st_asked_utc = st_seen;
    st_send(ST_FETCHING);
  } else {
    st_send(ST_OK);
  }
}

static void st_begin() {
  st_load();
  st_ble_at = millis() + 20000;
  hclk_holds |= HCLK_HOLD_BRIDGE;  // (on USB power: Wi-Fi joined once stays — the weather every 10 minutes at once)
  halo_command("station", [](const char *a) {
    if (!strcmp(a, "reset")) return st_reset();
    if (!strcmp(a, "forget")) {
      Preferences p;
      if (p.begin("station", false)) p.clear(), p.end();
      return (void)LOG("station: forgotten — restart for the project's own cities\n");
    }
    const time_t now = time(nullptr);
    LOG("station: %s, %d cities (%s), weather %s, %lu requests, %lu answers; the watch %d%% %u mV%s, %s\n",
        st_link ? "a watch connected" : "advertising", wx_pages, wx_units_f ? "F" : "C",
        st_wx_at ? String((now - st_wx_at) / 60).c_str() : "none", (unsigned long)st_requests,
        (unsigned long)st_answers, st_pct, st_mv, st_wflags & STF_CHARGING ? " charging" : "",
        st_seen ? (String((now - st_seen) / 60) + " min ago").c_str() : "never");
  });
}

static void st_tick() {  // loop()
  static uint32_t down_ms;  // BOOT down since (0 — up): a press, released — the watch's run reset
  const bool down = digitalRead(ST_BOOT_PIN) == LOW;
  if (down && !down_ms) down_ms = millis() | 1;
  else if (!down && down_ms) {
    if (millis() - down_ms >= 40) st_reset();
    down_ms = 0;
  }
  if (st_ble_at && (hclk_state || (int32_t)(millis() - st_ble_at) >= 0)) st_ble_at = 0, st_ble();
  if (!st_wx_at && hclk_state == 2 && !hclk_busy && millis() - st_retry_ms > 20000) st_retry_ms = millis(), halo_clock_now();
  if (st_req_new) st_req_new = false, st_take();
  if (st_waiting && st_link && st_wx_at) st_waiting = false, st_send(ST_OK);
  else if (st_waiting && millis() - st_wait_ms > 15000) st_waiting = false, st_send(ST_NOWX);
}

// ---------- Its screen: over everything (as ota.h's) ----------
// Tall (172 × 320): the date, the time, a card with the weather (the sky, the temperature, the city, its high and low,
// how old), a card with the watch (its battery as a number and a bar, charging, when it was here). Wide (320 × 172):
// the date and the time at the left, the two cards at the right
#define ST_BG 0x000000
#define ST_CARD 0x16181D
#define ST_TEXT 0xF1F3F4
#define ST_DIM 0x8E939A
#define ST_ACCENT 0x8AB4F8
enum { SI_BG, SI_DATE, SI_TIME, SI_WCARD, SI_SKY, SI_TEMP, SI_CITY, SI_HILO, SI_WAGE, SI_MCARD, SI_MLABEL, SI_MPCT,
       SI_MRUN, SI_MBOLT, SI_MAGE, SI_MNOTE, SI_WDOT, SI_WTXT, SI_BDOT, SI_BTXT, SI_N };
static HaloItem st_it[SI_N];
static char st_date[40], st_time[8], st_temp[8], st_hilo[20], st_wage[56], st_pct_s[6], st_mage[56], st_sky_s[4],
    st_bolt_s[4], st_run_s[24], st_note[80];  // (Russian: 2 bytes a letter)
static float st_mid_date, st_mid_time, st_mid_temp, st_mid_t14, st_mid_t11, st_mid_pct, st_mid_run, st_mid_ic, st_mid_ic13;

static void st_dur(char *out, size_t n, uint32_t s) {  // 45m, 7h 32m, 1d 4h, 12d 9h — never more than 6 marks
  const uint32_t m = s / 60, h = m / 60;
  if (h >= 24) snprintf(out, n, TRS("%lud %luh", "%luд %luч"), (unsigned long)(h / 24), (unsigned long)(h % 24));
  else if (h) snprintf(out, n, TRS("%luh %lum", "%luч %luм"), (unsigned long)h, (unsigned long)(m % 60));
  else snprintf(out, n, TRS("%lum", "%luм"), (unsigned long)m);
}

static const char *st_utf8(char *out, uint32_t cp) {  // an icon's code point as UTF-8 (Font Awesome: three bytes)
  out[0] = (char)(0xE0 | (cp >> 12)), out[1] = (char)(0x80 | ((cp >> 6) & 0x3F)), out[2] = (char)(0x80 | (cp & 0x3F)), out[3] = 0;
  return out;
}
static void st_txt(HaloItem &it, const HaloFont &f, const char *s, float mid, float x, float y, int align, uint32_t color) {
  gl_text_mid(it, f, s, mid, x, y, 1, color, 1, &halo_black);
  it.align = (int8_t)align;
}
// (what — "updated " or "WATCH · ": with its space; never — the whole line when it never was)
static void st_ago(char *out, size_t n, const char *what, const char *never, uint32_t at, uint32_t now) {
  if (!at || !now) return (void)snprintf(out, n, "%s", never);
  const uint32_t m = now > at ? (now - at) / 60 : 0;
  if (m < 1) snprintf(out, n, "%s%s", what, TRS("just now", "только что"));
  else if (m < 60) snprintf(out, n, TRS("%s%lu min ago", "%s%lu мин назад"), what, (unsigned long)m);
  else snprintf(out, n, TRS("%s%lu h ago", "%s%lu ч назад"), what, (unsigned long)(m / 60));
}

static void st_build() {
  st_mid_date = halo_text_mid(gl_st_t14, "MON");
  st_mid_time = halo_text_mid(gl_st_n56, "0");
  st_mid_temp = halo_text_mid(gl_st_n38, "0");
  st_mid_t14 = halo_text_mid(gl_st_t14, "Ab");
  st_mid_t11 = halo_text_mid(gl_st_t11, "ab");
  st_mid_pct = halo_text_mid(gl_st_n24, "0");
  st_mid_run = halo_text_mid(gl_st_n20, "0");
  char ic[4];
  st_mid_ic = halo_text_mid(gl_st_ic30, st_utf8(ic, 0xF185));
  st_mid_ic13 = halo_text_mid(gl_st_ic13, st_utf8(ic, 0xF0E7));
}

static void st_layout() {
  const time_t now = time(nullptr);
  const uint32_t utc = now >= 1735689600 ? (uint32_t)now : 0;
  tm t;
  localtime_r(&now, &t);
  static const char *const WD[] = {"SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT"};
  static const char *const MO[] = {"JAN", "FEB", "MAR", "APR", "MAY", "JUN", "JUL", "AUG", "SEP", "OCT", "NOV", "DEC"};
  if (utc && lang_ru(LANG_SYS)) snprintf(st_date, sizeof st_date, "%s \xC2\xB7 %d %s", RU_WD2[t.tm_wday], t.tm_mday, RU_MON3[t.tm_mon]);
  else if (utc) snprintf(st_date, sizeof st_date, "%s \xC2\xB7 %d %s", WD[t.tm_wday], t.tm_mday, MO[t.tm_mon]);
  else snprintf(st_date, sizeof st_date, "%s", TRS("WEATHER STATION", "МЕТЕОСТАНЦИЯ"));
#if CLOCK_24H
  if (utc) snprintf(st_time, sizeof st_time, "%02d:%02d", t.tm_hour, t.tm_min);
#else
  if (utc) snprintf(st_time, sizeof st_time, "%d:%02d", t.tm_hour % 12 ? t.tm_hour % 12 : 12, t.tm_min);
#endif
  else snprintf(st_time, sizeof st_time, "--:--");
  const WxCity &c = wx_city[0];
  const bool wx = c.now != WX_NONE;
  if (wx) snprintf(st_temp, sizeof st_temp, "%d\xC2\xB0", c.now);
  else snprintf(st_temp, sizeof st_temp, "--");
  if (wx && c.hi != WX_NONE) snprintf(st_hilo, sizeof st_hilo, "%d\xC2\xB0 / %d\xC2\xB0", c.hi, c.lo);
  else st_hilo[0] = 0;
  // (Russian: the age alone — «обновлено 12 мин назад» is wider than the card)
  st_ago(st_wage, sizeof st_wage, TRS("updated ", ""), TRS("updated never", "нет данных"), st_wx_at, utc);
  const uint32_t sky = !wx ? 0xF0C2 : c.snow ? 0xF2DC : c.kind == WX_SUN ? 0xF185 : c.kind == WX_PARTLY ? 0xF6C4
                     : c.kind == WX_RAIN ? 0xF73D : 0xF0C2;
  const uint32_t sky_col = !wx ? ST_DIM : c.snow ? 0xE8EAED : c.kind == WX_SUN ? 0xFDD663 : c.kind == WX_PARTLY ? 0xFDD663
                         : c.kind == WX_RAIN ? 0x8AB4F8 : 0xC4C7C5;
  st_utf8(st_sky_s, sky), st_utf8(st_bolt_s, 0xF0E7);
  if (st_pct >= 0) snprintf(st_pct_s, sizeof st_pct_s, "%d%%", st_pct);
  else snprintf(st_pct_s, sizeof st_pct_s, "--");
  if (st_link) snprintf(st_mage, sizeof st_mage, "%s", TRS("WATCH \xC2\xB7 here now", "ЧАСЫ \xC2\xB7 здесь"));
  else st_ago(st_mage, sizeof st_mage, TRS("WATCH \xC2\xB7 ", "ЧАСЫ \xC2\xB7 "), TRS("WATCH \xC2\xB7 never", "ЧАСЫ \xC2\xB7 не было"), st_seen, utc);
  const uint32_t bat_col = st_pct < 0 ? ST_DIM : st_pct <= 20 ? 0xF28B82 : st_pct <= 50 ? 0xFDD663 : ST_TEXT;
  const bool charging = st_pct >= 0 && (st_wflags & STF_CHARGING), usb = st_wflags & STF_USB;
  // the run: live on battery; on USB — the last one, as it ended
  const bool on_bat = st_seen && !usb && st_run_u && !st_run_e;
  uint32_t run = 0;
  bool have_run = false;
  if (ms_start && utc) {
    const uint32_t end = on_bat ? utc : st_run_e > ms_start ? st_run_e : st_seen;
    run = end > ms_start ? end - ms_start : 0, have_run = true;
  } else if (ms_armed && on_bat && ms_reset && utc) {
    run = utc > ms_reset ? utc - ms_reset : 0, have_run = true;
  }
  if (have_run) st_dur(st_run_s, sizeof st_run_s, run);
  else snprintf(st_run_s, sizeof st_run_s, "%s", ms_armed ? TRS("ready", "готов") : "--");
  // what went since it started (its percent then − the last told), the rate, a full battery at it
  const int used = ms_start && ms_pct >= 0 && st_pct >= 0 ? ms_pct - st_pct : -1;
  const float hrs = ms_start && st_seen > ms_start ? (st_seen - ms_start) / 3600.0f : 0;
  const char *on_usb = charging ? TRS("charging", "заряд") : TRS("on USB", "от USB");
  if (st_flashing())
    snprintf(st_note, sizeof st_note, "%s", usb ? TRS("reset \xC2\xB7 unplug to start", "сброс \xC2\xB7 старт без USB")
                                                : TRS("reset \xC2\xB7 counting from now", "сброс \xC2\xB7 счёт пошёл"));
  else if (ms_armed && usb) snprintf(st_note, sizeof st_note, TRS("%s \xC2\xB7 unplug to start", "%s \xC2\xB7 старт без USB"), on_usb);
  else if (used >= 1 && hrs >= 0.5f) {
    const float rate = used / hrs;
    if (usb) snprintf(st_note, sizeof st_note, TRS("last -%d%% \xC2\xB7 %.0f h full", "итог -%d%% \xC2\xB7 %.0f ч всего"), used, 100 / rate);
    else snprintf(st_note, sizeof st_note, TRS("-%d%% \xC2\xB7 %.1f%%/h \xC2\xB7 %.0f h full", "-%d%% \xC2\xB7 %.1f%%/ч \xC2\xB7 %.0f ч всего"), used, rate, 100 / rate);
  } else if (usb) snprintf(st_note, sizeof st_note, "%s", on_usb);
  else if (have_run) snprintf(st_note, sizeof st_note, TRS("on battery \xC2\xB7 from %d%%", "от батареи \xC2\xB7 с %d%%"), ms_pct >= 0 ? ms_pct : st_pct);
  else snprintf(st_note, sizeof st_note, "%s", TRS("BOOT: start a run", "BOOT: начать замер"));

  HaloItem &bg = st_it[SI_BG];
  bg.kind = HI_RRECT, bg.x = HALO_W * 0.5f, bg.y = HALO_H * 0.5f, bg.w = HALO_W, bg.h = HALO_H, bg.r = 0, bg.color = ST_BG;
  const bool wide = HALO_W > HALO_H;
  // the cards: the weather's and the watch's — (x, y) middle, w, h
  float wx0, wy, ww, wh, mx0, my, mw, mh;
  if (!wide) {
    st_txt(st_it[SI_DATE], gl_st_t14, st_date, st_mid_date, HALO_W * 0.5f, 26, 1, ST_ACCENT);
    st_txt(st_it[SI_TIME], gl_st_n56, st_time, st_mid_time, HALO_W * 0.5f, 74, 1, ST_TEXT);
    wx0 = 10, wy = 160, ww = HALO_W - 20, wh = 100;
    mx0 = 10, my = 266, mw = HALO_W - 20, mh = 92;
  } else {
    st_txt(st_it[SI_DATE], gl_st_t14, st_date, st_mid_date, 80, 46, 1, ST_ACCENT);
    st_txt(st_it[SI_TIME], gl_st_n56, st_time, st_mid_time, 80, 100, 1, ST_TEXT);
    wx0 = 162, wy = 52, ww = 150, wh = 88;
    mx0 = 162, my = 132, mw = 150, mh = 68;
  }
  HaloItem &wc = st_it[SI_WCARD], &mc = st_it[SI_MCARD];
  wc.kind = mc.kind = HI_RRECT, wc.r = mc.r = 14, wc.color = mc.color = ST_CARD, wc.on_black = mc.on_black = true;
  wc.x = wx0 + ww * 0.5f, wc.y = wy, wc.w = ww, wc.h = wh;
  mc.x = mx0 + mw * 0.5f, mc.y = my, mc.w = mw, mc.h = mh;
  const float l = wx0 + 12, r = wx0 + ww - 12, top = wy - wh * 0.5f;
  // the weather: the sky and the temperature, the city and its high / low, how old
  gl_text_mid(st_it[SI_SKY], gl_st_ic30, st_sky_s, st_mid_ic, l + 18, top + 28, 1, sky_col, 1, &wc);
  gl_text_mid(st_it[SI_TEMP], gl_st_n38, st_temp, st_mid_temp, l + 44, top + 28, 1, ST_TEXT, 1, &wc);
  st_it[SI_TEMP].align = 0;
  gl_text_mid(st_it[SI_CITY], gl_st_t14, c.name[0] ? c.name : TRS("Weather", "Погода"), st_mid_t14, l, top + wh - (wide ? 34 : 38), 1,
              ST_TEXT, 1, &wc);
  st_it[SI_CITY].align = 0;
  gl_text_mid(st_it[SI_HILO], gl_st_t14, st_hilo, st_mid_t14, r, top + wh - (wide ? 34 : 38), 1, ST_DIM, 1, &wc);
  st_it[SI_HILO].align = 2;
  gl_text_mid(st_it[SI_WAGE], gl_st_t11, st_wage, st_mid_t11, l, top + wh - (wide ? 14 : 16), 1, ST_DIM, 1, &wc);
  st_it[SI_WAGE].align = 0;
  // the watch: WATCH and when it was here; its percent (and charging) and how long it has run on battery; what went
  const float ml = mx0 + 12, mr = mx0 + mw - 12, mtop = my - mh * 0.5f;
  gl_text_mid(st_it[SI_MLABEL], gl_st_t11, st_mage, st_mid_t11, ml, mtop + 14, 1, st_link ? ST_ACCENT : ST_DIM, 1, &mc);
  st_it[SI_MLABEL].align = 0;
  st_it[SI_MAGE].alpha = 0;
  const float py = mtop + mh * (wide ? 0.54f : 0.5f);
  gl_text_mid(st_it[SI_MPCT], gl_st_n24, st_pct_s, st_mid_pct, ml, py, 1, bat_col, 1, &mc);
  st_it[SI_MPCT].align = 0;
  const float pw = halo_text_width(gl_st_n24, st_pct_s);
  gl_text_mid(st_it[SI_MBOLT], gl_st_ic13, st_bolt_s, st_mid_ic13, ml + pw + 9, py, 1, 0xFDD663, charging ? 1 : 0, &mc);
  // (the timer right of the percent: smaller rather than over it — 100 % and "23h 59m", or 10 days and more)
  const float left = ml + pw + (charging ? 26 : 10), rw = halo_text_width(gl_st_n20, st_run_s);
  const float rs = rw > 0 && mr - left < rw ? fmaxf(0.7f, (mr - left) / rw) : 1;
  gl_text_mid(st_it[SI_MRUN], gl_st_n20, st_run_s, st_mid_run, mr, py, rs, on_bat || ms_armed ? ST_ACCENT : ST_DIM, 1, &mc);
  st_it[SI_MRUN].align = 2;
  const bool flash = st_flashing();
  gl_text_mid(st_it[SI_MNOTE], gl_st_t11, st_note, st_mid_t11, ml, mtop + mh - (wide ? 12 : 15), 1, flash ? 0x6DD58C : ST_DIM,
              1, &mc);
  st_it[SI_MNOTE].align = 0;
  // the station itself (wide: under the time): Wi-Fi joined, the watch's link — a dot each
  const bool wifi = WiFi.status() == WL_CONNECTED;
  const float sy = wide ? 146 : -40, sx = 26;
  HaloItem &wd = st_it[SI_WDOT], &bd = st_it[SI_BDOT];
  wd.kind = bd.kind = HI_CIRCLE, wd.r = bd.r = 3.5f, wd.on_black = bd.on_black = true, wd.y = bd.y = sy;
  wd.x = sx, wd.color = wifi ? 0x6DD58C : 0x5F6368;
  bd.x = sx + 62, bd.color = st_link ? ST_ACCENT : st_server ? 0x5F6368 : 0x3C4043;
  wd.alpha = bd.alpha = wide ? 1 : 0;
  gl_text_mid(st_it[SI_WTXT], gl_st_t11, "Wi-Fi", st_mid_t11, sx + 9, sy, 1, ST_DIM, wide ? 1 : 0, &halo_black);
  st_it[SI_WTXT].align = 0;
  gl_text_mid(st_it[SI_BTXT], gl_st_t11, st_link ? TRS("watch here", "часы тут") : TRS("watch", "часы"), st_mid_t11, sx + 71, sy, 1, ST_DIM, wide ? 1 : 0,
              &halo_black);
  st_it[SI_BTXT].align = 0;
  for (auto &it : st_it) halo_item_commit(it);
}

static void st_draw() {
  for (auto &it : st_it) halo_item_draw(it);
}
#else
static inline void st_begin() {}
static inline void st_tick() {}
static inline void st_build() {}
static inline void st_layout() {}
static inline void st_draw() {}
#endif
