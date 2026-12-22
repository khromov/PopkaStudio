// bridge.h — Wi-Fi in, Bluetooth out (the editor: Functions → Wi-Fi and Bluetooth, both on). Only a board whose radio
// takes both at once (board.h: HALO_COEX — the ESP32-C6-LCD-1.47; its passport's "coex"): on an S3 the two don't fit in
// internal memory together (bt.h).
//
// What comes over Wi-Fi goes out over Bluetooth to whoever is connected — another ESP32 (experiments/BleBridgeRx: an
// ESP32-S3 that connects by itself) or a phone (nRF Connect, Bluefruit Connect: "UART").
//   Wi-Fi, in:  HTTP on port 80 — POST /send (a text/plain body, or a form's text=…: curl -4 -d "text=hi"
//               http://popka-bridge.local/send) or GET /send?text=…; GET / — a page with a box to type in (a phone on
//               the same network); UDP port 4210 — each packet a message (the quickest from a script:
//               echo hi | nc -u -w0 <ip> 4210). The board's address: the log ("bridge: listening on …"), the command
//               bridge, or popka-bridge.local (a Mac: curl -4 — without it the name waits for an IPv6 answer first)
//   Bluetooth, out: the Nordic UART Service (6E400001-…), as most "BLE UART" tools know it: the other side subscribes
//               to TX (6E400003, notify); a message comes as notifications of up to MTU − 3 bytes, ending with '\n'.
//               What it writes to RX (6E400002) comes into the log and to GET /last (the other way, for checks).
// Wi-Fi stays connected (hclk_holds: HCLK_HOLD_BRIDGE — the clock's syncs join it and leave it on); Bluetooth starts a
// moment after the first frames, as bt.h's. The command bridge — the state; bridge send TEXT — a message from the port
// (no Wi-Fi needed: checks the Bluetooth half alone).
#pragma once

#include <BLE.h>
#include <ESPmDNS.h>
#include <WebServer.h>
#include <WiFiUdp.h>

#define BR_NAME "PopkaBridge"  // the Bluetooth name (the S3's receiver looks for it) and the network name (.local)
#define BR_UDP 4210
#define BR_MAX 512  // the longest message, bytes
#define BR_SERVICE "6E400001-B5A3-F393-E0A9-E50E24DCCA9E"
#define BR_RX "6E400002-B5A3-F393-E0A9-E50E24DCCA9E"  // the other side writes
#define BR_TX "6E400003-B5A3-F393-E0A9-E50E24DCCA9E"  // we notify

static uint32_t bt_at;  // when to start Bluetooth (ms); 0 — started
static BLEServer br_server;
static BLECharacteristic br_tx;
static volatile int br_peers;           // connected over Bluetooth now
static volatile uint32_t br_in, br_out, br_lost;  // messages: came over Wi-Fi (and the port), went out, went to nobody
static char br_last_in[96], br_last_back[96];     // the last message in; the last one the other side wrote back
static SemaphoreHandle_t br_lock;                 // one sender at a time (the bridge's task, the port's command)
static WebServer br_http(80);
static WiFiUDP br_udp;

// The colour LED (a board that has one: the C6's WS2812B): a blue blink for each message out
static void br_blink(bool on) {
#ifdef RGB_BUILTIN
  rgbLedWrite(RGB_BUILTIN, 0, 0, on ? 40 : 0);
#endif
}

// The MTU the connections agreed on — the smallest of them (each gets the same pieces); BLE.getMTU() is only
// what we offered: a phone that kept 23 would get the pieces cut
static uint16_t br_mtu() {
  uint16_t m = 0;
  for (const auto &c : br_server.getConnections()) {
    const uint16_t k = br_server.getPeerMTU(c.getHandle());
    if (k && (!m || k < m)) m = k;
  }
  return m ? m : 23;
}

// A message out over Bluetooth: in pieces the connection's MTU takes, the last ending with '\n'
static void br_send(const char *data, size_t n) {
  n = min<size_t>(n, BR_MAX);
  xSemaphoreTake(br_lock, portMAX_DELAY);
  br_in++;
  strlcpy(br_last_in, data, min(sizeof(br_last_in), n + 1));
  if (!br_peers || !br_tx) {
    br_lost++;
    xSemaphoreGive(br_lock);
    LOG("bridge: %u bytes in — nobody on Bluetooth\n", (unsigned)n);
    return;
  }
  br_blink(true);
  const size_t piece = constrain((int)br_mtu() - 3, 20, 244);
  static uint8_t buf[BR_MAX + 1];
  memcpy(buf, data, n);
  if (!n || buf[n - 1] != '\n') buf[n++] = '\n';
  for (size_t off = 0; off < n; off += piece) {
    br_tx.setValue(buf + off, min(piece, n - off));
    br_tx.notify();
    if (off + piece < n) vTaskDelay(pdMS_TO_TICKS(3));  // (the stack's buffers: a long message a piece at a time)
  }
  br_out++;
  br_blink(false);
  xSemaphoreGive(br_lock);
  LOG("bridge: %u bytes -> Bluetooth (%u a piece)\n", (unsigned)n, (unsigned)piece);
}

// ---------- Bluetooth: the UART service ----------
static void br_connected(BLEServer &, const BLEConnInfo &) {
  br_peers = br_peers + 1;
  LOG("bridge: Bluetooth connected (%d)\n", (int)br_peers);
  if (br_peers < 3) BLE.startAdvertising();  // (room for more: keep showing itself)
}
static void br_disconnected(BLEServer &, const BLEConnInfo &, uint8_t) {  // (the library shows it again by itself)
  br_peers = max(0, br_peers - 1);
  LOG("bridge: Bluetooth disconnected (%d)\n", (int)br_peers);
}
static void br_wrote(BLECharacteristic &c, const BLEConnInfo &) {
  strlcpy(br_last_back, c.getStringValue().c_str(), sizeof(br_last_back));
  LOG("bridge: from Bluetooth: %s\n", br_last_back);
}

static void br_ble_begin() {
  const unsigned before = heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024;
  if (const BTStatus st = BLE.begin(BR_NAME); !st) return LOG("bridge: Bluetooth did not start (%s)\n", st.toString());
  BLE.setMTU(247);  // (an ESP32 on the other side takes it: a message of 244 bytes in one piece)
  br_server = BLE.createServer();
  br_server.onConnect(br_connected), br_server.onDisconnect(br_disconnected);
  br_server.advertiseOnDisconnect(true);
  BLEService svc = br_server.createService(BR_SERVICE);
  br_tx = svc.createCharacteristic(BR_TX, BLEProperty::Notify | BLEProperty::Read, BLEPermission::ReadOpen);
  svc.createCharacteristic(BR_RX, BLEProperty::Write | BLEProperty::WriteNR, BLEPermission::WriteOpen).onWrite(br_wrote);
  if (const BTStatus st = br_server.start(); !st) LOG("bridge: the service did not start (%s)\n", st.toString());
  BLEAdvertising adv = BLE.getAdvertising();
  adv.addServiceUUID(BR_SERVICE);
  adv.setScanResponse(true);
  BLE.startAdvertising();
  LOG("bridge: Bluetooth on, %s, free internal %u -> %u KB (largest %u KB)\n", BR_NAME, before,
      (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
      (unsigned)(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) / 1024));
}

// ---------- Wi-Fi: the HTTP server and UDP ----------
static const char BR_PAGE[] PROGMEM = R"(<!doctype html><meta name=viewport content="width=device-width">
<title>PopkaBridge</title><body style="font:16px system-ui;background:#000;color:#fff8ee;margin:24px">
<h3>PopkaBridge</h3><p>Wi-Fi in, Bluetooth out</p>
<form onsubmit="fetch('/send',{method:'POST',body:t.value}).then(r=>r.text()).then(x=>o.textContent=x);return false">
<input id=t style="font:inherit;width:70%" autofocus> <button>Send</button></form><pre id=o></pre>)";

static void br_reply() {
  char out[160];
  snprintf(out, sizeof(out), "{\"ok\":true,\"bluetooth\":%d,\"in\":%lu,\"out\":%lu,\"lost\":%lu}\n", (int)br_peers,
           (unsigned long)br_in, (unsigned long)br_out, (unsigned long)br_lost);
  br_http.send(200, "application/json", out);
}

// A POST's message: the raw body (text/plain — the page, a script); a form's (curl -d "…" sends the text as a form's
// field name: "hello" → hello=) — text=… if it has one, else the first field as it came
static String br_body() {
  if (br_http.hasArg("plain")) return br_http.arg("plain");
  if (br_http.hasArg("text")) return br_http.arg("text");
  if (!br_http.args()) return String();
  const String v = br_http.arg(0);
  return v.length() ? br_http.argName(0) + "=" + v : br_http.argName(0);
}

// (an empty one is a mistake on the other side — the library drops a form's field without "=": curl -d "hi" comes
// empty, curl -d "text=hi" does not)
static void br_take(const String &msg) {
  if (!msg.length()) return br_http.send(400, "application/json", "{\"ok\":false,\"error\":\"empty: send text=... or a text/plain body\"}\n");
  br_send(msg.c_str(), msg.length());
  br_reply();
}

static void br_http_begin() {
  br_http.on("/", HTTP_GET, [] { br_http.send_P(200, "text/html", BR_PAGE); });
  br_http.on("/send", HTTP_POST, [] { br_take(br_body()); });
  br_http.on("/send", HTTP_GET, [] { br_take(br_http.arg("text")); });
  br_http.on("/last", HTTP_GET, [] { br_http.send(200, "text/plain", String(br_last_back) + "\n"); });
}

static void br_task(void *) {
  bool up = false, http_ready = false;
  uint32_t asked = 0;
  hclk_holds |= HCLK_HOLD_BRIDGE;  // (the clock's syncs leave Wi-Fi on for us)
  for (;;) {
    if (WiFi.status() != WL_CONNECTED) {
      if (up) br_http.stop(), br_udp.stop(), MDNS.end(), up = false, LOG("bridge: Wi-Fi lost\n");
      if (!hclk_busy && *hclk_ssid && (!asked || millis() - asked > 15000)) {  // (the clock joining: it joins for us too)
        WiFi.mode(WIFI_STA);
        halo_clock_join(!asked || millis() - asked > 60000);
        asked = millis();
      }
      vTaskDelay(pdMS_TO_TICKS(250));
      continue;
    }
    if (!up) {
      if (!http_ready) br_http_begin(), http_ready = true;
      br_http.begin();
      br_udp.begin(BR_UDP);
      MDNS.begin("popka-bridge");
      MDNS.addService("http", "tcp", 80);
      up = true, asked = 0;
      // (the clock's own try may have found no network — a router refuses the first association now and then: it
      // would wait 10 minutes; joined now — the time at once)
      if (!halo_clock_valid() && !hclk_busy) halo_clock_now();
      LOG("bridge: listening on http://%s/ (popka-bridge.local) and UDP %d, %d dBm\n", WiFi.localIP().toString().c_str(),
          BR_UDP, (int)WiFi.RSSI());
    }
    br_http.handleClient();
    const int n = br_udp.parsePacket();
    if (n > 0) {
      static char pkt[BR_MAX + 1];
      const int got = br_udp.read((uint8_t *)pkt, BR_MAX);
      if (got > 0) pkt[got] = 0, br_send(pkt, got);
    }
    vTaskDelay(pdMS_TO_TICKS(5));
  }
}

static void bt_begin() {
  bt_at = millis() + 1500;
  br_lock = xSemaphoreCreateMutex();
  halo_command("bridge", [](const char *a) {
    if (!strncmp(a, "send ", 5)) return br_send(a + 5, strlen(a + 5));
    LOG("bridge: wifi %s %s, bluetooth %d connected (mtu %u), in %lu, out %lu, to nobody %lu, free internal %u KB\n",
        WiFi.status() == WL_CONNECTED ? "on" : "off", WiFi.status() == WL_CONNECTED ? WiFi.localIP().toString().c_str() : "",
        (int)br_peers, br_server && br_peers ? (unsigned)br_mtu() : 0u, (unsigned long)br_in, (unsigned long)br_out, (unsigned long)br_lost,
        (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024));
  });
}

static void bt_tick() {
  if (!bt_at || (int32_t)(millis() - bt_at) < 0) return;
  bt_at = 0;
  br_ble_begin();
  xTaskCreate(br_task, "bridge", 6144, nullptr, 2, nullptr);
}
