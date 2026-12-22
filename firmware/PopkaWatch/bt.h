// bt.h — Bluetooth (the editor: Functions → Bluetooth). On — the watch shows itself over Bluetooth Low Energy under
// its name, PopkaWatch: a phone sees it (in an app such as nRF Connect or LightBlue; iOS's own Bluetooth settings list
// only devices it has a use for). Off — no Bluetooth code in the firmware at all, and its memory is free for the rest
// (the Arduino core gives it back when nothing uses Bluetooth).
// It starts a moment after the first frames (bt_tick, from loop): the panel's buffers are in internal memory by then.
#pragma once

// One at a time with Wi-Fi: Bluetooth keeps ~89 KB of internal memory (NimBLE, the core keeps it internal; ~71 KB
// before the core 4.0), Wi-Fi needs ~65 KB to start, and next to the panel's buffers there are 103 KB free — both on crashed at the first frame (the
// editor and studio.py turn the other one off). A board whose radio takes both (board.h: HALO_COEX — the C6, its
// passport's "coex") runs them together: Wi-Fi in, Bluetooth out (bridge.h)
// The weather over Bluetooth takes Bluetooth itself: on the watch (wxble.h) for its exchanges, on the station (station.h)
// all the time — the studio turns this Bluetooth off with it (studio.py)
#if FN_BT && ((defined(FN_WXBLE) && FN_WXBLE) || (defined(FN_STATION) && FN_STATION))
#error "System → Weather takes Bluetooth itself: turn the Bluetooth function off"
#endif
#if defined(FN_WXBLE) && FN_WXBLE && FN_WIFI
#error "The weather from the station needs no Wi-Fi, and Bluetooth and Wi-Fi don't fit in this watch's memory together"
#endif
#if FN_BT && FN_WIFI && !defined(HALO_COEX)
#error "Bluetooth and Wi-Fi don't fit in internal memory together: turn one of them off"
#endif

#if FN_BT && FN_WIFI && !defined(__EMSCRIPTEN__)
#include "bridge.h"
#elif FN_BT && !defined(__EMSCRIPTEN__)
#include <BLE.h>

static uint32_t bt_at;  // when to start (ms); 0 — started

static void bt_begin() {
  bt_at = millis() + 1500;
}

static void bt_tick() {
  if (!bt_at || (int32_t)(millis() - bt_at) < 0) return;
  bt_at = 0;
  const unsigned before = heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024;
  if (const BTStatus st = BLE.begin("PopkaWatch"); !st) return LOG("bt: did not start (%s)\n", st.toString());
  BLEAdvertising adv = BLE.getAdvertising();
  adv.setAppearance(0x00C0);  // a watch (Bluetooth's appearance list: 0x00C0 — generic watch)
  adv.setScanResponse(true);
  BLE.startAdvertising();
  LOG("bt: on, PopkaWatch, free internal %u -> %u KB (largest %u KB)\n", before,
      (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
      (unsigned)(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) / 1024));
}
#else
static inline void bt_begin() {}
static inline void bt_tick() {}
#endif
