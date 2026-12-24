// Звук для Halo: динамик через кодек ES8311 (I2C 0x18 — на шине тача) и усилитель (GPIO46), два микрофона через
// АЦП ES7210 (I2C 0x40).
//
// I2S (драйвер ESP-IDF i2s_std): ESP32 ведёт шину — MCLK = 256·fs на GPIO16, BCLK 9, LRCK 45, данные 8 (→ ES8311) и
// 10 (← ES7210); 16 бит, стерео (в динамик — в оба канала одно и то же: он один). Кодеки — ведомые на одних тактах,
// поэтому приём — пара к передаче на том же порту: i2s_new_channel сразу с обоими (полный дуплекс). Приём
// инициализируется, когда понадобился микрофон: поздний канал пары драйвер делает ведомым на BCLK/LRCK передачи
// (общие внутри I2S0). Но MCLK после этого идёт от делителя приёма (i2s_hal_set_rx_clock, частота та же), поэтому канал
// приёма не удаляется никогда: с ним остановился бы MCLK, а с ним и динамик. Регистры ES8311 — из драйвера Espressif
// (es8311.c, Apache-2.0; он же в lib/AmoledAudio): сброс, тактирование для MCLK = 256·fs (одинаковое для
// 16 000…48 000 Гц), формат 16 бит, питание ЦАП и выхода, громкость — регистр 0x32. ES7210 — из es7210.cpp там же.
//
// Звук даёт скетч: задача звука (ядро 0) зовёт fill(buf, n) — n отсчётов моно; вернул меньше n — дальше тишина.
// Пока тишина дольше 150 мс — усилитель выключен (динамик не шипит), задача спит по 10 мс, а DMA сам шлёт нули. Буфер
// DMA — 6 × 256 кадров (~70 мс при 22 050 Гц): запись во флеш (настройки) на миг останавливает задачи из флеша, звук
// за это время доигрывает из буфера. Микрофон: та же задача на каждом круге забирает из DMA приёма всё, что пришло
// (не ждёт), в кольцо в PSRAM, halo_mic_read — из кольца. DMA приёма — тоже 6 × 256 отсчётов (моно, 3 КБ): задача
// может опоздать на ~80 мс при 16 000 Гц, дальше пропадает самое старое.
// The 1.8 (HALO_MIC_ES8311) has no ES7210: its one microphone is the ES8311's own ADC (MIC1P/N), on GPIO10 as well —
// the same sample in both slots of a frame, so the pairs below are averaged as they are on the 1.75C.
// The 1.43C has the 1.75C's two chips on its own pins, behind an LDO of their own (HALO_PIN_AUDIO_EN: audio_power), and
// the 2.06's way with them when idle (HALO_AUDIO_PARK).
#include <sdkconfig.h>
#if CONFIG_IDF_TARGET_ESP32S3 && !defined(HALO_BOARD_WT32SC01P) && !defined(HALO_BOARD_LCD4B) && !defined(HALO_BOARD_GUITION4848) && !defined(HALO_BOARD_S3GEEK)  // this board's port: other boards build their own
#include "halo_s3.h"

#include <driver/gpio.h>
#include <driver/i2c_master.h>
#include <driver/i2s_std.h>
#include <esp_heap_caps.h>

#define FRAMES 256
#define MIC_RING 16384  // отсчётов (32 КБ PSRAM): ~1 с при 16 000 Гц; степень двойки
#define MIC_GAIN 10     // усиление ES7210 шагами по 3 дБ: 10 — 30 дБ (как в AmoledAudio; тишина ≈ −61 дБ)
static i2s_chan_handle_t tx, rx;  // tx ≠ nullptr — шина запущена целиком
static i2c_master_dev_handle_t es, adc;
static HaloAudioFill fill_cb;
static int rate;
static volatile int volume = 60;
static volatile bool vol_dirty;
// Микрофон: кольцо пишет задача звука (ring_head), читает halo_mic_read (ring_tail)
static volatile bool rx_ready;  // канал приёма инициализирован (DMA выделен)
static volatile bool mic_want;  // halo_mic_begin / halo_mic_end
static bool rx_on;              // the receiving channel runs (parked boards: till bus_park — MCLK comes from its divider)
static bool mic_run;            // задача звука: приём включён (включает и выключает только она — она же читает)
static int16_t *ring;
static volatile uint32_t ring_head;
static uint32_t ring_tail, mic_lost;
static volatile float mic_level = -90, mic_level1 = -90, mic_level2 = -90;  // оба вместе, MIC1, MIC2
static void mic_codec_off();
#ifdef HALO_AUDIO_PARK
// The bus off when idle (1 Dec 2026, the 2.06's night: the agent's microphone used once at 02:29 — the codec stayed
// powered and the I2S pair with its DMA stayed taken till a restart: ES8311 ~8 mA by its datasheet, and ~15 KB of
// internal memory that Bluetooth then lacked — the weather station's exchange hung in BLEDevice::init, the board held
// awake). Now: no microphone and ~2 s of silence — the amplifier off (as before), both codecs powered down (ES8311 as
// Espressif's es8311_suspend: the state machine off, all its resets on, 0x0D back to its reset 0xFC — 0 uA by the
// datasheet; ES7210 as es7210_stop), the I2S pair deleted (its DMA back to internal memory), its pins held low. The task
// stays: the next sound (its fill) or microphone brings the bus up again — audio_start, ~30 ms of I2C.
// halo_audio_keep(true) — the bus stays up as before (the drain test's "as at night"); halo_audio_park() — off now
static SemaphoreHandle_t bus_mx;           // the pair is made, used and freed under it (the task, mic begin / end)
static bool task_up, ever_up;              // the audio task is there (it goes when the bus is off and no sound waits)
#ifdef HALO_AUDIO_PARK_ASKED  // (the 1.75 G: up when idle unless the firmware asks — halo_audio_keep(false))
static volatile bool park_keep = true, park_now;
#else
static volatile bool park_keep, park_now;  // keep the bus up; park at once (when nothing plays)
#endif
static void bus_park();
static bool audio_start(HaloAudioFill fill, int sample_rate, bool with_rx);
static void bus_mx_make() {  // (the first user makes it: the speaker's task or the microphone's)
  static portMUX_TYPE m = portMUX_INITIALIZER_UNLOCKED;
  if (bus_mx) return;
  SemaphoreHandle_t s = xSemaphoreCreateMutex();
  portENTER_CRITICAL(&m);
  if (!bus_mx) bus_mx = s, s = nullptr;
  portEXIT_CRITICAL(&m);
  if (s) vSemaphoreDelete(s);
}
#endif

#ifdef HALO_PIN_AUDIO_EN
// The 1.43C's codecs have an LDO of their own; a resistor holds its enable pin high, so it is on from the start
// (Waveshare's schematic: 10 k to 3.3 V; both chips answer on a board just started). The pin is held high here as well,
// as Waveshare's BSP does — the level first, then the direction: an output's first level is low. It is never driven
// low: without their power the codecs hold down the I2C bus they share with the touch
static void audio_power() {
  static bool done;
  if (done) return;
  done = true;
  gpio_set_level((gpio_num_t)HALO_PIN_AUDIO_EN, 1);
  gpio_set_direction((gpio_num_t)HALO_PIN_AUDIO_EN, GPIO_MODE_OUTPUT);
  delay(10);
}
#endif

// (the I2C bus is the touch task's too: every exchange under its lock — without it a codec's power-down was lost now and
// then)
static void es_w(uint8_t r, uint8_t v) {
  const uint8_t b[2] = {r, v};
  ht_bus_lock();
  i2c_master_transmit(es, b, 2, 20);
  ht_bus_unlock();
}

static uint8_t es_r(uint8_t r) {
  uint8_t v = 0;
  ht_bus_lock();
  i2c_master_transmit_receive(es, &r, 1, &v, 1, 20);
  ht_bus_unlock();
  return v;
}

#ifndef HALO_MIC_ES8311  // (the ES7210's)
static void adc_w(uint8_t r, uint8_t v) {
  const uint8_t b[2] = {r, v};
  ht_bus_lock();
  i2c_master_transmit(adc, b, 2, 20);
  ht_bus_unlock();
}

static uint8_t adc_r(uint8_t r) {
  uint8_t v = 0;
  ht_bus_lock();
  i2c_master_transmit_receive(adc, &r, 1, &v, 1, 20);
  ht_bus_unlock();
  return v;
}
#endif

static uint8_t vol_reg(int v) {  // 0..100 → регистр 0x32 (как es8311_voice_volume_set: 0 — тишина, 100 — +32 дБ)
  return v <= 0 ? 0 : (uint8_t)(v * 256 / 100 - 1);
}

// Всё, что пришло с микрофонов, — в кольцо (прямо из DMA, не ждёт); громкость — по последнему куску
// Приём, хоть и настроен на моно, приносит оба слота кадра LRCK — левый, правый, левый… (замер 2026-11-05: 42 970
// отсчётов в секунду на шине 22 050, и когда шину запускал микрофон, и когда динамик; видимо, в паре каналов слоты
// приёма — как у передачи, стерео). Это и есть оба микрофона: ES7210 кладёт АЦП 1 (MIC1) в левый слот SDOUT1, АЦП 2
// (MIC2) — в правый. Берём их среднее: голос у обоих один, а собственный шум у каждого свой — вместе на ~3 дБ тише
// (замер: каждый −50 дБ в комнате, их разница (L−R)/2 — −66…−72 дБ: два разных микрофона, слышат одно и то же).
// Пара может разорваться между чтениями: левый отсчёт ждёт правого в mic_carry
static bool mic_half;  // левый отсчёт пары уже прочитан и ждёт в mic_carry
static int16_t mic_carry;
static void mic_pull() {
  for (;;) {
    const uint32_t h = ring_head, at = h & (MIC_RING - 1);
    const int room = min(FRAMES, (int)(MIC_RING - at));  // до конца кольца
    size_t got = 0;
    i2s_channel_read(rx, ring + at, room * 2, &got, 0);
    const int raw = got / 2;
    if (raw <= 0) return;
    int n = 0, i = 0;
    float s1 = 0, s2 = 0;
    auto pair = [&](int l, int r) {  // (на месте: пишем в n ≤ i, уже прочитанное)
      ring[at + n++] = (int16_t)((l + r) >> 1);
      s1 += (float)l * l, s2 += (float)r * r;
    };
    if (mic_half) mic_half = false, pair(mic_carry, ring[at]), i = 1;
    for (; i + 1 < raw; i += 2) pair(ring[at + i], ring[at + i + 1]);
    if (i < raw) mic_carry = ring[at + i], mic_half = true;
    float s = 0;
    for (int k = 0; k < n; k++) {
      const float v = ring[at + k];
      s += v * v;
    }
    mic_level = s > 0 && n ? fmaxf(-90, 10 * log10f(s / n) - 90.309f) : -90;  // 90,309 = 20·lg 32768
    mic_level1 = s1 > 0 && n ? fmaxf(-90, 10 * log10f(s1 / n) - 90.309f) : -90;
    mic_level2 = s2 > 0 && n ? fmaxf(-90, 10 * log10f(s2 / n) - 90.309f) : -90;
    __atomic_store_n(&ring_head, h + n, __ATOMIC_RELEASE);
    if (raw < room) return;
  }
}

// Sound holds the board up, from its first sample till ~2 s after its last (a pause between two tracks is not its end).
// Without it the music stopped as soon as Always On really slept — on battery, 15 s after a touch
static void play_hold(bool on) {  // (the audio task only)
  static bool held;
  if (on != held) held = on, halo_stay_awake(on);
}
#ifdef HALO_AUDIO_PARK
static void audio_task(void *) {
  static int16_t mono[FRAMES], st[FRAMES * 2];
  bool pa = false;
  int silent = 1 << 30;  // отсчётов тишины подряд
  for (;;) {
    xSemaphoreTake(bus_mx, portMAX_DELAY);
    int n = -1;  // (−1 — fill not asked yet this round)
    if (!tx && !fill_cb) {  // parked, no sound to wait for: the task goes (the microphone makes it again — audio_start)
      task_up = false;
      xSemaphoreGive(bus_mx);
      // Parked till audio_start wakes it — not deleted (9 Dec 2026: vTaskDeleteWithCaps(self) hung IDF's clean-up task
      // in a critical section, the interrupt watchdog reset the watch). Its 3 KB of stack are PSRAM; its TCB stays
      ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
      pa = false, silent = 1 << 30;  // (as a new task starts)
      continue;
    }
    if (!tx) {   // parked: the sound's first samples bring the bus up (the microphone brings it up itself)
      n = fill_cb ? fill_cb(mono, FRAMES) : 0;
      if (n > 0 && !audio_start(nullptr, rate, false)) n = 0;  // (no bus — these samples lost)
      if (n <= 0) {
        xSemaphoreGive(bus_mx);
        vTaskDelay(pdMS_TO_TICKS(10));
        continue;
      }
      pa = false, silent = 0;
    }
    if (vol_dirty) vol_dirty = false, es_w(0x32, vol_reg(volume));
    if (rx_ready && mic_want != mic_run) {
      mic_run = mic_want;
      if (mic_run) {
        mic_half = false;
        if (!rx_on) rx_on = true, i2s_channel_enable(rx);  // (the first sample — the left slot)
      }  // (off — in bus_park only: with it goes MCLK, and a codec without its clock does not go down)
    }
    if (mic_run) mic_pull();
    if (n < 0) n = fill_cb ? fill_cb(mono, FRAMES) : 0;
    if (n <= 0) {
      if (silent < (1 << 30)) silent += FRAMES;
      if (silent > rate * 2) play_hold(false);
      if (pa && silent > rate * 15 / 100) gpio_set_level((gpio_num_t)HALO_PIN_PA, 0), pa = false;
      if (!pa) {  // тихо: DMA сам шлёт нули (auto_clear), задаче — спать; ~2 s of it, no microphone — the bus off
        if (!mic_want && !mic_run && !park_keep && (park_now || silent > rate * 2)) bus_park();
        xSemaphoreGive(bus_mx);
        vTaskDelay(pdMS_TO_TICKS(10));
        continue;
      }
    } else {
      silent = 0, play_hold(true);
      if (!pa) gpio_set_level((gpio_num_t)HALO_PIN_PA, 1), pa = true;
    }
    for (int i = 0; i < FRAMES; i++) st[2 * i] = st[2 * i + 1] = i < n ? mono[i] : 0;
    size_t w = 0;
    i2s_channel_write(tx, st, sizeof(st), &w, pdMS_TO_TICKS(200));
    xSemaphoreGive(bus_mx);
  }
}
#else
static void audio_task(void *) {
  static int16_t mono[FRAMES], st[FRAMES * 2];
  bool pa = false;
  int silent = 1 << 30;  // отсчётов тишины подряд
  for (;;) {
    if (vol_dirty) vol_dirty = false, es_w(0x32, vol_reg(volume));
    if (rx_ready && mic_want != mic_run) {
      mic_run = mic_want;
      if (mic_run) mic_half = false, i2s_channel_enable(rx);  // (the first sample — the left slot)
      else i2s_channel_disable(rx);
    }
    if (mic_run) mic_pull();
    const int n = fill_cb ? fill_cb(mono, FRAMES) : 0;
    if (n <= 0) {
      if (silent < (1 << 30)) silent += FRAMES;
      if (silent > rate * 2) play_hold(false);
      if (pa && silent > rate * 15 / 100) gpio_set_level((gpio_num_t)HALO_PIN_PA, 0), pa = false;
      if (!pa) {  // тихо: DMA сам шлёт нули (auto_clear), задаче — спать
        vTaskDelay(pdMS_TO_TICKS(10));
        continue;
      }
    } else {
      silent = 0, play_hold(true);
      if (!pa) gpio_set_level((gpio_num_t)HALO_PIN_PA, 1), pa = true;
    }
    for (int i = 0; i < FRAMES; i++) st[2 * i] = st[2 * i + 1] = i < n ? mono[i] : 0;
    size_t w = 0;
    i2s_channel_write(tx, st, sizeof(st), &w, pdMS_TO_TICKS(200));
  }
}
#endif

// Канал приёма пары: моно (левый слот — MIC1), BCLK/LRCK — входы с тех же выводов (драйвер делает его ведомым на
// тактах передачи), вывод MCLK не трогаем. С этого момента MCLK — от делителя приёма
static bool rx_init(i2s_chan_handle_t r) {
  i2s_std_config_t sc = {};
  sc.clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG((uint32_t)rate);
  sc.clk_cfg.mclk_multiple = I2S_MCLK_MULTIPLE_256;
  sc.slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_MONO);
  sc.gpio_cfg.mclk = I2S_GPIO_UNUSED, sc.gpio_cfg.bclk = (gpio_num_t)HALO_PIN_BCLK;
  sc.gpio_cfg.ws = (gpio_num_t)HALO_PIN_LRCK, sc.gpio_cfg.dout = I2S_GPIO_UNUSED;
  sc.gpio_cfg.din = (gpio_num_t)HALO_PIN_DIN;
  if (i2s_channel_init_std_mode(r, &sc) != ESP_OK) return LOG("mic: I2S RX FAILED\n"), false;
  rx_ready = true;
  return true;
}

// with_rx — шину запускает микрофон: приём — сразу после передачи, до настройки кодеков (как в AmoledAudio), чтобы
// смена источника MCLK пришлась на время, когда кодеки ещё не настроены
static bool audio_start(HaloAudioFill fill, int sample_rate, bool with_rx) {
  if (tx) {  // шина уже идёт (её мог запустить микрофон — без fill): частота остаётся прежней
    if (!fill_cb) fill_cb = fill;
    if (sample_rate != rate) LOG("audio: already running at %d Hz, not %d\n", rate, sample_rate);
    return true;
  }
#ifdef HALO_PIN_AUDIO_EN
  audio_power();
#endif
  if (!es) es = ht_i2c_device(0x18);  // (there since the start, ha_codecs_down)
  if (!es) {
    LOG("audio: ES8311 NOT FOUND\n");
    return false;
  }
  gpio_set_direction((gpio_num_t)HALO_PIN_PA, GPIO_MODE_OUTPUT);
  gpio_set_level((gpio_num_t)HALO_PIN_PA, 0);
  // I2S: сначала такты (кодеку нужен MCLK, чтобы принять настройки). Пара каналов занимает порт: второй запуск
  // одновременно из другой задачи здесь получит отказ, а не испортит первый
  i2s_chan_config_t cc = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
  cc.dma_desc_num = 6, cc.dma_frame_num = FRAMES, cc.auto_clear = true;
#ifdef HALO_BOARD_AMOLED206
  // The microphone alone wakes the bus (the Agent's question, 8 Dec 2026): a third of the DMA — 4 × 128 frames a way,
  // ~4 KB of internal memory instead of ~12 (32 ms kept; the task comes every ~16 ms). With the phone's link standing
  // only 11–17 KB are left, and the bus at full size failed ("allocate DMA buffer failed", "no microphones")
  if (with_rx && !fill && !fill_cb) cc.dma_desc_num = 4, cc.dma_frame_num = 128;
#endif
#ifdef HALO_AUDIO_PARK_ASKED  // (the 1.75 G with the map and the phone link: the same small bus for the microphone alone —
                              // with the link's Bluetooth on, ~27 KB of internal memory are left; the full bus took 16)
  if (with_rx && !fill && !fill_cb && !park_keep) cc.dma_desc_num = 4, cc.dma_frame_num = 128;
#endif
  i2s_chan_handle_t t = nullptr, r = nullptr;
  if (i2s_new_channel(&cc, &t, &r) != ESP_OK) return LOG("audio: I2S FAILED\n"), false;
#ifdef HALO_AUDIO_PARK
  if (fill_cb) sample_rate = rate;  // (up again: the sound's rate stays — the microphone shares it)
  if (!fill) fill = fill_cb;
#endif
  rate = sample_rate, fill_cb = fill;
  i2s_std_config_t sc = {};
  sc.clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG((uint32_t)rate);
  sc.clk_cfg.mclk_multiple = I2S_MCLK_MULTIPLE_256;
  sc.slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO);
  sc.gpio_cfg.mclk = (gpio_num_t)HALO_PIN_MCLK, sc.gpio_cfg.bclk = (gpio_num_t)HALO_PIN_BCLK;
  sc.gpio_cfg.ws = (gpio_num_t)HALO_PIN_LRCK, sc.gpio_cfg.dout = (gpio_num_t)HALO_PIN_DOUT;
  sc.gpio_cfg.din = I2S_GPIO_UNUSED;
  i2s_channel_init_std_mode(t, &sc);
  if (with_rx) rx_init(r);
  i2s_channel_enable(t);
  // ES8311: сброс и включение, MCLK с вывода, все такты; делители для MCLK = 256·fs (pre_div 1, ×1, adc/dac div 1,
  // одинарная скорость, LRCK = MCLK/256, BCLK = MCLK/4, OSR 0x10)
  es_w(0x00, 0x1F), es_w(0x00, 0x00), es_w(0x00, 0x80);
  es_w(0x01, 0x3F);
  es_w(0x06, es_r(0x06) & ~0x20);                // BCLK не инвертирован
  es_w(0x02, es_r(0x02) & 0x07);                 // pre_div 1, pre_multi ×1
  es_w(0x03, 0x10), es_w(0x04, 0x10), es_w(0x05, 0x00);
  es_w(0x06, (es_r(0x06) & 0xE0) | 0x03);        // BCLK = MCLK / 4
  es_w(0x07, es_r(0x07) & 0xC0), es_w(0x08, 0xFF);  // LRCK = MCLK / 256
  es_w(0x00, es_r(0x00) & 0xBF);                 // ведомый
  es_w(0x09, 0x0C), es_w(0x0A, 0x0C);            // 16 бит на входе и выходе
  es_w(0x0D, 0x01), es_w(0x0E, 0x02), es_w(0x12, 0x00), es_w(0x13, 0x10);  // питание: аналог, ЦАП, выход
  es_w(0x1C, 0x6A), es_w(0x37, 0x08);            // без эквалайзеров
  es_w(0x32, vol_reg(volume));
  rx = r, tx = t;
#ifdef HALO_AUDIO_PARK
  if (task_up) return LOG("audio: on again, %d Hz\n", rate), true;
  task_up = ever_up = true;
#endif
  #ifdef HALO_BOARD_AMOLED206
  // (its stack in PSRAM: 3 KB of internal memory back for Bluetooth — the task makes no flash calls; made once, then
  // parked and woken — audio_task)
  static TaskHandle_t at;
  if (at) xTaskNotifyGive(at);
  else if (xTaskCreatePinnedToCoreWithCaps(audio_task, "halo_audio", 3072, nullptr, 5, &at, 0, MALLOC_CAP_SPIRAM) != pdPASS)
    at = nullptr, task_up = false, LOG("audio: no room for its task\n");
#elif defined(HALO_AUDIO_PARK_ASKED)
  // (the 1.75 G: made once, parked and woken as the 2.06's — a parked task is never deleted, a second one never made;
  // its stack in PSRAM only in a firmware that parks the bus: the others' sound keeps its internal stack)
  static TaskHandle_t at;
  if (at) xTaskNotifyGive(at);
  else if ((park_keep ? xTaskCreatePinnedToCore(audio_task, "halo_audio", 3072, nullptr, 5, &at, 0)
                      : xTaskCreatePinnedToCoreWithCaps(audio_task, "halo_audio", 3072, nullptr, 5, &at, 0, MALLOC_CAP_SPIRAM)) != pdPASS)
    at = nullptr, task_up = false, LOG("audio: no room for its task\n");
#elif defined(HALO_BOARD_AMOLED18)
  static TaskHandle_t at;  // (made once, then parked and woken, as the 2.06's; bus_park runs in it: 3 KB left ~700 bytes)
  if (at) xTaskNotifyGive(at);
  else if (xTaskCreatePinnedToCore(audio_task, "halo_audio", 4096, nullptr, 5, &at, 0) != pdPASS)
    at = nullptr, task_up = false, LOG("audio: no room for its task\n");
#else
  xTaskCreatePinnedToCore(audio_task, "halo_audio", 3072, nullptr, 5, nullptr, 0);
#endif
  LOG("audio: ES8311 ok, %d Hz\n", rate);
  return true;
}

static void codec_down() {
  static const uint8_t down[][2] = {{0x32, 0x00}, {0x17, 0x00}, {0x0E, 0xFF}, {0x12, 0x02}, {0x14, 0x00}, {0x0D, 0xFA},
                                    {0x15, 0x00}, {0x02, 0x10}, {0x00, 0x00}, {0x00, 0x1F}, {0x01, 0x30}, {0x01, 0x00},
                                    {0x45, 0x00}, {0x0D, 0xFC}, {0x02, 0x00}};  // (es8311_suspend)
  for (const auto &d : down) es_w(d[0], d[1]);
}

static void pins_park() {  // the bus's pins held low
  static const int out[] = {HALO_PIN_MCLK, HALO_PIN_BCLK, HALO_PIN_LRCK, HALO_PIN_DOUT};
  for (int p : out) gpio_reset_pin((gpio_num_t)p), gpio_set_direction((gpio_num_t)p, GPIO_MODE_OUTPUT), gpio_set_level((gpio_num_t)p, 0);
  gpio_reset_pin((gpio_num_t)HALO_PIN_DIN), gpio_set_pull_mode((gpio_num_t)HALO_PIN_DIN, GPIO_PULLDOWN_ONLY);
}

// At the start: the codecs off till a sound. They keep what they were doing through a restart — a battery never lets their
// power go: a watch that restarted while it played kept its codec on, 50 mW asleep (24 Dec 2026)
void ha_codecs_down() {
#ifdef HALO_PIN_AUDIO_EN
  audio_power();
#endif
  if (!es) es = ht_i2c_device(0x18);
  if (!es) return;
  gpio_set_direction((gpio_num_t)HALO_PIN_PA, GPIO_MODE_OUTPUT);
  gpio_set_level((gpio_num_t)HALO_PIN_PA, 0);
  codec_down();
#ifndef HALO_MIC_ES8311
  if (!adc) adc = ht_i2c_device(0x40);
  if (adc) mic_codec_off();
#endif
  pins_park();
}

#ifdef HALO_AUDIO_PARK
// The bus off (the audio task, under bus_mx, silent, no microphone): the codecs down while MCLK still runs, then the pair
static void bus_park() {
  gpio_set_level((gpio_num_t)HALO_PIN_PA, 0);
  codec_down();
  if (adc) mic_codec_off();  // (off since halo_mic_end — again, a few bytes)
  if (rx_on) rx_on = false, i2s_channel_disable(rx);
  i2s_channel_disable(tx);
  i2s_del_channel(tx), i2s_del_channel(rx);
  tx = rx = nullptr, rx_ready = false, mic_run = false, park_now = false;
  play_hold(false);
  pins_park();
  LOG("audio: off — idle (codecs powered down, I2S freed; internal %u KB free)\n",
      (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024));
}

void halo_audio_keep(bool keep) {
  park_keep = keep;
  LOG("audio: the bus %s\n", keep ? "kept up when idle (as before 1 Dec 2026)" : "off when idle");
}

void halo_audio_park() {
  park_now = true;
}

int halo_audio_state() {  // 0 — never started, 1 — on, 2 — off (parked)
  return tx ? 1 : ever_up || task_up ? 2 : 0;
}
#endif

bool halo_audio_begin(HaloAudioFill fill, int sample_rate) {
#ifdef HALO_AUDIO_PARK
  bus_mx_make();
  xSemaphoreTake(bus_mx, portMAX_DELAY);
  bool ok = true;
  if (tx) {  // (running: as audio_start's own check)
    if (!fill_cb) fill_cb = fill;
    if (sample_rate != rate) LOG("audio: already running at %d Hz, not %d\n", rate, sample_rate);
  } else if (task_up) {  // (off: the task brings the bus up with the sound's first samples — at its rate)
    if (!fill_cb) fill_cb = fill, rate = sample_rate;
  } else {
    ok = audio_start(fill, sample_rate, false);
  }
  xSemaphoreGive(bus_mx);
  return ok;
#else
  return audio_start(fill, sample_rate, false);
#endif
}

void halo_audio_volume(int v) {
  volume = constrain(v, 0, 100), vol_dirty = true;
}

int halo_audio_get_volume() {
  return volume;
}

// ---------- Микрофоны ----------
// ES7210 — регистры как у es7210_adc_init + config_i2s + set_gain_all + start в lib/AmoledAudio (проверено на плате,
// 16 000 Гц): ведомый; делители для MCLK = 256·fs (adc_div 1, удвоитель, DLL в обход, OSR 32, LRCK = MCLK / 256 —
// одни и те же в таблице драйвера для 16, 44,1 и 48 кГц); 16 бит I2S, АЦП 1–2 → SDOUT1; микрофоны 1–4 (на плате
// два: MIC1 и MIC2 — левый и правый канал)
#ifdef HALO_MIC_ES8311
// The ES8311's ADC, as esp_codec_dev's es8311 driver starts it: the analog microphone (MIC1P/N) with the PGA at 30 dB,
// the ADC's ramp, its digital gain (24 dB), its volume 0 dB. Its power (0x0D, 0x0E) is already on (audio_start)
static void mic_codec_on() {
  es_w(0x14, 0x1A), es_w(0x15, 0x40), es_w(0x16, 0x24), es_w(0x17, 0xBF);
}

static void mic_codec_off() {
  es_w(0x17, 0x00);  // the ADC's volume to nothing (the speaker shares the chip: it stays on)
}
#else
static void mic_codec_on() {
  adc_w(0x00, 0xFF), adc_w(0x00, 0x41);                      // сброс
  adc_w(0x01, 0x1F);                                          // такты выключены, пока настраиваем
  adc_w(0x09, 0x30), adc_w(0x0A, 0x30);                       // время начального состояния и включения
  adc_w(0x40, 0xC3), adc_w(0x41, 0x70), adc_w(0x42, 0x70);    // аналог 3,3 В; смещение микрофонов 2,87 В
  adc_w(0x07, 0x20), adc_w(0x02, 0xC1), adc_w(0x04, 0x01), adc_w(0x05, 0x00);  // OSR, делитель АЦП, LRCK
  adc_w(0x4B, 0x00), adc_w(0x4C, 0x00), adc_w(0x01, 0x00);    // питание смещения, АЦП и усилителей 1–4; такты
  for (int i = 0; i < 4; i++) adc_w(0x43 + i, (adc_r(0x43 + i) & 0xE0) | 0x10 | MIC_GAIN);  // усилитель вкл.
  adc_w(0x11, (adc_r(0x11) & 0x1C) | 0x60), adc_w(0x12, 0x00);  // 16 бит, I2S; АЦП 1–2 → SDOUT1
  adc_w(0x06, 0x00);                                          // из выключенного состояния
  for (int i = 0; i < 4; i++) adc_w(0x47 + i, 0x00);          // микрофоны 1–4
}

static void mic_codec_off() {  // как es7210_stop
  // Reset first: told to go down as its clock stops, the chip now and then stayed half on — its registers all "off", the
  // board 25–30 mW up, asleep too, till a reset (the 2.06, 24 Dec 2026)
  adc_w(0x00, 0xFF), adc_w(0x00, 0x32);
  for (int i = 0; i < 4; i++) adc_w(0x47 + i, 0xFF);
  adc_w(0x4B, 0xFF), adc_w(0x4C, 0xFF), adc_w(0x01, 0x7F), adc_w(0x06, 0x07);
}
#endif

int halo_mic_begin(int sample_rate) {
  if (mic_want) return rate;
#ifdef HALO_PIN_AUDIO_EN  // (the microphone may be the first to use the codecs)
  audio_power();
#endif
#ifndef HALO_MIC_ES8311
  if (!adc) adc = ht_i2c_device(0x40);
  if (!adc) return LOG("mic: ES7210 NOT FOUND\n"), 0;
#endif
  if (!ring) ring = (int16_t *)heap_caps_malloc(MIC_RING * 2, MALLOC_CAP_SPIRAM);
  if (!ring) return LOG("mic: no PSRAM for the ring\n"), 0;
#ifdef HALO_AUDIO_PARK
  bus_mx_make();
  xSemaphoreTake(bus_mx, portMAX_DELAY);
  if ((!tx && !audio_start(nullptr, sample_rate, true)) || (!rx_ready && !rx_init(rx))) return xSemaphoreGive(bus_mx), 0;
#else
  if (!tx && !audio_start(nullptr, sample_rate, true)) return 0;
  // Шина шла и раньше (динамик): приём — сейчас; MCLK переходит на делитель приёма той же частоты на ходу
  if (!rx_ready && !rx_init(rx)) return 0;
#endif
  mic_codec_on();
  ring_tail = __atomic_load_n(&ring_head, __ATOMIC_ACQUIRE), mic_lost = 0;
  mic_level = mic_level1 = mic_level2 = -90;
  mic_want = true;  // приём включит задача звука на следующем круге (≤ 10–16 мс)
#ifdef HALO_AUDIO_PARK
  xSemaphoreGive(bus_mx);
#endif
  halo_stay_awake(true);  // в настоящем сне I2S стоит
#ifdef HALO_MIC_ES8311
  LOG("mic: ES8311 ok, %d Hz\n", rate);
#else
  LOG("mic: ES7210 ok, %d Hz, gain %d dB\n", rate, MIC_GAIN * 3);
#endif
  return rate;
}

int halo_mic_read(int16_t *mono, int n) {
  if (!mic_want || n <= 0) return 0;
  const uint32_t h = __atomic_load_n(&ring_head, __ATOMIC_ACQUIRE);
  // Отстали почти на круг: старое уже перезаписывается — пропустить его (запас в четверть кольца: задача звука
  // может разом дописать весь DMA приёма, пока мы копируем)
  if (h - ring_tail > MIC_RING - MIC_RING / 4) {
    const uint32_t t = h - (MIC_RING - MIC_RING / 4);
    mic_lost += t - ring_tail, ring_tail = t;
  }
  const int k = (int)min((uint32_t)n, h - ring_tail);
  for (int i = 0; i < k; i++) mono[i] = ring[(ring_tail + i) & (MIC_RING - 1)];
  ring_tail += k;
  return k;
}

float halo_mic_db() {
  return mic_want ? mic_level : -90;
}

void halo_mic_db2(float &mic1, float &mic2) {
  mic1 = mic_want ? mic_level1 : -90, mic2 = mic_want ? mic_level2 : -90;
}

void halo_mic_end() {
  if (!mic_want) return;
#ifdef HALO_AUDIO_PARK
  xSemaphoreTake(bus_mx, portMAX_DELAY);
#endif
  mic_want = false;  // приём выключит задача звука на следующем круге
  mic_codec_off();
#ifdef HALO_AUDIO_PARK
  xSemaphoreGive(bus_mx);
#endif
  halo_stay_awake(false);
  if (mic_lost) LOG("mic: %u samples skipped (read too late)\n", (unsigned)mic_lost);
  LOG("mic: off\n");
}

#endif  // CONFIG_IDF_TARGET_ESP32S3
