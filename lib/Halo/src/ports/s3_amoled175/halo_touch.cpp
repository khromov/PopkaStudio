// Свой драйвер тача CST9217 (I2C 0x5A) для Halo.
//
// The 2.06 (-DHALO_BOARD_AMOLED206) has a FocalTech FT3168 instead (I2C 0x38, INT GPIO38, reset GPIO9): a report is the
// registers 0x02..0x06 — [fingers] [event << 6 | x >> 8] [x] [id << 4 | y >> 8] [y], event 0 down, 1 up, 2 contact; axes
// as the panel's (no mirroring). Its INT is switched to "trigger" (0xA4 = 1): a pulse per report, as the CST9217's;
// while a finger is down and no pulse came for 25 ms the registers are read anyway — a lift is never missed.
// The 1.8 V2 (-DHALO_BOARD_AMOLED18) has a Hynitron CST820 (I2C 0x15, INT GPIO21, reset on the I/O expander): its
// registers 0x02..0x06 are the same report, read the same way; its INT pulses while a finger is down and on a change
// (0xFA, IrqCtl: 0x70 — its own, and it keeps no other: a write reads back and is undone in ~50 ms, on the board). Its
// resets and the panel's power are on a TCA9554 (I2C 0x20) — hx_reset, before the panel starts.
// The 1.43C (-DHALO_BOARD_AMOLED143C) has the same CST820 (INT GPIO17, reset GPIO16), its axes turned with the glass
// (x = 465 − x, y = 465 − y: HALO_TOUCH_TURNED). It has no power chip: no PWR presses (its PWR switches the board's power
// itself), and the battery is read from an ADC pin (HALO_BATTERY_ADC — battery_poll below).
// The LCD 1.83 (-DHALO_BOARD_LCD183) has a CST816 (I2C 0x15, INT GPIO13, reset GPIO39) — the CST820's family and its
// report, read the same way; the power chip is the 1.8's.
//
// Пока палец на экране, чип ~60 раз в секунду опускает линию INT (GPIO11) — новый отчёт. Прерывание запоминает
// время и будит задачу чтения (ядро 0). Отчёт: записать 0xD0 0x00, прочитать 15 байт, подтвердить 0xD0 0x00 0xAB.
//   байт 6 — 0xAB (отчёт настоящий); байт 5 & 0x7F — сколько пальцев;
//   палец: [id << 4 | состояние (6 — нажат)] [x >> 4] [y >> 4] [x & 15 << 4 | y & 15];
//   оси зеркальные: x = 466 − x, y = 466 − y.
// Когда палец убрали, приходит отчёт без пальцев — отпускаем сразу (60 мс без отчётов — тоже).
//
// A palm (Halo.h: halo_palm_listen, halo_touch_palm): FT3168 — a report with the gesture register 0x01 = 0x01 and no
// fingers (measured, boards/amoled206/hardware.md «Ладонь»; so the 2.06 reads its reports from 0x01); CST9217 — bit 7
// of the report's byte 4 (SensorLib's "cover screen"; not yet checked on our board). Only while the sketch listens:
// then the touch the palm began is cancelled (hu_cancel_touch) and let go, and a palm counts once — again after 0.5 s
// without palm reports or after a report that is not one.
//
// На той же шине — чип питания AXP2101 (0x34): кнопку PWR читает он, а не ESP32. Эта же задача раз в 100 мс читает
// его флаги прерываний (регистр 0x49: бит 3 — короткое нажатие, после отпускания; бит 2 — долгое, ~1,5 с, пока
// держат) и сбрасывает их, записав те же биты. Шина у драйвера i2c_master одна на оба чипа и сама их чередует.
// Раз в 2 с — батарея: есть ли (0x00, бит 3), USB (0x00 бит 5 и 0x01 бит 3 = 0), заряжается (0x01, биты 6..5 = 1),
// процент (0xA4 — «топливомер» чипа, включён битом 3 в 0x18), напряжение (0x34/0x35, мВ — АЦП включён битом 0 в 0x30);
// там же АЦП: USB (0x38/0x39, мВ, бит 2), система (0x3A/0x3B, мВ, бит 3), температура чипа (0x3C/0x3D, бит 4:
// 22 + (7274 − отсчёт) / 20 °C — как XPowersLib). Каждое — 6 старших бит и 8 младших
#include <sdkconfig.h>
#if CONFIG_IDF_TARGET_ESP32S3 && !defined(HALO_BOARD_WT32SC01P) && !defined(HALO_BOARD_LCD4B) && !defined(HALO_BOARD_GUITION4848) && !defined(HALO_BOARD_S3GEEK)  // this board's port: other boards build their own
#include "halo_s3.h"

#include <driver/gpio.h>
#include <driver/i2c_master.h>

#if defined(HALO_BOARD_AMOLED206) || defined(HALO_BOARD_AMOLED18) || defined(HALO_BOARD_AMOLED143C) || defined(HALO_BOARD_LCD183)
#define HT_REG_REPORT 1  // a report in registers 0x02..0x06 (FT3168, CST820, CST816), not the CST9217's
#endif
#ifdef HALO_BATTERY_ADC
#include <driver/usb_serial_jtag.h>
#include <esp_adc/adc_cali.h>
#include <esp_adc/adc_cali_scheme.h>
#include <esp_adc/adc_oneshot.h>
#endif

static i2c_master_bus_handle_t bus;
static i2c_master_dev_handle_t dev, pmu;
static SemaphoreHandle_t bus_mx;  // задача тача держит шину на время своих обменов, сон — на время сна

void ht_bus_lock() {
  if (bus_mx) xSemaphoreTake(bus_mx, portMAX_DELAY);
}
void ht_bus_unlock() {
  if (bus_mx) xSemaphoreGive(bus_mx);
}
static volatile uint8_t pwr_ev;  // HALO_PWR_* с прошлого halo_pwr_event()
static uint32_t pmu_at, batt_at;
static HaloBattery batt;
static portMUX_TYPE batt_mux = portMUX_INITIALIZER_UNLOCKED;

static uint8_t pmu_reg(uint8_t r) {
  uint8_t v = 0;
  i2c_master_transmit_receive(pmu, &r, 1, &v, 1, 20);
  return v;
}
#if defined(HALO_BOARD_AMOLED206) || defined(HALO_BOARD_AMOLED18)
// The 2.06's rails (29 Nov 2026, the Always On research — boards/amoled206/hardware.md): the AXP2101's factory settings
// keep DCDC1…4 and all nine LDOs on, but the board feeds only DCDC1 (VCC3V3: the ESP32, the panel, the chips), ALDO1
// (A3V3: the codec) and ALDO2 (the panel's DSI_PWR_EN pull-up); ALDO3 is the vibration motor (not used). The rest off:
// each idle converter or regulator costs the battery. The 1.8: only DCDC1 and ALDO1 (its DSI_PWR_EN is on the I/O
// expander; Waveshare's schematic) — −2.4 mW asleep. lean false — the factory's (the command rails on|off: to compare)
#ifdef HALO_BOARD_AMOLED18
#define PMU_LDOS 0x01  // ALDO1
#else
#define PMU_LDOS 0x03  // ALDO1, ALDO2
#endif
static void pmu_rails(bool lean) {
  auto put = [](uint8_t r, uint8_t v) { const uint8_t w[2] = {r, v}; i2c_master_transmit(pmu, w, 2, 20); };
  const uint8_t dc = pmu_reg(0x80), ldo = pmu_reg(0x90), ldo2 = pmu_reg(0x91), uvp = pmu_reg(0x23);
  // (0x23: "DCDCn below 85 % — turn the PMIC off", on for all four by default: a converter switched off while it is
  // watched could take the whole watch down — once, live, it did: "last off by DCDC under voltage". DCDC2..4 are
  // unwatched first, then off; back on — on first, watched again once they are up. DCDC1 stays watched)
  if (lean) {
    put(0x23, (uint8_t)(uvp & ~0x0E));
    put(0x80, (uint8_t)((dc & ~0x1E) | 0x01)), put(0x90, (uint8_t)((ldo & ~0xFF) | PMU_LDOS)), put(0x91, (uint8_t)(ldo2 & ~0x01));
  } else {
    put(0x80, (uint8_t)(dc | 0x0F)), put(0x90, 0xFF), put(0x91, (uint8_t)(ldo2 | 0x01));
    vTaskDelay(pdMS_TO_TICKS(10));
    put(0x23, (uint8_t)(uvp | 0x0E));
  }
  LOG("power: rails %s — DCDC 0x%02x, LDO 0x%02x 0x%02x, UVP off 0x%02x\n", lean ? "lean" : "as the factory's", pmu_reg(0x80),
      pmu_reg(0x90), pmu_reg(0x91), pmu_reg(0x23));
}
#endif
#ifndef HALO_BATTERY_ADC
static uint16_t pmu_adc(uint8_t hi) {  // 6 бит из hi, 8 — из следующего
  uint8_t b[2] = {0, 0};
  i2c_master_transmit_receive(pmu, &hi, 1, b, 2, 20);
  return (uint16_t)((b[0] & 0x3F) << 8 | b[1]);
}

static void pmu_set_bits(uint8_t r, uint8_t bits) {
  const uint8_t w[2] = {r, (uint8_t)(pmu_reg(r) | bits)};
  i2c_master_transmit(pmu, w, 2, 20);
}
#endif

#ifdef HALO_BOARD_AMOLED206
// The percent of the 2.06 — our own, not the power chip's (0xA4). The chip's gauge runs on its own generic curve: it
// fell from 100 at once after charging and stood for hours at ~20 % and on 3.6 V (the user, 6 Dec 2026). So: a LiPo
// table "rest voltage → percent" (21 points, each 5 %; 100 % from 4.08 V — where the 2.06 settles after a full charge),
// the voltage at rest (the sleep's own reading, vlog — not the live one, which the screen and the radio pull down),
// a slow average, and the shown percent moves one way only — down on battery, up while charging — at 1 % a minute at
// most (2 while charging). ~0 cost: a few integer operations every 2 s, no I2C beyond what was read anyway.
// The table is this watch's own cell, fitted 12 Dec 2026 from the full Always On discharge of 4–5 Dec (4.085 V full →
// 3.40 V in ~19.5 h, 0 % ~1 h before the cut-off): each 5 % is an equal share of the time. Half of it runs below
// 3.70 V — the generic LiPo curve (and the chip's 0xA4) put that at ~10 %. (boards/amoled206/hardware.md, "Процент батареи")
uint16_t hp_vlog_rest(uint32_t max_age_s);  // halo_power.cpp
static const uint16_t bp_tab[21] = {3400, 3470, 3495, 3520, 3570, 3595, 3620, 3630, 3640, 3670, 3700,
                                    3720, 3750, 3785, 3820, 3860, 3900, 3940, 3985, 4035, 4085};
static int bp_of_mv(int mv) {  // tenths of a percent, 0..1000
  if (mv <= bp_tab[0]) return 0;
  if (mv >= bp_tab[20]) return 1000;
  int i = 0;
  while (mv >= bp_tab[i + 1]) i++;
  return i * 50 + 50 * (mv - bp_tab[i]) / (bp_tab[i + 1] - bp_tab[i]);
}
static int16_t bp_shown = -1;  // tenths of a percent; −1 — not yet
static uint16_t bp_mv;         // the averaged voltage
static uint32_t bp_at;         // the rate's clock (runs only while the shown percent catches up)
static bool bp_rested;         // a rest reading seen since the start (before it — the live one, both ways)
static int8_t battery_percent(const HaloBattery &b, uint8_t s2) {  // s2 — the status byte 0x01
  const uint32_t now = millis();
  const uint16_t rest = b.usb ? 0 : hp_vlog_rest(180);  // at rest: the sleep's reading of the last 3 min
  const uint16_t mv = rest ? rest : b.mv;
  if (mv < 2500) return bp_shown < 0 ? -1 : (int8_t)((bp_shown + 5) / 10);
  bp_mv = bp_shown >= 0 ? (uint16_t)((bp_mv * 3 + mv + 2) / 4) : mv;
  const bool done = b.usb && (s2 & 0x07) == 4;  // the charger: "charge done"
  // (charging: the voltage stands above rest by the current through the battery — ~80 mV at 100–200 mA; 100 % — only
  // when the charger says done)
  int want = done ? 1000 : b.charging ? min(990, bp_of_mv(bp_mv - 80)) : bp_of_mv(bp_mv);
  if (!b.usb && !rest && bp_rested && want > bp_shown - 50) want = bp_shown;  // the screen on long: the live voltage
  if (bp_shown < 0) return bp_shown = (int16_t)want, bp_at = now, (int8_t)((want + 5) / 10);  // is pulled down — hold
  if (!b.usb && rest && !bp_rested) bp_rested = true, bp_mv = rest, want = bp_of_mv(rest), bp_shown = (int16_t)want;
  const bool down = !b.usb && want < bp_shown, up = b.usb && (b.charging || done) && want > bp_shown;
  if (!down && !up) bp_at = now;
  const int step = (int)((now - bp_at) / 6000);  // tenths: 1 % a minute
  if (step > 0) {
    bp_at += (uint32_t)step * 6000;
    bp_shown = (int16_t)(down ? max(want, bp_shown - step) : min(want, bp_shown + 2 * step));
  }
  return (int8_t)(bp_shown >= 995 ? 100 : min(99, (bp_shown + 5) / 10));
}
#endif

#ifdef HALO_BATTERY_ADC
// The 1.43C: no power chip. The battery — half its voltage on an ADC pin (200 k / 200 k and 100 nF: 16 readings, the
// chip's own calibration); its charger (ETA6098) says one thing, STAT low — charging. USB itself is on no pin: "on USB"
// is charging, or a computer talking (its frames: usb_serial_jtag_is_connected) — a charger with the battery full is
// not seen, and the board then sleeps as on battery. The percent is read off the voltage (a lithium cell at rest; the
// load's sag and the charger's lift are in it): an estimate, not the AXP2101's count. Three things keep it steady.
// Full is where this charger leaves the cell, BAT_FULL_MV: it stops when its current falls to 130 mA of the ~200 it is
// set to (its datasheet; R8 = 820 k), so the cell then rests near 4.07 V, not 4.20 — seen on the board, 8 Dec 2026: it
// sat at "84 %" for good. The voltage is smoothed over about a minute (a reading after a sleep, or a step — taken as
// it is). And the number goes one way: on battery only down, on the charger only up, a point a minute (its lift put
// 96 % on the screen the moment a cable went in); when the charger stops, it is what the voltage says.
// No battery in the socket: the charger's own output is on the pin, ~4.2 V — "present" all the same
#define BAT_FULL_MV 4070
static adc_oneshot_unit_handle_t bat_adc;
static adc_cali_handle_t bat_cal;
static adc_channel_t bat_ch;
static float bat_mv;           // smoothed
static int8_t bat_shown = -1;  // the percent as shown
static uint32_t bat_rise_ms;   // its last point up on the charger

static bool bat_begin() {
  adc_unit_t unit = ADC_UNIT_1;
  if (adc_oneshot_io_to_channel(HALO_PIN_BAT_ADC, &unit, &bat_ch) != ESP_OK || unit != ADC_UNIT_1) return false;
  adc_oneshot_unit_init_cfg_t uc = {};
  uc.unit_id = ADC_UNIT_1;
  if (adc_oneshot_new_unit(&uc, &bat_adc) != ESP_OK) return bat_adc = nullptr, false;
  adc_oneshot_chan_cfg_t cc = {};
  cc.atten = ADC_ATTEN_DB_12, cc.bitwidth = ADC_BITWIDTH_12;
  adc_oneshot_config_channel(bat_adc, bat_ch, &cc);
  adc_cali_curve_fitting_config_t cal = {};
  cal.unit_id = ADC_UNIT_1, cal.chan = bat_ch, cal.atten = ADC_ATTEN_DB_12, cal.bitwidth = ADC_BITWIDTH_12;
  if (adc_cali_create_scheme_curve_fitting(&cal, &bat_cal) != ESP_OK) bat_cal = nullptr;
  gpio_config_t io = {};
  io.pin_bit_mask = 1ull << HALO_PIN_CHG, io.mode = GPIO_MODE_INPUT, io.pull_up_en = GPIO_PULLUP_ENABLE;
  gpio_config(&io);
  return true;
}

static float bat_curve(float mv) {  // a lithium cell's voltage at rest, every 5 %
  static const uint16_t curve[21] = {3270, 3610, 3690, 3710, 3730, 3750, 3770, 3790, 3800, 3820, 3840,
                                     3850, 3870, 3910, 3950, 3980, 4020, 4080, 4110, 4150, 4200};
  if (mv <= curve[0]) return 0;
  for (int i = 1; i < 21; i++)
    if (mv < curve[i]) return 5 * (i - 1) + 5 * (mv - curve[i - 1]) / (curve[i] - curve[i - 1]);
  return 100;
}

static int bat_percent(float mv) {  // … of what this charger fills
  return min(100, (int)lroundf(bat_curve(mv) * 100 / bat_curve(BAT_FULL_MV)));
}

static void battery_poll() {
  if (!bat_adc || (batt.ok && millis() - batt_at < 2000)) return;
  const uint32_t gap = millis() - batt_at;  // (since the last reading: a sleep is in it)
  batt_at = millis();
  int sum = 0, n = 0;
  for (int i = 0; i < 16; i++) {
    int raw = 0, mv = 0;
    if (adc_oneshot_read(bat_adc, bat_ch, &raw) != ESP_OK) continue;
    if (!bat_cal || adc_cali_raw_to_voltage(bat_cal, raw, &mv) != ESP_OK) mv = raw * 3100 / 4095;  // (no calibration: roughly)
    sum += mv, n++;
  }
  if (!n) return;
  const float now = 2.0f * sum / n;  // (the divider halves it)
  bat_mv = batt.ok && gap < 10000 && fabsf(now - bat_mv) < 150 ? bat_mv + (now - bat_mv) * 0.03f : now;
  HaloBattery b = {};
  b.ok = true, b.present = bat_mv > 2500, b.charging = !gpio_get_level((gpio_num_t)HALO_PIN_CHG);
  b.usb = b.charging || usb_serial_jtag_is_connected();
  b.mv = b.present ? (uint16_t)lroundf(bat_mv) : 0;
  static bool was_charging;
  const int p = bat_percent(bat_mv);
  if (bat_shown < 0 || (was_charging && !b.charging)) bat_shown = (int8_t)p;  // (the first one; the charger has stopped)
  else if (b.charging) {
    if (p > bat_shown && millis() - bat_rise_ms >= 60000) bat_shown++, bat_rise_ms = millis();
  } else if (p < bat_shown) bat_shown = (int8_t)p;
  was_charging = b.charging;
  b.percent = b.present ? bat_shown : -1;
  b.vsys_mv = b.usb ? 0 : b.mv;  // (on battery the board runs straight off it; on USB — off USB, which nothing measures)
  portENTER_CRITICAL(&batt_mux);
  batt = b;
  portEXIT_CRITICAL(&batt_mux);
}

// On USB now — read anew (halo_power.cpp: the charger's pin woke the chip; the touch task's own look is up to 2 s old).
// Under the bus's lock, as the touch task reads: one reader at a time
bool ht_usb_now() {
  ht_bus_lock();
  batt_at = millis() - 2001;  // (battery_poll: due now)
  battery_poll();
  ht_bus_unlock();
  return batt.ok && batt.usb;
}
#else
static void battery_poll() {
  if (!pmu) return;
#ifdef HALO_BOARD_AMOLED206
  // The power plug between the full reads: its two status bytes every 250 ms — a charger put on or taken off is known
  // in a quarter of a second (10 Dec 2026, the dock: the full read every 2 s made it wait up to 2 s); a change — the full
  // read now (it reads them twice and must agree)
  if (batt.ok && millis() - batt_at < 2000) {
    static uint32_t quick_at;
    if (millis() - quick_at < 250) return;
    quick_at = millis();
    const uint8_t r0 = 0x00;
    uint8_t st[2] = {};
    if (i2c_master_transmit_receive(pmu, &r0, 1, st, 2, 20) != ESP_OK) return;
    if (((st[0] & 0x20) && !(st[1] & 0x08)) == batt.usb) return;
  }
#else
  if (batt.ok && millis() - batt_at < 2000) return;
#endif
  batt_at = millis();
#ifdef HALO_BOARD_AMOLED206
  // (a read that failed is no news: 1 Dec 2026 a sleeping 2.06 once got "USB, no battery, 0 mV" out of a bad exchange —
  // "on USB" keeps the board up, and it ended a measurement. The two status bytes are read twice and must agree)
  uint8_t st[2][2] = {};
  for (int k = 0; k < 2; k++) {
    const uint8_t r0 = 0x00;
    if (i2c_master_transmit_receive(pmu, &r0, 1, st[k], 2, 20) != ESP_OK) return;
  }
  if (st[0][0] != st[1][0] || st[0][1] != st[1][1]) return;
  const uint8_t s1 = st[0][0], s2 = st[0][1];
#else
  uint8_t st[2] = {};  // (a read that failed is no news: it was "no battery, no USB" for 2 s)
  const uint8_t r0 = 0x00;
  if (i2c_master_transmit_receive(pmu, &r0, 1, st, 2, 20) != ESP_OK) return;
  const uint8_t s1 = st[0], s2 = st[1];
#endif
  HaloBattery b;
  b.ok = true, b.present = s1 & 0x08, b.usb = (s1 & 0x20) && !(s2 & 0x08), b.charging = (s2 >> 5) == 1;
#ifndef HALO_BOARD_AMOLED206
  b.percent = b.present ? (int8_t)min(100, (int)pmu_reg(0xA4)) : -1;
#endif
  b.mv = b.present ? (uint16_t)((pmu_reg(0x34) & 0x1F) << 8 | pmu_reg(0x35)) : 0;
#ifdef HALO_BOARD_AMOLED206
  b.percent = b.present ? battery_percent(b, s2) : -1;
#endif
  b.vbus_mv = b.usb ? pmu_adc(0x38) : 0;
  b.vsys_mv = pmu_adc(0x3A);
  b.temp10 = (int16_t)(220 + (7274 - (int)pmu_adc(0x3C)) / 2);  // (22 + (7274 − x) / 20) · 10
  portENTER_CRITICAL(&batt_mux);
  batt = b;
  portEXIT_CRITICAL(&batt_mux);
}
#endif

#ifdef HALO_BOARD_AMOLED206
// USB power now — read anew (halo_power.cpp: asleep, a look every 20 s: the power chip's "plugged in" is not wired to
// the ESP32, so a cable put in while the board really slept went unseen till the next wake-up, and the computer's call
// went unanswered)
bool ht_usb_now() {
  if (!pmu) return false;
  ht_bus_lock();
  const bool was = batt.ok && batt.usb;
  batt_at = millis() - 2001;  // (battery_poll: due now)
  battery_poll();
  if ((batt.ok && batt.usb) != was) batt_at = millis() - 2001, battery_poll();  // (a change — only if read so again)
  ht_bus_unlock();
  return batt.ok && batt.usb;
}
#endif
#ifdef HALO_BOARD_AMOLED206
// Asleep, the looks for a cable (halo_power.cpp, every few seconds): the status bytes once — the same as before: done;
// a change (or no answer) — read in full, as ht_usb_now
bool ht_usb_quick() {
  if (!pmu) return false;
  const uint8_t r0 = 0x00;
  uint8_t st[2] = {};
  ht_bus_lock();
  const bool ok = i2c_master_transmit_receive(pmu, &r0, 1, st, 2, 20) == ESP_OK;
  ht_bus_unlock();
  const bool usb = (st[0] & 0x20) && !(st[1] & 0x08);
  if (ok && batt.ok && usb == batt.usb) return usb;
  return ht_usb_now();
}
#endif
HaloBattery halo_battery() {
  portENTER_CRITICAL(&batt_mux);
  const HaloBattery b = batt;
  portEXIT_CRITICAL(&batt_mux);
  return b;
}
static TaskHandle_t task;
static DRAM_ATTR volatile uint32_t irq_us;

#define HIST 8
static HaloTouchSample hist[HIST];
static int hist_n, hist_head;
static portMUX_TYPE hist_mux = portMUX_INITIALIZER_UNLOCKED;

int halo_touch_samples(HaloTouchSample *out, int max) {
  portENTER_CRITICAL(&hist_mux);
  const int n = min(max, hist_n);
  for (int i = 0; i < n; i++) out[i] = hist[(hist_head - i + HIST) % HIST];
  portEXIT_CRITICAL(&hist_mux);
  return n;
}

// (diagnostics, 29 Nov 2026 — the first tap after a long Always On woke nothing: was it the chip or the board) The
// pulses; with tpwidth on the line's both edges are seen — how long INT stays low (a light sleep wakes on its level:
// a pulse too short could pass unseen)
static DRAM_ATTR volatile uint32_t tp_pulses, tp_w_n, tp_w_min = 0xFFFFFFFF, tp_w_max, tp_w_fall;
static DRAM_ATTR volatile bool tp_width;
static volatile bool tp_kicked;  // the next report is the one whose pulse woke the board (ht_kick)
static void IRAM_ATTR tp_isr(void *) {
  const uint32_t now = (uint32_t)esp_timer_get_time();
  if (tp_width) {
#if HALO_PIN_TP_INT >= 32
    if ((REG_READ(GPIO_IN1_REG) >> (HALO_PIN_TP_INT - 32)) & 1) {  // (up again: the pulse's end)
#else
    if ((REG_READ(GPIO_IN_REG) >> HALO_PIN_TP_INT) & 1) {
#endif
      const uint32_t w = now - tp_w_fall;
      if (tp_w_fall && w < 100000) tp_w_n++, tp_w_min = w < tp_w_min ? w : tp_w_min, tp_w_max = w > tp_w_max ? w : tp_w_max;
      return;
    }
    tp_w_fall = now;
  }
  irq_us = now, tp_pulses++;
  if (halo_trace_on) halo_trace_put(TR_TOUCH, irq_us, 0, 0);
  BaseType_t woken = pdFALSE;
  if (task) vTaskNotifyGiveFromISR(task, &woken);
  if (woken) portYIELD_FROM_ISR();
}

// Для журнала: где коснулся и отпустил, сколько отчётов
static int16_t down_x, down_y, last_x, last_y;
// Touches begun so far: the sleep's "touched?" (halo_power.cpp) — a quick tap is one report, ~13 ms down, and a frame
// that only looks whether a finger is down now missed it (the board up in Always On: on USB, or held for Wi-Fi)
static volatile uint32_t tp_downs;
uint32_t ht_touch_downs() {
  return tp_downs;
}
static uint16_t reports;

static void release(const char *why) {
  portENTER_CRITICAL(&hist_mux);
  hist_n = 0;
  portEXIT_CRITICAL(&hist_mux);
  if (reports) LOG("touch up %d,%d: moved %+d,%+d, %u reports (%s)\n", last_x, last_y, last_x - down_x, last_y - down_y,
                   reports, why);
  reports = 0;
}

static volatile bool palm_listen, palm_ev, palm_lying;
static volatile uint32_t palm_ms, palm_up_ms;  // the last palm report; when the palm went (0 — not yet)
static volatile uint32_t palm_seen_ms;         // the palm last known on the glass: a report, or its strength read
static uint8_t palm_peak;                      // the strength's top since the palm came (0x80)
// The 2.06 knows when a palm goes: while it lies the task reads the FT3168's 0x80 (the touch's strength: ~0x0A nothing,
// a finger up to 0x12, a palm 0x1A..0x22 — hardware.md «Ладонь») every 40 ms. The palm is flagged while it still rises
// (0x0B..0x0E at the flag, a quick light palm tops at ~0x12 — measured 26 Nov 2026), so: gone once it rose and is back to
// nothing (or never rose in 0.4 s), or no answer (the chip asleep: nothing on it). Other chips: 0.6 s after its last report
#define PALM_NONE 0x0B
#define TP_QUIET_MS 5000  // (diagnostics: a report after this long without one — logged)
#define PALM_AFTER_MS 300  // its edge, the last to leave the glass, touches as the palm goes: those touches are the palm's

void halo_palm_listen(bool on) {
  palm_listen = on;
}

bool halo_touch_palm() {
  if (!palm_ev) return false;
  palm_ev = false;
  return true;
}

static bool palm_still() {
#ifdef HALO_BOARD_AMOLED206
  return palm_lying;
#else
  return palm_lying && millis() - palm_ms < 600;
#endif
}

bool halo_palm_near() {
  return palm_listen && (palm_still() || (palm_up_ms && millis() - palm_up_ms < PALM_AFTER_MS));
}

// The palm gone. Seen going (its strength read while awake) — now; found gone only by a later touch (the board slept: no
// one read it) — when it was last seen. Else, put to sleep by a palm, the first tap after it — however long after —
// counted as the palm's edge leaving (gone "just now") and woke nothing: the second one did (29 Nov 2026, the user's
// battery log: "palm up after 805 ms" — the tap's own report — and the tap swallowed)
static void palm_lift(bool seen = true) {
  if (!palm_lying) return;
  const uint32_t now = millis();
  palm_lying = false, palm_up_ms = (!seen && now - palm_seen_ms > PALM_AFTER_MS ? palm_seen_ms : now) | 1;
  LOG("touch: palm up after %u ms%s\n", (unsigned)(now - palm_ms), palm_up_ms == (now | 1) ? "" : " (gone before: seen last then)");
}

bool ht_palm_wake() {
  if (!palm_listen) return false;
  vTaskDelay(pdMS_TO_TICKS(4));  // (the touch task reads the report whose pulse woke the board: ht_kick)
  return palm_lying && millis() - palm_ms < 300 && !hist_n;
}

// A report: a palm or not (listening only — else it is never one); a new palm cancels the touch before it is let go
static void palm_report(bool palm) {
  if (!palm) {
    palm_lift(false);  // (a touch that is not a palm: the palm went — when, its last sight says)
    return;
  }
  if (!palm_still()) {
    palm_peak = 0;
    hu_cancel_touch();
    palm_ev = true;
    LOG("touch: palm\n");
  }
  palm_lying = true, palm_ms = palm_seen_ms = millis();
}

// Кнопка PWR: флаги чипа питания — раз в 100 мс (из задачи тача: она просыпается не реже чем через 60 мс)
static void pmu_poll(bool now = false) {
  if (!pmu || (!now && millis() - pmu_at < 100)) return;
  pmu_at = millis();
  uint8_t reg = 0x49, st = 0;
  if (i2c_master_transmit_receive(pmu, &reg, 1, &st, 1, 20) != ESP_OK || !(st &= 0x0C)) return;
  const uint8_t clr[2] = {0x49, st};
  i2c_master_transmit(pmu, clr, 2, 20);
  const uint8_t ev = (st & 0x08 ? HALO_PWR_CLICK : 0) | (st & 0x04 ? HALO_PWR_LONG : 0);
  __atomic_fetch_or(&pwr_ev, ev, __ATOMIC_RELAXED);
  LOG("pwr:%s%s\n", ev & HALO_PWR_CLICK ? " click" : "", ev & HALO_PWR_LONG ? " long" : "");
}

bool ht_pwr_look() {
  ht_bus_lock();
  pmu_poll(true);
  ht_bus_unlock();
  return __atomic_load_n(&pwr_ev, __ATOMIC_RELAXED);
}

uint8_t halo_pwr_event() {
  return __atomic_exchange_n(&pwr_ev, 0, __ATOMIC_RELAXED);
}

#ifdef HALO_BOARD_AMOLED206
// The fullest restart the watch has (8 Dec 2026; its case hides the buttons and the battery's plug): REG 0x10 bit 1 —
// "restart the SoC system, POWOFF/POWON and reset the related registers". The chip takes every rail down (VCC3V3: the
// ESP32, the panel, the touch, the motion sensor, the codec) and brings them up again by itself, its own registers back
// at the factory's (pmu_rails puts ours at the start). Checked on the cable: USB gone and back in under a second, the
// start's line "on by ? (0x00)", the clock chip kept its time. true — the order went out (the power goes in a moment)
bool halo_power_cycle() {
  if (!pmu) return false;
  ht_bus_lock();
  const uint8_t w[2] = {0x10, (uint8_t)(pmu_reg(0x10) | 0x02)};
  const bool ok = i2c_master_transmit(pmu, w, 2, 20) == ESP_OK;
  ht_bus_unlock();
  return ok;
}
#endif

#ifdef HALO_BOARD_AMOLED206
// (debug) What the FT3168 says beyond the first finger — a palm, its proximity mode (0xB0; FocalTech's phones read
// "near"/"far" at 0x01). tpwatch on|off — every 20 ms read 0x00..0x0E, 0xB0, 0xD3 and 0x80..0xCF and log what changes,
// and 0x01 with every report;
// tpreg R — read, tpreg R V — write; hex. Without a finger the chip sleeps and does not answer: a write it missed waits
// (up to 4) and goes in the moment it answers again — the next touch
static volatile bool tp_watch;
static volatile int tp_pend[4] = {-1, -1, -1, -1};  // reg << 8 | value
static void tp_dump() {
  static uint8_t last[17];
  static const uint8_t r0 = 0x00, rb = 0xB0, rd = 0xD3;
  uint8_t b[17] = {};
  ht_bus_lock();
  bool ok = i2c_master_transmit_receive(dev, &r0, 1, b, 15, 20) == ESP_OK;
  ok = ok && i2c_master_transmit_receive(dev, &rb, 1, b + 15, 1, 20) == ESP_OK;
  ok = ok && i2c_master_transmit_receive(dev, &rd, 1, b + 16, 1, 20) == ESP_OK;
  ht_bus_unlock();
  static bool was_ok = true;
  if (ok != was_ok) LOG("tp: %s\n", ok ? "answers" : "no answer (asleep?)"), was_ok = ok;
  for (int i = 0; ok && i < 4; i++)
    if (tp_pend[i] >= 0) {
      const uint8_t w[2] = {(uint8_t)(tp_pend[i] >> 8), (uint8_t)tp_pend[i]};
      ht_bus_lock();
      const bool done = i2c_master_transmit(dev, w, 2, 20) == ESP_OK;
      ht_bus_unlock();
      LOG("tpreg 0x%02x <- 0x%02x %s (waited)\n", w[0], w[1], done ? "done" : "FAILED");
      if (done) tp_pend[i] = -1;
    }
  if (!ok) return;
  // The chip's settings and state, 0x80..0xCF: the first read whole, then only what changed
  static uint8_t hi_last[80];
  static bool hi_seen;
  static const uint8_t r8 = 0x80;
  uint8_t hi[80] = {};
  ht_bus_lock();
  const bool hi_ok = i2c_master_transmit_receive(dev, &r8, 1, hi, sizeof hi, 20) == ESP_OK;
  ht_bus_unlock();
  if (hi_ok && !hi_seen) {
    hi_seen = true, memcpy(hi_last, hi, sizeof hi);
    for (int row = 0; row < 80; row += 16) {
      char s[64];
      int n = 0;
      for (int i = 0; i < 16; i++) n += snprintf(s + n, sizeof s - n, "%02X ", hi[row + i]);
      LOG("tp 0x%02X: %s\n", 0x80 + row, s);
    }
  } else if (hi_ok && memcmp(hi, hi_last, sizeof hi)) {
    char s[160];
    int n = 0;
    for (int i = 0; i < 80 && n < (int)sizeof s - 16; i++)
      if (hi[i] != hi_last[i]) n += snprintf(s + n, sizeof s - n, "%02X:%02X>%02X ", 0x80 + i, hi_last[i], hi[i]);
    memcpy(hi_last, hi, sizeof hi);
    LOG("tp hi %s\n", s);
  }
  if (!memcmp(b, last, sizeof b)) return;
  memcpy(last, b, sizeof b);
  char s[96];
  int n = 0;
  for (int i = 0; i < 15; i++) n += snprintf(s + n, sizeof s - n, "%02X%s", b[i], i == 1 || i == 2 || i == 8 ? " | " : " ");
  LOG("tp %s| B0 %02X D3 %02X\n", s, b[15], b[16]);
}
#endif

static void touch_task(void *) {
  for (;;) {
    ht_bus_lock();
    pmu_poll();
    battery_poll();
    ht_bus_unlock();
#ifdef HALO_IMU_POLLED
    static uint32_t motion_at;  // the motion sensor's flag, every 100 ms (halo_power.cpp)
    if (millis() - motion_at >= 100) motion_at = millis(), hp_motion_poll();
#endif
#ifdef HT_REG_REPORT
#ifdef HALO_BOARD_AMOLED206
    if (tp_watch) tp_dump();
    const bool pulse = ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(tp_watch ? 20 : palm_lying ? 40 : hist_n ? 25 : 60));
    if (!pulse && palm_lying) {  // (a palm lying: is it still there — its strength)
      static const uint8_t r80 = 0x80;
      uint8_t v = 0;
      ht_bus_lock();
      const bool ok = i2c_master_transmit_receive(dev, &r80, 1, &v, 1, 20) == ESP_OK;
      ht_bus_unlock();
      if (ok && v > palm_peak) palm_peak = v;
      if (ok && v > PALM_NONE) palm_seen_ms = millis();  // (still on the glass)
      if (!ok || (v <= PALM_NONE && (palm_peak > PALM_NONE + 1 || millis() - palm_ms > 400))) palm_lift();
    }
#else
    const bool pulse = ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(hist_n ? 25 : 60));
#endif
    if (!pulse && !hist_n) continue;
    const uint32_t t = pulse ? irq_us : (uint32_t)esp_timer_get_time();
    static const uint8_t reg = 0x01;  // (from the gesture register: a palm)
    uint8_t raw[6] = {};
    const uint8_t *b = raw + 1;
    ht_bus_lock();
    bool ok = i2c_master_transmit_receive(dev, &reg, 1, raw, sizeof raw, 20) == ESP_OK;
    ht_bus_unlock();
    int tries = 1;
    if (!ok && pulse) {  // (a chip just out of its own sleep may not answer at once: once more, 3 ms on)
      vTaskDelay(pdMS_TO_TICKS(3));
      ht_bus_lock();
      ok = i2c_master_transmit_receive(dev, &reg, 1, raw, sizeof raw, 20) == ESP_OK;
      ht_bus_unlock();
      tries = 2;
    }
    // The first report after a quiet spell — in the log: did the chip send one, could it be read, what it said (the
    // first tap after a long Always On woke nothing, the second did: 29 Nov 2026)
    static uint32_t tp_last_ms;
    if (pulse && millis() - tp_last_ms > TP_QUIET_MS) {
      LOG("touch: first report after %lu s quiet%s: %s, fingers %d, event %d, gesture %02X\n",
          (unsigned long)((millis() - tp_last_ms) / 1000), tp_kicked ? " (the one that woke the board)" : "",
          !ok ? "NOT read (no answer twice)" : tries > 1 ? "read on the 2nd try" : "read", ok ? b[0] & 0x0F : -1,
          ok ? b[1] >> 6 : -1, raw[0]);
    }
    if (pulse) tp_last_ms = millis();
    tp_kicked = false;
    if (!ok) continue;
#ifdef HALO_BOARD_AMOLED206  // (tpwatch: the 2.06's only)
    if (tp_watch) {
      static uint8_t g;
      if (raw[0] != g) LOG("tp g %02X > %02X (fingers %d, event %d)\n", g, raw[0], b[0] & 0x0F, b[1] >> 6), g = raw[0];
    }
#endif
    if (palm_listen) palm_report(raw[0] == 0x01 && !(b[0] & 0x0F));
    if (!(b[0] & 0x0F) || (b[1] >> 6) == 1) {
      release(pulse ? "lift" : "lift, read");
      continue;
    }
    static int16_t raw_x = -1, raw_y = -1;
    const int px = (b[1] & 0x0F) << 8 | b[2], py = (b[3] & 0x0F) << 8 | b[4];
    if (!pulse && hist_n && px == raw_x && py == raw_y) continue;  // (a read between pulses: the same report again)
    raw_x = px, raw_y = py;
#if defined(HALO_LANDSCAPE) && defined(HALO_FLIP)  // (held wide, turned right: as halo_display.cpp turns the bands)
    const int x = HALO_W - 1 - py, y = px;
#elif defined(HALO_LANDSCAPE)  // (held wide, turned left)
    const int x = py, y = HALO_H - 1 - px;
#elif defined(HALO_UPSIDE) || defined(HALO_TOUCH_TURNED)  // (upright, turned 180°: as halo_display.cpp turns the bands;
    const int x = HALO_W - 1 - px, y = HALO_H - 1 - py;        // the 1.43C — as its panel is told to turn the picture)
#else
    const int x = px, y = py;
#endif
#else
    if (!ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(60))) {  // 60 мс без отчётов — палец убрали
      if (hist_n) release("timeout");
      continue;
    }
    const uint32_t t = irq_us;
    static const uint8_t cmd[2] = {0xD0, 0x00}, ack[3] = {0xD0, 0x00, 0xAB};
    uint8_t b[15] = {};
    ht_bus_lock();
    const bool ok = i2c_master_transmit_receive(dev, cmd, 2, b, sizeof(b), 20) == ESP_OK;
    if (ok) i2c_master_transmit(dev, ack, 3, 20);
    ht_bus_unlock();
    if (!ok) continue;
    if (b[6] != 0xAB) continue;
    const int n = b[5] & 0x7F;
    const bool palm = palm_listen && (b[4] & 0x80);
    if (palm_listen) palm_report(palm);
    if (!n || (b[0] & 0x0F) != 6 || palm) {
      release("lift");
      continue;
    }
    // (the rect inside the round: the panel's point less where our screen starts on it — board.h; outside it the
    // finger is held to the screen's edge below, so a swipe from the circle's rim is a swipe from the screen's edge)
    const int x = HALO_PANEL_W - ((b[1] << 4) | (b[3] >> 4)) - HALO_PANEL_DX,
              y = HALO_PANEL_H - ((b[2] << 4) | (b[3] & 0x0F)) - HALO_PANEL_Y;
#endif
    const HaloTouchSample s = {(int16_t)constrain(x, 0, HALO_W - 1), (int16_t)constrain(y, 0, HALO_H - 1), t};
    portENTER_CRITICAL(&hist_mux);
    hist_head = (hist_head + 1) % HIST;
    hist[hist_head] = s;
    if (hist_n < HIST) hist_n++;
    portEXIT_CRITICAL(&hist_mux);
    trace_mark(TR_TOUCH_READ, s.x, s.y);
    if (!reports++) down_x = s.x, down_y = s.y, tp_downs++, LOG("touch down %d,%d\n", s.x, s.y);
    last_x = s.x, last_y = s.y;
  }
}

void ht_kick() {  // read a report now (its interrupt may have been missed: halo_power.cpp turns it off in sleep)
  tp_kicked = true;
  if (task) xTaskNotifyGive(task);
}

i2c_master_dev_t *ht_i2c_device(uint8_t addr);
i2c_master_dev_t *ht_i2c_device(uint8_t addr) {
  if (!bus) return nullptr;
  i2c_device_config_t dc = {};
  dc.dev_addr_length = I2C_ADDR_BIT_LEN_7, dc.device_address = addr, dc.scl_speed_hz = 400000;
  i2c_master_dev_handle_t h = nullptr;
  ht_bus_lock();
  if (i2c_master_probe(bus, addr, 50) != ESP_OK || i2c_master_bus_add_device(bus, &dc, &h) != ESP_OK) h = nullptr;
  ht_bus_unlock();
  return h;
}

#if defined(HALO_BOARD_AMOLED206) || defined(HALO_BOARD_AMOLED143C) || defined(HALO_BOARD_LCD183)
void ht_mic_chip_down(bool down) {
  static i2c_master_dev_t *adc;
  if (!adc) adc = ht_i2c_device(0x40);
  if (!adc) return;
  const uint8_t ch = down ? 0xFF : 0x00;
  const uint8_t w[][2] = {{0x47, ch}, {0x48, ch}, {0x49, ch}, {0x4A, ch}, {0x4B, 0xFF}, {0x4C, 0xFF},
                          {0x01, (uint8_t)(down ? 0x7F : 0x20)}, {0x06, (uint8_t)(down ? 0x07 : 0x00)}};
  ht_bus_lock();
  for (const auto &r : w) i2c_master_transmit(adc, r, 2, 20);
  ht_bus_unlock();
}
#endif

HaloI2c halo_i2c(uint8_t addr) {
  return ht_i2c_device(addr);
}

bool halo_i2c_write(HaloI2c d, uint8_t reg, uint8_t val) {
  const uint8_t w[2] = {reg, val};
  if (!d) return false;
  ht_bus_lock();
  const bool ok = i2c_master_transmit(d, w, 2, 20) == ESP_OK;
  ht_bus_unlock();
  return ok;
}

bool halo_i2c_read(HaloI2c d, uint8_t reg, uint8_t *buf, int n) {
  if (!d) return false;
  ht_bus_lock();
  const bool ok = i2c_master_transmit_receive(d, &reg, 1, buf, n, 20) == ESP_OK;
  ht_bus_unlock();
  return ok;
}

#ifdef HALO_BOARD_AMOLED206
// ---------- pbench: what the panel costs, read off the battery's own voltage (30 Nov 2026) ----------
// The user: "the screen always on — how can it burn the least". The AXP2101 measures no current, but the battery's
// voltage sags by I·R (the cell, its wires, the connector): the panel is switched between states again and again, the
// voltage averaged in each; the differences are the currents' differences × R. A round goes through the states forward
// then backward (a slow drift — discharge, warmth — cancels); its result — each state's sag below the first one; over
// the rounds — the median, and the mean ± its error of the rounds near the median (a Wi-Fi sync or a touch spoils a
// round or two). On battery only: armed on USB, it starts 20 s after the cable goes (Always On by then), holds the board
// awake, ends after its minutes or as soon as the cable is back. R (the mA) — pbench cal, on USB while charging below
// ~4.1 V: the charger's current 100 ↔ 200 mA (0x62: 4 / 8), the battery's step / 100 mA.
// pbench S1,S2,… [min] — states: sleep (0x10: its DC/DC, oscillator and scan stopped), off (0x28), black (0x22: all
// pixels off, the panel running), face (0x13: what the watch shows), white (0x23: all pixels on), rows / cols (partial,
// 0x12: only the middle third of the rows / of the columns shown), idle / idlerows (0x39: the panel's own scan 60 → 15 Hz —
// found 30 Nov 2026 by TE; the colours stay, so the eye saw no change on 29 Nov; idlerows — with rows' partial), asis (as
// the watch keeps it: the engine's brightness and Idle — Always On's own, the control run); S@N — the brightness (0x51) in it, else 24 (Always
// On's). pbench cal [min]; pbench r N — R known (mΩ: it lives till a restart); pbench stop; pbench — the result.
#include <esp_heap_caps.h>
enum { PB_SLEEP, PB_OFF, PB_BLACK, PB_FACE, PB_WHITE, PB_ROWS, PB_COLS, PB_IDLE, PB_IDLEROWS, PB_ASIS, PB_KINDS };
static const char *const PB_NAMES[PB_KINDS] = {"sleep", "off", "black", "face", "white", "rows", "cols", "idle", "idlerows", "asis"};
#define PB_MAX 8
#define PB_ROUNDS 200
#define PB_SETTLE_MS 400  // after a switch: the panel's own supplies settle, the battery's quick part of the sag
#define PB_DWELL_MS 1100  // then averaged (a sample every 5 ms)
struct PbState {
  uint8_t kind, bright;
};
static PbState pb_st[PB_MAX];
static int pb_n, pb_min, pb_rounds;
static bool pb_cal, pb_asleep;
static volatile bool pb_stop;
static volatile int pb_phase;  // 0 — nothing, 1 — armed (the cable still in), 2 — running, 3 — done
static float *pb_d;            // [round][state]: the sag below the first state, µV (cal: the rise of 200 mA over 100)
static float pb_rmohm;         // R, mΩ (pbench cal); 0 — not known
static uint8_t pb_icc0, pb_bright0;

static uint32_t pb_vbat_uv(int ms) {  // the battery's mean voltage over ms, µV
  int64_t s = 0;
  int n = 0;
  const uint32_t t0 = millis();
  while (millis() - t0 < (uint32_t)ms) {
    uint8_t r = 0x34, b[2] = {0, 0};
    ht_bus_lock();
    i2c_master_transmit_receive(pmu, &r, 1, b, 2, 20);
    ht_bus_unlock();
    s += (b[0] & 0x1F) << 8 | b[1], n++;
    vTaskDelay(pdMS_TO_TICKS(5));
  }
  return n ? (uint32_t)(s * 1000 / n) : 0;
}

uint32_t ht_vbat_uv(int ms) {  // (drain, halo_power.cpp)
  return pb_vbat_uv(ms);
}

// (sbench, halo_power.cpp) n raw readings of the battery's voltage one after another, mV, each with its time since t0
// (in 0.1 ms): the first ones after a wake-up are the nearest thing to the voltage the battery had asleep
int ht_vbat_burst(uint16_t *mv, uint16_t *at, int n, int64_t t0_us) {
  if (!pmu) return 0;
  ht_bus_lock();
  for (int i = 0; i < n; i++) {
    uint8_t r = 0x34, b[2] = {0, 0};
    i2c_master_transmit_receive(pmu, &r, 1, b, 2, 20);
    mv[i] = (b[0] & 0x3F) << 8 | b[1];
    const int64_t t = (esp_timer_get_time() - t0_us) / 100;
    at[i] = t > 65535 ? 65535 : (uint16_t)t;
    esp_rom_delay_us(250);
  }
  ht_bus_unlock();
  return n;
}
int ht_pmu_rw(uint8_t r, int v) {  // the power chip's register: v < 0 — read, else written and read back
  if (!pmu) return -1;
  ht_bus_lock();
  if (v >= 0) {
    const uint8_t w[2] = {r, (uint8_t)v};
    i2c_master_transmit(pmu, w, 2, 20);
  }
  const uint8_t got = pmu_reg(r);
  ht_bus_unlock();
  return got;
}
int ht_pmu_bits(uint8_t r, uint8_t set, uint8_t clear) {  // the power chip's register: bits set / cleared in one lock
  if (!pmu) return -1;
  ht_bus_lock();
  const uint8_t w[2] = {r, (uint8_t)((pmu_reg(r) & ~clear) | set)};
  i2c_master_transmit(pmu, w, 2, 20);
  const uint8_t got = pmu_reg(r);
  ht_bus_unlock();
  return got;
}
void ht_touch_hibernate(bool on) {  // the FT3168 off (0xA5 = 3: only its reset brings it back) / reset and set up again
  ht_bus_lock();
  if (on) {
    const uint8_t w[2] = {0xA5, 0x03};
    i2c_master_transmit(dev, w, 2, 20);
  } else {
    gpio_set_level((gpio_num_t)HALO_PIN_TP_RST, 0);
    vTaskDelay(pdMS_TO_TICKS(10));
    gpio_set_level((gpio_num_t)HALO_PIN_TP_RST, 1);
    vTaskDelay(pdMS_TO_TICKS(200));
    const uint8_t w_mode[2] = {0xA4, 0x01}, w_mon[2] = {0x89, 10};
    i2c_master_transmit(dev, w_mode, 2, 20);
    i2c_master_transmit(dev, w_mon, 2, 20);
  }
  ht_bus_unlock();
}

static uint32_t pb_area(int a, int b) {  // the partial area's 4 bytes: start high, start low, end high, end low
  return (uint32_t)(a >> 8) | (uint32_t)(a & 0xFF) << 8 | (uint32_t)(b >> 8) << 16 | (uint32_t)(b & 0xFF) << 24;
}

static void pb_apply(int i) {
  if (pb_cal) {  // (the charger's constant current: 100 mA, 200 mA)
    const uint8_t w[2] = {0x62, (uint8_t)((pb_icc0 & 0xE0) | (i ? 8 : 4))};
    ht_bus_lock();
    i2c_master_transmit(pmu, w, 2, 20);
    ht_bus_unlock();
    return;
  }
  const PbState &s = pb_st[i];
  if (s.kind == PB_SLEEP) {
    if (!pb_asleep) hf_panel_cmd(0x10, 0, 0), pb_asleep = true;
    return;
  }
  if (pb_asleep) {  // (Sleep Out: its supplies up again; the picture sent anew in case a frame was lost meanwhile)
    hf_panel_cmd(0x11, 0, 0), pb_asleep = false;
    vTaskDelay(pdMS_TO_TICKS(130));
    halo_damage_all();
  }
  if (s.kind == PB_ASIS) {
    hf_panel_cmd(0x51, hd_brightness(), 1), hf_panel_cmd(0x29, 0, 0), hf_panel_cmd(0x13, 0, 0);
    hf_panel_cmd(hd_idle() ? 0x39 : 0x38, 0, 0);
    return;
  }
  hf_panel_cmd(0x51, s.bright, 1);
  hf_panel_cmd(0x29, 0, 0);
  hf_panel_cmd(0x13, 0, 0);  // (Normal Display Mode: out of all pixels off / on and of partial)
  hf_panel_cmd(s.kind == PB_IDLE || s.kind == PB_IDLEROWS ? 0x39 : 0x38, 0, 0);  // (Idle on / off)
  const int r0 = 0, r1 = HALO_PANEL_H - 1, c0 = HALO_PANEL_X, c1 = HALO_PANEL_X + HALO_PANEL_W - 1;
  switch (s.kind) {
    case PB_OFF: hf_panel_cmd(0x28, 0, 0); break;
    case PB_BLACK: hf_panel_cmd(0x22, 0, 0); break;
    case PB_WHITE: hf_panel_cmd(0x23, 0, 0); break;
    case PB_ROWS:
    case PB_IDLEROWS:
    case PB_COLS: {
      const bool rows = s.kind != PB_COLS;
      const int h3 = HALO_PANEL_H / 3, w3 = HALO_PANEL_W / 3;
      hf_panel_cmd(0x30, rows ? pb_area(h3, 2 * h3 - 1) : pb_area(r0, r1), 4);
      hf_panel_cmd(0x31, rows ? pb_area(c0, c1) : pb_area(c0 + w3, c0 + 2 * w3 - 1), 4);
      hf_panel_cmd(0x12, 0, 0);
      break;
    }
  }
}

static void pb_restore() {
  if (pb_cal) {
    const uint8_t w[2] = {0x62, pb_icc0};
    ht_bus_lock();
    i2c_master_transmit(pmu, w, 2, 20);
    ht_bus_unlock();
    return;
  }
  if (pb_asleep) hf_panel_cmd(0x11, 0, 0), pb_asleep = false, vTaskDelay(pdMS_TO_TICKS(130));
  hf_panel_cmd(0x13, 0, 0);
  hf_panel_cmd(hd_idle() ? 0x39 : 0x38, 0, 0);  // (Idle as the engine keeps it: Always On's own)
  hf_panel_cmd(halo_display_is_on() ? 0x29 : 0x28, 0, 0);
  hf_panel_cmd(0x51, pb_bright0, 1);
  halo_damage_all();
}

static float pb_report() {  // (returns the last state's mean: cal — the step that gives R)
  const int n = pb_cal ? 2 : pb_n;
  float last = 0;
  if (!pb_rounds) return LOG("pbench: no rounds yet\n"), 0;
  LOG("pbench: %d rounds%s, R %s\n", pb_rounds, pb_phase == 2 ? " so far" : "", pb_rmohm > 0 ? "known" : "unknown");
  static float v[PB_ROUNDS];
  for (int i = 1; i < n; i++) {
    for (int r = 0; r < pb_rounds; r++) v[r] = pb_d[r * PB_MAX + i];
    for (int a = 1; a < pb_rounds; a++)  // (insertion sort: a few hundred at most)
      for (int b = a; b > 0 && v[b] < v[b - 1]; b--) std::swap(v[b], v[b - 1]);
    const float med = v[pb_rounds / 2];
    static float dev[PB_ROUNDS];
    for (int r = 0; r < pb_rounds; r++) dev[r] = fabsf(v[r] - med);
    for (int a = 1; a < pb_rounds; a++)
      for (int b = a; b > 0 && dev[b] < dev[b - 1]; b--) std::swap(dev[b], dev[b - 1]);
    const float lim = fmaxf(4 * 1.4826f * dev[pb_rounds / 2], 30);  // (4 robust sigmas, at least 30 µV)
    double s = 0, q = 0;
    int k = 0;
    for (int r = 0; r < pb_rounds; r++)
      if (fabsf(v[r] - med) <= lim) s += v[r], q += (double)v[r] * v[r], k++;
    const double mean = k ? s / k : 0, sd = k > 1 ? sqrt(fmax(0, (q - s * s / k) / (k - 1))) : 0;
    const double se = k ? sd / sqrt((double)k) : 0;
    last = (float)mean;
    if (pb_cal) {
      LOG("pbench cal: 200 mA lifts the battery %.0f uV over 100 mA (median %.0f, +-%.0f, %d of %d rounds) -> R %.0f mOhm\n",
          mean, med, se, k, pb_rounds, mean / 100);
    } else {
      char ma[40] = "";
      if (pb_rmohm > 0) snprintf(ma, sizeof ma, " = %.2f mA (+-%.2f)", mean / pb_rmohm, se / pb_rmohm);
      LOG("pbench: %-5s@%-3d over %-5s@%-3d: %6.0f uV (median %6.0f, +-%.0f, %d of %d rounds)%s\n",
          PB_NAMES[pb_st[i].kind], pb_st[i].bright, PB_NAMES[pb_st[0].kind], pb_st[0].bright, mean, med, se, k,
          pb_rounds, ma);
    }
  }
  return last;
}

static void pb_task(void *) {
  // armed: the panel's bench waits for the cable to go (20 s more — Always On by then), the charger's for nothing
  if (!pb_cal) {
    uint32_t gone = 0;
    while (!pb_stop) {
      const bool usb = halo_battery().usb;
      if (usb) gone = 0;
      else if (!gone) gone = millis() | 1, LOG("pbench: on battery — starting in 20 s\n");
      else if (millis() - gone > 20000) break;
      vTaskDelay(pdMS_TO_TICKS(250));
    }
  }
  if (!pb_stop) {
    pb_phase = 2, pb_rounds = 0, pb_bright0 = hd_brightness();
    halo_stay_awake(true);
    if (!pb_cal) hf_bench_hold(true);  // (the panel alone: the CPU's per-frame work held — halo_frame.cpp)
    LOG("pbench: running %d min\n", pb_min);
    const int n = pb_cal ? 2 : pb_n;
    const uint32_t t0 = millis();
    while (!pb_stop && pb_rounds < PB_ROUNDS && millis() - t0 < (uint32_t)pb_min * 60000) {
      double m[PB_MAX] = {0};
      bool ok = true;
      for (int pass = 0; pass < 2 && ok; pass++)
        for (int k = 0; k < n && ok; k++) {
          const int i = pass ? n - 1 - k : k;
          pb_apply(i);
          vTaskDelay(pdMS_TO_TICKS(PB_SETTLE_MS));
          m[i] += pb_vbat_uv(PB_DWELL_MS) * 0.5;
          ok = !pb_stop && halo_battery().usb == pb_cal;  // (the cable back — the panel's bench ends; gone — the cal's)
        }
      if (!ok) break;
      for (int i = 0; i < n; i++) pb_d[pb_rounds * PB_MAX + i] = (float)(pb_cal ? m[1] - m[0] : m[0] - m[i]);
      pb_rounds++;
    }
    hf_bench_hold(false);
    pb_restore();
    halo_stay_awake(false);
    pb_phase = 3;
    const float step = pb_report();
    if (pb_cal && step > 0) pb_rmohm = step / 100;  // (µV per mA = mΩ)
    LOG("pbench: done\n");
  } else {
    pb_phase = 0;
  }
  vTaskDelete(nullptr);
}

static void pb_command(const char *a) {
  while (*a == ' ') a++;
  if (!*a) return (void)pb_report();
  if (!strncmp(a, "stop", 4)) return (void)(pb_stop = true);
  if (a[0] == 'r' && a[1] == ' ') return (void)(pb_rmohm = (float)atof(a + 2), LOG("pbench: R %.0f mOhm\n", pb_rmohm));
  if (pb_phase == 1 || pb_phase == 2) return (void)LOG("pbench: busy (pbench stop)\n");
  if (!pmu) return;
  if (!pb_d) pb_d = (float *)heap_caps_calloc(PB_ROUNDS * PB_MAX, sizeof(float), MALLOC_CAP_SPIRAM);
  if (!pb_d) return (void)LOG("pbench: no memory\n");
  pb_cal = !strncmp(a, "cal", 3), pb_stop = false, pb_rounds = 0;
  if (pb_cal) {
    const HaloBattery b = halo_battery();
    if (!b.usb || !b.charging || b.mv > 4100) return (void)LOG("pbench cal: on USB, charging, below 4.1 V only\n");
    ht_bus_lock();
    pb_icc0 = pmu_reg(0x62);
    ht_bus_unlock();
    const int m = atoi(a + 3);
    pb_min = m > 0 ? constrain(m, 1, 10) : 2;
  } else {
    char names[96];
    int min = 10;
    if (sscanf(a, "%95s %d", names, &min) < 1) return;
    pb_n = 0;
    for (char *t = strtok(names, ","); t && pb_n < PB_MAX; t = strtok(nullptr, ",")) {
      char *at = strchr(t, '@');
      const int br = at ? constrain(atoi(at + 1), 0, 255) : 24;
      if (at) *at = 0;
      int k = 0;
      while (k < PB_KINDS && strcmp(t, PB_NAMES[k])) k++;
      if (k == PB_KINDS) return (void)LOG("pbench: no state %s (sleep off black face white rows cols idle idlerows asis)\n", t);
      pb_st[pb_n++] = {(uint8_t)k, (uint8_t)br};
    }
    if (pb_n < 2) return (void)LOG("pbench: two states at least\n");
    pb_min = constrain(min, 1, 60);
  }
  pb_phase = 1, pb_asleep = false;
  LOG("pbench: armed — %s\n", pb_cal ? "the charger's 100 / 200 mA" : "unplug the cable, don't touch the watch");
  xTaskCreatePinnedToCore(pb_task, "pbench", 4096, nullptr, 2, nullptr, 0);
}
#endif

static bool bus_begin() {
#ifdef HALO_XIO_ADDR
  if (bus) return true;  // (the 1.8: hx_reset started it before the panel)
#endif
  bus_mx = xSemaphoreCreateMutex();
  i2c_master_bus_config_t bc = {};
  bc.i2c_port = I2C_NUM_0;
  bc.sda_io_num = (gpio_num_t)HALO_PIN_SDA;
  bc.scl_io_num = (gpio_num_t)HALO_PIN_SCL;
  bc.clk_source = I2C_CLK_SRC_DEFAULT;
  bc.glitch_ignore_cnt = 7;
  bc.flags.enable_internal_pullup = 1;
  return i2c_new_master_bus(&bc, &bus) == ESP_OK;
}

#ifdef HALO_XIO_ADDR
// The 1.8's TCA9554: register 1 — the outputs, 3 — which pins are inputs (1). EXIO0..2 and EXIO7 are driven; the
// rest stay inputs: the clock chip's interrupt (3), SYS_OUT — PWR held (4), the power chip's (5), the motion
// sensor's (6)
static i2c_master_dev_handle_t xio;
static bool xio_w(uint8_t r, uint8_t v) {
  const uint8_t w[2] = {r, v};
  return i2c_master_transmit(xio, w, 2, 20) == ESP_OK;
}

bool hx_reset() {
  if (!bus_begin()) return false;
  i2c_device_config_t dc = {};
  dc.dev_addr_length = I2C_ADDR_BIT_LEN_7, dc.device_address = HALO_XIO_ADDR, dc.scl_speed_hz = 400000;
  if (!xio &&
      (i2c_master_probe(bus, HALO_XIO_ADDR, 50) != ESP_OK || i2c_master_bus_add_device(bus, &dc, &xio) != ESP_OK)) {
    xio = nullptr;
    return LOG("display: the I/O expander (TCA9554, 0x20) NOT FOUND\n"), false;
  }
  // As Waveshare's examples: the panel's power and both resets low for 20 ms, then high (the card's CS stays high)
  const uint8_t outs = HALO_XIO_LCD_RST | HALO_XIO_LCD_PWR | HALO_XIO_TP_RST | HALO_XIO_SD_CS;
  bool ok = xio_w(0x01, HALO_XIO_SD_CS) && xio_w(0x03, (uint8_t)~outs);
  delay(20);
  ok = ok && xio_w(0x01, outs);
  if (!ok) LOG("display: the I/O expander did not take its outputs\n");
  return ok;
}
#endif

bool ht_begin() {
  if (!bus_begin()) return false;
  i2c_device_config_t dc = {};
  dc.dev_addr_length = I2C_ADDR_BIT_LEN_7;
  dc.device_address = HALO_TOUCH_ADDR;
  dc.scl_speed_hz = 400000;
  if (i2c_master_bus_add_device(bus, &dc, &dev) != ESP_OK) return false;

#ifndef HALO_BOARD_AMOLED18  // (the 1.8's reset: hx_reset, with the panel's — more than 50 ms ago by now)
  gpio_set_direction((gpio_num_t)HALO_PIN_TP_RST, GPIO_MODE_OUTPUT);  // сброс: низкий 10 мс
  gpio_set_level((gpio_num_t)HALO_PIN_TP_RST, 0);
  delay(10);
  gpio_set_level((gpio_num_t)HALO_PIN_TP_RST, 1);
#endif
#if defined(HALO_BOARD_AMOLED18) || defined(HALO_BOARD_AMOLED143C) || defined(HALO_BOARD_LCD183)
#if defined(HALO_BOARD_AMOLED143C) || defined(HALO_BOARD_LCD183)  // (its reset was just now: the chip answers ~50 ms
                                                                  // later — asked up to 300 ms)
  bool found = false;
  for (int i = 0; i < 6 && !found; i++) delay(50), found = i2c_master_probe(bus, HALO_TOUCH_ADDR, 50) == ESP_OK;
#else
  const bool found = i2c_master_probe(bus, HALO_TOUCH_ADDR, 50) == ESP_OK;
#endif
  uint8_t tp_id = 0, tp_mode = 0;
  if (found) {
    const uint8_t r_id = 0xA7, r_mode = 0xFA;  // chip id; INT mode (its own: while touched, on a change, a gesture)
    i2c_master_transmit_receive(dev, &r_id, 1, &tp_id, 1, 20);
    i2c_master_transmit_receive(dev, &r_mode, 1, &tp_mode, 1, 20);
#if defined(HALO_BOARD_AMOLED18) || defined(HALO_BOARD_AMOLED143C)
    // Its own sleep, off from the factory: 2 s untouched (0xF9) — it only looks for a touch (0xFE: 0 — may sleep), INT
    // as ever. −8 mW, asleep and awake
    const uint8_t w_after[2] = {0xF9, 2}, w_sleep[2] = {0xFE, 0};
    i2c_master_transmit(dev, w_after, 2, 20), i2c_master_transmit(dev, w_sleep, 2, 20);
#endif
  }
#elif defined(HALO_BOARD_AMOLED206)
  delay(200);  // (FocalTech: ~200 ms after the reset before it answers)
  const bool found = i2c_master_probe(bus, HALO_TOUCH_ADDR, 50) == ESP_OK;
  uint8_t tp_id = 0, tp_mode = 0;
  if (found) {
    const uint8_t r_id = 0xA0, r_mode = 0xA4, w_mode[2] = {0xA4, 0x01};  // id; INT: a pulse per report
    // Its monitor (untouched 10 s: it only looks for a touch, reports none — a quick tap could be gone before it is
    // active again) scans more often: 10 as active, its own 50 (29 Nov 2026, the first tap after Always On)
    const uint8_t w_mon[2] = {0x89, 10};
    i2c_master_transmit_receive(dev, &r_id, 1, &tp_id, 1, 20);
    i2c_master_transmit(dev, w_mode, 2, 20);
    i2c_master_transmit(dev, w_mon, 2, 20);
    i2c_master_transmit_receive(dev, &r_mode, 1, &tp_mode, 1, 20);
    // Its own sleep (FocalTech's registers: 0x86 — to "monitor" by itself when untouched, 0x87 — after how many s,
    // 0x88 / 0x89 — the scan rate active / in monitor, 0xA5 — the power mode): only readable now, right after the reset
    uint8_t mon[4] = {}, pm = 0;
    const uint8_t r_mon = 0x86, r_pm = 0xA5;
    const bool mon_ok = i2c_master_transmit_receive(dev, &r_mon, 1, mon, 4, 20) == ESP_OK;
    i2c_master_transmit_receive(dev, &r_pm, 1, &pm, 1, 20);
    if (mon_ok) LOG("touch: FT3168 own sleep — auto %d, after %d s, scan %d / %d (active / monitor), power mode %d\n",
                    mon[0], mon[1], mon[2], mon[3], pm);
  }
#else
  delay(50);
  const bool found = i2c_master_probe(bus, 0x5A, 50) == ESP_OK;
#endif
#ifdef HALO_BATTERY_ADC  // (no power chip on the bus: the battery — an ADC pin)
  const bool bat_ok = bat_begin();
  ht_mic_chip_down(true);  // (the ES7210's reset leaves all four channels powered, and its LDO is always on: down till used)
#else
  // Чип питания: прерывания короткого и долгого нажатия PWR (регистр 0x41, биты 3 и 2), старые флаги — сбросить
  dc.device_address = 0x34;
  if (i2c_master_probe(bus, 0x34, 50) == ESP_OK && i2c_master_bus_add_device(bus, &dc, &pmu) == ESP_OK) {
    uint8_t reg = 0x41, en = 0;
    i2c_master_transmit_receive(pmu, &reg, 1, &en, 1, 20);
    const uint8_t w[2] = {0x41, (uint8_t)(en | 0x0C)}, c[2] = {0x49, 0x0F};
    i2c_master_transmit(pmu, w, 2, 20);
    i2c_master_transmit(pmu, c, 2, 20);
#ifdef HALO_BOARD_AMOLED206
    pmu_rails(true);  // (the factory leaves all 13 on: only DCDC1, ALDO1, ALDO2 feed anything)
    ht_mic_chip_down(true);  // (its reset leaves all four channels powered; before, only a use of the microphone ended it)
    hv_begin();              // the vibration motor: its pin low, its commands (halo_vibe.cpp)
#endif
#ifdef HALO_BOARD_AMOLED18
    pmu_rails(true);  // (only DCDC1 and ALDO1 feed anything)
#endif
#ifdef HALO_BOARD_LCD183
    ht_mic_chip_down(true);  // (the 2.06's ES7210: its reset leaves all four channels powered — down till used)
#endif
    pmu_set_bits(0x30, 0x1D), pmu_set_bits(0x68, 0x01), pmu_set_bits(0x18, 0x08);  // АЦП: батарея, USB, система,
                                                                                    // температура; поиск батареи, топливомер
  } else {
    pmu = nullptr;
  }
#endif
  halo_command("battery", [](const char *) {
    const HaloBattery b = halo_battery();
#ifdef HALO_BATTERY_ADC
    LOG("battery: %s, %d%% (by its voltage), %u mV, usb %s, %s (no power chip: an ADC pin and the charger's STAT)\n",
        b.present ? "present" : "none", b.percent, b.mv, b.usb ? "yes" : "no", b.charging ? "charging" : "not charging");
    return;
#endif
    LOG("battery: %s, %d%%, %u mV, usb %s (%u mV), %s; system %u mV, power chip %.1f C\n", b.present ? "present" : "none",
        b.percent, b.mv, b.usb ? "yes" : "no", b.vbus_mv, b.charging ? "charging" : "not charging", b.vsys_mv,
        b.temp10 / 10.0f);
  });
#ifdef HALO_BOARD_AMOLED206
  halo_command("rails", [](const char *a) {  // rails on — the factory's (all on), off — only those the board feeds
    if (!pmu) return;
    ht_bus_lock();
    pmu_rails(!strstr(a, "on"));
    ht_bus_unlock();
  });
  halo_command("pbench", pb_command);  // what the panel costs, by the battery's voltage (above)
#endif
  halo_command("sleepcpu", [](const char *a) { hp_cpu_pd(!strstr(a, "off")); });  // sleepcpu on|off (halo_power.cpp)
  halo_command("pmureg", [](const char *a) {  // (debug) pmureg R [V] — the power chip AXP2101, hex: read, or write then read
    unsigned r = 0, v = 0;
    const int n = sscanf(a, "%x %x", &r, &v);
    if (!pmu || n < 1) return;
    ht_bus_lock();
    if (n == 2) {
      const uint8_t w[2] = {(uint8_t)r, (uint8_t)v};
      i2c_master_transmit(pmu, w, 2, 20);
    }
    const uint8_t got = pmu_reg((uint8_t)r);
    ht_bus_unlock();
    LOG("pmureg 0x%02x = 0x%02x\n", r, got);
  });
  halo_command("pwr", [](const char *a) {  // pwr / pwr long — то же, что нажатие кнопки PWR
    __atomic_fetch_or(&pwr_ev, strstr(a, "long") ? HALO_PWR_LONG : HALO_PWR_CLICK, __ATOMIC_RELAXED);
  });
  halo_command("palm", [](const char *) {  // as a palm laid on the screen (listening)
    if (palm_listen) palm_ev = true;
    LOG("palm%s\n", palm_listen ? "" : ": not listening");
  });
#ifdef HALO_BOARD_AMOLED206
  // tpmon AUTO AFTER MON — the chip reset and its own sleep set: 0x86 (1 — to monitor by itself), 0x87 (after how many s
  // untouched), 0x89 (the monitor's scan; 50 its own). Monitor only looks for a touch, no report: found, it switches to
  // active — a quick tap may be gone by then (FT3168 datasheet 2.2.2; the first tap after Always On, 29 Nov 2026)
  halo_command("tpmon", [](const char *a) {
    int au = 1, af = 10, mo = 50;
    sscanf(a, "%d %d %d", &au, &af, &mo);
    gpio_set_level((gpio_num_t)HALO_PIN_TP_RST, 0);
    delay(10);
    gpio_set_level((gpio_num_t)HALO_PIN_TP_RST, 1);
    delay(200);
    const uint8_t w[4][2] = {{0xA4, 0x01}, {0x86, (uint8_t)au}, {0x87, (uint8_t)af}, {0x89, (uint8_t)mo}};
    uint8_t got[4] = {}, r = 0x86;
    ht_bus_lock();
    bool ok = true;
    for (auto &x : w) ok = ok && i2c_master_transmit(dev, x, 2, 20) == ESP_OK;
    ok = ok && i2c_master_transmit_receive(dev, &r, 1, got, 4, 20) == ESP_OK;
    ht_bus_unlock();
    LOG("tpmon: %s — auto %d, after %d s, scan %d / %d (active / monitor)\n", ok ? "set" : "NOT set (no answer)", got[0],
        got[1], got[2], got[3]);
  });
  halo_command("tpwidth", [](const char *a) {  // tpwidth on — measure INT's low pulses; tpwidth — what was measured
    if (strstr(a, "on")) {
      tp_w_n = tp_w_max = tp_w_fall = 0, tp_w_min = 0xFFFFFFFF, tp_width = true;
      gpio_set_intr_type((gpio_num_t)HALO_PIN_TP_INT, GPIO_INTR_ANYEDGE);
    } else if (strstr(a, "off")) {
      tp_width = false;
      gpio_set_intr_type((gpio_num_t)HALO_PIN_TP_INT, GPIO_INTR_NEGEDGE);
    }
    LOG("tpwidth %s: %lu pulses since start; measured %lu, low %lu..%lu us\n", tp_width ? "on" : "off",
        (unsigned long)tp_pulses, (unsigned long)tp_w_n, (unsigned long)(tp_w_n ? tp_w_min : 0), (unsigned long)tp_w_max);
  });
  halo_command("tpwatch", [](const char *a) {
    tp_watch = !strstr(a, "off");
    LOG("tpwatch %s\n", tp_watch ? "on" : "off");
  });
  halo_command("tpreg", [](const char *a) {
    unsigned r = 0, v = 0;
    const int n = sscanf(a, "%x %x", &r, &v);
    uint8_t got = 0;
    if (n == 2 && halo_i2c_write(dev, (uint8_t)r, (uint8_t)v)) {
      LOG("tpreg 0x%02x <- 0x%02x\n", r, v);
    } else if (n == 2) {
      for (int i = 0; i < 4; i++)
        if (tp_pend[i] < 0) {
          tp_pend[i] = (int)(r << 8 | (v & 0xFF));
          break;
        }
      LOG("tpreg 0x%02x <- 0x%02x waits for the chip (touch the screen; tpwatch on)\n", r, v);
      return;
    }
    if (n >= 1 && halo_i2c_read(dev, (uint8_t)r, &got, 1)) LOG("tpreg 0x%02x = 0x%02x\n", r, got);
    else if (n >= 1) LOG("tpreg 0x%02x: no answer\n", r);
  });
#endif

  xTaskCreatePinnedToCore(touch_task, "halo_touch", 3072, nullptr, 12, &task, 0);
  gpio_config_t io = {};
  io.pin_bit_mask = 1ull << HALO_PIN_TP_INT;
  io.mode = GPIO_MODE_INPUT;
  io.pull_up_en = GPIO_PULLUP_ENABLE;
  io.intr_type = GPIO_INTR_NEGEDGE;
  gpio_config(&io);
  gpio_install_isr_service(ESP_INTR_FLAG_IRAM);
  gpio_isr_handler_add((gpio_num_t)HALO_PIN_TP_INT, tp_isr, nullptr);
#ifdef HALO_BOARD_AMOLED206
  LOG("touch: FT3168 %s (id 0x%02X, INT mode %d), PWR button (AXP2101) %s\n", found ? "ok" : "NOT FOUND", tp_id, tp_mode,
      pmu ? "ok" : "NOT FOUND");
  if (pmu) {  // Why the power chip turned the board on, and why off the last time (registers 0x20, 0x21: XPowersLib's
              // getPowerOnSource / getPowerOffSource) — the 2.06 lost its power while plugged in (hardware.md)
    static const char *const ON[6] = {"PWR key", "IRQ pin", "USB", "battery charged", "battery in", "EN pin"};
    static const char *const OFF[8] = {"PWR key held", "software", "PWR held low (EN)", "Vsys too low", "USB over voltage",
                                       "DCDC under voltage", "DCDC over voltage", "too hot"};
    const uint8_t on = pmu_reg(0x20), off = pmu_reg(0x21);
    char a[96] = "", b[160] = "";
    for (int i = 0; i < 6; i++)
      if (on >> i & 1) strlcat(a, a[0] ? ", " : "", sizeof a), strlcat(a, ON[i], sizeof a);
    for (int i = 0; i < 8; i++)
      if (off >> i & 1) strlcat(b, b[0] ? ", " : "", sizeof b), strlcat(b, OFF[i], sizeof b);
    LOG("power: on by %s (0x%02X), last off by %s (0x%02X)\n", a[0] ? a : "?", on, b[0] ? b : "nothing", off);
  }
#elif defined(HALO_BOARD_AMOLED18)
  LOG("touch: CST820 %s (id 0x%02X, INT mode 0x%02X), PWR button (AXP2101) %s\n", found ? "ok" : "NOT FOUND", tp_id,
      tp_mode, pmu ? "ok" : "NOT FOUND");
#elif defined(HALO_BOARD_AMOLED143C)
  LOG("touch: CST820 %s (id 0x%02X, INT mode 0x%02X), battery on an ADC pin %s (no power chip)\n", found ? "ok" : "NOT FOUND",
      tp_id, tp_mode, bat_ok ? "ok" : "NOT READ");
#elif defined(HALO_BOARD_LCD183)
  LOG("touch: CST816 %s (id 0x%02X, INT mode 0x%02X), PWR button (AXP2101) %s\n", found ? "ok" : "NOT FOUND", tp_id,
      tp_mode, pmu ? "ok" : "NOT FOUND");
#else
  LOG("touch: CST9217 %s, PWR button (AXP2101) %s\n", found ? "ok" : "NOT FOUND", pmu ? "ok" : "NOT FOUND");
#endif
  return found;
}

#endif  // CONFIG_IDF_TARGET_ESP32S3
