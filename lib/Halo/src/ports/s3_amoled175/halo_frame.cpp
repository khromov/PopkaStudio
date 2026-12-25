// Движок кадров Halo: по сигналу TE рисует и отправляет только пачки строк с изменениями.
//
//   задача кадров (ядро 1)                         помощник (ядро 0)
//     ждёт TE
//     изменения прошлого update → пачки с изменениями
//     для каждой: буфер (ждёт на семафоре) ───→     правая часть (если пачка широкая): чёрный фон + draw
//                 левая часть: чёрный фон + draw
//                 ждёт помощника ←───              готово
//                 в очередь DMA (не ждёт)
//     ждёт, пока всё уйдёт
//     update(dt) — следующий кадр; изменений нет — следующий кадр не рисуется вовсе
//
// В пачке перерисовывается и уходит не весь круг, а только столбцы с изменениями (объединение по пачке).
//
// Без разрыва (дисплей сам 60 раз в секунду проходит свою память сверху вниз, ~34 мкс на строку, проход начинается
// с концом паузы TE). Строки одного кадра должны попасть в один и тот же проход, есть два способа:
//   * впереди прохода — лёгкий кадр: пишем сразу после TE, каждая пачка успевает раньше, чем до неё дойдёт проход
//     (у верхней строки — 0,6 мс, у нижней — 16 мс). Задержка от расчёта до экрана — меньше;
//   * вслед за проходом — тяжёлый кадр: пачку отправляем, только когда текущий проход её миновал, а следующий
//     покажет кадр целиком. У каждой пачки — почти весь период 16,6 мс, но кадр на экране на проход позже.
// Какой выбрать — по оценке: рисование пачек (по прошлым кадрам) и очередь на шине против срока каждой «впереди».
//
// Ровный шаг движения (как Choreographer в Android: время кадра — от сигнала дисплея, а не от того, когда считали):
//   * время анимации — момент, когда кадр покажет экран: перед update решаем, с какого TE кадр начнётся и пойдёт ли
//     вслед за проходом, и берём начало этого прохода. Раньше брали время самого update — оно гуляет с ценой кадра
//     (лёгкий кадр кончился через 2 мс после TE, тяжёлый — через 10), и шаг движения на экране гулял так же;
//   * способ не меняется посреди движения: переход «впереди → вслед» показывает прошлый кадр дважды, обратный
//     (два кадра в один проход) — один не показывает вовсе. Раз пошли вслед — так и идём, пока движение не встанет
//     (0,1 с без изменений) или кадры долго лёгкие с запасом; тогда обратно «впереди», а чтобы два кадра не попали в
//     один проход, новый ждёт следующего TE (проход тот же, что был бы вслед, — ничего не теряется).
// Замер HaloWatch (лента, бросок): было 10 смен способа на 80 кадров — 6 кадров дважды, 6 ни разу, шаг движения
// гулял до 14 мс (tools/trace.py: «кадры на экране»).
#include <sdkconfig.h>
#if CONFIG_IDF_TARGET_ESP32S3 && !defined(HALO_BOARD_WT32SC01P) && !defined(HALO_BOARD_LCD4B) && !defined(HALO_BOARD_GUITION4848) && !defined(HALO_BOARD_S3GEEK)  // this board's port: other boards build their own
#include "halo_s3.h"
#include "halo_spans.h"
#include <esp_timer.h>

#pragma GCC optimize("O3", "fast-math")

__thread HaloBand hb;
uint32_t hf_finger_t;

#ifdef HALO_TALL_BANDS
// The 2.06 held wide (board.h): band b is the panel's rows b·64 … — 64 of our columns (x, or 501 − x turned right) as
// tall as the damage, its spans run along our rows. Bands go in the panel's row order — the order of its pass, so they
// race it or follow it as the round watch's do. Before (26 Nov 2026) a band was 16 of our rows: the panel's columns,
// every row of the pass — nothing to race, a moving frame came out torn (the panel showed half old, half new)
#define SPAN_LEN HALO_H         // the spans' axis: our rows
#define SCAN_ROWS HALO_PANEL_H  // rows of the panel's pass
#define BAND_T HALO_BAND_COLS   // a band's rows of the pass
static inline void band_cols(int b, int &x0, int &x1) {  // our columns of band b
  const int r0 = b * BAND_T, r1 = min(r0 + BAND_T, SCAN_ROWS) - 1;
#ifdef HALO_FLIP
  x0 = HALO_W - 1 - r1, x1 = HALO_W - 1 - r0;
#else
  x0 = r0, x1 = r1;
#endif
}
#define BAND_ROWS SCAN_ROWS  // rows the bands cover
#define SCAN_Y0 0             // the pass's row of the bands' first
#else
#define SPAN_LEN HALO_W
#define SCAN_ROWS HALO_PANEL_H  // rows of the panel's pass (the rect inside the round: more than ours — board.h)
#define BAND_ROWS HALO_H
#define SCAN_Y0 HALO_PANEL_Y    // our row 0 is the pass's row SCAN_Y0
#define BAND_T HALO_ROWS
#endif

static HaloConfig cfg;
static HaloUpdate m_update;
static HaloDraw m_draw;

// ---------- Что изменилось: по пачке — до HALO_SPANS отрезков столбцов (halo_spans.h) ----------
static HaloSpans dmg[HALO_BANDS];  // n = 0 — пачка чистая
static portMUX_TYPE dmg_mux = portMUX_INITIALIZER_UNLOCKED;
static int16_t chord_x0[HALO_BANDS], chord_x1[HALO_BANDS];  // круг экрана в пачке (чётный — нечётный)

static void chords() {
#ifndef HALO_ROUND  // the 2.06: a rectangle — every band is the whole width (its rounded corners are the panel's own)
  for (int b = 0; b < HALO_BANDS; b++) chord_x0[b] = 0, chord_x1[b] = (SPAN_LEN - 1) | 1, dmg[b].n = 0;
  return;
#endif
  const float c = (HALO_W - 1) / 2.0f, R = HALO_W / 2.0f;
  for (int b = 0; b < HALO_BANDS; b++) {
    const int y = b * HALO_ROWS, rows = min(HALO_ROWS, HALO_H - y);
    const float dy = (y <= c && y + rows >= c) ? 0 : fminf(fabsf(y - c), fabsf(y + rows - c));
    const float half = halo_sqrt(fmaxf(0, R * R - dy * dy)) + 2;
    chord_x0[b] = max(0, (int)(c - half)) & ~1;
    chord_x1[b] = min(HALO_W - 1, (int)(c + half)) | 1;
    dmg[b].n = 0;
  }
}

#ifdef HALO_BOARD_AMOLED206  // (Halo.h: halo_damage_hold)
static TaskHandle_t dmg_held;  // this task's damage is dropped — another's (a new firmware coming: ota.h) is not
void halo_damage_hold(bool on) {
  dmg_held = on ? xTaskGetCurrentTaskHandle() : nullptr;
}
#endif

void halo_damage(int x0, int y0, int x1, int y1) {
#ifdef HALO_BOARD_AMOLED206
  if (dmg_held && dmg_held == xTaskGetCurrentTaskHandle()) return;
#endif
  x0 = max(x0, 0), y0 = max(y0, 0), x1 = min(x1, HALO_W - 1), y1 = min(y1, HALO_H - 1);
  if (x0 > x1 || y0 > y1) return;
#ifdef HALO_TALL_BANDS  // (our columns are the panel's rows: the bands; our rows — the span)
#ifdef HALO_FLIP
  const int r0 = HALO_W - 1 - x1, r1 = HALO_W - 1 - x0;
#else
  const int r0 = x0, r1 = x1;
#endif
  portENTER_CRITICAL(&dmg_mux);
  for (int b = r0 / BAND_T; b <= r1 / BAND_T; b++) halo_spans_add(dmg[b], y0, y1);
  portEXIT_CRITICAL(&dmg_mux);
#elif defined(HALO_PASS_UP)  // (turned 180°, by us or by the panel: the bands are the panel's rows — our rows from the bottom)
  portENTER_CRITICAL(&dmg_mux);
  for (int b = (HALO_H - 1 - y1) / HALO_ROWS; b <= (HALO_H - 1 - y0) / HALO_ROWS; b++) halo_spans_add(dmg[b], x0, x1);
  portEXIT_CRITICAL(&dmg_mux);
#else
  portENTER_CRITICAL(&dmg_mux);
  for (int b = y0 / HALO_ROWS; b <= y1 / HALO_ROWS; b++) halo_spans_add(dmg[b], x0, x1);
  portEXIT_CRITICAL(&dmg_mux);
#endif
}

void halo_damage_f(float x0, float y0, float x1, float y1) {
  halo_damage(halo_floor(x0) - 1, halo_floor(y0) - 1, halo_floor(x1) + 2, halo_floor(y1) + 2);
}

void halo_damage_all() {
  halo_damage(0, 0, HALO_W - 1, HALO_H - 1);
}

// ---------- Время анимаций ----------
static uint64_t m_clock;
static volatile bool vt_paused, vt_fixed;
static volatile int vt_steps;
static volatile float slowmo = 1;

uint32_t halo_us() {
  return (uint32_t)m_clock;
}
uint32_t halo_ms() {
  return (uint32_t)(m_clock / 1000);
}

// ---------- Запись кадров (rec): как в AmoledMotion, но кадр — изменения поверх прошлого ----------
// Записи (чётной длины): 'F' 0 номер(2) TE(4) начало_мкс(4) часы_мкс(4) 0(4); 'S' 0 номер(2) y(2) x0(2)
// пикселей(2) слов(2) слова…; 'E' 0 номер(2) кадр_мкс(4) пропущено_TE(2) 0(2). Сжатие: слово с битом 0x8000 —
// столько чёрных пикселей, иначе — столько пикселей следом. На Mac кадр собирается поверх прошлого
static uint8_t *rec_pool[2];
static uint32_t rec_cap, rec_len[2];
static volatile int rec_left;
static volatile bool rec_half, rec_cur, rec_over, rec_first;
static uint16_t rec_no;

static void rec_put(int pool, char kind, const uint32_t *v, int n32, uint16_t extra) {
  uint8_t *h = rec_pool[pool] + rec_len[pool];
  h[0] = kind, h[1] = 0;
  memcpy(h + 2, &rec_no, 2);
  memcpy(h + 4, v, n32 * 4);
  memcpy(h + 4 + n32 * 4, &extra, 2);
  h[6 + n32 * 4] = h[7 + n32 * 4] = 0;
  rec_len[pool] += 8 + n32 * 4;
}

static void __attribute__((noinline, noclone)) rec_band(int pool) {  // во флеше: нужна только при записи
  const int step = rec_half ? 2 : 1;
  const int n = (hb.x1 - hb.x0) / step + 1;
  if (n <= 0) return;
  for (int r = 0; r < hb.rows; r++) {
    const int y = hb.y + r;
    if (rec_half && (y & 1)) continue;
    if (rec_len[pool] + 12 + n * 3 + 8 > rec_cap) {
      rec_over = true;
      return;
    }
    uint16_t *h = (uint16_t *)(rec_pool[pool] + rec_len[pool]);
    uint16_t *o = h + 6;
    const uint16_t *src = hb.buf + r * hb.w + (hb.x0 - hb.bx);
    for (int i = 0; i < n;) {
      int j = i;
      if (!src[i * step]) {
        while (j < n && !src[j * step] && j - i < 0x7FFF) j++;
        *o++ = 0x8000 | (j - i);
      } else {
        uint16_t *cnt = o++;
        while (j < n && src[j * step] && j - i < 0x7FFF) *o++ = src[j * step], j++;
        *cnt = j - i;
      }
      i = j;
    }
    const int words = o - (h + 6);
    h[0] = 'S', h[1] = rec_no, h[2] = y, h[3] = hb.x0, h[4] = n, h[5] = words;
    rec_len[pool] += 12 + words * 2;
  }
}

static void cmd_rec(const char *a) {
  if (!strncmp(a, "dump", 4)) {
    rec_left = 0;
    delay(40);
    if (!rec_pool[0] || !rec_pool[1]) rec_len[0] = rec_len[1] = 0;
    uint32_t sum = 0;
    for (int p = 0; p < 2; p++)
      for (uint32_t i = 0; i < rec_len[p]; i++) sum += rec_pool[p][i];
    halo_serial_binary(true);
    // 6-е поле 1: кадры — изменения поверх прошлого (record.py собирает их по очереди)
    Serial.printf("REC %lu %lu %d %u %d 1\n", (unsigned long)rec_len[0], (unsigned long)rec_len[1], rec_half ? 2 : 1,
                  (unsigned)rec_no, HALO_W);
    for (int p = 0; p < 2; p++)
      if (!hc_serial_all(rec_pool[p], rec_len[p])) break;  // (nobody reads)
    Serial.printf("\nREC END %lu\n", (unsigned long)sum);
    halo_serial_binary(false);
    return;
  }
  if (!strncmp(a, "free", 4)) {
    rec_left = 0;
    delay(40);
    for (auto &p : rec_pool) free(p), p = nullptr;
    rec_cap = rec_len[0] = rec_len[1] = rec_no = 0;
    return;
  }
  int n = 0;
  float mb = 0;
  char mode[8] = "half";
  if (sscanf(a, "%d %7s %f", &n, mode, &mb) < 1 || n <= 0) {
    Serial.println("rec N [half|full] [MB] | rec dump | rec free");
    return;
  }
  rec_left = 0;
  delay(40);
  const uint32_t free_ps = heap_caps_get_free_size(MALLOC_CAP_SPIRAM) + rec_cap * 2;
  uint32_t total = mb > 0 ? (uint32_t)(mb * 1048576) : 4u << 20;
  total = min<uint32_t>(total, free_ps > (3u << 19) ? free_ps - (3u << 19) : 0) & ~15u;
  if (total / 2 != rec_cap) {
    for (auto &p : rec_pool) free(p), p = nullptr;
    rec_cap = total / 2;
    for (auto &p : rec_pool) p = (uint8_t *)heap_caps_malloc(rec_cap, MALLOC_CAP_SPIRAM);
    if (!rec_pool[0] || !rec_pool[1]) {
      for (auto &p : rec_pool) free(p), p = nullptr;
      rec_cap = 0;
      LOG("rec: no memory\n");
      return;
    }
  }
  rec_len[0] = rec_len[1] = 0;
  rec_no = 0;
  rec_over = false;
  rec_half = strcmp(mode, "full") != 0;
  rec_first = true;
  rec_left = n;
  halo_damage_all();  // первый кадр записи — целиком, дальше — изменения
  LOG("rec: %d frames, %s, %lu KB\n", n, rec_half ? "half" : "full", (unsigned long)(rec_cap * 2 / 1024));
}

// ---------- Помощник на ядре 0 ----------
static SemaphoreHandle_t half_go, half_done;
static volatile int job_y, job_rows, job_x0, job_x1, job_bx, job_w;
static uint16_t *volatile job_buf;
static volatile uint32_t job_us;
#ifdef HALO_TALL_BANDS
static uint16_t *volatile job_base;  // (held wide: the helper turns its rows of the piece too — rows k0..k1 of the piece
static volatile int job_k0, job_k1, job_n;  // at job_base, n rows of it: hd_turn_rows)
#endif

static void clear_part() {  // чёрный фон своей части пачки
  const uint32_t c0 = hp_on ? esp_cpu_get_cycle_count() : 0;
#ifdef HALO_TALL_BANDS  // (a tall band is the whole buffer's width: one memset, not one a row — 3.6 → 0.6 ms a frame)
  if (hb.x0 == hb.bx && hb.x1 - hb.x0 + 1 == hb.w) memset(hb.buf, 0, hb.rows * hb.w * 2);
  else
#endif
  for (int r = 0; r < hb.rows; r++) memset(hb.buf + r * hb.w + (hb.x0 - hb.bx), 0, (hb.x1 - hb.x0 + 1) * 2);
  if (hp_on) hp_cyc[xPortGetCoreID()][HP_CLEAR] += esp_cpu_get_cycle_count() - c0;
}

static void helper_task(void *) {
  for (;;) {
    xSemaphoreTake(half_go, portMAX_DELAY);
    const uint32_t t0 = trace_now();
    hb = {job_buf, job_y, job_rows, job_x0, job_x1, job_bx, job_w};
    clear_part();
    m_draw();
    if (rec_cur) rec_band(0);
#ifdef HALO_TALL_BANDS
    if (job_base) hd_turn_rows(job_base, job_w, job_n, job_k0, job_k1);
#endif
    job_us = trace_now() - t0;
#ifdef HALO_PASS_UP  // (the band's number is the panel's, as the frame task's: counted from our bottom row)
    trace_span(TR_BAND, t0, (HALO_H - 1 - job_y) / HALO_ROWS, t0 + job_us);
#else
    trace_span(TR_BAND, t0, job_y / HALO_ROWS, t0 + job_us);
#endif
    xSemaphoreGive(half_done);
  }
}

// ---------- Скриншот и замер: весь кадр одним ядром в память ----------
static uint16_t *volatile shot_buf;
static volatile bool shot_req, shot_ready, bench_ring_req;
#ifdef HALO_TALL_BANDS
static volatile bool shot_cols;  // shot cols: drawn as the frames are — the panel's bands (our columns), whole height
#endif

#ifdef HALO_TALL_BANDS
static void render_cols(uint16_t *dst, bool swap) {  // (shot cols: the same picture by the frames' tall bands)
  static uint16_t *tmp = (uint16_t *)heap_caps_malloc(BAND_T * HALO_H * 2, MALLOC_CAP_SPIRAM);
  if (!tmp) return;
  const HaloBand saved = hb;
  for (int b = 0; b < HALO_BANDS; b++) {
    int x0, x1;
    band_cols(b, x0, x1);
    const int w = x1 - x0 + 1;
    hb = {tmp, 0, HALO_H, x0, x1, x0, w};
    clear_part();
    m_draw();
    for (int y = 0; y < HALO_H; y++)
      for (int x = 0; x < w; x++) dst[y * HALO_W + x0 + x] = swap ? __builtin_bswap16(tmp[y * w + x]) : tmp[y * w + x];
  }
  hb = saved;
}
#endif

static void render_full(uint16_t *dst, bool swap) {  // dst — 466×466 в PSRAM
  // Пачка — во внутренней памяти, как у настоящего кадра: иначе замер bench врёт (запись в PSRAM медленная)
  // (asked again while there is none: a first shot taken during a Bluetooth visit found no 16 KB of internal memory,
  // and with the pointer set once every later shot sent the buffer undrawn, till a restart — 8 Dec 2026)
  // (the 2.06, 9 Dec 2026; every board since 20 Dec — a 1.75 G with many apps sent noise: the band is taken for this call alone and given back. Kept for good, the first shot cost the
  // watch 16 KB of internal memory till a restart — 63 KB free became 47, what the phone's visits and the voice live
  // on; and with Bluetooth up there is no 16 KB piece at all — the shot came back undrawn, an old picture or noise.
  // Then the band is in PSRAM: slower, the same picture)
  uint16_t *tmp = (uint16_t *)heap_caps_malloc(HALO_ROWS * HALO_W * 2, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  if (!tmp) tmp = (uint16_t *)heap_caps_malloc(HALO_ROWS * HALO_W * 2, MALLOC_CAP_SPIRAM);
  if (!tmp) return;
  const HaloBand saved = hb;
  for (int y = 0; y < HALO_H; y += HALO_ROWS) {
    hb = {tmp, y, min(HALO_ROWS, HALO_H - y), 0, HALO_W - 1, 0, HALO_W};
    clear_part();
    m_draw();
    if (!dst) continue;
    for (int i = 0; i < hb.rows * HALO_W; i++) dst[y * HALO_W + i] = swap ? __builtin_bswap16(tmp[i]) : tmp[i];
  }
  hb = saved;
  heap_caps_free(tmp);
}

// ---------- Задача кадров ----------
struct Stats {
  uint32_t ticks, drawn, bands, px, sum_us, max_us, missed, update_us, update_max, chased, late;
};
static Stats stats, report;
static uint32_t hp_report[2][HP_PARTS];
static volatile bool report_ready;
static volatile int bright_req = -1, power_req = -1, raw_req = -1;  // (raw: lcdcmd — cmd << 9 | has data << 8 | data)
#ifdef HALO_BOARD_AMOLED206  // (lcdcmd with up to 4 bytes, pbench's states: a few commands queued, sent between frames)
struct RawCmd {
  uint8_t c, n;
  uint32_t d;
};
#define RAW_Q 16
static RawCmd raw_q[RAW_Q];
static volatile uint32_t raw_head, raw_tail;
static portMUX_TYPE raw_mux = portMUX_INITIALIZER_UNLOCKED;
void hf_panel_cmd(uint8_t cmd, uint32_t data, int n) {
  portENTER_CRITICAL(&raw_mux);
  if (raw_head - raw_tail < RAW_Q) raw_q[raw_head % RAW_Q] = {cmd, (uint8_t)n, data}, raw_head = raw_head + 1;
  portEXIT_CRITICAL(&raw_mux);
}
// pbench: the frames held — each TE only its commands, no update, no drawing (the panel shows what its memory has). Else
// the CPU's work per frame follows the panel's own rate (Idle: 15 Hz) and is measured as the panel's current: in a real
// Always On the board sleeps between the minutes (30 Nov 2026: the second run, before this — "Idle saves 5 of 8 mA")
static volatile bool hf_hold;
void hf_bench_hold(bool on) {
  hf_hold = on;
}
#endif
#ifdef HALO_PANEL_IDLE
static volatile int idle_req = -1;  // halo_display_idle: sent between frames
void halo_display_idle(bool on) {
  idle_req = on;
}
#endif
static volatile bool disp_on = true, boot_cmd, boot_long_cmd;
// halo_heavy: первый кадр, который что-то нарисует, — вслед за проходом. Ждёт такого кадра до 4 тиков: в первом кадре
// движения на экране может ещё ничего не измениться (экран погоды поверх циферблата начинает с прозрачности 0)
static volatile uint8_t heavy_req;
static int16_t split[HALO_BANDS];
// Когда граница пачки делилась в последний раз (номер кадра): старая граница — от другой картинки (экран стоял, потом
// сменился целиком: первый кадр перехода Settings — правое ядро 18 мс, левое 6), начинать с середины
static uint32_t split_seq[HALO_BANDS], frame_seq;
#ifdef HALO_TALL_BANDS
// Held wide a band is cut into pieces (~100 rows each) of different work — the shade's slider, its vacuum, its lock, its
// ground: one border for all of them followed the last piece and fitted none, a core waited ~3.8 ms a frame of a pull
// for the other (8 Dec 2026). Each piece keeps its own (the k-th piece of the band, as the spans lie this frame)
#define SPLIT_PIECES 8
static int16_t split_p[HALO_BANDS][SPLIT_PIECES];
static uint32_t split_pseq[HALO_BANDS][SPLIT_PIECES];
#endif
// Сколько рисовалась каждая пачка в прошлых кадрах, мкс: середина с кольцами и цифрами в разы дороже краёв — по
// среднему выбор ошибался. Только рисование: ожидание буфера (очередь на шине) оценка считает сама — вслед за
// проходом его нет, и по такой цене кадр «впереди» казался легче, чем есть
static float band_cost[HALO_BANDS];
static float us_per_px;  // передача пикселя по шине: QSPI — 4 бита за такт, 2 байта на пиксель

// Успеет ли кадр впереди прохода: каждая пачка должна уйти на шину раньше, чем до неё дойдёт проход. Пачка ждёт
// свободный буфер (рисование обгоняет шину не больше чем на столько пачек, сколько буферов), рисуется (цена по
// прошлым кадрам × k) и встаёт в очередь на шину. start — сколько мкс прошло от TE до начала кадра.
// behind — период: кадр вслед за проходом этого TE (он уже идёт): пачка уходит, когда проход её миновал (следующая
// рисуется после этого — так идёт цикл кадра), и должна уйти раньше, чем до неё дойдёт следующий проход
// Отрезок пачки — свой буфер и своё окно на шине; цена пачки делится между её отрезками по ширине
static bool fits_ahead(const HaloSpans *fd, float start, float blank, float row_us, float k, float behind = 0) {
  const int nb = hd_buffers();
  float draw = start + 100, bus = draw, ends[4] = {};  // ends — когда освободится буфер каждой из последних пачек
  int n = 0;
  for (int b = 0; b < HALO_BANDS; b++) {
    int xs0[HALO_SPANS], xs1[HALO_SPANS], m = 0, tw = 0;
    for (int i = 0; i < fd[b].n; i++) {
      const int x0 = max(fd[b].x0[i] & ~1, (int)chord_x0[b]), x1 = min(fd[b].x1[i] | 1, (int)chord_x1[b]);
      if (x0 <= x1) xs0[m] = x0, xs1[m] = x1, m++, tw += x1 - x0 + 1;
    }
#ifdef HALO_WINDOW_X0  // (one window from the row's first column to the last span's end: board.h)
    if (m) {
      for (int k = 1; k < m; k++) xs1[0] = max(xs1[0], xs1[k]);
      xs0[0] = chord_x0[b], m = 1, tw = xs1[0] - xs0[0] + 1;
    }
#endif
    const int rows = min(BAND_T, BAND_ROWS - b * BAND_T);
    for (int i = 0; i < m; i++) {
      const int w = xs1[i] - xs0[i] + 1;
      if (n >= nb) draw = fmaxf(draw, ends[n % nb]);
      draw += band_cost[b] * k * w / tw + 20;
      float go = fmaxf(draw, bus);
      if (behind > 0) go = draw = fmaxf(go, blank + (SCAN_Y0 + b * BAND_T + rows) * row_us + 40);
      if (go + 250 > behind + blank + (SCAN_Y0 + b * BAND_T) * row_us) return false;
      bus = go + w * rows * us_per_px + 10;
#ifdef HALO_BAND_ROWS_BACK  // (the band's first row of the pass is the last one sent: all of it out before the pass)
      if (bus + 250 > behind + blank + b * BAND_T * row_us) return false;
#endif
      ends[n++ % nb] = bus;
    }
  }
  return true;
}

// Ждать до момента t (мкс): долго — спим, остаток — крутимся
// Короткое ожидание (вслед за проходом — до каждой пачки, ~0,5 мс) будит таймер: ядро в это время свободно (раньше
// оно крутилось — искорки по экрану держали кадры вслед за проходом, и ядро 1 было занято на 28 %, рисуя 8 %).
// Последние 60 мкс — крутимся, точно как раньше; таймер опоздал — пачка уйдёт чуть позже: не страшно, следующий проход
// до неё ещё далеко (раньше — нельзя: разрыв)
static TaskHandle_t wait_task;
static esp_timer_handle_t wait_timer;
static void wait_wake(void *) {
  xTaskNotifyGive(wait_task);
}

static uint32_t wait_skipped;  // waits that made no sense: skipped
static void wait_until(uint32_t t) {
  int32_t left = (int32_t)(t - trace_now());
  // A pass is ~17 ms: a wait of more than 40 ms is wrong numbers, not a pass (29 Nov 2026: a glitch on TE made one of
  // 9 minutes — the watch frozen, the touch alive). Better a frame a little early than none
  if (left > 40000) {
    if (wait_skipped++ < 8) LOG("frames: a wait of %ld ms skipped (wrong numbers)\n", (long)(left / 1000));
    return;
  }
  if (left > 2500) vTaskDelay(pdMS_TO_TICKS(left / 1000 - 1)), left = (int32_t)(t - trace_now());
  if (left > 150 && wait_timer) {
    ulTaskNotifyTake(pdTRUE, 0);  // (старый сигнал — прочь)
    if (esp_timer_start_once(wait_timer, left - 60) == ESP_OK) ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(5));
  }
  while ((int32_t)(t - trace_now()) > 0) {
  }
}

static void bench_ring();
#ifdef HALO_LANDSCAPE
static void bench_cols(int W);
static volatile int bench_cols_req;
#endif

#ifdef HALO_CPU_PACE
// The CPU's clock by need (23 Dec 2026): 80 MHz on a still screen, 160 while something moves, 240 for 2 s once a frame comes
// near its time. 240 as ever while someone holds the board up (sound, the radio, Wi-Fi, the phone: hp_held), while the
// sketch works in the background (halo_fast) and while something is measured. The buses and timers don't notice: APB is
// 80 MHz at all three
static uint32_t cpu_mhz = 240;
static volatile uint32_t cpu_fast_till;
void halo_fast(uint32_t ms) {  // (any task: the frame loop sets the clock)
  const uint32_t till = millis() + ms;
  if ((int32_t)(till - cpu_fast_till) > 0) cpu_fast_till = till;  // (never shorter than asked before)
}
static void cpu_set(uint32_t mhz) {
  if (mhz != cpu_mhz && setCpuFrequencyMhz(mhz)) cpu_mhz = mhz;
}
static void cpu_fast() {
  halo_fast(2000), cpu_set(240);
}
static void cpu_pace(bool moving, bool measured) {
  if (measured || hp_held() || (int32_t)(cpu_fast_till - millis()) > 0) cpu_set(240);
  else cpu_set(moving ? 160 : 80);
}
#endif

static void frame_task(void *) {
  wait_task = xTaskGetCurrentTaskHandle();
  const esp_timer_create_args_t wa = {wait_wake, nullptr, ESP_TIMER_TASK, "halo_wait", false};
  if (esp_timer_create(&wa, &wait_timer) != ESP_OK) wait_timer = nullptr;
  for (auto &c : band_cost) c = 300;
  us_per_px = 4e6f / cfg.bus_hz;
  chords();
  halo_damage_all();
  halo_subpixel = false;
  m_update(1.0f / 60);
  uint32_t report_at = millis() + cfg.report_ms;
  bool frame_new = true;
  uint32_t frame_clock = 0;
  // План следующего кадра (решается перед update): с какого TE начать, идти ли вслед за проходом, какой проход его
  // покажет и когда. Проход s — тот, что начинается после TE номер s
  uint32_t plan_te = hd_te_count() + 1, plan_show = plan_te, show_t = trace_now(), last_show = 0;
  bool plan_chase = false, sticky = false;
  int roomy = 0;  // сколько кадров подряд, идущих вслед, легко успели бы впереди
  int still = 0;  // сколько тиков подряд ничего не менялось
  uint32_t tick_te = 0;
  float lead_avg = 16000;  // от расчёта кадра до его показа, мкс, в среднем
  for (;;) {
    // Ждём свой TE; если он уже пришёл, пока рисовался прошлый кадр (тяжёлый, вслед за проходом), — начинаем сразу
#ifdef HALO_PANEL_IDLE
    // (Idle: the panel's passes 66 ms apart; Sleep In: none. Waking — 60 Hz or the panel on asked for: no wait for them,
    // the way out's first frame at once — else it waited up to 66 ms, the longest gap of the way out)
    hd_wait_te(plan_te, idle_req == 0 || power_req == 1 ? 0 : hd_idle() ? 90 : 50);
#else
    hd_wait_te(plan_te, 50);
#endif
    const uint32_t te = hd_te_count();
    if (!stats.ticks && !report.ticks) hc_stage(6);  // первый кадр
    stats.ticks += te != tick_te;  // кадр вслед за уже идущим проходом — второй в том же периоде TE
    tick_te = te;
    if (bright_req >= 0) hd_set_brightness(bright_req), bright_req = -1;
#ifdef HALO_PANEL_IDLE
    if (idle_req >= 0) hd_set_idle(idle_req), idle_req = -1;
    if (power_req >= 0) {  // (back from Sleep In: the whole picture again, in case its memory lost a frame meanwhile)
      hd_set_power(power_req);
      if (power_req) halo_damage_all();
      power_req = -1;
    }
#else
    if (power_req >= 0) hd_set_power(power_req), power_req = -1;
#endif
    if (raw_req >= 0) hd_raw_cmd((uint8_t)(raw_req >> 9), raw_req & 0x100 ? raw_req & 0xFF : -1), raw_req = -1;
#ifdef HALO_BOARD_AMOLED206
    while (raw_tail != raw_head) {
      const RawCmd r = raw_q[raw_tail % RAW_Q];
      raw_tail = raw_tail + 1;
      hd_raw_cmdn(r.c, r.d, r.n);
    }
    if (hf_hold) {
      plan_te = hd_te_count() + 1;
      continue;
    }
#endif

    HaloSpans fd[HALO_BANDS];
    portENTER_CRITICAL(&dmg_mux);
    memcpy(fd, dmg, sizeof(fd));
    for (int b = 0; b < HALO_BANDS; b++) dmg[b].n = 0;
    portEXIT_CRITICAL(&dmg_mux);
    for (auto &d : fd) halo_spans_sort(d);
#ifdef HALO_CPU_PACE
    bool moving = still < 15 || halo_finger.down;
    for (auto &d : fd) moving |= d.n > 0;
    cpu_pace(moving, hp_on || halo_trace_on || shot_req || rec_left > 0 || bench_ring_req);
#endif

    const uint32_t t0 = trace_now();
    int bands = 0, px = 0;
    // Впереди прохода или вслед за ним: как решено в плане, но если кадр впереди не успеет — вслед (иначе разрыв)
    // (a period and a pause that cannot be — the default ones: period - blank must not wrap round, wait_until)
    const uint32_t te_t = hd_te_rise(), per = hd_te_period(), period = per >= 8000 && per <= 25000 ? per : 16650,
                   blank = min(hd_te_blank(), period / 4);
    const float row_us = (float)(period - blank) / SCAN_ROWS;
    const uint32_t scan = te_t + blank;  // начало прохода после этого TE
#ifdef HALO_NO_TE  // (no panel pass to race or follow — a timer's ticks: every frame ahead, board.h)
    const bool chase = false;
#else
    const bool chase = plan_chase || heavy_req || !fits_ahead(fd, t0 - te_t, blank, row_us, 1.15f);
#endif
    const bool light = chase && fits_ahead(fd, 0, blank, row_us, 1.5f);  // успел бы впереди с запасом
#if defined(HALO_TALL_BANDS) || defined(HALO_PASS_UP)  // (rec keeps bands of our rows, top down: not held wide, not turned)
    rec_cur = false;
#else
    rec_cur = rec_left > 0 && (frame_new || rec_first) && !rec_over && rec_len[1] + 64 < rec_cap;
#endif
    frame_seq++;
    int carry = -1;  // граница последней поделённой пачки этого кадра (после поправки по её замеру)
    for (int b = 0; b < HALO_BANDS; b++) {
      // Отрезки пачки внутри круга; её цена — все они
      int xs0[HALO_SPANS], xs1[HALO_SPANS], m = 0;
      for (int sp = 0; sp < fd[b].n; sp++) {
        const int x0 = max(fd[b].x0[sp] & ~1, (int)chord_x0[b]), x1 = min(fd[b].x1[sp] | 1, (int)chord_x1[b]);
        if (x0 <= x1) xs0[m] = x0, xs1[m] = x1, m++;
      }
#ifdef HALO_WINDOW_X0
      if (m) {
        for (int k = 1; k < m; k++) xs1[0] = max(xs1[0], xs1[k]);
        xs0[0] = chord_x0[b], m = 1;
      }
#endif
      if (!m) continue;
      if (!bands && rec_cur) {
        const uint32_t v[3] = {te, t0, frame_clock};
        rec_put(1, 'F', v, 3, 0);
        rec_first = false;
      }
#ifdef HALO_TALL_BANDS
      // Held wide: our columns bx0..bx1 (the panel's rows b·64 …), its spans — our rows (even — odd), each cut into
      // pieces as big as a buffer (~100 rows, even, a span's pieces alike). A piece is drawn by both cores — its top rows
      // here, the rest the helper's (the border where the work splits evenly, from the last frames), each turns its own
      // rows for the panel; one buffer a piece, so the next is drawn while this one goes out (two pieces at once took
      // both buffers: drawing waited for the bus, 4 ms a frame)
      {
        int bx0, bx1;
        band_cols(b, bx0, bx1);
        const int bw = bx1 - bx0 + 1, pr = b * BAND_T, most = (HALO_ROWS * HALO_W / bw) & ~1;
        uint32_t band_us = 0;
        int piece = 0;
        for (int sp = 0; sp < m; sp++) {
          const int n_all = xs1[sp] - xs0[sp] + 1, k = (n_all + most - 1) / most, per = ((n_all + k - 1) / k + 1) & ~1;
          for (int y0 = xs0[sp]; y0 <= xs1[sp]; y0 += per) {
            const int n = min(per, xs1[sp] + 1 - y0);
            const uint32_t c0 = trace_now();
            uint16_t *buf = hd_buffer();
            bool turned = false;
            if (cfg.two_cores && n >= 32) {
              // the border: the share of the piece's rows this core drew in time as much as the helper did (per band)
              const int pk = min(piece, SPLIT_PIECES - 1);
              const float f = frame_seq - split_pseq[b][pk] <= 3 ? split_p[b][pk] * (1.0f / 1024) : 0.5f;
              const int sy = y0 + (constrain((int)(n * f), 8, n - 8) & ~1);
              job_base = buf, job_n = n, job_k0 = sy - y0, job_k1 = n;
              job_buf = buf + (sy - y0) * bw, job_y = sy, job_rows = y0 + n - sy, job_x0 = bx0, job_x1 = bx1, job_bx = bx0, job_w = bw;
              xSemaphoreGive(half_go);
              hb = {buf, y0, sy - y0, bx0, bx1, bx0, bw};
              clear_part();
              m_draw();
              hd_turn_rows(buf, bw, n, 0, sy - y0);
              turned = true;
              const uint32_t c1 = trace_now();
              trace_span(TR_BAND, c0, b, c1);
              xSemaphoreTake(half_done, portMAX_DELAY);
              const uint32_t c2 = trace_now();
              if (c2 - c1 >= 5) trace_span(TR_WAIT_HALF, c1, b, c2);
              // rows a µs each side: the border where both take as long
              const float top = fmaxf(1, c1 - c0) / (sy - y0), bot = fmaxf(1, job_us) / (y0 + n - sy);
              const float fn = bot / (top + bot);
              split_p[b][pk] = (int16_t)(1024 * constrain(f + (fn - f) * 0.5f, 0.1f, 0.9f)), split_pseq[b][pk] = frame_seq;
            } else {
              hb = {buf, y0, n, bx0, bx1, bx0, bw};
              clear_part();
              m_draw();
              trace_span(TR_BAND, c0, b);
            }
            band_us += trace_now() - c0;
            if (chase) wait_until(scan + (uint32_t)((pr + bw) * row_us) + 40);  // текущий проход миновал пачку
            if (turned) hd_send_turned(bx0, y0, bw, n);
            else hd_send(bx0, y0, bw, n);
            bands++, px += bw * n, piece++;
          }
        }
        band_cost[b] = band_cost[b] * 0.5f + 0.5f * (float)band_us;
      }
#else
#ifdef HALO_PASS_UP  // (band b: the panel's rows from pr — our rows from y, the same ones turned; the pass is the panel's)
      const int pr = b * HALO_ROWS, rows = min(HALO_ROWS, HALO_H - pr), y = HALO_H - pr - rows;
#define BAND_PASSED (pr + rows)  // the pass's row past the band
#else
      const int y = b * HALO_ROWS, rows = min(HALO_ROWS, HALO_H - y);
#define BAND_PASSED (SCAN_Y0 + y + rows)
#endif
      uint32_t band_us = 0;
      for (int sp = 0; sp < m; sp++) {
        const int x0 = xs0[sp], x1 = xs1[sp], w = x1 - x0 + 1;
        const uint32_t c0 = trace_now();
        // Два узких отрезка подряд — по одному на ядро: свой буфер каждому, на шину — по порядку (до 2026-11-04 отрезок
        // в пачке был один, узкие появились с отрезками — и всё рисовало одно ядро: искорки по экрану — 4 % и 29 %)
        const bool pair = cfg.two_cores && w < 160 && sp + 1 < m && xs1[sp + 1] - xs0[sp + 1] + 1 < 160 && hd_buffers() >= 2;
        if (pair) {
          const int x2 = xs0[sp + 1], w2 = xs1[sp + 1] - x2 + 1;
          uint16_t *buf, *buf2;
          hd_buffer2(&buf, &buf2);
          job_buf = buf2, job_y = y, job_rows = rows, job_x0 = x2, job_x1 = xs1[sp + 1], job_bx = x2, job_w = w2;
          xSemaphoreGive(half_go);
          hb = {buf, y, rows, x0, x1, x0, w};
          clear_part();
          m_draw();
          if (rec_cur) rec_band(1);
          const uint32_t c1 = trace_now();
          trace_span(TR_BAND, c0, b, c1);
          xSemaphoreTake(half_done, portMAX_DELAY);
          const uint32_t c2 = trace_now();
          if (c2 - c1 >= 5) trace_span(TR_WAIT_HALF, c1, b, c2);
          band_us += c2 - c0;
          if (chase) wait_until(scan + (uint32_t)(BAND_PASSED * row_us) + 40);  // текущий проход миновал пачку
          hd_send(x0, y, w, rows);
          hd_send(x2, y, w2, rows);
          bands += 2, px += (w + w2) * rows;
          sp++;
          continue;
        }
        uint16_t *buf = hd_buffer();
        if (cfg.two_cores && w >= 160) {  // широкий отрезок — пополам; граница — туда, где работы меньше
          // Своя граница из прошлых кадров — если свежая (делилась в одном из 3 прошлых). Нет — граница пачки выше в
          // этом же кадре: картинка по высоте похожа. С середины первый кадр открытия WearLab №67 (новый экран справа,
          // всё полупрозрачное) — правое ядро 26 мс, левое 8: кадр 28–30 мс и изредка разрыв
          const bool fresh = frame_seq - split_seq[b] <= 3;
          int sx = fresh && split[b] > x0 + 32 && split[b] < x1 - 32 ? split[b]
                   : carry >= 0                                       ? constrain(carry, x0 + 32, x1 - 32) & ~1
                                                                      : ((x0 + x1) / 2) & ~1;
          job_buf = buf, job_y = y, job_rows = rows, job_x0 = sx, job_x1 = x1, job_bx = x0, job_w = w;
          xSemaphoreGive(half_go);
          hb = {buf, y, rows, x0, sx - 1, x0, w};
          clear_part();
          m_draw();
          if (rec_cur) rec_band(1);
          const uint32_t c1 = trace_now();
          trace_span(TR_BAND, c0, b, c1);
          xSemaphoreTake(half_done, portMAX_DELAY);
          const uint32_t c2 = trace_now();
          if (c2 - c1 >= 5) trace_span(TR_WAIT_HALF, c1, b, c2);
          const int left = c1 - c0, right = job_us, tot = left + right;
          const int step = tot > 0 ? constrain((int)((left - right) * (float)w / (2.0f * tot)), -64, 64) : 0;
          split[b] = constrain(sx - step, x0 + 32, x1 - 32) & ~1, split_seq[b] = frame_seq, carry = split[b];
        } else {
          hb = {buf, y, rows, x0, x1, x0, w};
          clear_part();
          m_draw();
          if (rec_cur) rec_band(1);
          trace_span(TR_BAND, c0, b);
        }
        band_us += trace_now() - c0;
        if (chase) wait_until(scan + (uint32_t)(BAND_PASSED * row_us) + 40);  // текущий проход миновал пачку
        hd_send(x0, y, w, rows);
        bands++, px += w * rows;
      }
      band_cost[b] = band_cost[b] * 0.5f + 0.5f * (float)band_us;
#endif
    }
    uint32_t frame_us = 0, missed = 0;
    if (heavy_req) heavy_req = bands ? 0 : heavy_req - 1;
    if (bands) {
      const uint32_t f0 = trace_now();
      hd_wait_idle();
      trace_span(TR_FINISH, f0);
      frame_us = trace_now() - t0;
      missed = (int32_t)(te - plan_te) > 0 ? te - plan_te : 0;  // кадр начался позже своего TE
      trace_span(TR_FRAME, t0, min(missed, (uint32_t)255) | (chase ? 256 : 0), t0 + frame_us);
      stats.drawn++, stats.bands += bands, stats.px += px, stats.sum_us += frame_us, stats.missed += missed;
      stats.chased += chase;
      stats.max_us = max(stats.max_us, frame_us);
      // Показан не тем проходом, по которому считалось его время: впереди не успел (прошлый кадр — дважды) или начат
      // поздно
      last_show = te + chase;
      stats.late += last_show != plan_show;
#ifdef HALO_CPU_PACE
      if (frame_us > (chase ? 16500 : 13500) || missed || last_show != plan_show) cpu_fast();
#endif
      // Вслед за проходом — до конца движения; обратно впереди — только после полсекунды лёгких кадров подряд
      roomy = light ? roomy + 1 : 0;
      sticky = chase && roomy < 30;
      still = 0;
    } else if (++still >= 6) {
      // Ничего не движется 0,1 с — сменить способ можно незаметно. Пустой тик-другой — ещё не конец движения: лента
      // встала, а время сверху начинает возвращаться через 1–3 тика (первые шаги — меньше пикселя), пружина у края
      // доходит рывками по пикселю. Раньше способ сбрасывался на первом же пустом тике: следующий кадр планировался
      // «впереди», а рисовался всё равно вслед (верх экрана впереди не успеть) — показан на проход позже своего
      // времени, а следующий за ним шагнул на два кадра (WearLab, №7: «позже на проход» 3 на бросок)
      sticky = false, roomy = 0;
    }
    if (rec_cur && bands) {
      if (!rec_over) {
        const uint32_t v[1] = {frame_us};
        rec_put(1, 'E', v, 1, missed);
        rec_no++;
      }
      if (rec_over || --rec_left <= 0) {
        if (rec_over) LOG("rec: memory is full after %u frames\n", (unsigned)rec_no);
        rec_left = 0;
      }
    }
    rec_cur = false;
    hp_frame_end();  // скетч попросил уснуть (halo_sleep) — здесь: кадр уже на экране, шина свободна

    // План следующего кадра: начать с ближайшего TE (уже пришёл — сразу), способ — как сейчас. Два кадра в один проход
    // не ставим: после «вслед» кадр «впереди» ждёт ещё один TE
    const uint32_t p0 = trace_now();
    uint32_t te_now, te_now_t;
    hd_te_snapshot(&te_now, &te_now_t);
    plan_chase = sticky;
    plan_te = te_now != te ? te_now : te_now + 1;
    if ((int32_t)(plan_te + plan_chase - last_show) <= 0) plan_te = last_show + 1 - plan_chase;
    plan_show = plan_te + plan_chase;
    // Время анимации — начало прохода, который покажет кадр. Нет сигнала TE (панель молчит) — часы платы, как раньше
    const uint32_t te_per = hd_te_period(), show_prev = show_t;
    show_t = te_per ? te_now_t + (plan_show - te_now) * te_per + hd_te_blank() : p0;
    trace_mark(TR_CLOCK, (uint16_t)constrain((int32_t)(show_t - p0), 0, 65535), plan_chase);
    // Палец — за (среднее «расчёт → показ» + 8 мс) до показа: шаг ровно как у кадров, и почти всегда между двумя
    // отчётами тача (они раз в ~10 мс, не в такт экрану). Среднее, а не текущее: иначе шаг гулял бы с ценой кадра
    lead_avg += (constrain((int32_t)(show_t - p0), 0, 50000) - lead_avg) * 0.05f;
    hf_finger_t = show_t - (uint32_t)(lead_avg + 8000);
    // Виртуальное время — в паузе только по шагам (ровно 1/60 с)
    float dt = constrain((int32_t)(show_t - show_prev) / 1e6f, 0.001f, 0.1f);
    frame_new = !vt_paused || vt_steps > 0;
    if (vt_paused && frame_new) vt_steps--, trace_mark(TR_STEP, vt_steps);
    if (vt_paused || vt_fixed) dt = 1.0f / 60;
    if (frame_new) {
      m_clock += (uint32_t)(dt * 1e6f + 0.5f);
      frame_clock = (uint32_t)m_clock;
      halo_subpixel = false;  // каждый кадр заново: кому нужно — ставит в update
      m_update(vt_paused || vt_fixed ? dt : dt * slowmo);
      const uint32_t u = trace_now() - p0;
      trace_span(TR_PREPARE, p0, 0, p0 + u);
      stats.update_us += u, stats.update_max = max(stats.update_max, u);
    }
    // Кадр, задуманный впереди следующего прохода, впереди не успеет (подсказка halo_heavy или оценка по ценам пачек):
    // начать его сразу — вслед за проходом, который идёт сейчас. Покажет его тот же проход, что и по плану: время
    // анимации верное, прошлый кадр не висит дважды. Раньше он ждал TE и шёл вслед уже за следующим проходом — на
    // проход позже. Так было в начале каждого тяжёлого движения, перед которым что-то менялось впереди (нажатие на
    // карточку ленты — потом лента поехала: «показан дважды 1» на бросок), а следующий кадр шагал на два
#ifndef HALO_NO_TE
    if (!plan_chase && plan_te == te_now + 1 && te_per) {
      HaloSpans dd[HALO_BANDS];
      portENTER_CRITICAL(&dmg_mux);
      memcpy(dd, dmg, sizeof(dd));
      portEXIT_CRITICAL(&dmg_mux);
      bool any = false;
      for (int b = 0; b < HALO_BANDS; b++) any |= dd[b].n > 0;
      const uint32_t bl = hd_te_blank();
      const float rus = (float)(te_per - bl) / SCAN_ROWS;
      uint32_t te_c, te_c_t;
      hd_te_snapshot(&te_c, &te_c_t);
      // Цены пачек могут быть от прошлой картинки (подсказку для того и зовут) — оценка вслед с запасом 1,5
      if (any && te_c == te_now && (heavy_req || !fits_ahead(dd, 30, bl, rus, 1.15f)) &&
          fits_ahead(dd, (float)(trace_now() - te_c_t) + 50, bl, rus, 1.5f, (float)te_per))
        plan_te = te_now, plan_chase = true;
    }
#endif
    if (shot_req) {
#ifdef HALO_TALL_BANDS
      if (shot_cols) render_cols(shot_buf, true);
      else
#endif
      render_full(shot_buf, true);
      shot_req = false, shot_ready = true;
    }
    if (bench_ring_req) bench_ring(), bench_ring_req = false;
#ifdef HALO_LANDSCAPE
    if (bench_cols_req) bench_cols(bench_cols_req), bench_cols_req = 0;
#endif
    if (cfg.report_ms && (int32_t)(millis() - report_at) >= 0) {
      // После сна часы прыгают вперёд: пропущенные строки не догонять (было бы по строке в кадр)
      report_at = (int32_t)(millis() - report_at) >= cfg.report_ms ? millis() + cfg.report_ms : report_at + cfg.report_ms;
      if (!report_ready) {
        report = stats, report_ready = true;
        memcpy(hp_report, hp_cyc, sizeof(hp_report));
      }
      stats = {};
      memset(hp_cyc, 0, sizeof(hp_cyc));
    }
    halo_trace_pump();
  }
}

// ---------- Команды ----------
static void cmd_shot(const char *a) {
#ifdef HALO_TALL_BANDS
  shot_cols = !strncmp(a, "cols", 4);
#endif
  if (!shot_buf) shot_buf = (uint16_t *)heap_caps_malloc(HALO_W * HALO_H * 2, MALLOC_CAP_SPIRAM);
  if (!shot_buf) return;
  shot_ready = false, shot_req = true;
  const uint32_t t0 = millis();
  while (!shot_ready && millis() - t0 < 1000) delay(2);
  if (shot_ready) hc_send_image(shot_buf, HALO_W, HALO_H);
}

// bench ring — одно кольцо (r 100, толщина 20) во внутреннюю пачку в разных вариантах: тактов на пиксель кольца
static void bench_ring() {
  static uint16_t *tmp = (uint16_t *)heap_caps_malloc(HALO_ROWS * HALO_W * 2, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  const HaloBand saved = hb;
  const float area = 2 * HALO_PI * 100 * 20;
  struct V {
    const char *name;
    float frac;
    uint32_t track;
  } vs[] = {{"full", 1, 0}, {"arc 0.7", 0.7f, 0}, {"arc 0.7 + track", 0.7f, 0x303030}, {"arc 0.3 + track", 0.3f, 0x303030}};
  for (auto &v : vs) {
    uint32_t cyc = 0;
    for (int y = 0; y < HALO_H; y += HALO_ROWS) {
      hb = {tmp, y, min(HALO_ROWS, HALO_H - y), 0, HALO_W - 1, 0, HALO_W};
      const uint32_t c0 = esp_cpu_get_cycle_count();
      halo_ring(233, 233, 100, 20, v.frac, 0xFF3060, v.track);
      cyc += esp_cpu_get_cycle_count() - c0;
    }
    LOG("bench ring %s: %.2f ms, %.0f cycles/px\n", v.name, cyc / 240000.0f, cyc / area);
  }
  struct R {
    const char *name;
    float x0, y0, x1, y1, r, a;
  } rs[] = {{"panel 466x466 r120", 0, -100, 466, 366, 120, 1}, {"row 300x62 r31", 83, 200, 383, 262, 31, 1},
            {"row 300x62 r31 alpha 0.5", 83, 200, 383, 262, 31, 0.5f}};
  for (auto &v : rs) {
    uint32_t cyc = 0;
    for (int y = 0; y < HALO_H; y += HALO_ROWS) {
      hb = {tmp, y, min(HALO_ROWS, HALO_H - y), 0, HALO_W - 1, 0, HALO_W};
      const uint32_t c0 = esp_cpu_get_cycle_count();
      halo_rrect(v.x0, v.y0, v.x1, v.y1, v.r, 0x202024, v.a);
      cyc += esp_cpu_get_cycle_count() - c0;
    }
    const float area = (v.x1 - v.x0) * (fminf(v.y1, 466) - fmaxf(v.y0, 0));
    LOG("bench rrect %s: %.2f ms, %.1f cycles/px\n", v.name, cyc / 240000.0f, cyc / area);
  }
  hb = saved;
}

#ifdef HALO_LANDSCAPE
// bench cols W (an experiment, 26 Nov 2026): the whole frame as it is drawn now (bands of our rows) against strips of W
// of our columns — the panel's rows, what its pass could be chased by — drawn HALO_ROWS rows at a time (layers keep
// per-row tables of a band's height). One core, in the frame task between frames, nothing sent
static void bench_cols(int W) {
  static uint16_t *tmp = (uint16_t *)heap_caps_malloc(HALO_ROWS * HALO_W * 2, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  if (!tmp || W < 2 || W > HALO_W) return;
  const HaloBand saved = hb;
  const bool hp_was = hp_on;
  const int core = xPortGetCoreID();
  uint32_t k_rows[HP_PARTS], k_tall[HP_PARTS];
  hp_on = true;
  memcpy(k_rows, hp_cyc[core], sizeof(k_rows));
  uint32_t c0 = esp_cpu_get_cycle_count();
  for (int y = 0; y < HALO_H; y += HALO_ROWS) {
    hb = {tmp, y, min(HALO_ROWS, HALO_H - y), 0, HALO_W - 1, 0, HALO_W};
    clear_part();
    m_draw();
  }
  const uint32_t rows_c = esp_cpu_get_cycle_count() - c0;
  for (int i = 0; i < HP_PARTS; i++) k_rows[i] = hp_cyc[core][i] - k_rows[i];
  hp_on = false;
  c0 = esp_cpu_get_cycle_count();
  int calls = 0;
  for (int x = 0; x < HALO_W; x += W)
    for (int y = 0; y < HALO_H; y += HALO_ROWS, calls++) {
      const int x1 = min(x + W - 1, HALO_W - 1);
      hb = {tmp, y, min(HALO_ROWS, HALO_H - y), x, x1, x, x1 - x + 1};
      clear_part();
      m_draw();
    }
  const uint32_t cols_c = esp_cpu_get_cycle_count() - c0;
  // the same strips, each whole in one draw (W × HALO_H rows: a table of a band's rows would overflow — Sunset has its slow way)
  uint32_t tall_c = 0;
  uint16_t *big = (uint16_t *)heap_caps_malloc(W * HALO_H * 2, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  memset(k_tall, 0, sizeof(k_tall));
  if (big) {
    hp_on = true;
    memcpy(k_tall, hp_cyc[core], sizeof(k_tall));
    c0 = esp_cpu_get_cycle_count();
    for (int x = 0; x < HALO_W; x += W) {
      const int x1 = min(x + W - 1, HALO_W - 1);
      hb = {big, 0, HALO_H, x, x1, x, x1 - x + 1};
      clear_part();
      m_draw();
    }
    tall_c = esp_cpu_get_cycle_count() - c0;
    for (int i = 0; i < HP_PARTS; i++) k_tall[i] = hp_cyc[core][i] - k_tall[i];
    free(big);
  }
  // single shapes: rows against tall strips (the same pixels)
  struct Sh {
    const char *name;
    float x0, y0, x1, y1, r;
  } shs[] = {{"pill 458x100 r50", 22, 94, 480, 194, 50}, {"half pill 230x100", 22, 220, 252, 320, 50}, {"ground 504x128 r64", -1, 282, 503, 410, 64},
             {"tile 146x100 r27", 22, 130, 168, 230, 27}, {"middle only r50", -1000, 94, 1500, 194, 50}, {"rect r0", 22, 94, 480, 194, 0}};
  uint16_t *big2 = (uint16_t *)heap_caps_malloc(16 * HALO_H * 2, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  for (auto &v : shs) {
    uint32_t cr = 0, cs = 0;
    for (int y = 0; y < HALO_H; y += HALO_ROWS) {
      hb = {tmp, y, min(HALO_ROWS, HALO_H - y), 0, HALO_W - 1, 0, HALO_W};
      const uint32_t q = esp_cpu_get_cycle_count();
      halo_rrect(v.x0, v.y0, v.x1, v.y1, v.r, 0x403020, 1);
      cr += esp_cpu_get_cycle_count() - q;
    }
    for (int x = 0; big2 && x < HALO_W; x += 16) {
      const int x1 = min(x + 15, HALO_W - 1);
      hb = {big2, 0, HALO_H, x, x1, x, x1 - x + 1};
      const uint32_t q = esp_cpu_get_cycle_count();
      halo_rrect(v.x0, v.y0, v.x1, v.y1, v.r, 0x403020, 1);
      cs += esp_cpu_get_cycle_count() - q;
    }
    LOG("  shape %s: rows %.3f ms, strips %.3f ms\n", v.name, cr / 240000.0f, cs / 240000.0f);
  }
  free(big2);
  hp_on = hp_was;
  hb = saved;
  static const char *const N[HP_PARTS] = {"text", "mask", "image", "rrect", "circle", "ring", "arc", "edge", "pixels", "clear", "-"};
  for (int i = 0; i < HP_PARTS; i++)
    if (k_rows[i] > 24000 || k_tall[i] > 24000)
      LOG("  %s: rows %.2f ms, whole strips %.2f ms\n", N[i], k_rows[i] / 240000.0f, k_tall[i] / 240000.0f);
  LOG("bench cols %d: rows %.2f ms, strips %.2f ms (%d draws), x%.2f; whole strips %.2f ms, x%.2f\n", W, rows_c / 240000.0f,
      cols_c / 240000.0f, calls, (float)cols_c / (rows_c ? rows_c : 1), tall_c / 240000.0f, (float)tall_c / (rows_c ? rows_c : 1));
}
#endif

static volatile bool bench_req;
static void cmd_bench(const char *a) {  // весь кадр одним ядром, без вывода — сколько стоит рисование
  if (!strcmp(a, "ring")) {  // в задаче кадров, между кадрами: её никто не перебивает
    bench_ring_req = true;
    return;
  }
#ifdef HALO_LANDSCAPE
  if (!strncmp(a, "cols", 4)) return (void)(bench_cols_req = a[4] ? atoi(a + 4) : 16);
#endif
  static uint16_t *dummy;
  vt_paused = true;  // состояние не меняется, пока меряем
  delay(40);
  const uint32_t t0 = trace_now();
  for (int k = 0; k < 5; k++) render_full(dummy, false);
  LOG("bench: full frame on one core %.2f ms\n", (trace_now() - t0) / 5000.0f);
  vt_paused = false;
}

void halo_heavy() {
  heavy_req = 4;
}

void halo_brightness(uint8_t level) {
  bright_req = level;
}

void halo_display_on(bool on) {
  disp_on = on, power_req = on;
}

bool halo_display_is_on() {
  return disp_on;
}

// Кнопка BOOT — GPIO0 (нажата — 0): нажатие засчитывается, когда она нажата два кадра подряд после двух отпущенных
// (дребезг контактов — короче кадра). Команда boot — то же нажатие из порта. Держат дольше HALO_BOOT_LONG_MS — ещё и
// долгое (halo_boot_long), и у нажатия, которым её разбудили, тоже
static bool boot_swallow;  // BOOT разбудила плату (halo_power.cpp): это нажатие уже «засчитано»
static bool boot_down, boot_long_done = true;
static uint32_t boot_down_ms;

void hf_swallow_boot() {
  boot_swallow = true;
}

bool halo_boot_click() {
  static uint8_t hist = 0xFF;
  hist = hist << 1 | (gpio_get_level(GPIO_NUM_0) ? 1 : 0);
  if (boot_cmd) return boot_cmd = false, true;
  if (boot_swallow) boot_swallow = false, boot_down = true, boot_down_ms = millis(), boot_long_done = false;
  if (!boot_down && (hist & 3) == 0) return boot_down_ms = millis(), boot_long_done = false, boot_down = true;
  if (boot_down && (hist & 3) == 3) boot_down = false, boot_long_done = true;
  return false;
}

bool halo_boot_long() {
  if (boot_long_cmd) return boot_long_cmd = false, true;
  if (boot_long_done || !boot_down || millis() - boot_down_ms < HALO_BOOT_LONG_MS) return false;
  return boot_long_done = true;
}

bool halo_begin(HaloUpdate update, HaloDraw draw, const HaloConfig &c) {
  cfg = c;
  m_update = update;
  m_draw = draw;
#ifdef HALO_BOARD_AMOLED206
  hp_dsleep_boot();  // (dsleep's wake-up: a note of the battery and asleep again — before anything is started)
#endif
  hc_begin(cfg.name);
  if (hc_safe_mode()) return false;
  if (!hd_begin(cfg.bus_hz, cfg.buffers, cfg.brightness)) return hc_boot_done(), false;
  hc_stage(4);
  if (cfg.touch) ht_begin(), ha_codecs_down();
#ifdef HALO_RTC_PCF85063
  hr_begin();  // (the 1.75's clock chip: on the touch's I2C bus — after ht_begin)
#endif
  pinMode(0, INPUT_PULLUP);  // кнопка BOOT
#ifdef HALO_PIN_PWR
  gpio_wakeup_disable((gpio_num_t)HALO_PIN_PWR);  // (a crash in sleep leaves it "wake on level")
  pinMode(HALO_PIN_PWR, INPUT);
#endif
  hc_stage(5);
  hc_boot_done();
  hu_begin();
  half_go = xSemaphoreCreateBinary();
  half_done = xSemaphoreCreateBinary();
  halo_trace_name(TR_FRAME, "frame", 'X');
  halo_trace_name(TR_PREPARE, "prepare", 'X');
  halo_trace_name(TR_BAND, "band", 'X');
  halo_trace_name(TR_WAIT_HALF, "wait right half", 'X');
  halo_trace_name(TR_FINISH, "last band out", 'X');
  halo_trace_name(TR_REC, "rec", 'X');
  halo_trace_name(TR_STEP, "step", 'i');
  halo_trace_name(TR_CLOCK, "clock", 'i');  // перед update: через сколько мкс экран покажет кадр; 1 — вслед за проходом
  halo_command("shot", cmd_shot);
  halo_command("bench", cmd_bench);
  halo_command("rec", cmd_rec);
  halo_command("pause", [](const char *) { vt_steps = 0, vt_paused = true; });
  halo_command("resume", [](const char *) { vt_steps = 0, vt_paused = false; });
  halo_command("step", [](const char *a) { vt_steps += max(1, atoi(a)), vt_paused = true; });
#ifdef HALO_BOARD_AMOLED206
  halo_command("lcdcmd", [](const char *a) {  // (debug) lcdcmd C [D1 … D4] — a panel command, hex, 0…4 bytes of data (the
                                              // partial area 30 / 31: start high, start low, end high, end low)
    unsigned c = 0, d[4] = {0, 0, 0, 0};
    const int n = sscanf(a, "%x %x %x %x %x", &c, &d[0], &d[1], &d[2], &d[3]);
    if (n < 1) return;
    hf_panel_cmd((uint8_t)c, (d[0] & 0xFF) | (d[1] & 0xFF) << 8 | (d[2] & 0xFF) << 16 | (d[3] & 0xFF) << 24, n - 1);
    LOG("lcdcmd 0x%02x + %d bytes\n", c, n - 1);
  });
  halo_command("usbkick", [](const char *) {  // (debug) the board "unplugged" from USB a moment — its port comes back
    LOG("usb: off a moment and on again (by hand)\n");
    delay(50);  // (the line out first)
    hp_usb_kick();
  });
  halo_command("vlog", hp_vlog_cmd);  // (debug) vlog — the battery's voltage at every look asleep; vlog clear
  halo_command("sbench", hp_sbench_cmd);  // (debug) sbench D N flags,… — sleep's variants by the battery's voltage
  halo_command("i2creg", [](const char *a) {  // (debug) i2creg A R — read any chip of the bus, i2creg A R V — write; hex
    unsigned ad = 0, r = 0, v = 0;
    const int n = sscanf(a, "%x %x %x", &ad, &r, &v);
    HaloI2c d = n >= 2 ? (HaloI2c)ht_i2c_device((uint8_t)ad) : nullptr;
    if (!d) return (void)LOG("i2creg A R [V] — hex\n");
    if (n == 3) halo_i2c_write(d, (uint8_t)r, (uint8_t)v);
    uint8_t b = 0;
    const bool ok = halo_i2c_read(d, (uint8_t)r, &b, 1);
    LOG("i2creg 0x%02x 0x%02x = 0x%02x%s\n", ad, r, b, ok ? "" : " (no answer)");
  });
  halo_command("dsleep", hp_dsleep_cmd);  // (debug) dsleep M N — the chip's deep sleep as the zero for the sleep's cost
  halo_command("drain", hp_drain_cmd);  // (debug) drain S M — the current while really asleep, three parts (halo_power.cpp)
  halo_command("audio", [](const char *a) {  // (debug) audio — the bus's state; audio keep on|off; audio off — now
    if (!strncmp(a, "keep", 4)) return halo_audio_keep(!strstr(a, "off"));
    if (!strcmp(a, "off")) return halo_audio_park();
    static const char *const st[] = {"never started", "on", "off (idle)"};
    LOG("audio: %s; internal %u KB free (largest %u KB)\n", st[halo_audio_state()],
        (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
        (unsigned)(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) / 1024));
  });
#else
  halo_command("lcdcmd", [](const char *a) {  // (debug) lcdcmd C [D] — a panel command, hex (its power modes by hand)
    unsigned c = 0, d = 0;
    const int n = sscanf(a, "%x %x", &c, &d);
    if (n < 1) return;
    raw_req = (int)(c << 9 | (n == 2 ? 0x100 | (d & 0xFF) : 0));
    LOG("lcdcmd 0x%02x%s\n", c, n == 2 ? " + data" : "");
  });
#endif
  halo_command("clock", [](const char *a) { vt_fixed = !strcmp(a, "fixed"); });
  halo_command("slow", [](const char *a) { slowmo = 1 / constrain(atof(a), 1.0f, 100.0f); });
  halo_command("bright", [](const char *a) { halo_brightness(atoi(a)); });
  halo_command("boot", [](const char *a) { (strstr(a, "long") ? boot_long_cmd : boot_cmd) = true; });
  halo_command("redraw", [](const char *) { halo_damage_all(); });
  halo_command("prof", [](const char *) { hp_on = !hp_on; });
  if (cfg.two_cores) xTaskCreatePinnedToCore(helper_task, "halo_helper", 4096, nullptr, 10, nullptr, 0);
  xTaskCreatePinnedToCore(frame_task, "halo_frames", 6144, nullptr, 5, nullptr, 1);
  LOG("halo: started, free internal %u KB, psram %u KB\n", heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024,
      heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024);
  return true;
}

void halo_loop() {
  hc_loop();
#ifdef HALO_RTC_PCF85063
  hr_tick();
#endif
  if (report_ready) {
    const Stats &s = report;
    const float sec = cfg.report_ms / 1000.0f;
    if (s.drawn)
      LOG("%s: %.0f fps drawn of %.0f (%lu%% behind the scan), frame %.2f ms (max %.2f), %.1f bands %.0f%% of "
          "screen, update %.2f ms (max %.2f), missed %lu, late %lu\n", cfg.name, s.drawn / sec, s.ticks / sec,
          (unsigned long)(100 * s.chased / s.drawn), s.sum_us / 1000.0f / s.drawn, s.max_us / 1000.0f,
          (float)s.bands / s.drawn, 100.0f * s.px / s.drawn / (HALO_W * HALO_H),
          s.update_us / 1000.0f / max((uint32_t)1, s.ticks), s.update_max / 1000.0f, (unsigned long)s.missed,
          (unsigned long)s.late);
    else
      LOG("%s: idle (%.0f ticks/s), update %.2f ms\n", cfg.name, s.ticks / sec, s.update_us / 1000.0f / max((uint32_t)1, s.ticks));
    if (hp_on && s.drawn) {  // мс на нарисованный кадр: ядро 1 / ядро 0
      static const char *const N[HP_PARTS] = {"text", "mask", "image", "rrect", "circle", "ring", "arc", "edge", "pixels", "clear", "-"};
      char line[280];
      for (int half = 0; half < 2; half++) {  // (двумя строками: длинную LOG обрезал — после «pixels» было не видно)
        int n = snprintf(line, sizeof(line), "%s prof ms/frame (core1/core0):", cfg.name);
        for (int i = half ? 6 : 0; i < (half ? HP_PARTS - 1 : 6); i++)
          n += snprintf(line + n, sizeof(line) - n, " %s %.2f/%.2f", N[i], hp_report[1][i] / 240000.0f / s.drawn,
                        hp_report[0][i] / 240000.0f / s.drawn);
        LOG("%s\n", line);
      }
    }
    report_ready = false;
  }
  delay(5);
}

#endif  // CONFIG_IDF_TARGET_ESP32S3
