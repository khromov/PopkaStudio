// HaloClock — точное время из интернета для скетчей на Halo: Wi-Fi включается, узнаёт время по NTP и выключается;
// через 6 часов — снова (сети нет — через 10 минут). Как net_time_only() в AmoledNet, но без LVGL и AmoledBoard.
//
// Отдельный заголовок, а не часть Halo.h: Wi-Fi попадает в прошивку только тем скетчам, что его подключили
// (~0,4 МБ прошивки и ~65 КБ внутренней памяти на время подключения — у Halo её с запасом). Сеть и пароль — общие
// (заголовок с WIFI_SSID и WIFI_PASSWORD, если он есть), или свои (PopkaStudio передаёт сеть, выбранную в редакторе). Всё — в своей задаче
// FreeRTOS на ядре 0: кадры не ждут сети.
//   #include <HaloClock.h>
//   setup():  halo_begin(update, draw, cfg);  halo_clock_begin("EST5EDT,M3.2.0,M11.1.0");  // или (tz, ssid, пароль)
//   update(): if (halo_clock_valid()) { time_t now = time(nullptr); struct tm t; localtime_r(&now, &t); … }
// Работа «пока есть сеть» (погода, …): halo_clock_online(fn, раз в N с) до halo_clock_begin — тогда Wi-Fi включается
// раз в N с (а не в 6 часов), сверяет время и вызывает fn, пока подключён (HaloHttp.h — запрос JSON).
// Battery (26 Nov 2026, the 2.06 on a battery): the schedule is kept by esp_timer — FreeRTOS ticks stop while the board
// really sleeps (esp_light_sleep_start), so a wait in ticks alone stretched by the hours asleep; a sketch that sleeps
// pokes the task when it wakes (halo_clock_poke) and may hold a scheduled sync back (halo_clock_gate: a watch on a
// battery — only while its screen is on: the weather when it is seen). No network: the joining gives up after
// HCLK_JOIN_MS (it searched a whole minute — the radio at full power) and the next try waits twice as long each time,
// 10 min … 4 h. The access point and channel that answered last are remembered: the next join goes straight to them
// (~1 s instead of 3–5 s of scanning every channel; halo_clock_join — the Load over Wi-Fi and the radio join so too).
// halo_clock_now() — sync now (the command ntp; a shade's Wi-Fi button).
// Команды: ntp — сверить сейчас (и сделать работу); wifi — как прошла последняя сверка; wifi scan — какие сети видит плата (по строке
// «wifi: net <уровень дБм> <0 — открытая, 1 — с паролем> <имя>», в конце «wifi: scan done <сколько>»; ими пользуется
// PopkaStudio: studio.py, список сетей в меню Functions).
#pragma once

#include <Halo.h>
#include <WiFi.h>
#include <esp_sntp.h>
#if __has_include("wifi_secrets.h")  // the shared network (if there is one); else — only the one passed to begin
#include "wifi_secrets.h"
#endif
#ifndef WIFI_SSID
#define WIFI_SSID ""
#define WIFI_PASSWORD ""
#endif

static volatile bool hclk_synced, hclk_scan_req;
// Последняя сверка: 0 — ещё не было, 1 — время есть, 2 — к сети не подключилась, 3 — подключилась, но время не пришло
static volatile uint8_t hclk_state;
static char hclk_tz[48] = "UTC0";
static const char *hclk_ssid = WIFI_SSID, *hclk_pass = WIFI_PASSWORD;
static TaskHandle_t hclk_handle;
static void (*hclk_online)();         // работа, пока Wi-Fi подключён (halo_clock_online)
static uint32_t hclk_every = 6 * 3600;  // как часто включать Wi-Fi, когда всё прошло (с)
// Who keeps Wi-Fi connected (bits): the P4's Video (video_net.h), the Radio (radio_net.h), the Load over Wi-Fi
// (ota.h), the Wi-Fi → Bluetooth bridge (bridge.h) — the clock leaves it connected, and one letting go leaves it to
// the others
enum : uint8_t { HCLK_HOLD_VIDEO = 1, HCLK_HOLD_RADIO = 2, HCLK_HOLD_OTA = 4, HCLK_HOLD_BRIDGE = 8, HCLK_HOLD_AGENT = 16 };
static volatile uint8_t hclk_holds;
static volatile bool hclk_busy;  // the clock's task has Wi-Fi on now (a sync or a scan): it turns it off itself
static volatile bool hclk_force;       // sync now (halo_clock_now): not by the schedule
static volatile int64_t hclk_due_us;   // the next scheduled sync (esp_timer, µs)
static bool (*hclk_may)();             // may a scheduled sync turn Wi-Fi on now (halo_clock_gate; none — always)
static uint8_t hclk_fails;             // syncs in a row without the network (the wait doubles)
static volatile uint16_t hclk_syncs, hclk_nonet;  // syncs done, of them without the network (energy.h counts them)
// The access point and channel that answered last (ARDUINO_EVENT_WIFI_STA_CONNECTED): the next join goes straight there
static uint8_t hclk_bssid[6];
static volatile uint8_t hclk_chan;
// A join refused (a router turns down the first one after a start now and then, and ESP-IDF tries no more: "no network"
// after 15 s, the weather 10 minutes later — the C6, 30 Nov 2026; the 1.75 G, 20 Dec): asked again. Not on the 2.06
static volatile uint32_t hclk_refused_ms;  // 0 — not
static volatile uint8_t hclk_refused_why;
#ifdef HALO_WIFI_KEEP
#define HCLK_JOIN_MS 60000  // (the P4: Wi-Fi through the C6 — its own pace; as before)
#else
#define HCLK_JOIN_MS 15000  // no network this long — give up (a scan and a join take 2–5 s)
#endif
#define HCLK_DIRECT_MS 4000  // the remembered access point silent this long — join as usual (it moved, or a mesh's other)

// Room for Wi-Fi: a Bluetooth controller sharing the board (the 4B's room receiver — receiver.h) steps aside first —
// Wi-Fi and Bluetooth together don't fit in the S3's internal memory. Whoever turns Wi-Fi on asks (hclk_room): the flag
// is seen by the owner's loop, which stops its controller; this waits for that, at most 1.5 s. None registered — at once
static volatile bool hclk_room_ask;
static bool (*hclk_room_busy)();  // the controller still on the air (receiver.h sets it)
static void hclk_room() {
  if (!hclk_room_busy) return;
  hclk_room_ask = true;
  for (int i = 0; i < 75 && hclk_room_busy(); i++) vTaskDelay(pdMS_TO_TICKS(20));
}

// Join the network: straight to the access point that answered last (direct), else as usual — every channel
static bool halo_clock_join(bool direct = true) {
#ifndef HALO_WIFI_KEEP
  if (direct && hclk_chan) {
    WiFi.begin(hclk_ssid, hclk_pass, hclk_chan, hclk_bssid);
    return true;
  }
#endif
  WiFi.begin(hclk_ssid, hclk_pass);
  return false;
}

static inline bool halo_clock_valid() {
  return time(nullptr) > 1735689600;  // 2025-01-01: раньше — время ещё не получено
}

static void hclk_on_sync(struct timeval *) {
  halo_time_set();
  hclk_synced = true;
}

static void hclk_status() {
  static const char *const name[4] = {"wait", "synced", "nonet", "noinet"};
  LOG("wifi: status %s %s\n", name[hclk_state & 3], hclk_ssid);
}

// Сети вокруг (только 2,4 ГГц — другие плата не видит): Wi-Fi на время поиска, 2–4 с
static void hclk_scan() {
  hclk_busy = true;
  halo_stay_awake(true);
  hclk_room();
  WiFi.mode(WIFI_STA);
  const int n = WiFi.scanNetworks();
  hclk_status();
  for (int i = 0; i < n; i++)
    if (WiFi.SSID(i).length())  // (скрытые сети — без имени)
      LOG("wifi: net %d %d %s\n", (int)WiFi.RSSI(i), WiFi.encryptionType(i) == WIFI_AUTH_OPEN ? 0 : 1, WiFi.SSID(i).c_str());
  WiFi.scanDelete();
#ifndef HALO_WIFI_KEEP
  if (!hclk_holds) WiFi.mode(WIFI_OFF);
#endif
  halo_stay_awake(false);
  hclk_busy = false;
  LOG("wifi: scan done %d\n", n < 0 ? 0 : n);
}

// The time from the network only every HCLK_NTP_S (29 Nov 2026, the watch's Always On: a sync every 15 minutes for the
// weather — the clock drifts seconds a day, and the 2.06 has a clock chip too): between them a sync only joins and does
// its work (the weather), the radio on a little shorter. A sync asked for (ntp, halo_clock_now) — the time too
#define HCLK_NTP_S (6 * 3600)
static int64_t hclk_ntp_us = -1;  // the last time the time came (esp_timer, µs; −1 — never)
// Подключиться и узнать время (не дольше минуты; просьба поискать сети прерывает попытку — она повторится)
static void hclk_sync(bool forced = false) {
  const bool ntp = forced || !halo_clock_valid() || hclk_ntp_us < 0 || esp_timer_get_time() - hclk_ntp_us > HCLK_NTP_S * 1000000ll;
  hclk_synced = false, hclk_busy = true;
  halo_stay_awake(true);  // пока Wi-Fi включён, плата не засыпает по-настоящему (halo_sleep): связь оборвалась бы
  LOG("clock: wifi on\n");
  hclk_room();
  WiFi.mode(WIFI_STA);
  bool direct = false;
  if (WiFi.status() != WL_CONNECTED)  // (begin on a connected station drops it first: a stream would stop)
    direct = halo_clock_join();
  // SNTP asked before the network is there gets no answer and asks again only 15 s later (lwIP's retry), Wi-Fi on all the
  // while: asked once joined (20 Dec 2026, the 1.75 G: 15–17 s a sync became 2–5). The 2.06 — as it was
#ifdef HALO_BOARD_AMOLED206
  const bool early = true;
#else
  const bool early = false;
#endif
  bool asked = !ntp;
  const auto ask = [&]() {
    asked = true;
    sntp_set_time_sync_notification_cb(hclk_on_sync);
    configTzTime(hclk_tz, "pool.ntp.org", "time.google.com");  // SNTP сам дождётся сети
  };
  if (early && !asked) ask();
  const uint32_t t0 = millis();
  hclk_refused_ms = 0;
  bool joined = false;
  while (!hclk_synced && !hclk_scan_req && millis() - t0 < 60000) {
    vTaskDelay(pdMS_TO_TICKS(ntp ? 250 : 50));
    joined |= WiFi.status() == WL_CONNECTED;
    if (joined && !ntp) break;  // (no time asked for: joined is all)
    if (joined && !asked) ask();
    if (joined) continue;
    if (direct && millis() - t0 > HCLK_DIRECT_MS) direct = false, halo_clock_join(false);  // (that access point: silent)
#if !defined(HALO_WIFI_KEEP) && !defined(HALO_BOARD_AMOLED206)
    const uint32_t ref = hclk_refused_ms;
    if (ref && (int32_t)(millis() - ref) > 1200) {
      LOG("clock: refused (reason %u), joining again\n", hclk_refused_why);
      hclk_refused_ms = 0, direct = false, halo_clock_join(false);
    }
#endif
    if (millis() - t0 > HCLK_JOIN_MS) break;  // no network here: the radio off, try later
  }
  const bool ok = ntp ? hclk_synced : joined;
  if (ntp && hclk_synced) hclk_ntp_us = esp_timer_get_time();
  if (hclk_online && !hclk_scan_req && WiFi.status() == WL_CONNECTED) hclk_online();  // (погода и т. п.)
  // Попытки подключения занимают ядро 0 — выключаем сразу, как только время есть (или сети нет минуту)
  if (ntp && asked) esp_sntp_stop();
#ifdef HALO_WIFI_KEEP
  if (!hclk_holds) WiFi.disconnect(false);  // (the board's port: its Wi-Fi driver can't be started twice — board.h)
#else
  if (!hclk_holds) WiFi.disconnect(true), WiFi.mode(WIFI_OFF);
#endif
  halo_stay_awake(false);
  hclk_busy = false;
  if (ok || !hclk_scan_req) hclk_state = ok ? 1 : joined ? 3 : 2, hclk_syncs++, hclk_nonet += !joined;
  LOG("clock: %s, wifi %s, %u ms, free internal %u KB\n",
      ok ? (ntp ? "time synced" : "joined (the time: not due)") : hclk_scan_req ? "stopped for a scan" : joined ? "no time" : "no network",
      hclk_holds ? "kept on (held)" : "off", (unsigned)(millis() - t0),
      (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024));
}

static void hclk_task(void *) {
  hclk_due_us = 0;  // at once
  for (;;) {
    if (hclk_scan_req) {  // (a scan is no reason to sync the time)
      hclk_scan();
      hclk_scan_req = false;
      continue;
    }
    const int64_t now = esp_timer_get_time();
    const bool due = now >= hclk_due_us;
    if (!hclk_force && !(due && (!hclk_may || hclk_may()))) {
      // Wait: until due, or a word (ntp, wifi scan, the sketch's poke after a sleep — the ticks stood while it slept).
      // Due but held back (halo_clock_gate) — until a poke. Not pdMS_TO_TICKS(6 h): ms × 1000 overflows 32 bits
      const int64_t left_s = due ? 3600 : min<int64_t>((hclk_due_us - now) / 1000000 + 1, 3600);
      ulTaskNotifyTake(pdTRUE, (TickType_t)left_s * configTICK_RATE_HZ);
      continue;
    }
    const bool forced = hclk_force;
    hclk_force = false;
    if (!*hclk_ssid) {  // (сети нет: только поиск)
      hclk_state = 2, hclk_due_us = now + 24 * 3600 * 1000000ll;
      continue;
    }
    hclk_sync(forced);
    if (hclk_scan_req) {  // (прервана поиском — сверить сразу после него)
      hclk_due_us = 0;
      continue;
    }
    uint32_t wait_s = hclk_every;
    if (hclk_state != 1) wait_s = min<uint32_t>(600u << hclk_fails, 4 * 3600), hclk_fails = min(hclk_fails + 1, 5);
    else hclk_fails = 0;
    hclk_due_us = esp_timer_get_time() + wait_s * 1000000ll;
  }
}

// The sketch: sync now (the command ntp, a button); look at the schedule now (it slept: the task's wait stood still);
// is a sync due; may a scheduled sync run now (from the clock's task — keep it quick)
static inline void halo_clock_now() {
  hclk_force = true;
  if (hclk_handle) xTaskNotifyGive(hclk_handle);
}
static inline void halo_clock_poke() {
  if (hclk_handle) xTaskNotifyGive(hclk_handle);
}
static inline bool halo_clock_due() {
  return esp_timer_get_time() >= hclk_due_us;
}
static inline void halo_clock_gate(bool (*may)()) {
  hclk_may = may;
}

// Работа на время Wi-Fi и как часто (с): до halo_clock_begin
static inline void halo_clock_online(void (*fn)(), uint32_t every_s) {
  hclk_online = fn, hclk_every = every_s;
}

static inline void halo_clock_begin(const char *tz, const char *ssid = WIFI_SSID, const char *pass = WIFI_PASSWORD) {
  strlcpy(hclk_tz, tz ? tz : "UTC0", sizeof(hclk_tz));
  setenv("TZ", hclk_tz, 1);
  tzset();
  hclk_ssid = ssid ? ssid : "", hclk_pass = pass ? pass : "";
  if (!strlen(hclk_ssid)) LOG("clock: wifi not configured (no network given)\n");
  xTaskCreatePinnedToCore(hclk_task, "clock", hclk_online ? 8192 : 6144, nullptr, 1, &hclk_handle, 0);  // (запрос — глубже)
  halo_command("ntp", [](const char *) { halo_clock_now(); });  // сверить время сейчас
  WiFi.onEvent([](arduino_event_id_t, arduino_event_info_t info) {  // (where it joined: the next join goes straight there)
    memcpy(hclk_bssid, info.wifi_sta_connected.bssid, 6);
    hclk_chan = info.wifi_sta_connected.channel;
    hclk_refused_ms = 0;
  }, ARDUINO_EVENT_WIFI_STA_CONNECTED);
#if !defined(HALO_WIFI_KEEP) && !defined(HALO_BOARD_AMOLED206)
  WiFi.onEvent([](arduino_event_id_t, arduino_event_info_t info) {
    if (info.wifi_sta_disconnected.reason == WIFI_REASON_ASSOC_LEAVE) return;  // (our own: a new begin drops the old one)
    hclk_refused_why = info.wifi_sta_disconnected.reason, hclk_refused_ms = millis() | 1;
  }, ARDUINO_EVENT_WIFI_STA_DISCONNECTED);
#endif
  halo_command("wifi", [](const char *a) {
    if (strncmp(a, "scan", 4)) return hclk_status();
    hclk_scan_req = true;
    xTaskNotifyGive(hclk_handle);
  });
}
