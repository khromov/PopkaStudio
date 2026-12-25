// The S3 board's own declarations: its pins and what its files give each other. Other boards never see this file.
#pragma once

#include "halo_internal.h"
#include "../esp32_common/halo_esp32.h"

// Пины платы (схема Waveshare ESP32-S3-Touch-AMOLED-1.75C)
// ESP32-S3-Touch-AMOLED-1.75 и -G (с GPS, -DHALO_BOARD_AMOLED175G) — те же чипы, свои сбросы экрана и тача, MCLK,
// и у датчика движения на GPIO21 вывод INT2 (INT1 — на расширителе TCA9554): boards/amoled175g/hardware.md
// ESP32-S3-Touch-AMOLED-2.06 (-DHALO_BOARD_AMOLED206): the same chips but the touch (FT3168 at 0x38), its own pins
// for nearly everything — the block below; boards/amoled206/hardware.md
#if defined(HALO_BOARD_AMOLED206)
#define HALO_PIN_SD0 4
#define HALO_PIN_SD1 5
#define HALO_PIN_SD2 6
#define HALO_PIN_SD3 7
#define HALO_PIN_SCLK 11
#define HALO_PIN_CS 12
#define HALO_PIN_TE 13
#define HALO_PIN_SDA 15
#define HALO_PIN_SCL 14
#define HALO_PIN_TP_INT 38
#define HALO_PIN_BOOT 0
#define HALO_PIN_PWR 10       // SYS_OUT: high while PWR is held (the AXP2101 reports the presses too)
#define HALO_PIN_IMU_INT1 21  // QMI8658 INT1
#define HALO_PIN_RTC_INT 39   // PCF85063 INT
#define HALO_PIN_MOTOR 18     // the vibration motor (through a transistor): high — it runs
#define HALO_PIN_BCLK 41
#define HALO_PIN_LRCK 45
#define HALO_PIN_DOUT 40
#define HALO_PIN_DIN 42
#define HALO_PIN_PA 46
#define HALO_PIN_RST 8
#define HALO_PIN_TP_RST 9
#define HALO_PIN_MCLK 16
#define HALO_IMU_WOM_PIN 0x80  // CAL1_H[7:6]: INT1, starting high
#define HALO_IMU_INT_OUT 0x08  // CTRL1: INT1 output on
#define HALO_IMU_INT_NAME "INT1"
#define HALO_TOUCH_ADDR 0x38
#define HALO_PANEL_X 22  // the panel's first column
#define HALO_RTC_PCF85063 1
#elif defined(HALO_BOARD_AMOLED18)
// ESP32-S3-Touch-AMOLED-1.8, V2 (-DHALO_BOARD_AMOLED18): the CO5300 panel, a Hynitron CST820 touch (I2C 0x15), the
// 1.75C's sound pins but one ES8311 for the speaker and the microphone (no ES7210), and a TCA9554 I/O expander (I2C
// 0x20) with the panel's and the touch's resets, the panel's power and the interrupts of the motion sensor, the clock
// chip and the power chip. The expander's own INT is not wired: none of those reach the ESP32 — the motion sensor's
// wake-on-motion flag is polled over I2C instead (HALO_IMU_POLLED) (Waveshare's schematic; its V2 examples and the
// esp32_s3_touch_amoled_1_8 BSP for the X offset and the touch)
#define HALO_PIN_SD0 4
#define HALO_PIN_SD1 5
#define HALO_PIN_SD2 6
#define HALO_PIN_SD3 7
#define HALO_PIN_SCLK 11
#define HALO_PIN_CS 12
#define HALO_PIN_TE 13
#define HALO_PIN_SDA 15
#define HALO_PIN_SCL 14
#define HALO_PIN_TP_INT 21
#define HALO_PIN_BOOT 0
#define HALO_PIN_BCLK 9
#define HALO_PIN_LRCK 45
#define HALO_PIN_DOUT 8
#define HALO_PIN_DIN 10  // ← ES8311 ASDOUT (its ADC: the one microphone)
#define HALO_PIN_PA 46
#define HALO_PIN_MCLK 16
#define HALO_IMU_WOM_PIN 0x80  // CAL1_H[7:6]: INT1 (to the expander's EXIO6 only), starting high
#define HALO_IMU_INT_OUT 0x08  // CTRL1: INT1 output on
#define HALO_IMU_INT_NAME "INT1"
#define HALO_IMU_POLLED 1      // no INT1 pin: its wake-on-motion flag read over I2C (halo_power.cpp hp_motion_poll)
#define HALO_TOUCH_ADDR 0x15
#define HALO_PANEL_X 16  // the panel's first column (the BSP's CO5300 X gap on the V2)
#define HALO_RTC_PCF85063 1
#define HALO_MIC_ES8311 1  // the microphone is the ES8311's ADC (halo_audio.cpp)
#define HALO_XIO_ADDR 0x20  // TCA9554: its outputs (halo_touch.cpp hx_*)
#define HALO_XIO_LCD_RST 0x01   // EXIO0: the panel's reset, low — in reset
#define HALO_XIO_LCD_PWR 0x02   // EXIO1: DSI_PWR_EN, the panel's power
#define HALO_XIO_TP_RST 0x04    // EXIO2: the touch's reset, low — in reset
#define HALO_XIO_SD_CS 0x80     // EXIO7: the microSD's CS (D3): high
#elif defined(HALO_BOARD_AMOLED143C)
// ESP32-S3-Touch-AMOLED-1.43C (-DHALO_BOARD_AMOLED143C): the 1.75C's panel (CO5300, 466 × 466, mounted the other way
// up — board.h) and its two codecs (ES8311, ES7210) behind an LDO of their own, the 1.8's touch (CST820, I2C 0x15) —
// and little else: no power chip (the battery is a divider on an ADC pin, its charger says only "charging"), no
// motion sensor, no clock chip, no card. PWR is not a button of ours: it switches the board's power itself
// (ECJ23001 — a press turns it on, a long one off), no pin tells of it (Waveshare's schematic and its
// esp32_s3_touch_amoled_1_43c BSP)
#define HALO_PIN_SD0 9
#define HALO_PIN_SD1 10
#define HALO_PIN_SD2 11
#define HALO_PIN_SD3 12
#define HALO_PIN_SCLK 14
#define HALO_PIN_CS 15
#define HALO_PIN_TE 8
#define HALO_PIN_SDA 47
#define HALO_PIN_SCL 48
#define HALO_PIN_TP_INT 17
#define HALO_PIN_BOOT 0
#define HALO_PIN_BCLK 39
#define HALO_PIN_LRCK 40
#define HALO_PIN_DOUT 41
#define HALO_PIN_DIN 42  // ← ES7210 SDOUT1 (microphones 1 and 2)
#define HALO_PIN_PA 46
#define HALO_PIN_RST 13
#define HALO_PIN_TP_RST 16
#define HALO_PIN_MCLK 38
#define HALO_PIN_AUDIO_EN 18  // CODEC_EN: the LDO that feeds both codecs, high — on; a resistor holds it high from the
                              // start. Held high, never driven low (halo_audio.cpp audio_power)
#define HALO_PIN_BAT_ADC 4    // the battery through 200 k / 200 k: half its voltage (ADC1, channel 3)
#define HALO_PIN_CHG 7        // the charger's STAT (ETA6098, open drain, 100 k up): low — charging
#define HALO_BATTERY_ADC 1    // the battery read so, not from a power chip (halo_touch.cpp)
#define HALO_NO_IMU 1         // no QMI8658: nothing wakes on motion, no steps (halo_power.cpp)
#define HALO_TOUCH_ADDR 0x15
#define HALO_TOUCH_TURNED 1   // the touch is mounted with the glass: its axes are turned as the panel's (halo_touch.cpp)
#define HALO_PANEL_X 8        // the panel's first column, counted its turned way (the 1.75C's 6 from the other end of 480)
#elif defined(HALO_BOARD_LCD183)
// ESP32-S3-Touch-LCD-1.83 (-DHALO_BOARD_LCD183): the 1.8's chips — AXP2101, QMI8658 (0x6B), PCF85063, a CST816 touch
// (I2C 0x15: the CST820's report, the CST816 family's) — and the 1.75C's two codecs (ES8311, ES7210 at 0x40) on the same
// sound pins as both, but not an AMOLED: a 240 × 284 IPS LCD, an ST7789P on plain SPI (one data line and a D/C pin) with
// a PWM backlight and no TE line (halo_display_st7789.cpp). Every reset is a pin, no I/O expander (Waveshare's
// schematic, the docs' pin table and its esp32_s3_touch_lcd_1_83 BSP)
#define HALO_PIN_LCD_DC 4
#define HALO_PIN_LCD_CS 5
#define HALO_PIN_LCD_SCLK 6
#define HALO_PIN_LCD_MOSI 7
#define HALO_PIN_LCD_RST 38
#define HALO_PIN_LCD_BL 40   // the backlight (PWM)
#define HALO_PIN_SDA 15
#define HALO_PIN_SCL 14
#define HALO_PIN_TP_INT 13
#define HALO_PIN_TP_RST 39
#define HALO_PIN_BOOT 0
#define HALO_PIN_IMU_INT1 11  // QMI8658 INT1 (its INT2 — GPIO21, not used)
#define HALO_PIN_BCLK 9
#define HALO_PIN_LRCK 45
#define HALO_PIN_DOUT 8
#define HALO_PIN_DIN 10  // ← ES7210 SDOUT1 (microphones 1 and 2)
#define HALO_PIN_PA 46
#define HALO_PIN_MCLK 16
#define HALO_IMU_WOM_PIN 0x80  // CAL1_H[7:6]: INT1, starting high
#define HALO_IMU_INT_OUT 0x08  // CTRL1: INT1 output on
#define HALO_IMU_INT_NAME "INT1"
#define HALO_TOUCH_ADDR 0x15
#define HALO_RTC_PCF85063 1
#else
#define HALO_PIN_SD0 4
#define HALO_PIN_SD1 5
#define HALO_PIN_SD2 6
#define HALO_PIN_SD3 7
#define HALO_PIN_SCLK 38
#define HALO_PIN_CS 12
#define HALO_PIN_TE 13
#define HALO_PIN_SDA 15
#define HALO_PIN_SCL 14
#define HALO_PIN_TP_INT 11
#define HALO_PIN_BOOT 0
#define HALO_PIN_IMU_INT1 21  // QMI8658: the interrupt wired to the ESP32 (1.75C — INT1, its INT2 is not wired; 1.75 — INT2)
// Звук: I2S к кодеку ES8311 (динамик) и АЦП ES7210 (микрофоны) — одна шина, и усилитель динамика
#define HALO_PIN_BCLK 9
#define HALO_PIN_LRCK 45
#define HALO_PIN_DOUT 8
#define HALO_PIN_DIN 10  // ← ES7210 SDOUT1 (микрофоны 1 и 2 — левый и правый)
#define HALO_PIN_PA 46
#if defined(HALO_BOARD_AMOLED175G)
#define HALO_PIN_RST 39
#define HALO_PIN_TP_RST 40
#define HALO_PIN_MCLK 42
#define HALO_IMU_WOM_PIN 0xC0  // CAL1_H[7:6] of wake-on-motion: INT2, starting high (datasheet, table 39)
#define HALO_IMU_INT_OUT 0x10  // CTRL1: INT2 output on
#define HALO_IMU_INT_NAME "INT2"
#else
#define HALO_PIN_RST 1
#define HALO_PIN_TP_RST 2
#define HALO_PIN_MCLK 16
#define HALO_IMU_WOM_PIN 0x80  // CAL1_H[7:6]: INT1, starting high
#define HALO_IMU_INT_OUT 0x08  // CTRL1: INT1 output on
#define HALO_IMU_INT_NAME "INT1"
#endif
#define HALO_TOUCH_ADDR 0x5A
#define HALO_PANEL_X 6
#if defined(HALO_BOARD_AMOLED175G)
#define HALO_RTC_PCF85063 1
#endif
#endif  // HALO_BOARD_AMOLED206

// The audio bus and both codecs off when idle (halo_audio.cpp: the 2.06's, 1 Dec 2026): on a board that lives on its
// battery. The 1.43C too — its codecs' LDO is always on, so only their own power-down saves anything. The LCD 1.83 too —
// the 2.06's two codecs, a battery. The 1.8 too: its ES8311 left on after a sound cost ~54 mW, asleep as well
#if defined(HALO_BOARD_AMOLED206) || defined(HALO_BOARD_AMOLED143C) || defined(HALO_BOARD_LCD183) || defined(HALO_BOARD_AMOLED18)
#define HALO_AUDIO_PARK 1
#endif
// The 1.75 G can park it too, but only a firmware that asks — halo_audio_keep(false): the GPS map with the phone link
// (21 Dec 2026: after the Agent's first question the bus held 16 KB of internal memory, and the link's Bluetooth had no
// room for its next visit). Any other project of this board keeps the bus up, as ever (HALO_AUDIO_PARK_ASKED)
#ifdef HALO_BOARD_AMOLED175G
#define HALO_AUDIO_PARK 1
#define HALO_AUDIO_PARK_ASKED 1
#endif

#ifdef HALO_XIO_ADDR
// ---------- The 1.8's I/O expander (halo_touch.cpp) ----------
// The panel's and the touch's resets pulsed and the panel powered (before hd_begin talks to the panel: it starts the
// I2C bus itself, ht_begin takes it over). false — the expander did not answer
bool hx_reset();
#endif

// ---------- Дисплей (halo_display.cpp) ----------
bool hd_begin(uint32_t hz, int buffers, uint8_t brightness);
uint16_t *hd_buffer();                       // свободный DMA-буфер (ждёт, если все в очереди)
void hd_buffer2(uint16_t **a, uint16_t **b);  // два сразу — следующий и за ним (уходят двумя hd_send по порядку)
void hd_send(int x0, int y, int w, int rows);  // буфер, выданный hd_buffer, — в очередь (не ждёт)
#ifdef HALO_LANDSCAPE  // (the 2.06 held wide: a piece turned for the panel — both cores turn their rows of it)
void hd_turn_rows(const uint16_t *src, int w, int rows, int k0, int k1);  // its rows k0..k1 − 1 into the spare
void hd_send_turned(int x0, int y, int w, int rows);  // the piece already turned (hd_turn_rows): into the queue
#endif
void hd_wait_idle();                         // всё ушло на дисплей
bool hd_wait_te(uint32_t count, uint32_t timeout_ms);  // ждать, пока счётчик TE дойдёт до count (дошёл — сразу)
void hd_te_snapshot(uint32_t *count, uint32_t *rise);   // номер последнего TE и его время — согласованной парой
uint32_t hd_te_count();
uint32_t hd_te_period();
uint32_t hd_te_rise();
uint32_t hd_te_blank();                    // пауза TE: с её концом начинается проход по строкам
void hd_set_brightness(uint8_t level);       // между кадрами (зовёт движок)
#ifdef HALO_BOARD_LCD183
bool hd_lit();                               // the screen on: it holds the board up itself (halo_stay_awake)
#endif
void hd_set_power(bool on);                  // панель видна / погашена — тоже между кадрами
void hd_raw_cmd(uint8_t cmd, int data);      // (debug: lcdcmd) a command, one byte of data or none (−1) — between frames
#ifdef HALO_PANEL_IDLE
void hd_set_idle(bool on);                   // Idle on / off (0x39 / 0x38) — between frames
bool hd_idle();                              // the panel in Idle now (its passes 66 ms apart)
#endif
#ifdef HALO_BOARD_AMOLED206
void hd_raw_cmdn(uint8_t cmd, uint32_t data, int n);  // (debug: lcdcmd, pbench) 0…4 bytes of data, the first in the lowest
void hf_panel_cmd(uint8_t cmd, uint32_t data, int n);  // the same queued for the frame loop: sent between frames
uint8_t hd_brightness();                               // the brightness the engine set last
void hf_bench_hold(bool on);                           // pbench: frames held (only the queued commands each TE)
bool ht_usb_now();                                     // USB power now, the power chip read anew (halo_touch.cpp)
bool ht_usb_quick();                                   // the same in one read when nothing changed (asleep: the looks)
void hp_usb_kick();                                    // as if unplugged a moment: the computer sees the board anew
uint32_t ht_vbat_uv(int ms);
void hp_cpu_pd_release();                              // the CPU's sleep copy (~13 KB) let go — a visit's Bluetooth                           // the battery's mean voltage over ms, µV (pbench's)
int ht_vbat_burst(uint16_t *mv, uint16_t *at, int n, int64_t t0_us);  // (sbench) raw readings in a row, mV + time
int ht_pmu_bits(uint8_t r, uint8_t set, uint8_t clear);  // the power chip's register: bits set / cleared, read back
void hv_begin();                                       // the vibration motor's pin and commands (halo_vibe.cpp)
int ht_pmu_rw(uint8_t r, int v);                       // (sbench) the power chip's register read / written
void ht_touch_hibernate(bool on);                      // (sbench) the touch chip off / reset and set up again
bool hd_dark();                                        // the panel in Sleep In now
void hp_vlog_cmd(const char *a);                       // (debug) vlog: the battery's voltage through the sleep
void hp_sbench_cmd(const char *a);                     // (debug) sbench: sleep's variants compared (halo_power.cpp)
void hp_dsleep_cmd(const char *a);                     // (debug) dsleep: deep sleep as the zero (halo_power.cpp)
void hp_dsleep_boot();                                 // … its wake-up: the first thing of the start
void hp_drain_cmd(const char *a);                      // (debug) drain: the current while really asleep (halo_power.cpp)
void halo_audio_keep(bool keep);                       // the audio bus kept up when idle (as before 1 Dec 2026)
void halo_audio_park();                                // the audio bus off now (when nothing plays)
int halo_audio_state();                                // 0 — never started, 1 — on, 2 — off (halo_audio.cpp)
#endif
void hp_cpu_pd(bool off);                    // the CPU's power off in light sleep (halo_power.cpp; the command sleepcpu)
int hd_buffers();
void hd_state(int *fly, int *queued, int *free_bufs);  // очередь вывода — для sys (кто чего ждёт)
void hd_regs(char *out, int n);  // регистры канала DMA и SPI2 — для sys (разбор зависаний)

// Шина I2C тача (halo_touch.cpp): ещё одно устройство на ней (400 кГц), nullptr — не ответило или шины нет
struct i2c_master_dev_t;
i2c_master_dev_t *ht_i2c_device(uint8_t addr);
void ht_mic_chip_down(bool down);  // the ES7210: powered down (es7210_stop) / as its reset leaves it
// Шина занята: задача тача держит её на время своих обменов, сон — на время сна (не уснуть посреди обмена)
bool ht_pwr_look();  // PWR's flags read now: true — a press waits (halo_pwr_event)
void ht_bus_lock();
void ht_bus_unlock();
uint32_t ht_touch_downs();  // touches begun so far (the sleep: a quick tap between two frames is a touch too)
void ht_kick();  // прочитать отчёт тача сейчас (его прерывание могло быть выключено — сон)
// Woken by a touch pulse: was it a palm (listening; waits ≤ 4 ms for its report) — then it is no wake-up (halo_power.cpp)
bool ht_palm_wake();

// ---------- Сон и кнопки (halo_power.cpp, halo_frame.cpp) ----------
void hp_frame_end();  // движок, когда кадр уже на экране: уснуть, если просили; «притворяясь» — ждать пробуждения
#ifdef HALO_CPU_PACE
bool hp_held();           // someone holds the board up (halo_stay_awake): sound, the microphone, the radio, Wi-Fi, the phone
#endif
void hf_swallow_boot();   // нажатие BOOT, которое разбудило: не нажатие (halo_frame.cpp)
#ifdef HALO_IMU_POLLED
void hp_motion_poll();    // the 1.8: has the motion sensor seen motion since the last look (its flag, over I2C)
#endif

#if defined(HALO_AUDIO_PARK) && !defined(HALO_BOARD_AMOLED206)  // (the 2.06 has them above, with its benches)
void halo_audio_keep(bool keep);  // the audio bus kept up when idle
void halo_audio_park();           // the audio bus off now (when nothing plays)
int halo_audio_state();           // 0 — never started, 1 — on, 2 — off (halo_audio.cpp)
#endif
void ha_codecs_down();  // at the start: the codecs off till a sound (they keep their state through a restart)
#ifdef HALO_BATTERY_ADC
bool ht_usb_now();  // the battery and the charger's pin read anew: on USB now (halo_touch.cpp; halo_power.cpp asks on waking)
#endif

#ifdef HALO_RTC_PCF85063
// ---------- Clock chip PCF85063 of the 1.75 and the 2.06 (halo_rtc175g.cpp) ----------
void hr_begin();  // the system clock from the chip, when it has a time
void hr_tick();   // halo_loop: the chip follows the system clock's jumps
#endif

// ---------- Тач (halo_touch.cpp) ----------
bool ht_begin();
