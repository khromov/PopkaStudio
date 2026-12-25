// PopkaWatch — the board firmware of PopkaStudio (docs/devlog.md): the screen made in the editor.
//
// The home is HaloWatch's face (projects/HaloWatch/face.h), one to one, made of layers — the date, the clock and the
// weather pill, as many of each as the editor put on the screen, where it put them and as it styled them (face.h); the
// other screens are made of the same layers and open over the face from a layer with a link, as HaloWatch opens its
// Weather screen from the pill (Fade; back — a swipe up from the bottom edge). HaloWatch's Weather screen and its
// gallery are layers too (wxscreen.h, gallery.h): the gallery is reached by a swipe up on the face, its cards open
// their screens with the Android 16 transition (back — a swipe from the left edge). The editor writes layers.h and
// assets/halo.conf (the fonts and icons at the sizes picked); tools/halo_assets.py makes them into src/halo_assets.*.
// The other parts of HaloWatch (Always On, the buttons, the screens behind the gallery's cards) come into PopkaStudio
// one at a time.
//
// The editor builds a copy of this folder with its own layers in build/PopkaStudio/PopkaWatch and flashes that; this
// folder holds the default — HaloWatch's face as it is, so ./tools/flash.sh firmware/PopkaWatch shows it.
// The same code runs in the editor's browser page (studio/engine): what the page shows is what the board shows.
// Commands: demo, wx N, tick [N], day (face.h); aod, idle, sleep, wake (power.h); time N; live (live.h); hello (hello.h);
// ota (ota.h);
// ntp, wifi, wifi scan
// (with Wi-Fi: HaloClock.h); Halo's own — face / face off, back,
// boot / boot long, pwr / pwr long, steps (power.h, steps.h), shot, trace, sys, log ...
#pragma GCC optimize("O3", "fast-math")
#include <Halo.h>
#include "config.h"  // the editor's Functions that decide what is built at all: Wi-Fi, Bluetooth; the zone, 12/24 h
#if FN_WIFI
#include <HaloClock.h>  // the time from the internet (and the networks the board sees: the command wifi scan)
#if __has_include("wifi_net.h")
#include "wifi_net.h"  // the network picked in the editor — written into the editor's build copy only, never into git
#endif
#else
static inline bool halo_clock_valid() {  // no Wi-Fi: the time comes from the computer (studio.py: the command time)
  return time(nullptr) > 1735689600;
}
#include "wifiscan.h"  // no Wi-Fi function: still "wifi scan" — the editor's Wi-Fi window lists the networks it sees
#endif
#include "src/halo_assets.h"

#define W HALO_W
#define CX (HALO_W / 2.0f)
#define CY (HALO_H / 2.0f)
// The rectangular watch's own layouts (HALO_WATCH, *_rect.h) were drawn for the 2.06, 410 × 502: a smaller watch (the
// 1.8, 368 × 448) takes their widths and heights in proportion. On the 2.06 WATCH_X(x) is x itself, WATCH_Y(y) — y
// itself. The 2.06 held wide (HALO_WATCH_WIDE, 502 × 410) — its own wide layouts: the same, by its long and short sides
#ifdef HALO_WATCH_WIDE
#define WATCH_X(x) ((x) * (HALO_W / 502.0f))
#define WATCH_Y(y) ((y) * (HALO_H / 410.0f))
#else
#define WATCH_X(x) ((x) * (HALO_W / 410.0f))
#define WATCH_Y(y) ((y) * (HALO_H / 502.0f))
#endif
// A small watch (the LCD 1.83, 240 × 284 — HALO_WATCH_SMALL) takes in proportion even what the 1.8 keeps at the 2.06's
// numbers (the face's status line and clock): WATCH_SX, WATCH_SY — on the 2.06 and the 1.8 the number itself
#ifdef HALO_WATCH_SMALL
#define WATCH_SX(x) WATCH_X(x)
#define WATCH_SY(y) WATCH_Y(y)
#else
#define WATCH_SX(x) (x)
#define WATCH_SY(y) (y)
#endif

#include "lang.h"     // the words in English or Russian: the project's language, a layer's own (TR)
#include "weather.h"  // the weather: the editor's cities (wxdata.h) and their weather
#include "theme.h"    // Theme: the whole interface in one colour (System → Theme)
#include "face.h"     // the watch face made of layers
#if HAS_AGENT_NET
#include "agentnet.h"  // the Agent over Wi-Fi: the Mac's relay hears, answers and speaks (the 4B on the wall)
#endif
#include "wxfetch.h"  // fresh weather from Open-Meteo over Wi-Fi (only with Wi-Fi)
#include "hello.h"    // hello: who this board is — its model, the firmware, the project (the editor asks)
#include "ota.h"      // Load over Wi-Fi: listening while awake, the "Updating" screen (only with FN_OTA)
#include "energy.h"   // where the battery goes: the screen's, the sleep's and Wi-Fi's time (the command energy)
#include "beacon.h"   // "I am here" over Bluetooth all the time, between the visits (System → App → Presence; the 2.06)
#include "wxble.h"    // the weather from the station over Bluetooth (System → Weather on the watch: no Wi-Fi) — after
                      // energy.h: its battery run goes to the station
#include "power.h"    // the Functions: Always On, the BOOT and PWR buttons
#include "steps.h"    // today's steps (only with a Steps layer)
#include "bt.h"       // Bluetooth (only when it is on)
#include "station.h"  // the weather station: the watch's weather over Bluetooth, its screen (System → Weather on the C6)
#include "receiver.h" // a room's receiver: hears the watch's beacon — who is home (System → Receiver; the square 4B)
#include "live.h"     // Live: the layers' looks from the editor over USB, at once (no Load)
// (the 1.75 G with the phone's map too: 22 Dec 2026, it crashed once on the first ride and nothing told why)
#if (defined(HALO_BOARD_AMOLED206) || (defined(HALO_BOARD_AMOLED175G) && HAS_GPSMAP && FN_WXBLE)) && !defined(__EMSCRIPTEN__)
#include "boots.h"    // the journal of starts: why the chip was reset, what the run before left (the command boots)
#define HAS_BOOTS 1
#else
#define HAS_BOOTS 0
#endif
#include "updmode.h"  // Update mode: the way into the updater in the other slot, and a firmware on trial (FN_UPDATER)

static void update(float dt) {
  halo_finger_update();  // the finger — once a frame, first
  live_tick();           // the editor's Live: the layers it sent since the last frame (it wakes the screen)
  power_tick(dt);        // Always On, sleep and the buttons — before the face: in Always On its digits don't roll
#if HAS_THEME
  theme_tick();          // Theme's schedule: once a second, its window's start and end
#endif
  steps_tick();          // today's steps (the motion chip counts them)
  settings_tick(dt);     // Display: the brightness glides to the slider's value (power.h sends it); Battery: its words
  wx_poll();             // new weather from the Wi-Fi task — to the pills and pages (it rolls)
  face_tick(dt);         // the time, the date and the layers' animations, on every screen
  power_view();          // the whole interface's view on the way to Always On (after face_tick: its minute is fresh)
#if HAS_TIMER
  timer_wake_view(pw_amb.x, pw_aod_way, pw_view);  // out of the timer's Always On screen: "depth" (the face's view)
#endif
  gallery_tick();        // a card tapped in the last frame: open its screen (face.h)
#if HAS_FACEPICK
  fp_tick(dt);           // Watch faces: the picked one on its way to the home, the cards' pictures (facepick.h)
#endif
#if HAS_SHADE
  shade_tick(dt, pw_mode == PW_ACTIVE && pw_amb.x == 0 && !pw_locked);  // the quick settings panel: its finger first
#endif
  halo_nav_update(dt);   // the face, the gallery, the screens open over them, the transitions, the ways back
  power_lock_layout();   // the lock at the top — over everything
#if HAS_TIMER
  timer_over_layout(pw_amb.x, pw_aod_way, pw_view);  // Time's up over everything; Always On's line along the glass
#endif
  ota_layout();          // a new firmware coming over Wi-Fi: "Updating" over everything
  st_layout();           // the weather station's screen (station.h) — over everything
}

static void draw() {  // both cores, each its part of a band
  halo_nav_draw();
  power_lock_draw();
#if HAS_TIMER
  timer_over_draw();
#endif
  ota_draw();
  st_draw();
#if HAS_THEME
  theme_paint();  // Theme: this part of the band, drawn — into one colour (nothing when it is off)
#endif
}

#if HAS_GPSMAP && FN_WXBLE && defined(HALO_BOARD_AMOLED175G) && !defined(__EMSCRIPTEN__)
extern void halo_audio_keep(bool keep);  // (the 1.75 G's port: the audio bus kept up when idle, or parked)
#endif
void setup() {
  um_begin();  // (first: a start that keeps failing goes into the updater before anything else can fail)
#if !defined(HALO_ROUND) && !defined(__EMSCRIPTEN__)
  layers_alloc();  // (layers.h: this board's PSRAM is in the heap only now)
#endif
  face_build();
  gallery_begin();      // the gallery (if the project has one) — lib/Halo's main screen: a swipe up on the face
#ifdef MAIN_SIDE
  halo_nav_side(true);  // (layers.h: the project's swipes sideways — the gallery to the left, back from the left edge)
#endif
#if defined(HALO_WATCH) || defined(HALO_WATCH_WIDE)
  halo_nav_over_down(true);  // (a screen opened by a widget on the face — Weather: back by a swipe down from the top too)
#endif
  halo_nav_face(FACE);  // the home: the board starts on it
#if PW_LEAN
  heap_caps_malloc_extmem_enable(512);  // (plain mallocs from 512 bytes on — PSRAM; the core's 4096 left them all inside)
#endif
  HaloConfig cfg;
  cfg.name = "PopkaWatch";
  settings_load();  // Display's saved brightness, the battery's history (flash)
#if HAS_FACEPICK && !defined(__EMSCRIPTEN__)
  fp_load();  // Watch faces: the one picked on the watch — on the home from the first frame
#endif
  cfg.brightness = pw_awake_level;  // Display's (else HaloWatch's default: Settings -> Display, step 7)
#if defined(HALO_SQUARE) && (HAS_RADIO || (defined(FN_RECEIVER) && FN_RECEIVER)) && FN_WIFI && !defined(__EMSCRIPTEN__)
  cfg.buffers = 2;  // (the square with the Radio: Wi-Fi, the stream and the speaker left 5 KB of internal memory with three
                    // band buffers of 15 KB — boards/lcd4b/hardware.md; as the 7″'s hf_tiles(2))
#endif
#if HAS_GPSMAP && FN_WXBLE && !defined(__EMSCRIPTEN__)
  cfg.buffers = 2;  // (the GPS map with the phone link, 21 Dec 2026: the map's own tables and code take ~75 KB of internal
                    // memory, and the link's Bluetooth needs 92 free — the third band buffer is 15 KB of it; measured on
                    // the 1.75 G: 59 frames of 59 with two, driving and turning — boards/amoled175g/hardware.md)
#endif
  halo_begin(update, draw, cfg);
#if HAS_GPSMAP && FN_WXBLE && defined(HALO_BOARD_AMOLED175G) && !defined(__EMSCRIPTEN__)
  halo_audio_keep(false);  // (the microphones' bus off when idle: its 16 KB back to the phone link after the Agent's question)
#endif
  power_build();         // the motion sensor (it wakes the board when picked up) and the commands aod, idle, sleep
#if HAS_THEME
  theme_build();         // the theme's table, what the watch kept of it, the command theme
#endif
  energy_build();        // the command energy
  steps_build();         // the chip's pedometer, today's steps from flash
  live_build();          // the command live (the editor's Live)
  hello_build();         // the command hello (the editor: is this board ours, and which project)
#if HAS_BOOTS
  boots_begin();
#endif
  setenv("TZ", TZ, 1), tzset();
  // The time from the computer: studio.py sends "time <seconds since 1970, UTC>" after Flash (also with Wi-Fi: the
  // clock is right at once, before the first sync)
  halo_command("time", [](const char *a) {
    const long long t = atoll(a);
    if (t < 1735689600) return;
#ifndef __EMSCRIPTEN__  // (the editor's page has the computer's clock already)
    const timeval tv = {(time_t)t, 0};
    settimeofday(&tv, nullptr), halo_time_set();
#endif
    LOG("time: set by the computer\n");
  });
  rx_seat_take();  // (the receiver's Bluetooth piece, while the memory is whole — before the first Wi-Fi; receiver.h)
#if FN_WIFI
  wx_begin();  // the weather with every Wi-Fi wake (every 30 minutes)
#ifdef PW_WIFI_SSID
  halo_clock_begin(TZ, PW_WIFI_SSID, PW_WIFI_PASS);  // Wi-Fi — to learn the time; the editor's network
#else
  halo_clock_begin(TZ);  // Wi-Fi — to learn the time; the shared network (HaloClock.h), if there is one
#endif
  ota_build();  // (Load over Wi-Fi: after the clock — its network)
#if HAS_AGENT_NET
  agentnet_build();  // (the command agent; the relay's address kept in flash)
#endif
#endif
  bt_begin();
  bcn_begin();  // the beacon (beacon.h)
  wxb_begin();  // the weather from the station over Bluetooth (wxble.h)
  st_begin(), st_build();  // the weather station (station.h)
  rx_begin();  // the room's receiver (receiver.h)
#if !FN_WIFI
  wifiscan_build();  // (the editor's Wi-Fi window: the networks around, before the first Load with Wi-Fi)
#endif
  Serial.println("setup done");
}

void loop() {
  halo_loop();
  steps_write();  // flash: here, not in the frame task
  bt_tick();      // Bluetooth starts a moment after the first frames
  bcn_tick();     // the beacon: its start, its rate by motion
  wxb_tick();     // the weather from the station: the start's exchange
  st_tick();      // the weather station: its Bluetooth, the watch's requests
  rx_tick();      // the room's receiver: its start, who is home
  um_tick();  // Update mode: the new firmware's trial, BOOT held
  settings_poll();  // Display's brightness and the battery's history into flash
#if HAS_FACEPICK && !defined(__EMSCRIPTEN__)
  fp_save_poll();  // (Watch faces: the one picked on the watch — into flash)
#endif
#if HAS_THEME
  theme_poll();  // (Theme's switch and schedule, changed on the watch: into flash)
#endif
#if HAS_BOOTS
  boots_tick();  // (the journal of starts: its one write, 15 s after the start)
#endif
#if HAS_SHADE
  shade_poll();  // (the panel's own brightness, without Display)
#endif
}
