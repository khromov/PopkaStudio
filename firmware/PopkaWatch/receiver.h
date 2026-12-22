// receiver.h — this board is a room's receiver (the editor: System → Receiver, a room picked; the passport's
// "receiver" — the square 4B). 4 Dec 2026, the user: "instead of the C6 — a station for the living room: the 4B on the
// wall by my desk takes the watch's signal; there is a signal — I am home, in the living room; Nastya — Offline".
//
// The watch (the 2.06 in Saver, beacon.h) says "I am here" 1–4 times a second: the name "PopkaWatch" and the
// manufacturer's data FF FF 'P' 'B' + the mode, a counter, the battery's mV, the interval, % asleep. Here only the
// Bluetooth controller runs (no host: the scan is set by raw HCI commands, as the beacon's advertising is — ~40 KB of
// internal memory beside Wi-Fi), listening passively; nothing is sent, nothing is paired: any packet with that mark is
// "the watch" — the first person of the Presence layer (presence.h). One watch and one receiver for now: heard within
// RX_AWAY_S — home, in this board's room; silent longer — Away. The second person has no tracker: Offline.
//
// The house's vacuum (vacuum.h) is kept in step both ways: the watch's packet carries its status and version — a newer
// one is taken here at once; the hub advertises its own (FF FF 'P' 'H') — the watch listens when its Vacuum screen opens.
//
// Commands: rx — the state (packets, the last one's age and strength, the watch's address and battery);
// rx scan I W — the scan's interval and window in ms (trials: Wi-Fi shares the radio).
// rx stop | go — the receiver off and on; rx gap off | on — the controller's memory beside the display's gap or in it.
#pragma once

#if defined(FN_RECEIVER) && FN_RECEIVER && !defined(__EMSCRIPTEN__)
#include <esp_bt.h>
#include <esp32-hal-bt.h>
#include <Preferences.h>

// Arduino's start gives the Bluetooth controller's memory away for good unless the sketch says it uses Bluetooth (a
// firmware with the BLE library says so by itself; this one has only the controller). 4 Dec 2026, the first Load:
// without this the controller's start hung the 4B with interrupts off — deaf to commands and to a reset over USB,
// then "reset: INT WATCHDOG" every start
extern "C" bool bleInUse(void) { return true; }  // (btInUse before the core 4.0 — a name it does not ask any more)

#ifdef HALO_BOARD_LCD4B
void hd_quiet_zone(uintptr_t *from, uintptr_t *to);  // the port: the memory beside the LCD's bounce buffers
#endif

#define RX_AWAY_S 40     // silent this long — away (a visit to the phone is a gap of ~3–5 s; lying still — a packet a second)
#define RX_NEED_KB 56    // internal memory to start the controller with (it takes ~40)

static volatile int64_t rx_last_us = -1;  // the last packet of the watch
static volatile uint32_t rx_n, rx_all;    // the watch's packets; every advertising report heard
static volatile int8_t rx_rssi;
static volatile uint16_t rx_mv, rx_itvl, rx_seq;
static volatile uint8_t rx_slept, rx_mode;
static uint8_t rx_mac[6];
static bool rx_up;
static uint16_t rx_int_ms = 100, rx_win_ms = 70;
static SemaphoreHandle_t rx_hci;
static volatile uint8_t rx_status;

// Every watch heard lately (the Watch screen's search — wlink.h): its address, signal, battery, when. And the one the
// board keeps (9 Dec 2026, the user: "Find watch — the right one is found, tap Connect and the board is linked to it";
// web/mockups/square-watch-pair.html, take 1). Kept — only its packets count (who is home, the vacuum); none kept —
// any watch's, as before. The watch knows nothing of it: the board only listens
#define RX_SEEN 6
#ifndef RX_WATCH_T  // (wlink.h has it, when the firmware has the Watch screen)
#define RX_WATCH_T
struct RxWatch {  // a watch for the screen: its address, signal, battery % (−1 — not told), its last packet's age
  uint8_t mac[6];
  int8_t rssi;
  int8_t pct;
  int32_t age_ms;
};
#endif
struct RxSeen {
  uint8_t mac[6];
  int8_t rssi;
  uint16_t mv;
  int64_t at_us;
};
static RxSeen rx_seen[RX_SEEN];
static portMUX_TYPE rx_mux = portMUX_INITIALIZER_UNLOCKED;
static uint8_t rx_kept[6];
static volatile bool rx_has_kept;
static void rx_saw(const uint8_t *mac, int8_t rssi, uint16_t mv, int64_t now) {  // (the controller's task)
  portENTER_CRITICAL(&rx_mux);
  int at = -1, old = 0;
  for (int i = 0; i < RX_SEEN; i++) {
    if (rx_seen[i].at_us && !memcmp(rx_seen[i].mac, mac, 6)) { at = i; break; }
    if (rx_seen[i].at_us < rx_seen[old].at_us) old = i;  // (none of it: the oldest one's place)
  }
  RxSeen &s = rx_seen[at < 0 ? old : at];
  // (the signal smoothed: one packet jumps by 10 dB, the list's order should not)
  s.rssi = at < 0 ? rssi : (int8_t)((s.rssi * 3 + rssi) / 4);
  if (at < 0) memcpy(s.mac, mac, 6);
  s.mv = mv, s.at_us = now;
  portEXIT_CRITICAL(&rx_mux);
}

static void rx_can_send() {}
static int rx_recv(uint8_t *d, uint16_t n) {  // (the controller's task: no LOG, no waits)
  if (n >= 7 && d[0] == 0x04 && d[1] == 0x0E) return rx_status = d[6], xSemaphoreGive(rx_hci), 0;  // Command Complete
  if (n < 14 || d[0] != 0x04 || d[1] != 0x3E || d[3] != 0x02) return 0;                               // LE Advertising Report
  const uint8_t *p = d + 5, *end = d + n;
  for (int k = 0; k < d[4] && p + 9 <= end; k++) {
    const uint8_t *mac = p + 2, len = p[8], *ad = p + 9;
    if (ad + len + 1 > end) break;
    rx_all = rx_all + 1;
    for (int i = 0; i + 1 < len;) {  // the packet's parts: length, type, data
      const uint8_t l = ad[i], t = ad[i + 1];
      if (!l || i + 1 + l > len) break;
      if (t == 0xFF && l >= 13 && ad[i + 2] == 0xFF && ad[i + 3] == 0xFF && ad[i + 4] == 'P' && ad[i + 5] == 'B') {
        const uint8_t *b = ad + i + 6;
        const int64_t now = esp_timer_get_time();
        rx_saw(mac, (int8_t)ad[len], b[3] | b[4] << 8, now);
        if (rx_has_kept && memcmp(mac, rx_kept, 6)) break;  // (another watch: heard, but not ours)
#if defined(FN_WLINK) && FN_WLINK
        if (!rx_has_kept) break;  // (with the Watch screen a watch counts only after Connect: Forget — nobody's home at once)
#endif
        rx_mode = b[0], rx_seq = b[1] | b[2] << 8, rx_mv = b[3] | b[4] << 8, rx_itvl = b[5] | b[6] << 8, rx_slept = b[7];
        rx_rssi = (int8_t)ad[len], memcpy(rx_mac, mac, 6);
        rx_n = rx_n + 1, rx_last_us = now;
#if HAS_VACUUM
        if (l >= 15) vc_hear(b[8], b[9]);  // (the watch's vacuum status, its version: a newer one is taken — vacuum.h)
#endif
      }
      i += l + 1;
    }
    p = ad + len + 1;
  }
  return 0;
}
static esp_vhci_host_callback_t rx_cb = {rx_can_send, rx_recv};

static bool rx_send(uint16_t op, const uint8_t *par, int n) {
  static uint8_t buf[40];
  buf[0] = 0x01, buf[1] = op & 0xFF, buf[2] = op >> 8, buf[3] = n;
  if (n) memcpy(buf + 4, par, n);
  for (int i = 0; i < 100 && !esp_vhci_host_check_send_available(); i++) vTaskDelay(1);
  if (!esp_vhci_host_check_send_available()) return false;
  xSemaphoreTake(rx_hci, 0);
  esp_vhci_host_send_packet(buf, n + 4);
  if (xSemaphoreTake(rx_hci, pdMS_TO_TICKS(400)) != pdTRUE) return LOG("rx: no answer to HCI %04x\n", op), false;
  if (rx_status) LOG("rx: HCI %04x status %02x\n", op, rx_status);
  return rx_status == 0;
}
static bool rx_scan(bool on) {  // passive, every packet told (no filter of repeats: each one is "still here")
  const uint16_t i = rx_int_ms * 8 / 5, w = rx_win_ms * 8 / 5;  // units of 0.625 ms
  const uint8_t par[7] = {0, (uint8_t)(i & 0xFF), (uint8_t)(i >> 8), (uint8_t)(w & 0xFF), (uint8_t)(w >> 8), 0, 0}, en[2] = {on, 0}, off[2] = {0, 0};
  rx_send(0x200C, off, 2);
  return !on || (rx_send(0x200B, par, 7) && rx_send(0x200C, en, 2));
}
// The hub says the house's vacuum status itself — the watch listens for it when its Vacuum screen opens (beacon.h):
// flags, the name "PopkaHub", FF FF 'P' 'H', the status, its version; every 100 ms (the board is on the mains)
static uint8_t rx_ver_sent;
static uint32_t rx_starts;
static volatile bool rx_hold;  // (rx stop / rx go — trials: the receiver off)
static bool rx_keep_gap = true;  // (rx gap off — trials: the controller where the heap puts it)
static bool rx_adv_data() {
#if HAS_VACUUM
  const uint8_t st = vs.st, ver = vc_ver;
#else
  const uint8_t st = 0xFF, ver = 0;
#endif
  uint8_t p[32] = {21, 2, 0x01, 0x06, 9, 0x09, 'P', 'o', 'p', 'k', 'a', 'H', 'u', 'b', 7, 0xFF, 0xFF, 0xFF, 'P', 'H', st, ver};
  rx_ver_sent = ver;
  return rx_send(0x2008, p, 32);
}
static bool rx_adv() {
  const uint8_t par[15] = {0xA0, 0, 0xA0, 0, 0x03 /* not connectable */, 0, 0, 0, 0, 0, 0, 0, 0, 0x07, 0}, on = 1;
  return rx_send(0x2006, par, 15) && rx_adv_data() && rx_send(0x200A, &on, 1);
}
// Pieces of free memory beside the display held while the controller takes its own (the reason — the comment below)
static void *rx_hz[24];
static int rx_nz;
static void rx_zone_hold() {
  static void *away[40];
  int nk = 0, na = 0;
  void **keep = rx_hz;
#ifdef HALO_BOARD_LCD4B
  if (rx_keep_gap) {
    uintptr_t z0, z1;
    hd_quiet_zone(&z0, &z1);
    for (;;) {
      const size_t big = heap_caps_get_largest_free_block(MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
      if (big < 512 || nk >= 24 || na >= 40) break;
      void *q = heap_caps_malloc(big - 64, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
      if (!q) break;
      if ((uintptr_t)q + big > z0 && (uintptr_t)q < z1) keep[nk++] = q;
      else away[na++] = q;
    }
    for (int i = 0; i < na; i++) free(away[i]);
  }
#endif
  rx_nz = nk;
}
static void rx_zone_free() {
  for (int i = 0; i < rx_nz; i++) free(rx_hz[i]);
  rx_nz = 0;
}
// Wi-Fi's own memory into the PSRAM (a trial, 9 Dec 2026 — the idea from ESPresense's memory budget): the core's Wi-Fi
// asks through a table of functions (g_wifi_osi_funcs), and Arduino's build leaves them on plain malloc — every piece
// under 4 KB lands in the internal memory, beside the display's and the controller's. IDF has a switch for it
// (SPIRAM_TRY_ALLOCATE_WIFI_LWIP), off in Arduino's libraries; these are its functions, put into the table by hand
// before Wi-Fi's start. rx wram off / on — the next Wi-Fi start takes it
#if FN_WIFI
#include <esp_wifi.h>
#include <esp_private/wifi_os_adapter.h>
#define RX_WM_CAPS 2, MALLOC_CAP_DEFAULT | MALLOC_CAP_SPIRAM, MALLOC_CAP_DEFAULT | MALLOC_CAP_INTERNAL
// (the count: what Wi-Fi asked since the start — its own pieces, by size, and the ones it wants internal by name)
static volatile uint32_t rx_wm_small, rx_wm_big, rx_wm_int, rx_wm_n;
static wifi_osi_funcs_t rx_wm_was;
static bool rx_wram;
static inline void rx_wm_count(size_t n) { (n < 4096 ? rx_wm_small : rx_wm_big) += n, rx_wm_n++; }
static void *rx_wm_malloc(size_t n) { return rx_wm_count(n), rx_wram ? heap_caps_malloc_prefer(n, RX_WM_CAPS) : malloc(n); }
static void *rx_wm_realloc(void *q, size_t n) { return rx_wm_count(n), rx_wram ? heap_caps_realloc_prefer(q, n, RX_WM_CAPS) : realloc(q, n); }
static void *rx_wm_calloc(size_t k, size_t n) { return rx_wm_count(k * n), rx_wram ? heap_caps_calloc_prefer(k, n, RX_WM_CAPS) : calloc(k, n); }
static void *rx_wm_zalloc(size_t n) { return rx_wm_count(n), rx_wram ? heap_caps_calloc_prefer(1, n, RX_WM_CAPS) : calloc(1, n); }
static void *rx_wi_malloc(size_t n) { return rx_wm_int += n, rx_wm_was._malloc_internal(n); }
static void *rx_wi_calloc(size_t k, size_t n) { return rx_wm_int += k * n, rx_wm_was._calloc_internal(k, n); }
static void *rx_wi_zalloc(size_t n) { return rx_wm_int += n, rx_wm_was._zalloc_internal(n); }
static void rx_wifi_psram(bool on) {
  static bool kept;
  if (!kept) {
    rx_wm_was = g_wifi_osi_funcs, kept = true;
    g_wifi_osi_funcs._malloc_internal = rx_wi_malloc, g_wifi_osi_funcs._calloc_internal = rx_wi_calloc;
    g_wifi_osi_funcs._zalloc_internal = rx_wi_zalloc;
  }
  rx_wram = on;
  on = true;  // (the table keeps ours either way: they count, and go the core's way when the trial is off)
  wifi_osi_funcs_t &was = rx_wm_was;
  g_wifi_osi_funcs._wifi_malloc = on ? rx_wm_malloc : was._wifi_malloc;
  g_wifi_osi_funcs._wifi_realloc = on ? rx_wm_realloc : was._wifi_realloc;
  g_wifi_osi_funcs._wifi_calloc = on ? rx_wm_calloc : was._wifi_calloc;
  g_wifi_osi_funcs._wifi_zalloc = on ? rx_wm_zalloc : was._wifi_zalloc;
}
static void rx_wm_say() {
  LOG("rx: Wi-Fi's memory %s; asked since the start: %lu pieces — small (< 4 KB) %lu KB, big %lu KB, internal by name %lu KB\n",
      rx_wram ? "PSRAM first" : "as the core has it", (unsigned long)rx_wm_n, (unsigned long)(rx_wm_small / 1024),
      (unsigned long)(rx_wm_big / 1024), (unsigned long)(rx_wm_int / 1024));
}
#else
static bool rx_wram;
static inline void rx_wm_say() {}
static inline void rx_wifi_psram(bool) {}
#endif
// The seat: the controller wants one 30 KB piece, and after a Wi-Fi the heap has none — Wi-Fi leaves its pieces all over
// (9 Dec 2026: 62 KB free after the clock's sync, the largest 21). So the piece is taken while the memory is whole — at
// the boot, and again the moment the controller steps aside (its own memory just came back) — and kept through the
// Wi-Fi; rx_start gives it back right before the controller asks
static void *rx_seat;
// The seat is exactly the controller's piece (0x7800). It was 31 KB: the controller took 30 of it, something small took
// the rest, and when the controller left, the hole was 30 KB and a bit — under 31, so the seat was not taken again and
// the receiver stayed off until a restart (9 Dec 2026, after rx stop / rx go: "the largest piece 30 KB, needs 31")
#define RX_SEAT 0x7800
static void rx_seat_take() {
  static bool first = true;
  if (first) first = false, rx_wifi_psram(true);  // (the first call is setup()'s, before any Wi-Fi)
  if (rx_seat) return;
  rx_zone_hold();
  rx_seat = heap_caps_malloc(RX_SEAT, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  rx_zone_free();
  static int said;
  if (said++ < 2 || !rx_seat)
    LOG("rx: the controller's seat %s (%p), internal %u KB free after, the largest piece %u bytes\n", rx_seat ? "kept" : "NOT TAKEN",
        rx_seat, (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
        (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));
}
static bool rx_start() {
  const unsigned fr = (heap_caps_get_free_size(MALLOC_CAP_INTERNAL) + (rx_seat ? RX_SEAT : 0)) / 1024;  // (the seat is its)
  if (fr < RX_NEED_KB) return LOG("rx: not started — internal %u KB free, needs %d\n", fr, RX_NEED_KB), false;
  if (esp_bt_controller_get_status() != ESP_BT_CONTROLLER_STATUS_IDLE) return false;
  // The 4B's display keeps a gap of free internal memory beside the LCD's bounce buffers (halo_lcd4b_display.cpp: "in a
  // block the processors go before DMA"). A controller whose memory lands there — read and written all the time — holds
  // the LCD's DMA: thin dark lines across the picture, the image jumping (4 Dec 2026, the user's photo; and again after
  // the first Wi-Fi sync, when the controller came back into another place). So every free piece in that zone is held
  // while the controller takes its memory: it goes elsewhere, whatever the heap looks like by then
  rx_zone_hold();
  void **keep = rx_hz;
  const int nk = rx_nz;
  // ...and the seat kept for it since the boot (rx_seat_take) goes back: the one piece big enough, outside the zone
  if (rx_seat) heap_caps_free(rx_seat), rx_seat = nullptr;
  const unsigned room = heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024;
  // The controller asks for one 30 KB piece (0x7800, emi.c) and asserts when it is not there — a reboot loop, not an
  // error (9 Dec 2026: 62 KB free in pieces after the clock's sync). So the largest piece is looked at first
  const unsigned big = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL);
  if (big < RX_SEAT) {
    rx_zone_free(), rx_seat_take();
    return LOG("rx: not started — the largest internal piece %u bytes (of %u KB free), needs %d\n", big, room, RX_SEAT), false;
  }
  esp_bt_controller_config_t cfg = BT_CONTROLLER_INIT_CONFIG_DEFAULT();
  esp_err_t e = esp_bt_controller_init(&cfg);
  if (e == ESP_OK) e = esp_bt_controller_enable(ESP_BT_MODE_BLE);
  if (rx_starts < 3 || e != ESP_OK)
    LOG("rx: %d pieces beside the display held (first %p), %u KB left for the controller — %s\n", nk, nk ? keep[0] : nullptr, room,
        e == ESP_OK ? "started" : "did not fit");
  rx_zone_free();
  if (e != ESP_OK) return LOG("rx: the controller did not start (%s)\n", esp_err_to_name(e)), esp_bt_controller_deinit(), rx_seat_take(), false;
  esp_vhci_host_register_callback(&rx_cb);
  const bool ok = rx_send(0x0C03, nullptr, 0) && rx_scan(true) && rx_adv();
  rx_up = true;
  if (ok && rx_starts++) return true;  // (back after a sync: no line every time)
  LOG("rx: listening%s — every %d ms for %d; internal %u -> %u KB free\n", ok ? "" : " (HCI FAILED)", rx_int_ms, rx_win_ms, fr,
      (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024));
  return ok;
}
static void rx_stop() {  // (Wi-Fi's sync needs the memory: the controller steps aside — rx_tick)
  if (!rx_up) return;
  const uint8_t off[2] = {0, 0};
  rx_send(0x200C, off, 2), rx_send(0x200A, off, 1);
  rx_up = false;
  esp_bt_controller_disable();
  esp_bt_controller_deinit();
  rx_seat_take();  // (its own memory is whole again: the seat keeps it through the Wi-Fi)
}
// Stepped aside for Wi-Fi (the clock's sync, the Radio, the Agent's question): the time off the air is not silence —
// who is home stays as it was, the age counts on from where it stopped (rx_tick moves rx_last_us on by the gap)
static int64_t rx_aside_us = -1;
static inline int64_t rx_now_us() { return rx_aside_us >= 0 ? rx_aside_us : esp_timer_get_time(); }
static inline bool rx_home() {  // the watch is heard
  return rx_last_us >= 0 && rx_now_us() - rx_last_us < RX_AWAY_S * 1000000ll;
}

// ---------- the Watch screen's side (wlink.h): the search, the kept watch ----------
#define RX_FIND_MS 12000
static volatile uint32_t rx_find_end;  // the search runs till then (millis; 0 — none)
static int64_t rx_find_from;           // heard since then — in the list
static bool rx_air() { return rx_up; }
static void rx_find() {
  rx_find_from = esp_timer_get_time(), rx_find_end = millis() + RX_FIND_MS;
  if (!rx_find_end) rx_find_end = 1;
  LOG("rx: looking for watches for %d s%s\n", RX_FIND_MS / 1000, rx_up ? "" : " (the receiver is off the air now)");
}
static void rx_find_stop() { rx_find_end = 0; }
static int rx_find_left_ms() {
  if (!rx_find_end) return 0;
  const int32_t left = (int32_t)(rx_find_end - millis());
  if (left <= 0) rx_find_end = 0;
  return left > 0 ? left : 0;
}
static int rx_pct(uint16_t mv) {  // the watch's battery from its packet's mV (a LiPo's rough curve; 0 — not told)
  static const uint16_t V[7] = {3300, 3500, 3650, 3750, 3850, 4000, 4180};
  static const uint8_t P[7] = {0, 5, 15, 35, 55, 78, 100};
  if (!mv) return -1;
  if (mv <= V[0]) return 0;
  for (int i = 1; i < 7; i++)
    if (mv <= V[i]) return P[i - 1] + (P[i] - P[i - 1]) * (mv - V[i - 1]) / (V[i] - V[i - 1]);
  return 100;
}
// The watches heard since the search began, strongest first (n ≤ max)
static int rx_list(RxWatch *out, int max) {
  RxSeen s[RX_SEEN];
  portENTER_CRITICAL(&rx_mux);
  memcpy(s, rx_seen, sizeof s);
  portEXIT_CRITICAL(&rx_mux);
  const int64_t now = esp_timer_get_time();
  int n = 0;
  for (int i = 0; i < RX_SEEN && n < max; i++) {
    if (!s[i].at_us || s[i].at_us < rx_find_from) continue;
    RxWatch w;
    memcpy(w.mac, s[i].mac, 6), w.rssi = s[i].rssi, w.pct = rx_pct(s[i].mv), w.age_ms = (int32_t)((now - s[i].at_us) / 1000);
    int at = n++;
    while (at > 0 && out[at - 1].rssi < w.rssi) out[at] = out[at - 1], at--;
    out[at] = w;
  }
  return n;
}
static void rx_keep_save() {
  Preferences p;
  if (!p.begin("rx", false)) return;
  if (rx_has_kept) p.putBytes("mac", rx_kept, 6);
  else p.remove("mac");
  p.end();
}
static void rx_bind(const uint8_t *mac) {
  memcpy(rx_kept, mac, 6), rx_has_kept = true, rx_find_end = 0;
  rx_last_us = -1, rx_n = 0;  // (who is home — from this watch's next packet)
  RxSeen s[RX_SEEN];
  portENTER_CRITICAL(&rx_mux);
  memcpy(s, rx_seen, sizeof s);
  portEXIT_CRITICAL(&rx_mux);
  for (int i = 0; i < RX_SEEN; i++)  // (just heard in the search: home at once)
    if (s[i].at_us && !memcmp(s[i].mac, mac, 6)) rx_last_us = s[i].at_us, rx_rssi = s[i].rssi, rx_mv = s[i].mv, memcpy(rx_mac, mac, 6);
  rx_keep_save();
  LOG("rx: kept the watch %02X:%02X:%02X:%02X:%02X:%02X — only its packets count\n", mac[5], mac[4], mac[3], mac[2], mac[1], mac[0]);
}
static void rx_forget() {
  rx_has_kept = false, rx_last_us = -1, rx_n = 0;
  rx_keep_save();
#if defined(FN_WLINK) && FN_WLINK
  LOG("rx: no watch kept — nobody is home until one is connected on the Watch screen\n");
#else
  LOG("rx: no watch kept — any watch's packets count\n");
#endif
}
// The kept watch and its last packet (age_ms −1 — not heard since the start); false — none kept
static bool rx_kept_watch(RxWatch *w) {
  if (!rx_has_kept) return false;
  memcpy(w->mac, rx_kept, 6), w->rssi = rx_rssi, w->pct = rx_pct(rx_mv);
  w->age_ms = rx_last_us < 0 ? -1 : (int32_t)((rx_now_us() - rx_last_us) / 1000);
  return true;
}
static void rx_begin() {
  rx_hci = xSemaphoreCreateBinary();
#if HAS_PRESENCE
  // (nobody known yet: both away without a move; the second has no tracker — Offline; the layer's demo off)
  for (int k = 0; k < 2; k++) pr_p[k].from = pr_p[k].to = PR_AWAY, strcpy(pr_p[k].since, "--:--");
  pr_off[1] = true, pr_demo_cmd = 0;
#endif
  {
    Preferences p;
    if (p.begin("rx", true)) rx_has_kept = p.getBytes("mac", rx_kept, 6) == 6, p.end();
  }
#if FN_WIFI
  hclk_room_busy = []() { return rx_up; };  // (Wi-Fi asks for the room: HaloClock.h hclk_room)
#endif
  halo_command("rx", [](const char *a) {
    int i, w;
    if (strstr(a, "find")) rx_find();
    if (strstr(a, "forget")) rx_forget();
    if (sscanf(a, " keep %d", &i) == 1) {  // (keep the N-th of the search's list, from 1)
      RxWatch l[RX_SEEN];
      const int n = rx_list(l, RX_SEEN);
      if (i >= 1 && i <= n) rx_bind(l[i - 1].mac);
    }
    if (strstr(a, "list")) {
      RxWatch l[RX_SEEN];
      const int n = rx_list(l, RX_SEEN);
      LOG("rx: %d watches heard%s (searching %d s more)\n", n, rx_find_from ? " since the search" : "", rx_find_left_ms() / 1000);
      for (int k = 0; k < n; k++)
        LOG("rx:  %d. %02X:%02X:%02X:%02X:%02X:%02X  %d dBm  %d %%  %.1f s ago\n", k + 1, l[k].mac[5], l[k].mac[4], l[k].mac[3],
            l[k].mac[2], l[k].mac[1], l[k].mac[0], l[k].rssi, l[k].pct, l[k].age_ms / 1000.0f);
    }
    if (strstr(a, "gap")) rx_keep_gap = !strstr(a, "off"), rx_stop();  // (starts again by rx_tick)
    if (strstr(a, "wram")) {
      if (strstr(a, "off") || strstr(a, "on")) rx_wifi_psram(!strstr(a, "off"));
      rx_wm_say();
    }
    if (strstr(a, "stop")) rx_stop(), rx_hold = true;
    if (strstr(a, "go")) rx_hold = false;
    if (sscanf(a, " scan %d %d", &i, &w) == 2 && i >= 10 && w >= 5 && w <= i) {
      rx_int_ms = i, rx_win_ms = w;
      if (rx_up) rx_scan(true);
    }
    const float age = rx_last_us < 0 ? -1 : (rx_now_us() - rx_last_us) / 1e6f;
    if (rx_has_kept) LOG("rx: kept %02X:%02X:%02X:%02X:%02X:%02X\n", rx_kept[5], rx_kept[4], rx_kept[3], rx_kept[2], rx_kept[1], rx_kept[0]);
    LOG("rx: room %d, %s%s; the watch %s — %lu packets (of %lu heard), the last %.1f s ago, %d dBm, %02x:%02x:%02x:%02x:%02x:%02x, "
        "%u mV, every %u ms, asleep %u%%, counter %u; scan %d/%d ms; vacuum version %u told; %lu starts; internal %u KB free\n", FN_RECEIVER, rx_up ? "listening" : "NOT listening",
        rx_aside_us >= 0 ? " (aside for Wi-Fi)" : "",
        rx_home() ? "HOME" : "away", (unsigned long)rx_n, (unsigned long)rx_all, age, rx_rssi, rx_mac[5], rx_mac[4], rx_mac[3], rx_mac[2],
        rx_mac[1], rx_mac[0], rx_mv, rx_itvl, rx_slept, rx_seq, rx_int_ms, rx_win_ms, (unsigned)rx_ver_sent, (unsigned long)rx_starts,
        (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024));
  });
}
static void rx_tick() {  // loop()
  static uint32_t at, try_at;
  if (!at) at = millis() + 6000;  // (after the first frames and Wi-Fi's first sync)
#if FN_WIFI
  // Wi-Fi is on only for a sync (the time, the weather: ~5 s every 15–30 minutes), the Radio playing, the Agent's
  // question — and needs ~40 KB of internal memory: with the controller's ~35 beside it 4 KB were left (4 Dec 2026,
  // "lowest ever 4 KB"). So the receiver steps aside — asked before Wi-Fi starts (hclk_room) or seeing it on — and
  // comes back 3 s after it; meanwhile who is home stays as it was (rx_aside_us)
  const bool wifi = hclk_busy || hclk_holds || hclk_room_ask || WiFi.getMode() != WIFI_OFF;
  if (wifi) {
    if (rx_up || rx_aside_us < 0) rx_stop(), rx_aside_us = esp_timer_get_time();
    hclk_room_ask = false;
    at = millis() + 3000;
  }
#endif
  if (!rx_up && !rx_hold && (int32_t)(millis() - at) >= 0 && (int32_t)(millis() - try_at) >= 0) {
    try_at = rx_start() ? millis() : millis() + 15000;
    if (rx_aside_us >= 0) {  // (Wi-Fi gone: the gap was not silence — back on the air, or not, the age counts on)
      const int64_t gap = esp_timer_get_time() - rx_aside_us;
      if (rx_last_us >= 0) rx_last_us = rx_last_us + gap;
      rx_aside_us = -1;
    }
  }
#if HAS_VACUUM
  if (rx_up && rx_ver_sent != vc_ver) rx_adv_data();  // (the status changed — here or heard from the watch)
#endif
#if HAS_PRESENCE
#if defined(FN_WLINK) && FN_WLINK
  pr_off[0] = !rx_has_kept;  // (no watch connected on the Watch screen: "Offline · no tracker", as the second person)
#endif
  pr_set(0, rx_home() ? FN_RECEIVER - 1 : PR_AWAY);  // (FN_RECEIVER: 1 bedroom, 2 kitchen, 3 living room)
#endif
}
#else
static inline void rx_seat_take() {}
static inline void rx_begin() {}
static inline void rx_tick() {}
#endif
