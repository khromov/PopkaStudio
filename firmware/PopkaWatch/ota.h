// ota.h — Load over Wi-Fi (FN_OTA: a project with Wi-Fi on a board whose passport says "ota" — studio.py; the
// editor's choice, web/mockups/ota206.html: 1A, 3A, 4B, 5A). While the watch is awake it keeps Wi-Fi on and listens:
//   UDP 3233 — "POPKA?" from the studio: this firmware's hello line back (hello.h) with " ota=1 mac=…" — who is on
//              the network, for the studio's board list (studio.py: WifiWatch);
//   TCP 3232 — the watch says "POPKA-OTA 2 <nonce>" (2: it takes Live too; 1 — before 26 Nov 2026, a Load only), the
//              studio proves its key — proof is sha256 of "<key>:<nonce>" (the key: studio/secrets/ota_key, written into
//              config.h at a Load as FN_OTA_KEY — only this studio may load the watch or change it live):
//              "LOAD <bytes> <md5> <proof>" — a new firmware: "GO", the bytes, then "OK" or "FAIL <why>";
//              "LIVE <proof>" — the editor's Live without a cable (studio.py LiveLink): the watch answers its map
//              ("LIVE 1 <shape> <map>", as live.h's "live ?") and holds the connection; on it only Live's own lines go —
//              "live …" (live.h), "qs …" (shade_watch.h), "live ?" and "ping" (-> "pong": the studio's every 2 s; silent
//              10 s — gone). The watch going to sleep (Wi-Fi off) says "SLEEP" and closes it. One at a time: a new one
//              takes its place. While it is held the modem doesn't doze (a change shows at once, not at the next beacon).
// The new firmware goes into the other app slot while this one runs (Update: the flash's app0 / app1); the watch shows
// "Updating", the percent and a bar over everything (4B), then "Restarting" and restarts into it. The new one must
// prove itself: verifyRollbackLater — it is marked good only after OTA_PROVE_S up; a crash before that, and the loader
// goes back to the old one (the core's bootloader has CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE). A Load over USB writes
// otadata anew (boot_app0.bin): app0 boots again.
// When it listens (26 Nov 2026 — the battery went fast: every glance at the watch joined Wi-Fi, ~1.5 s at full radio
// and frames lost, then the radio kept on while the screen was): on USB power — always, asleep too (plugged in, the board
// never truly sleeps anyway — Halo pretends — so Wi-Fi costs nothing there; the user's wish: "to reach it even when it
// sleeps"); on a battery — only in Studio (the shade's Studio button, the command studio on): Wi-Fi on and listening,
// Always On too (the board then only pretends to sleep — it costs, so Studio goes off by itself OTA_STUDIO_QUIET after
// the studio's last word, or at OTA_STUDIO_LOW % of the battery). Not listening — the studio waits for the watch (3A).
// The firmware coming wakes the screen for "Updating" (power.h). Commands: ota — the state; ota off|on — stop or go on
// listening (Wi-Fi off / on); ota show N|restart|off — the screen alone (debug); studio on|off.
#pragma once
#ifndef LIVE_MAP  // (a layers.h made before Live: live.h — Live over Wi-Fi answers with it too)
#define LIVE_SHAPE "0"
#define LIVE_MAP ""
#endif

enum { OTA_NONE, OTA_GETTING, OTA_RESTART };
static volatile bool ota_awake;     // power.h, every frame: the watch is awake — Wi-Fi on, listening
static volatile uint8_t ota_state;  // a new firmware coming: the screen over everything, the watch stays awake
static volatile uint32_t ota_asked_ms;  // the studio is about to send (its "POPKA? load", its connection): awake a while
static volatile bool ota_studio;        // Studio on the watch (the shade's button, the command studio): listening on battery
static volatile uint32_t ota_heard_ms;  // the studio's last word (its POPKA?, a connection, a Live line) — or Studio's start
#define OTA_STUDIO_QUIET (15 * 60 * 1000)  // Studio: the studio silent this long — off by itself
#define OTA_STUDIO_LOW 10                  // … or the battery down to this % (on battery)

// The studio is about to send (15 s from its word): the watch stays awake for it — power.h counts it as activity
static inline bool ota_wanted() {
  return ota_asked_ms && millis() - ota_asked_ms < 15000;
}

#if FN_OTA && FN_WIFI && !defined(__EMSCRIPTEN__)
#include <Update.h>
#include <WiFiUdp.h>
#include <esp_mac.h>
#include <esp_ota_ops.h>
#include <psa/crypto.h>

#define OTA_PORT 3232     // TCP: a new firmware from the studio
#define OTA_HELLO 3233    // UDP: who is here
#define OTA_PROVE_S 10    // a new firmware is good once it has been up this long
#define OTA_CHUNK 4096
#define OTA_BAR_W 260     // the bar under the percent (4B)
#define OTA_LIVE_QUIET 10000  // Live over Wi-Fi: not a line (its pings: every 2 s) this long — the studio is gone

static void live_cmd(const char *a);  // (live.h: included after this file)
static volatile bool ota_live_on;     // Live over Wi-Fi held (the command ota says it)
static char ota_ll[224];              // its line coming (a qs line: up to 200 with its sum)
static int ota_ll_n;

static volatile int ota_pct;
static volatile bool ota_off;  // (the command ota off)
static char ota_pct_s[8] = "0%";
static HaloItem ota_bg, ota_label, ota_num, ota_track, ota_fill, ota_dot[3];
static float ota_mid_label, ota_mid_restart, ota_mid_num;

// The new firmware boots "pending": the core marks it good at once unless the sketch says later — here, after
// OTA_PROVE_S up (ota_task)
extern "C" bool verifyRollbackLater() {
  return true;
}

static void ota_hex(const uint8_t *b, int n, char *out) {
  for (int i = 0; i < n; i++) sprintf(out + 2 * i, "%02x", b[i]);
}

// A connection from the studio: the key's proof, then a firmware (LOAD — the screen shows how far) or Live (LIVE: true —
// the caller holds c)
static bool ota_receive(WiFiClient &c) {
  uint8_t r[16];
  esp_fill_random(r, sizeof r);
  char nonce[33], want[65], line[200];
  ota_hex(r, sizeof r, nonce);
  {
    char proof_in[sizeof(FN_OTA_KEY) + 40];
    snprintf(proof_in, sizeof proof_in, "%s:%s", FN_OTA_KEY, nonce);
    uint8_t h[32];
    size_t hn = 0;
    if (psa_hash_compute(PSA_ALG_SHA_256, (const uint8_t *)proof_in, strlen(proof_in), h, sizeof h, &hn) != PSA_SUCCESS || hn != sizeof h)
      return LOG("ota: no SHA-256\n"), false;  // (nothing to check a proof against: nobody gets in)
    ota_hex(h, 32, want);
  }
  c.printf("POPKA-OTA 2 %s\n", nonce);
  const int n = c.readBytesUntil('\n', line, sizeof line - 1);
  line[n > 0 ? n : 0] = 0;
  unsigned long size = 0;
  char md5[40] = "", proof[80] = "";
  if (sscanf(line, "LIVE %79s", proof) == 1 && !strcmp(proof, want)) {
    c.printf("LIVE 1 %s %s\n", LIVE_SHAPE, LIVE_MAP);
    LOG("live: the studio over Wi-Fi (%s)\n", c.remoteIP().toString().c_str());
    return true;
  }
  if (sscanf(line, "LOAD %lu %39s %79s", &size, md5, proof) != 3 || strcmp(proof, want)) {
    c.print("NO key\n");
    LOG("ota: refused (%s)\n", n > 0 ? "a wrong key" : "nothing said");
    return false;
  }
  const esp_partition_t *next = esp_ota_get_next_update_partition(nullptr);
  if (!next || size == 0 || size > next->size) {
    c.printf("NO size %u\n", next ? (unsigned)next->size : 0);
    return false;
  }
  if (!Update.begin(size, U_FLASH) || !Update.setMD5(md5)) {
    c.printf("NO %s\n", Update.errorString());
    return false;
  }
  LOG("ota: %lu bytes into %s\n", size, next->label);
  ota_pct = 0, ota_state = OTA_GETTING;
  halo_touch_on(false);  // (the interface under "Updating" takes no touches: flash writes make a held finger flicker)
  WiFi.setSleep(false);  // (no modem sleep while the bytes come: steadier and quicker)
  c.print("GO\n");
  // (in PSRAM: internal memory is tight with Wi-Fi kept on — Update copies into its own buffer before a flash write)
  uint8_t *buf = (uint8_t *)heap_caps_malloc(OTA_CHUNK, MALLOC_CAP_SPIRAM);
  size_t got = 0;
  uint32_t last = millis();
  while (buf && got < size && millis() - last < 8000) {
    const int k = c.read(buf, min((size_t)OTA_CHUNK, (size_t)(size - got)));
    if (k <= 0) {
      if (!c.connected() && !c.available()) break;
      vTaskDelay(1);
      continue;
    }
    if (Update.write(buf, k) != (size_t)k) break;
    if ((got ^ (got + k)) >> 16) vTaskDelay(1);  // (every 64 KB a moment for core 0's idle task: the task watchdog)
    got += k, last = millis();
    ota_pct = (int)(got * 100 / size);
  }
  heap_caps_free(buf);
  if (got < size || !Update.end()) {
    const char *why = got < size ? "the bytes stopped" : Update.errorString();
    c.printf("FAIL %s\n", why);
    LOG("ota: failed at %u of %lu bytes: %s\n", (unsigned)got, size, why);
    Update.abort();
    ota_state = OTA_NONE;
    halo_touch_on(true);
    WiFi.setSleep(true);
    return false;
  }
  c.print("OK\n");
  c.flush();
  LOG("ota: done — restarting into %s\n", next->label);
  ota_state = OTA_RESTART;
  vTaskDelay(pdMS_TO_TICKS(900));  // ("Restarting" on the screen; the studio has read its OK)
  c.stop();
  ESP.restart();
  return false;
}

// Live's connection let go: the reason to the studio (it may still hear it), the modem may doze again
// (held: ota_live_on — the client's bool is connected(), and that stays true after the studio's FIN: recv's 0)
static void ota_live_drop(WiFiClient &live, const char *why) {
  if (!ota_live_on) return;
  if (why) live.printf("%s\n", why);
  live.stop();
  WiFi.setSleep(true);
  ota_live_on = false;
  LOG("live: over Wi-Fi — %s\n", why ? "the watch is going to sleep" : "the studio let go");
}

// Live over Wi-Fi: one line from the held connection — only Live's own (nothing else of the board's commands)
static void ota_live_line(WiFiClient &c, char *l) {
  if (!strcmp(l, "ping")) {
    c.print("pong\n");
  } else if (!strcmp(l, "bye")) {  // (Live off in the studio: let go now, not after OTA_LIVE_QUIET)
    ota_live_drop(c, nullptr);
  } else if (!strncmp(l, "live ", 5)) {
    const char *a = l + 5 + strspn(l + 5, " ");
    if (*a == '?') c.printf("LIVE 1 %s %s\n", LIVE_SHAPE, LIVE_MAP);
    else live_cmd(a);
  }
#if HAS_SHADE && (defined(HALO_WATCH) || defined(HALO_WATCH_WIDE))
  else if (!strncmp(l, "qs ", 3)) {
    qs_line(l + 3);  // (the whole panel: its lines, the last one — it is taken; shade_watch.h)
  }
#endif
}

// The held Live connection, every pass: its lines as they come (none waits for a frame: live.h and qs take them)
static void ota_live_poll(WiFiClient &live, uint32_t &heard) {
  if (!ota_live_on) return;
  if (!live.connected()) return ota_live_drop(live, nullptr);  // (a reset, a broken pipe; a quiet FIN — by the time)
  // (a whole panel at most a pass: the rest the next one; bye — let go in the middle)
  for (int k = 0; k < 4096 && ota_live_on && live.available(); k++) {
    const int ch = live.read();
    if (ch < 0) break;
    heard = ota_heard_ms = millis();
    if (ch == '\r') continue;
    if (ch != '\n') {
      if (ota_ll_n < (int)sizeof ota_ll - 1) ota_ll[ota_ll_n++] = (char)ch;
      continue;
    }
    ota_ll[ota_ll_n] = 0, ota_ll_n = 0;
    ota_live_line(live, ota_ll);
  }
  if (millis() - heard > OTA_LIVE_QUIET) ota_live_drop(live, nullptr);
}

static void ota_task(void *) {
  WiFiUDP udp;
  WiFiServer server(OTA_PORT);
  WiFiClient live;  // (the studio's Live over Wi-Fi, while it is on)
  bool held = false, up = false, proved = false;
  uint32_t asked = 0, live_heard = 0;
  char mac[18];
  {
    uint8_t m[6];
    esp_read_mac(m, ESP_MAC_WIFI_STA);
    snprintf(mac, sizeof mac, "%02X:%02X:%02X:%02X:%02X:%02X", m[0], m[1], m[2], m[3], m[4], m[5]);
  }
  for (;;) {
    vTaskDelay(pdMS_TO_TICKS(up ? 20 : 200));
    if (!proved && millis() > OTA_PROVE_S * 1000) {  // (up long enough: this firmware is good)
      proved = true;
      esp_ota_img_states_t st;
      if (esp_ota_get_state_partition(esp_ota_get_running_partition(), &st) == ESP_OK && st == ESP_OTA_IMG_PENDING_VERIFY)
        esp_ota_mark_app_valid_cancel_rollback(), LOG("ota: the new firmware is good — kept\n");
    }
    const HaloBattery bat = halo_battery();
    const bool plugged = !bat.ok || bat.usb;  // (on USB power: listening asleep too; not read yet — as on USB)
    if (ota_studio && !plugged && ota_state == OTA_NONE) {  // (Studio on battery: off by itself when the studio is gone)
      const bool quiet = millis() - ota_heard_ms > OTA_STUDIO_QUIET, low = bat.percent >= 0 && bat.percent <= OTA_STUDIO_LOW;
      if (quiet || low) ota_studio = false, LOG("studio: off (%s)\n", low ? "the battery is low" : "no word from the studio");
    }
    const bool want = ((ota_studio || plugged) && !ota_off) || ota_state != OTA_NONE || ota_wanted();
    if (!want) {
      if (held) {
        ota_live_drop(live, "SLEEP");  // (Wi-Fi goes off: the studio's Live waits for the watch to wake)
        if (up) server.end(), udp.stop(), up = false;
        hclk_holds &= ~HCLK_HOLD_OTA;
        if (!hclk_busy && !hclk_holds) WiFi.disconnect(true), WiFi.mode(WIFI_OFF);
        halo_stay_awake(false);
        held = false;
        LOG("ota: asleep — wifi off\n");
      }
      continue;
    }
    if (!held) held = true, asked = 0, hclk_holds |= HCLK_HOLD_OTA, halo_stay_awake(true);
    if (WiFi.status() != WL_CONNECTED) {
      if (ota_live_on) live.stop(), WiFi.setSleep(true), ota_live_on = false, LOG("live: over Wi-Fi — the network is gone\n");
      if (up) server.end(), udp.stop(), up = false;
      if (!hclk_busy && (!asked || millis() - asked > 15000)) {  // (the clock joining: it joins for us too)
        WiFi.mode(WIFI_STA);
        halo_clock_join(!asked || millis() - asked > 60000);  // (straight to the access point that answered last, first)
        asked = millis();
      }
      continue;
    }
    if (!up) {
      server.begin(), udp.begin(OTA_HELLO), up = true;
      LOG("ota: listening at %s\n", WiFi.localIP().toString().c_str());
    }
    if (udp.parsePacket() > 0) {
      char q[16] = {};
      udp.read(q, sizeof q - 1);
      if (!strncmp(q, "POPKA?", 6)) {
        ota_heard_ms = millis();
        if (strstr(q, "load")) ota_asked_ms = millis() | 1;  // (a Load is coming: no idle sleep now)
        char line[200];
        hello_line(line, sizeof line);
        udp.beginPacket(udp.remoteIP(), udp.remotePort());
        udp.printf("%s ota=1 mac=%s\n", line, mac);
        udp.endPacket();
      }
    }
    WiFiClient c = server.accept();
    if (c) {
      ota_asked_ms = ota_heard_ms = millis() | 1;
      if (ota_receive(c)) {  // (Live: held — the one before it, if any, let go)
        if (ota_live_on) live.stop();
        live = c, live_heard = millis(), ota_ll_n = 0, ota_live_on = true;
        WiFi.setSleep(false);
      } else {
        c.stop();
      }
    }
    ota_live_poll(live, live_heard);
  }
}

// Studio (the shade's button, the command studio): Wi-Fi on battery for the studio's Load and Live
[[maybe_unused]] static bool shade_studio_is_on() {
  return ota_studio;
}
[[maybe_unused]] static void shade_studio(bool on) {
  if (on) ota_heard_ms = millis();  // (the quiet counts from now)
  if (on != ota_studio) ota_studio = on, LOG("studio: %s\n", on ? "on — Wi-Fi listening for the studio" : "off");
}

static void ota_build() {
  ota_mid_label = halo_text_mid(gl_ota_t28, "Updating");
  ota_mid_restart = halo_text_mid(gl_ota_t40, "Restarting");
  ota_mid_num = halo_text_mid(gl_ota_n128, "0%");
  // core 0, beside Wi-Fi; its stack in internal memory (a flash write turns the PSRAM off for a moment)
  xTaskCreatePinnedToCore(ota_task, "ota", 6144, nullptr, 3, nullptr, 0);  // (~3 KB used)
  halo_command("studio", [](const char *a) {  // studio on|off — as the shade's Studio button; alone — the state
    if (*a) shade_studio(strcmp(a, "off") != 0);
    else LOG("studio: %s\n", ota_studio ? "on" : "off");
  });
  halo_command("ota", [](const char *a) {
    if (!strcmp(a, "off")) ota_off = true;
    else if (!strcmp(a, "on")) ota_off = false;
    if (!strncmp(a, "show", 4) && !Update.isRunning()) {  // (debug: the screen without a firmware — show N | restart | off)
      const char *v = a + 4 + strspn(a + 4, " ");
      ota_state = !strcmp(v, "off") ? OTA_NONE : !strcmp(v, "restart") ? OTA_RESTART : OTA_GETTING;
      if (isdigit((unsigned char)*v)) ota_pct = constrain(atoi(v), 0, 100);
      return;
    }
    const HaloBattery bat = halo_battery();
    LOG("ota: %s%s, wifi %s%s, %s\n", ota_live_on ? "Live over Wi-Fi, " : "",
        ota_off ? "off" : !bat.ok || bat.usb ? "listening on USB power" : ota_studio ? "listening in Studio" : "not listening (battery, Studio off)",
        WiFi.status() == WL_CONNECTED ? "joined " : "not joined", WiFi.status() == WL_CONNECTED ? WiFi.localIP().toString().c_str() : "",
        esp_ota_get_running_partition()->label);
  });
}

// Over everything (after power_lock_layout): black, "Updating", the percent and the bar (4B); "Restarting" and three
// dots. Hidden — alpha 0, nothing drawn
static void ota_layout() {
  const uint8_t st = ota_state;
  const float a = st ? 1 : 0;
  ota_bg.kind = HI_RRECT, ota_bg.x = CX, ota_bg.y = CY, ota_bg.w = HALO_W, ota_bg.h = HALO_H, ota_bg.r = 0;
  ota_bg.color = 0x000000, ota_bg.alpha = a;
  halo_item_commit(ota_bg);
  if (st == OTA_RESTART) {
    gl_text_mid(ota_label, gl_ota_t40, TRS("Restarting", "Перезапуск"), ota_mid_restart, CX, CY - 18, 1, GL_TEXT, 1, &halo_black);
    ota_num.alpha = ota_track.alpha = ota_fill.alpha = 0;
  } else {
    gl_text_mid(ota_label, gl_ota_t28, TRS("Updating", "Обновление"), ota_mid_label, CX, CY - 84, 1, GL_DIM, a, &halo_black);
    snprintf(ota_pct_s, sizeof ota_pct_s, "%d%%", (int)ota_pct);
    gl_text_mid(ota_num, gl_ota_n128, ota_pct_s, ota_mid_num, CX, CY - 8, 1, GL_TEXT, a, &halo_black);
    ota_track.kind = ota_fill.kind = HI_RRECT, ota_track.h = ota_fill.h = 10, ota_track.r = ota_fill.r = 5;
    ota_track.w = OTA_BAR_W, ota_track.x = CX, ota_track.y = ota_fill.y = CY + 77, ota_track.color = 0x232428;
    const float w = fmaxf(10, OTA_BAR_W * ota_pct * 0.01f);
    ota_fill.w = w, ota_fill.x = CX - OTA_BAR_W * 0.5f + w * 0.5f, ota_fill.color = 0xA8C7FA;
    ota_track.alpha = ota_fill.alpha = a, ota_track.on_black = ota_fill.on_black = true;
  }
  halo_item_commit(ota_label), halo_item_commit(ota_num), halo_item_commit(ota_track), halo_item_commit(ota_fill);
  for (int i = 0; i < 3; i++) {
    HaloItem &d = ota_dot[i];
    d.kind = HI_CIRCLE, d.r = 6, d.x = CX - 22 + 22 * i, d.y = CY + 30, d.on_black = true;
    d.color = i == 1 ? 0xA8C7FA : 0x3A3B40, d.alpha = st == OTA_RESTART ? 1 : 0;
    halo_item_commit(d);
  }
}

static void ota_draw() {
  halo_item_draw(ota_bg), halo_item_draw(ota_label), halo_item_draw(ota_num), halo_item_draw(ota_track), halo_item_draw(ota_fill);
  for (auto &d : ota_dot) halo_item_draw(d);
}
#else
static void ota_build() {}
static void ota_layout() {}
static void ota_draw() {}
// (no Load over Wi-Fi: the shade's Studio button stays off; the page shows it switch)
static bool ota_studio_page;
[[maybe_unused]] static bool shade_studio_is_on() {
#ifdef __EMSCRIPTEN__
  return ota_studio_page;
#else
  return false;
#endif
}
[[maybe_unused]] static void shade_studio(bool on) {
  ota_studio_page = on;
}
#endif
