// Updater — Update mode of the 2.06 (docs/updater.md). A small program of its own in the flash's second app slot
// (app1): PopkaWatch lives in app0 without Wi-Fi (its memory goes to the phone's visits), so a firmware over the air
// can't come to it. The watch restarts into this one instead (Settings / the panel's Studio, BOOT held, the command
// update — firmware/PopkaWatch/updmode.h), joins Wi-Fi and waits for the studio:
//   UDP 3233 — "POPKA?": the hello line, " ota=1 mac=… mode=update watch=ok|failed|none" (studio.py: WifiWatch);
//   TCP 3232 — "POPKA-OTA 1 <nonce>", the studio's key proven as ota.h's (sha256 of "<key>:<nonce>"), "LOAD <bytes>
//              <md5> <proof>": "GO", the bytes into app0, "OK" or "FAIL <why>" — then the watch restarts into it.
// It never writes itself: a failed Load, a cut power, a new firmware that doesn't start — the watch comes back here.
// The new PopkaWatch boots "pending": it is kept only once it has run a minute and been touched (updmode.h); a crash
// before that and the bootloader (CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE) goes back to the other slot — this one, which
// then says "The new firmware didn't start". Back to watch (the button, the command back) — app0 as it is, if it is
// whole. Built and installed by studio.py (updater_build / updater_install: the key and the network in upd_config.h).
#include <Halo.h>
#include <WiFi.h>
#include <WiFiUdp.h>
#include <Update.h>
#include <esp_mac.h>
#include <esp_ota_ops.h>
#include <psa/crypto.h>
#include <Preferences.h>
#if __has_include("wifi_secrets.h")  // (a public copy has no shared network: the studio's pick in upd_config.h)
#include "wifi_secrets.h"
#endif
#if __has_include("upd_config.h")
#include "upd_config.h"  // studio.py: UPD_KEY (this studio's key, studio/secrets/ota_key), UPD_SSID / UPD_PASS (its network)
#endif
#include "updater_version.h"
#include "src/halo_assets.h"

#ifndef UPD_WAY
#define UPD_WAY "-"  // (the way up it was built for: studio.py compares it with the project's)
#endif
#ifndef UPD_SSID
#ifdef WIFI_SSID
#define UPD_SSID WIFI_SSID
#define UPD_PASS WIFI_PASSWORD
#else
#define UPD_SSID ""
#define UPD_PASS ""
#endif
#endif

#define UPD_PORT 3232         // TCP: a firmware from the studio (as ota.h)
#define UPD_HELLO 3233        // UDP: who is here
#define UPD_CHUNK 4096
#define UPD_IDLE_MS (10 * 60 * 1000)  // the studio silent this long and the watch's firmware whole: back to it
#define UPD_DIM_MS 30000              // no touch this long: the screen dims
#define UPD_LOW 15                    // on a battery below this % no Load (a cut in the middle is safe, but long)
#define CX (HALO_W / 2.0f)
#define CY (HALO_H / 2.0f)

// The mark PopkaWatch looks for in app1 (updmode.h: um_mark): right after the image's esp_app_desc_t — the linker puts
// .rodata_custom_desc there (sections.ld), at the image's byte 0x120
struct UpdMark {
  char tag[16];  // "POPKA-UPDATER"
  uint32_t version;
  char board[16];
  char way[16];
};
__attribute__((used, section(".rodata_custom_desc"))) const UpdMark upd_mark = {"POPKA-UPDATER", UPDATER_VERSION, "amoled206", UPD_WAY};

enum { U_JOINING, U_WAITING, U_GETTING, U_RESTART, U_BACK };
static volatile uint8_t u_state = U_JOINING;
static volatile int u_pct;
static volatile uint32_t u_heard_ms, u_touch_ms;
static volatile bool u_back_req;
static char u_ip[20] = "", u_note[64] = "", u_sub[64] = "", u_pct_s[8] = "0%";
static const esp_partition_t *u_app0;
static bool u_watch_ok, u_watch_failed, u_watch_whole;  // app0: may be started; the last one there didn't start; its image reads

static void u_hex(const uint8_t *b, int n, char *out) {
  for (int i = 0; i < n; i++) sprintf(out + 2 * i, "%02x", b[i]);
}

// What app0 holds: whole (its description reads) and not given up by the bootloader (aborted: it didn't start)
static void u_look_at_watch() {
  u_app0 = esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_OTA_0, nullptr);
  esp_app_desc_t d;
  esp_ota_img_states_t st;
  const bool present = u_app0 && esp_ota_get_partition_description(u_app0, &d) == ESP_OK;
  u_watch_failed = u_app0 && esp_ota_get_state_partition(u_app0, &st) == ESP_OK && (st == ESP_OTA_IMG_ABORTED || st == ESP_OTA_IMG_INVALID);
  u_watch_whole = present, u_watch_ok = present && !u_watch_failed;
  if (u_watch_failed) snprintf(u_note, sizeof u_note, "The new firmware didn't start");
  else if (!present) snprintf(u_note, sizeof u_note, "No watch firmware");
}

// To PopkaWatch as it is (only when its image is whole). One that "didn't start" (12 Dec 2026, the user: the Power
// menu's Restart in its first minute rolled a good firmware back) is tried again — on trial, as a new one: the bootloader
// takes the boot partition set again as new (rollback), so if it really doesn't start the watch comes back here
static void u_back() {
  if (!u_watch_whole || esp_ota_set_boot_partition(u_app0) != ESP_OK) {
    LOG("updater: the watch's firmware can't be started — staying\n");
    return;
  }
  if (!u_watch_failed) {  // (the same firmware, not a new one: updmode.h keeps it at once instead of a trial — NVS "updmode" "back")
    Preferences p;
    if (p.begin("updmode", false)) p.putBool("back", true), p.end();
  }
  LOG("updater: back to the watch%s\n", u_watch_failed ? " — on trial again" : "");
  u_state = U_BACK;
  vTaskDelay(pdMS_TO_TICKS(700));
  esp_restart();
}

// A connection from the studio: the key's proof, then the firmware into app0
static void u_receive(WiFiClient &c) {
  uint8_t r[16];
  esp_fill_random(r, sizeof r);
  char nonce[33], want[65], line[200];
  u_hex(r, sizeof r, nonce);
#ifdef UPD_KEY
  {
    char in[sizeof(UPD_KEY) + 40];
    snprintf(in, sizeof in, "%s:%s", UPD_KEY, nonce);
    uint8_t h[32];
    size_t hn = 0;
    if (psa_hash_compute(PSA_ALG_SHA_256, (const uint8_t *)in, strlen(in), h, sizeof h, &hn) != PSA_SUCCESS || hn != sizeof h)
      return;  // (nothing to check a proof against: nobody gets in)
    u_hex(h, 32, want);
  }
#else
  strcpy(want, "-");  // (no key built in: no studio may load it)
#endif
  c.setTimeout(8000);  // (ms: the studio's line after the nonce)
  c.printf("POPKA-OTA 1 %s\n", nonce);
  const int n = c.readBytesUntil('\n', line, sizeof line - 1);
  line[n > 0 ? n : 0] = 0;
  unsigned long size = 0;
  char md5[40] = "", proof[80] = "";
  if (sscanf(line, "LOAD %lu %39s %79s", &size, md5, proof) != 3 || strcmp(proof, want)) {
    c.print("NO key\n");
    LOG("updater: refused (%s)\n", n > 0 ? "a wrong key" : "nothing said");
    return;
  }
  const HaloBattery b = halo_battery();
  if (b.ok && !b.usb && b.percent >= 0 && b.percent < UPD_LOW) {
    c.printf("NO battery %d%%\n", b.percent);
    return;
  }
  if (!u_app0 || size < 0x200 || size > u_app0->size) {
    c.printf("NO size %u\n", u_app0 ? (unsigned)u_app0->size : 0);
    return;
  }
  if (!Update.begin(size, U_FLASH) || !Update.setMD5(md5)) {  // (the next slot from app1: app0)
    c.printf("NO %s\n", Update.errorString());
    return;
  }
  LOG("updater: %lu bytes into app0\n", size);
  u_pct = 0, u_state = U_GETTING, u_watch_ok = false, u_note[0] = 0;
  WiFi.setSleep(false);
  c.print("GO\n");
  uint8_t *buf = (uint8_t *)heap_caps_malloc(UPD_CHUNK, MALLOC_CAP_SPIRAM);
  size_t got = 0;
  uint32_t last = millis();
  const char *why = nullptr;
  while (buf && got < size && millis() - last < 8000) {
    const int k = c.read(buf, min((size_t)UPD_CHUNK, (size_t)(size - got)));
    if (k <= 0) {
      if (!c.connected() && !c.available()) break;
      vTaskDelay(1);
      continue;
    }
    // (never the updater into app0: the mark at 0x120 of the image — then the watch would have no firmware of its own)
    if (got <= 0x120 && got + k >= 0x120 + 14 && !memcmp(buf + (0x120 - got), "POPKA-UPDATER", 14)) {
      why = "that is the updater";
      break;
    }
    if (Update.write(buf, k) != (size_t)k) break;
    if ((got ^ (got + k)) >> 16) vTaskDelay(1);  // (a moment for core 0's idle task every 64 KB: the task watchdog)
    got += k, last = millis();
    u_pct = (int)(got * 100 / size);
  }
  heap_caps_free(buf);
  if (why || got < size || !Update.end()) {  // (Update.end checks the MD5 and the image; only then the boot slot)
    if (!why) why = got < size ? "the bytes stopped" : Update.errorString();
    c.printf("FAIL %s\n", why);
    LOG("updater: failed at %u of %lu bytes: %s\n", (unsigned)got, size, why);
    Update.abort();
    WiFi.setSleep(true);
    u_look_at_watch();  // (app0 is half written now: no way back but a new Load)
    snprintf(u_note, sizeof u_note, "Load failed: %s", why);
    u_state = U_WAITING;
    return;
  }
  c.print("OK\n");
  c.flush();
  LOG("updater: done — restarting into the new firmware\n");
  u_state = U_RESTART;
  vTaskDelay(pdMS_TO_TICKS(900));
  c.stop();
  esp_restart();
}

static void u_net_task(void *) {
  WiFiUDP udp;
  WiFiServer server(UPD_PORT);
  bool up = false;
  uint32_t asked = 0;
  char mac[18];
  {
    uint8_t m[6];
    esp_read_mac(m, ESP_MAC_WIFI_STA);
    snprintf(mac, sizeof mac, "%02X:%02X:%02X:%02X:%02X:%02X", m[0], m[1], m[2], m[3], m[4], m[5]);
  }
  WiFi.mode(WIFI_STA);
  for (;;) {
    vTaskDelay(pdMS_TO_TICKS(up ? 20 : 200));
    if (WiFi.status() != WL_CONNECTED) {
      if (up) server.end(), udp.stop(), up = false, u_ip[0] = 0;
      if (u_state == U_WAITING) u_state = U_JOINING;
      if (!asked || millis() - asked > 15000) {
        if (!*UPD_SSID) {
          snprintf(u_note, sizeof u_note, "No Wi-Fi network in the studio");
        } else {
          WiFi.disconnect();
          WiFi.begin(UPD_SSID, UPD_PASS);
        }
        asked = millis();
      }
      continue;
    }
    if (!up) {
      server.begin(), udp.begin(UPD_HELLO), up = true;
      snprintf(u_ip, sizeof u_ip, "%s", WiFi.localIP().toString().c_str());
      if (u_state == U_JOINING) u_state = U_WAITING;
      LOG("updater: listening at %s\n", u_ip);
    }
    if (udp.parsePacket() > 0) {
      char q[16] = {};
      udp.read(q, sizeof q - 1);
      if (!strncmp(q, "POPKA?", 6)) {
        u_heard_ms = millis();
        udp.beginPacket(udp.remoteIP(), udp.remotePort());
        udp.printf("POPKA 1 board=%s fw=updater-%d project=- rev=0 loaded=- live=0 ota=1 mac=%s mode=update watch=%s\n",
                   upd_mark.board, UPDATER_VERSION, mac, u_watch_ok ? "ok" : u_watch_failed ? "failed" : "none");
        udp.endPacket();
      }
    }
    WiFiClient c = server.accept();
    if (c) {
      u_heard_ms = millis();
      u_receive(c);
      c.stop();
    }
  }
}

// ---------- the screen ----------
static HaloItem i_title, i_main, i_sub, i_note, i_num, i_track, i_fill, i_btn, i_btn_t, i_dot[3];
static const float BTN_W = 260, BTN_H = 72;
static const float BTN_Y = HALO_H - 70;
static uint8_t u_bright = 140;

static void update(float) {
  halo_finger_update();
  const uint32_t now = millis();
  if (halo_finger.down || halo_finger.pressed) u_touch_ms = now;
  halo_brightness(now - u_touch_ms > UPD_DIM_MS && u_state < U_GETTING ? 24 : u_bright);
  const uint8_t st = u_state;
  const bool can_back = u_watch_whole && st <= U_WAITING;  // (one that didn't start: Try again — by hand only)
  if (can_back && halo_finger.tap && fabsf(halo_finger.x - CX) < BTN_W / 2 + 10 && fabsf(halo_finger.y - BTN_Y) < BTN_H / 2 + 10)
    u_back_req = true;
  if (can_back && u_watch_ok && u_heard_ms && now - u_heard_ms > UPD_IDLE_MS && now - u_touch_ms > UPD_IDLE_MS) u_back_req = true;
  if (!u_heard_ms && can_back && u_watch_ok && now > UPD_IDLE_MS && now - u_touch_ms > UPD_IDLE_MS) u_back_req = true;

  const HaloBattery b = halo_battery();
  char bat[16] = "";
  if (b.ok && b.percent >= 0) snprintf(bat, sizeof bat, "  ·  %d%%", b.percent);
  if (st == U_JOINING) snprintf(u_sub, sizeof u_sub, "Joining Wi-Fi%s", bat);
  else snprintf(u_sub, sizeof u_sub, "Wi-Fi  %s%s", u_ip, bat);

  i_title.kind = HI_TEXT, i_title.font = &t28, i_title.text = "Update mode", i_title.color = 0x9A9A9F;
  i_title.x = CX, i_title.y = 56, i_title.on_black = true, i_title.on = &halo_black;
  i_title.alpha = st == U_RESTART || st == U_BACK ? 0 : 1;

  i_main.kind = HI_TEXT, i_main.font = &t40, i_main.on_black = true, i_main.on = &halo_black, i_main.x = CX;
  i_main.text = st == U_JOINING ? "Joining Wi-Fi" : st == U_WAITING ? "Waiting for the studio" : st == U_RESTART ? "Restarting"
              : st == U_BACK ? "Back to the watch" : "Updating";
  i_main.y = st == U_GETTING ? CY - 96 : st >= U_RESTART ? CY - 18 : CY - 40;
  i_main.color = st == U_GETTING ? 0x9A9A9F : 0xFFF8EE;
  i_main.font = st == U_GETTING ? &t28 : &t40;

  i_sub.kind = HI_TEXT, i_sub.font = &t24, i_sub.text = u_sub, i_sub.color = 0x9A9A9F, i_sub.x = CX, i_sub.y = CY + 12;
  i_sub.on_black = true, i_sub.on = &halo_black, i_sub.alpha = st <= U_WAITING ? 1 : 0;

  i_note.kind = HI_TEXT, i_note.font = &t24, i_note.text = u_note, i_note.color = 0xF2B8B5, i_note.x = CX, i_note.y = CY + 52;
  i_note.on_black = true, i_note.on = &halo_black, i_note.alpha = st <= U_WAITING && u_note[0] ? 1 : 0;

  snprintf(u_pct_s, sizeof u_pct_s, "%d%%", (int)u_pct);
  i_num.kind = HI_TEXT, i_num.font = &n128, i_num.text = u_pct_s, i_num.x = CX, i_num.y = CY - 8;
  i_num.on_black = true, i_num.on = &halo_black, i_num.alpha = st == U_GETTING ? 1 : 0;
  i_track.kind = i_fill.kind = HI_RRECT, i_track.h = i_fill.h = 10, i_track.r = i_fill.r = 5;
  i_track.w = 260, i_track.x = CX, i_track.y = i_fill.y = CY + 77, i_track.color = 0x232428;
  const float w = fmaxf(10, 260 * u_pct * 0.01f);
  i_fill.w = w, i_fill.x = CX - 130 + w * 0.5f, i_fill.color = 0xA8C7FA;
  i_track.alpha = i_fill.alpha = st == U_GETTING ? 1 : 0, i_track.on_black = i_fill.on_black = true;

  i_btn.kind = HI_RRECT, i_btn.w = BTN_W, i_btn.h = BTN_H, i_btn.r = BTN_H / 2, i_btn.x = CX, i_btn.y = BTN_Y;
  i_btn.color = 0x222832, i_btn.on_black = true, i_btn.alpha = can_back ? 1 : 0;
  i_btn_t.kind = HI_TEXT, i_btn_t.font = &t28, i_btn_t.text = u_watch_failed ? "Try again" : "Back to watch", i_btn_t.x = CX, i_btn_t.y = BTN_Y;
  i_btn_t.on = &i_btn, i_btn_t.alpha = can_back ? 1 : 0;

  for (int i = 0; i < 3; i++) {
    HaloItem &d = i_dot[i];
    d.kind = HI_CIRCLE, d.r = 6, d.x = CX - 22 + 22 * i, d.y = CY + 30, d.on_black = true;
    d.color = i == 1 ? 0xA8C7FA : 0x3A3B40, d.alpha = st >= U_RESTART ? 1 : 0;
  }
  halo_item_commit(i_title), halo_item_commit(i_main), halo_item_commit(i_sub), halo_item_commit(i_note);
  halo_item_commit(i_num), halo_item_commit(i_track), halo_item_commit(i_fill), halo_item_commit(i_btn), halo_item_commit(i_btn_t);
  for (auto &d : i_dot) halo_item_commit(d);
}

static void draw() {
  halo_item_draw(i_title), halo_item_draw(i_main), halo_item_draw(i_sub), halo_item_draw(i_note);
  halo_item_draw(i_num), halo_item_draw(i_track), halo_item_draw(i_fill), halo_item_draw(i_btn), halo_item_draw(i_btn_t);
  for (auto &d : i_dot) halo_item_draw(d);
}

void setup() {
  u_look_at_watch();
  HaloConfig cfg;
  cfg.name = "Updater";
  cfg.brightness = u_bright;
  cfg.buffers = 2;  // (Wi-Fi needs its internal memory)
  halo_command("back", [](const char *) { u_back_req = true; });
  halo_command("upd", [](const char *) {
    const esp_partition_t *run = esp_ota_get_running_partition();
    LOG("upd: %s v=%u way=%s on %s; the watch's firmware %s; wifi %s %s; internal %u KB free\n", upd_mark.tag, (unsigned)upd_mark.version, upd_mark.way,
        run ? run->label : "?", u_watch_ok ? "whole" : u_watch_failed ? "didn't start" : "missing", WiFi.status() == WL_CONNECTED ? "joined" : "not joined",
        u_ip, (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024));
  });
  halo_begin(update, draw, cfg);
  u_touch_ms = millis();
  LOG("updater: %s v%u — the watch's firmware %s\n", upd_mark.tag, (unsigned)upd_mark.version,
      u_watch_ok ? "whole" : u_watch_failed ? "didn't start" : "missing");
  xTaskCreatePinnedToCore(u_net_task, "upd", 6144, nullptr, 3, nullptr, 0);
  Serial.println("setup done");
}

void loop() {
  halo_loop();
  if (u_back_req) u_back_req = false, u_back();
}
