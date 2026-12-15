// PharmacyRave — a music-reactive "European pharmacy sign" for the round Waveshare ESP32-S3-Touch-AMOLED-1.43C, on
// PopkaStudio's lib/Halo. The whole round screen is an LED dot-matrix (66 × 66 dots, 7 px apart; the dark ones show as
// a faint grid, as on a real panel), the colors cycle with the music. Scenes change by themselves (16 beats, a drop,
// 30 s) and dissolve into each other; a tap or BOOT — the next one. README.md: what they are; SCENES.md: how to add one.
//
// This file is only the board: the LEDs' dots on the AMOLED, the microphones, the two cores, the serial commands. The
// show itself (rave.h, rave_audio.h, rave_show.h, scene_*.h) is plain C++ — tools/rave_sim.cpp runs it on a computer.
// Serial (115200): "scene N|name", "auto" (switching on/off), "bg N", "dbg", "beats", "perf"; Halo's own ("shot" …).

#include <Halo.h>
#include "rave.h"
#include "rave_audio.h"
#include "scenes.h"
#include "rave_show.h"

#define LP 7    // the LEDs' pitch, px
#define LOFF 2  // the first cell's left / top pixel: (466 − 66·7) / 2
static uint16_t col[LN][3];  // each LED's color at its dot's three levels (dim edge, edge, middle), display order
static uint16_t OFF_C[3];    // a dark LED: a faint grey dot
static const uint8_t SPR[5][5] = {{0, 1, 2, 1, 0}, {1, 3, 3, 3, 1}, {2, 3, 3, 3, 2}, {1, 3, 3, 3, 1}, {0, 1, 2, 1, 0}};

static void compose_rows(int j0, int j1) {  // val/hue → the dots' colors
  const int gh = (int)ghue & 255, fl = (int)(flash * 256);
  for (int j = j0; j <= j1; j++)
    for (int i = row_i0[j]; i <= row_i1[j]; i++) {
      const int k = j * LG + i, v = val[k];
      uint16_t *c = col[k];
      if (v < 8) {
        c[0] = OFF_C[0], c[1] = OFF_C[1], c[2] = OFF_C[2];
        continue;
      }
      int r, g, b;
      rave_rgb(v, hue[k], gh, fl, r, g, b);
      c[2] = halo_565((uint32_t)r << 16 | g << 8 | b);
      c[1] = halo_565((uint32_t)(r * 150 >> 8) << 16 | (g * 150 >> 8) << 8 | (b * 150 >> 8));
      c[0] = halo_565((uint32_t)(r * 60 >> 8) << 16 | (g * 60 >> 8) << 8 | (b * 60 >> 8));
    }
}

static void HALO_HOT draw() {
  for (int y = hb.y; y < hb.y + hb.rows; y++) {
    const int cy = y - LOFF;
    if (cy < 0) continue;
    const int j = cy / LP, sr = cy - j * LP - 1;
    if (j >= LG || (unsigned)sr > 4 || row_i0[j] > row_i1[j]) continue;
    const uint8_t *spr = SPR[sr];
    uint16_t *row = halo_row(y);
    const int ia = max<int>(row_i0[j], (hb.x0 - LOFF - 5) / LP), ib = min<int>(row_i1[j], (hb.x1 - LOFF - 1) / LP);
    for (int i = ia; i <= ib; i++) {
      const uint16_t *c = col[j * LG + i];
      const int x = LOFF + i * LP + 1;
      for (int q = 0; q < 5; q++) {
        const int l = spr[q], xx = x + q;
        if (l && xx >= hb.x0 && xx <= hb.x1) row[xx] = c[l - 1];
      }
    }
  }
}

// ---------- The second core renders the bottom half while the first does the top (update runs between frames, when
// the helper on core 0 has nothing to draw) ----------
static SemaphoreHandle_t w_go, w_done;
static void render_worker(void *) {
  for (;;) {
    xSemaphoreTake(w_go, portMAX_DELAY);
    show_render(LG / 2, LG - 1);
    compose_rows(LG / 2, LG - 1);
    xSemaphoreGive(w_done);
  }
}

static bool mic_ok;
static uint32_t mic_retry_at;
static volatile int cmd_scene = -1, cmd_bg = -1;
static volatile bool cmd_auto;
static uint32_t pf_n, pf_audio, pf_step, pf_render;

static void update(float dt) {
  const uint32_t c0 = esp_cpu_get_cycle_count();
  halo_finger_update();
  if (halo_finger.tap || halo_boot_click()) show_go((show_scene + 1) % SCENE_N);
  if (cmd_scene >= 0) show_go(cmd_scene), cmd_scene = -1;
  if (cmd_bg >= 0) bg_mode(cmd_bg), cmd_bg = -1;
  if (cmd_auto) show_auto = !show_auto, cmd_auto = false;

  if (!mic_ok && millis() - mic_retry_at > 2000) {
    mic_retry_at = millis();
    const int r = halo_mic_begin(22050);
    if (r > 0) mic_ok = true, audio_init(r);
  }
  int16_t buf[256];
  int got;
  while ((got = halo_mic_read(buf, 256)) > 0) audio_push(buf, got, millis());
  audio_frame(dt, millis());
  const uint32_t c1 = esp_cpu_get_cycle_count();
  show_step(dt);
  const uint32_t c2 = esp_cpu_get_cycle_count();
  xSemaphoreGive(w_go);
  show_render(0, LG / 2 - 1);
  compose_rows(0, LG / 2 - 1);
  xSemaphoreTake(w_done, portMAX_DELAY);
  halo_damage_all();
  pf_audio += c1 - c0, pf_step += c2 - c1, pf_render += esp_cpu_get_cycle_count() - c2, pf_n++;
}

void setup() {
  rave_init();
  audio_init(22050);
  rave_logf = halo_logf;
  OFF_C[0] = 0, OFF_C[1] = halo_565(0x0A0A0A), OFF_C[2] = halo_565(0x161616);
  w_go = xSemaphoreCreateBinary(), w_done = xSemaphoreCreateBinary();
  xTaskCreatePinnedToCore(render_worker, "rave_render", 6144, nullptr, 4, nullptr, 0);
  HaloConfig cfg;
  cfg.name = "rave";
  cfg.brightness = 220;
  halo_begin(update, draw, cfg);
  const int r = halo_mic_begin(22050);
  mic_ok = r > 0, mic_retry_at = millis();
  if (mic_ok) audio_init(r);
  halo_command("scene", [](const char *a) {
    const int s = show_find(a);
    cmd_scene = s >= 0 ? s : constrain(atoi(a), 0, SCENE_N - 1);
  });
  halo_command("auto", [](const char *) { cmd_auto = true; });
  halo_command("bg", [](const char *a) { cmd_bg = constrain(atoi(a), 0, BG_N - 1); });
  halo_command("beats", [](const char *) { log_beats = !log_beats; });
  halo_command("dbg", [](const char *) {
    halo_logf("rave: scene %s (%.1f s, %d beats)%s, bg %s, E %.2f bass %.2f mid %.2f treble %.2f, bpm %.0f, loud %.1f/%.1f, mic %s\n",
              SCENES[show_scene].name, show_age, show_beats, show_auto ? "" : " [held]", BG_NAMES[BG.mode], A.E, A.BASS,
              A.MID, A.TREB, A.bpm, A.loud_s, A.loud_l, mic_ok ? "on" : "OFF");
  });
  halo_command("perf", [](const char *) {
    const float n = pf_n ? 240000.0f * pf_n : 1;
    halo_logf("rave: %s: audio %.2f ms, step %.2f, render (both cores) %.2f, over %lu frames\n", SCENES[show_scene].name,
              pf_audio / n, pf_step / n, pf_render / n, (unsigned long)pf_n);
    pf_n = pf_audio = pf_step = pf_render = 0;
  });
  halo_logf("rave: mic %s, %d scenes\n", mic_ok ? "on" : "FAILED", SCENE_N);
}

void loop() {
  halo_loop();
}
