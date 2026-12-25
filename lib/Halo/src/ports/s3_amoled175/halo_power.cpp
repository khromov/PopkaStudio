// Sleep and wake-up for Halo: light sleep of the ESP32 — memory and program stay, the board goes on where it
// stopped, the picture is back in ~20–35 ms — and the motion sensor that can wake it. docs/halo.md, section 12.
// The same sensor gives accelerometer and gyroscope data while a screen asks for them (halo_imu_*, section 13).
//
// The sketch asks (halo_sleep) inside update; the frame engine calls hp_frame_end() once that frame is on the
// display, and the board sleeps right there. Wake-ups: a touch (CST9217 INT, GPIO11, low), BOOT (GPIO0, low),
// motion (QMI8658 INT1, GPIO21 — the level opposite to the current one; after halo_motion_begin), a timer. The
// next update sees halo_woke().
// On USB power, or while someone holds halo_stay_awake (Wi-Fi), the board only pretends: a really sleeping board
// leaves the USB port silent and cannot be flashed. The same wake-ups are then watched once a frame.
// Time during sleep is counted by the RTC slow clock. The default one, the slow RC oscillator (~140 kHz), ran 0.54 %
// fast in light sleep (half a minute per hour asleep); the fast RC oscillator / 256 (~70 kHz) — 0.03 %. It is
// switched over before the first sleep, kept running during sleep and measured against the crystal every 5 minutes.
#include <sdkconfig.h>
#if CONFIG_IDF_TARGET_ESP32S3 && !defined(HALO_BOARD_WT32SC01P) && !defined(HALO_BOARD_LCD4B) && !defined(HALO_BOARD_GUITION4848) && !defined(HALO_BOARD_S3GEEK)  // this board's port: other boards build their own
#include "halo_s3.h"

#include <driver/gpio.h>
#include <esp_private/esp_clk.h>
#include <esp_sleep.h>
#include <soc/rtc.h>

// ---------- Motion sensor: wake-on-motion on INT1 (register sequence as SensorLib configWakeOnMotion) ----------
// With steps (halo_steps_begin) — instead of wake-on-motion (it gives no data, so no pedometer either: datasheet
// 6.1) the accelerometer runs at 62.5 Hz with the chip's pedometer (datasheet 11) alone, its interrupt sent to INT2
// (not wired): the steps are counted silently and motion does not wake the board. Its Any-Motion engine (9.1) was
// meant for the wake-up, but with the pedometer on its flag stays set and INT1 flips at the data rate, ~140 edges a
// second, whatever its threshold (2026-11-04, on the board) — the board never slept
#ifdef HALO_NO_IMU
// A board without the sensor (the 1.43C): every call says no, and the sleep below has nothing of it to watch
#define HALO_PIN_IMU_INT1 -1
#define IMU_WATCHED false
static const bool imu_live = false;
static const uint32_t imu_edges = 0;
static const int64_t imu_burst_us = 0;
static void imu_edge_now() {}
bool halo_steps_begin() {
  return false;
}
uint32_t halo_steps() {
  return 0;
}
bool halo_motion_begin(int) {
  return LOG("motion: no motion sensor on this board\n"), false;
}
uint32_t halo_motion_count() {
  return 0;
}
bool halo_imu_begin() {
  return false;
}
bool halo_imu_read(HaloImu &) {
  return false;
}
void halo_imu_end() {}
#else
static HaloI2c imu;
static bool imu_on, imu_steps;
static uint32_t steps_total, steps_chip, steps_read_ms;
static bool imu_live;  // halo_imu_begin: accel + gyro data instead of wake-on-motion (INT1 off, its interrupt too)
static int imu_mg;     // the wake-on-motion threshold halo_motion_begin set: halo_imu_end goes back to it
static int64_t imu_live_us;
static volatile uint32_t imu_edges;
// The board wakes on motion only after lying still: pressing BOOT or putting it down in a hand moves it too. A burst
// starts with an edge after at least SETTLE_US of quiet; motion wakes only if a burst started after the sleep did
#define SETTLE_US 1500000
static volatile int64_t imu_last_us = -SETTLE_US, imu_burst_us = -SETTLE_US;
#ifdef HALO_IMU_POLLED  // the 1.8: INT1 goes to the I/O expander only, whose own INT is not wired — the sensor's
#define HALO_PIN_IMU_INT1 -1  // wake-on-motion flag is read over I2C instead (hp_motion_poll), as HaloWatch 2.0 does
static bool imu_poll;         // wake-on-motion armed, its flag polled (imu_on — INT1's pin — stays false)
#define IMU_WATCHED (imu_on || imu_poll)
#define MOTION_POLL_MS 250    // in real sleep a timer wakes the chip this often to look
#else
#define IMU_WATCHED imu_on
#endif

static void IRAM_ATTR imu_isr(void *) {
  const int64_t t = esp_timer_get_time();
  if (t - imu_last_us >= SETTLE_US) imu_burst_us = t;
  imu_last_us = t, imu_edges++;
}

static void imu_edge_now() {  // the INT1 flip that woke the board: its interrupt was off in sleep
  portDISABLE_INTERRUPTS();
  imu_isr(nullptr);
  portENABLE_INTERRUPTS();
}

#ifdef HALO_IMU_POLLED
// Has the sensor seen motion since the last look? Its STATUS1 (0x2F) bit 2 — wake-on-motion: set by a sample over the
// threshold, cleared by reading it (HaloWatch 2.0 on this board; the level of INT1 on the expander flips with every
// such sample and misses some). The touch task looks every 100 ms, a real sleep every MOTION_POLL_MS: motion counts as
// an edge of INT1 does on the other boards (the touch task and the sleep both look: one lock for the count)
static portMUX_TYPE imu_mux = portMUX_INITIALIZER_UNLOCKED;
void hp_motion_poll() {
  uint8_t st = 0;
  if (!imu_poll || imu_live || imu_steps || !halo_i2c_read(imu, 0x2F, &st, 1) || !(st & 0x04)) return;
  portENTER_CRITICAL(&imu_mux);
  imu_isr(nullptr);
  portEXIT_CRITICAL(&imu_mux);
}
#endif

static uint8_t imu_reg(uint8_t r) {
  uint8_t v = 0;
  halo_i2c_read(imu, r, &v, 1);
  return v;
}

static bool imu_wait(uint8_t r, uint8_t mask, uint8_t want, int tries = 100, int step_ms = 5) {
  for (int i = 0; i < tries; i++) {
    if ((imu_reg(r) & mask) == want) return true;
    delay(step_ms);
  }
  return false;
}

// A CTRL9 command with its settings in CAL1..CAL4 (0x08 — wake-on-motion, 0x0D — pedometer, 0x0E — motion): done —
// bit 7 of STATUSINT, then acknowledge. INT1 is off meanwhile (CTRL1), so the handshake does not flip it
static bool imu_cmd(uint8_t cmd, int tries, int step_ms) {
  halo_i2c_write(imu, 0x0A, cmd);
  const bool done = imu_wait(0x2D, 0x80, 0x80, tries, step_ms);
  halo_i2c_write(imu, 0x0A, 0x00);
  imu_wait(0x2D, 0x80, 0x00, tries, step_ms);
  return done;
}
static bool imu_wom_cmd(int tries, int step_ms) {
  return imu_cmd(0x08, tries, step_ms);
}
static bool imu_cal(const uint8_t (&cal)[8], uint8_t cmd, int tries, int step_ms) {  // CAL1_L … CAL4_H, then cmd
  for (int i = 0; i < 8; i++) halo_i2c_write(imu, 0x0B + i, cal[i]);
  return imu_cmd(cmd, tries, step_ms);
}

// Wake-on-motion: after a reset (halo_motion_begin) or from the accel + gyro data (halo_imu_end)
static bool imu_wom(int mg, int tries, int step_ms) {
  halo_i2c_write(imu, 0x02, 0x40);         // CTRL1: address auto-increment, INT pins off
  halo_i2c_write(imu, 0x08, 0x00);         // CTRL7: sensors off
  halo_i2c_write(imu, 0x06, 0x00);         // CTRL5: no filters (as after a reset)
  halo_i2c_write(imu, 0x03, 0x2C);         // CTRL2: ±8 g, low-power 128 Hz
  halo_i2c_write(imu, 0x0B, (uint8_t)mg);  // CAL1_L: threshold, 1 mg per step
  halo_i2c_write(imu, 0x0C, HALO_IMU_WOM_PIN | 0x20);  // CAL1_H: INT1 (INT2 on the 1.75) starting high, skip 32 samples
  const bool done = imu_wom_cmd(tries, step_ms);
  halo_i2c_write(imu, 0x08, 0x01);         // CTRL7: accelerometer on
  halo_i2c_write(imu, 0x02, 0x40 | HALO_IMU_INT_OUT);  // CTRL1: INT1 (INT2 on the 1.75) output on
  return done;
}

// Steps: out of wake-on-motion (threshold 0), then — the sensors off — the pedometer (the datasheet's example for
// 50 Hz with its windows at 62.5 Hz: a 1 s window, 200 mg peak to peak, 100 mg peak, a step 0.4…4 s, 10 steps in a
// row to start counting — those 10 are counted too; the count is updated every step); the accelerometer on, then the
// pedometer, its interrupt to INT2 (not wired), INT1 off. The chip's count starts from 0 again: what it had is in
// steps_total already
static bool imu_activity(int, int tries, int step_ms) {
  halo_i2c_write(imu, 0x02, 0x40);  // CTRL1: address auto-increment, INT pins off
  halo_i2c_write(imu, 0x08, 0x00);  // CTRL7: sensors off
  halo_i2c_write(imu, 0x09, 0x80);  // CTRL8: CTRL9 handshake by STATUSINT.bit7, no engines yet
  halo_i2c_write(imu, 0x0B, 0x00);  // CAL1_L = 0: out of wake-on-motion
  bool done = imu_wom_cmd(tries, step_ms);
  halo_i2c_write(imu, 0x06, 0x00);  // CTRL5: no filters
  halo_i2c_write(imu, 0x03, 0x27);  // CTRL2: ±8 g, 62.5 Hz
  const uint8_t ped1[8] = {62, 0, 0xCC, 0x00, 0x66, 0x00, 0x02, 0x01};  // window, peak to peak, peak; 1st set
  const uint8_t ped2[8] = {250, 0, 25, 10, 0, 1, 0x02, 0x02};             // longest, shortest, entry, -, every; 2nd
  done &= imu_cal(ped1, 0x0D, tries, step_ms) && imu_cal(ped2, 0x0D, tries, step_ms);
  halo_i2c_write(imu, 0x08, 0x01);         // CTRL7: accelerometer on
  halo_i2c_write(imu, 0x09, 0x80 | 0x10);  // CTRL8: the pedometer, its interrupt to INT2 (not wired)
  steps_chip = 0, steps_read_ms = millis();
  return done;
}

// The motion sensor at rest (no data asked for): wake-on-motion, or with steps — the pedometer and Any-Motion (by a
// pointer halo_steps_begin sets: a firmware that never counts steps has none of this code)
static bool (*imu_steps_setup)(int mg, int tries, int step_ms);
static bool imu_rest(int tries, int step_ms) {
  return imu_steps_setup ? imu_steps_setup(imu_mg, tries, step_ms) : imu_wom(imu_mg, tries, step_ms);
}

static void steps_poll() {  // the chip's count into steps_total (it starts from 0 when set up again)
  uint8_t b[3];
  if (!halo_i2c_read(imu, 0x5A, b, 3)) return;
  const uint32_t c = b[0] | b[1] << 8 | (uint32_t)b[2] << 16;
  steps_total += c >= steps_chip ? c - steps_chip : c;
  steps_chip = c, steps_read_ms = millis();
}

bool halo_steps_begin() {
  if (imu_steps) return true;
  if (!imu_mg) return LOG("steps: halo_motion_begin first\n"), false;
  imu_steps = true, imu_steps_setup = imu_activity;
  if (imu_live) return true;  // halo_imu_end comes back to them
  if (imu_on) gpio_intr_disable((gpio_num_t)HALO_PIN_IMU_INT1);
  const bool done = imu_activity(imu_mg, 100, 5);
  imu_last_us = esp_timer_get_time();
  if (imu_on) gpio_intr_enable((gpio_num_t)HALO_PIN_IMU_INT1);
  LOG("steps: the chip's pedometer (62.5 Hz; motion does not wake the board now)%s\n", done ? "" : ", settings NOT confirmed");
  halo_command("imureg", [](const char *a) {  // (debug) imureg R — read, imureg R V — write; hex
    unsigned r = 0, v = 0;
    const int n = sscanf(a, "%x %x", &r, &v);
    if (n == 2) halo_i2c_write(imu, (uint8_t)r, (uint8_t)v);
    if (n >= 1) LOG("imureg 0x%02x = 0x%02x\n", r, imu_reg((uint8_t)r));
  });
  halo_command("steps", [](const char *) {
    LOG("steps: %lu (the chip's count %lu), INT1 edges %lu, INT1 now %d\n", (unsigned long)halo_steps(),
        (unsigned long)steps_chip, (unsigned long)imu_edges,
        HALO_PIN_IMU_INT1 >= 0 ? gpio_get_level((gpio_num_t)HALO_PIN_IMU_INT1) : -1);
  });
  return done;
}

uint32_t halo_steps() {
  if (imu_steps && imu && !imu_live && millis() - steps_read_ms >= 500) steps_poll();
  return steps_total;
}

bool halo_motion_begin(int mg) {
  if (imu_live) halo_imu_end();
  if (!imu) imu = halo_i2c(0x6B);
  const uint8_t who = imu ? imu_reg(0x00) : 0;
  if (who != 0x05) return LOG("motion: QMI8658 not found (who am i 0x%02x)\n", who), false;
  halo_i2c_write(imu, 0x60, 0xB0);  // reset; done when 0x4D reads 0x80
  if (!imu_wait(0x4D, 0xFF, 0x80)) return LOG("motion: QMI8658 reset failed\n"), false;
  imu_mg = constrain(mg, 1, 255);
  const bool done = imu_rest(100, 5);
#ifndef HALO_IMU_POLLED
  if (!imu_on) {
    gpio_config_t io = {};
    io.pin_bit_mask = 1ull << HALO_PIN_IMU_INT1;
    io.mode = GPIO_MODE_INPUT;
    io.pull_up_en = GPIO_PULLUP_ENABLE;
    io.intr_type = GPIO_INTR_ANYEDGE;
    gpio_config(&io);
    gpio_isr_handler_add((gpio_num_t)HALO_PIN_IMU_INT1, imu_isr, nullptr);
    imu_on = true;
  }
  LOG("motion: wake-on-motion %d mg (QMI8658 " HALO_IMU_INT_NAME ", GPIO21)%s\n", mg, done ? "" : ", settings NOT confirmed");
#else
  imu_reg(0x2F);  // (a flag from before: reading it clears it)
  imu_poll = true;
  LOG("motion: wake-on-motion %d mg (QMI8658, its flag read over I2C: INT1 reaches only the I/O expander)%s\n", mg,
      done ? "" : ", settings NOT confirmed");
#endif
  return done;
}

uint32_t halo_motion_count() {
  return imu_edges;
}

// ---------- Motion data: accelerometer + gyroscope for a screen that needs them ----------
// Out of wake-on-motion (datasheet 12.6): sensors off, threshold 0 and the same CTRL9 command; then the configuration
// AmoledImu used on this board (±8 g; ±512 °/s, gyro low-pass 13.37 % of ODR; accel without a filter), at 224.2 Hz
// (both sensors on: the gyroscope's rate). INT1 stays off (high-Z, pulled up), its interrupt too: no edges are
// counted and motion does not wake the board. Fast waits: begin/end run from a screen's update
bool halo_imu_begin() {
  if (imu_live) return true;
  if (!imu) imu = halo_i2c(0x6B);
  const uint8_t who = imu ? imu_reg(0x00) : 0;
  if (who != 0x05) return LOG("imu: QMI8658 not found (who am i 0x%02x)\n", who), false;
  if (imu_on) gpio_intr_disable((gpio_num_t)HALO_PIN_IMU_INT1);
  if (imu_steps) steps_poll();      // the steps so far (the pedometer stops while the data run)
  halo_i2c_write(imu, 0x08, 0x00);  // CTRL7: sensors off
  halo_i2c_write(imu, 0x02, 0x40);  // CTRL1: address auto-increment, little-endian, INT pins off
  halo_i2c_write(imu, 0x09, 0x00);  // CTRL8: no motion engines (tap, pedometer — a previous firmware may have left them)
  halo_i2c_write(imu, 0x0B, 0x00);  // CAL1_L = 0: wake-on-motion off (also when it was not on: harmless)
  const bool done = imu_wom_cmd(20, 1);
  halo_i2c_write(imu, 0x03, 0x25);  // CTRL2: ±8 g, 250 Hz (224.2 with the gyroscope)
  halo_i2c_write(imu, 0x04, 0x55);  // CTRL3: ±512 °/s, 224.2 Hz
  halo_i2c_write(imu, 0x06, 0x70);  // CTRL5: gyro low-pass on, mode 3 (13.37 % of ODR ≈ 30 Hz); accel — none
  halo_i2c_write(imu, 0x08, 0x03);  // CTRL7: accelerometer + gyroscope
  imu_live = true, imu_live_us = esp_timer_get_time();
  LOG("imu: accel + gyro on (224 Hz)%s\n", done ? "" : ", wake-on-motion exit NOT confirmed");
  return true;
}

bool halo_imu_read(HaloImu &out) {
  // The gyroscope turns on in 150 ms + 3 samples (datasheet, table 8): until then its registers are not data
  if (!imu_live || esp_timer_get_time() - imu_live_us < 170000) return false;
  uint8_t b[14];
  if (!halo_i2c_read(imu, 0x33, b, sizeof(b))) return false;  // TEMP_L, TEMP_H, AX_L … GZ_H, little-endian
  out.temp = (int8_t)b[1] + b[0] * (1.0f / 256);                // TEMP_H — целые °C, TEMP_L — доли
  int16_t v[6];
  for (int i = 0; i < 6; i++) v[i] = (int16_t)(b[2 + 2 * i] | b[3 + 2 * i] << 8);
  out.ax = v[0] * (1.0f / 4096), out.ay = v[1] * (1.0f / 4096), out.az = v[2] * (1.0f / 4096);  // 8 g / 32768
  out.gx = v[3] * (1.0f / 64), out.gy = v[4] * (1.0f / 64), out.gz = v[5] * (1.0f / 64);  // 512 °/s / 32768
  return true;
}

void halo_imu_end() {
  if (!imu_live) return;
  imu_live = false;
  if (!imu_mg) {  // halo_motion_begin was not called: just sensors off
    halo_i2c_write(imu, 0x08, 0x00);
    LOG("imu: off\n");
    return;
  }
  const bool done = imu_rest(20, 1);
  // INT1 starts high again, as the pull-up kept it: no edge. The board was in a hand until now — as if it moved
  // (motion wakes only after 1.5 s of quiet)
  imu_last_us = esp_timer_get_time();
  if (imu_on) gpio_intr_enable((gpio_num_t)HALO_PIN_IMU_INT1);
  LOG("imu: back to %s %d mg%s\n", imu_steps ? "the pedometer" : "wake-on-motion", imu_mg,
      done ? "" : ", settings NOT confirmed");
}
#endif  // HALO_NO_IMU

// ---------- Sleep ----------
static volatile bool req, wake_req;
static volatile uint32_t req_ms;
static volatile int holds;
static volatile bool on_usb_ok;
static bool asleep, boot_armed, touch_armed, told_usb;
static uint32_t downs_at;  // the touches begun when it went to sleep (ht_touch_downs)
static uint32_t sleep_ms;
static int64_t asleep_at_us;
static uint8_t woke;
static bool clock_ready;
static uint32_t cal_at_ms;

void halo_sleep(uint32_t ms) {
  req_ms = ms, req = true;
}

uint8_t halo_woke() {
  return woke;
}

void halo_wake() {
  wake_req = true;
}

#ifdef HALO_CPU_PACE
bool hp_held() {
#ifdef HALO_BOARD_LCD183  // (its lit screen holds the board too: that alone is no work)
  return holds > hd_lit();
#else
  return holds > 0;
#endif
}
#endif

bool halo_asleep() {
  return asleep;
}

void halo_sleep_on_usb(bool on) {
  on_usb_ok = on;
}

void halo_stay_awake(bool hold) {
  __atomic_add_fetch(&holds, hold ? 1 : -1, __ATOMIC_RELAXED);
}

// Time really asleep since the start (esp_light_sleep_start to its return): the firmware's energy counter (energy.h)
static volatile uint64_t slept_us;
uint64_t halo_sleep_us() {
  return slept_us;
}

static const char *wake_name(uint8_t w) {
  return w == HALO_WAKE_TOUCH ? "touch" : w == HALO_WAKE_BOOT ? "BOOT" : w == HALO_WAKE_MOTION ? "motion" : w == HALO_WAKE_PWR ? "PWR" : "timer";
}

// The slow clock keeps time while asleep: the fast RC oscillator / 256 instead of the slow RC one, re-measured
// against the 40 MHz crystal every 5 minutes (1024 cycles — 15 ms)
static bool sb_rc_slow;  // (sbench: the slow RC oscillator for a state — hands off)
static void clock_prepare() {
  if (sb_rc_slow) return;
  if (!clock_ready) {
    rtc_clk_8m_enable(true, true);
    rtc_clk_slow_src_set(SOC_RTC_SLOW_CLK_SRC_RC_FAST_D256);
    esp_sleep_pd_config(ESP_PD_DOMAIN_RC_FAST, ESP_PD_OPTION_ON);
    clock_ready = true, cal_at_ms = 0;
  }
  if (!cal_at_ms || millis() - cal_at_ms > 300000) {
    esp_clk_slowclk_cal_set(rtc_clk_cal(RTC_CAL_RTC_MUX, 1024));
    cal_at_ms = millis() | 1;
  }
}

static bool finger_down() {
  HaloTouchSample s;
  return halo_touch_samples(&s, 1) > 0;
}

static bool motion_new() {  // the board was lying still, and then it moved — after it was put to sleep
  return IMU_WATCHED && !imu_live && imu_burst_us > asleep_at_us;
}

#ifdef HALO_BOARD_AMOLED206
// USB put in while the board really slept (1 Dec 2026, the user: "the port is gone whenever Always On is on — needs a
// proper fix"): the power chip's "plugged in" is not wired to the ESP32 (boards/amoled206/hardware.md), so asleep the
// board looks every USB_LOOK_MS — one read of the power chip, a few ms (~0.005 mA on average); USB there — it stays up
// for USB (the sketch still asleep: its screen as it was). And the computer's call, made while nobody answered, is not
// made again: with USB power and no frames from it for 1.5 s (usb_serial_jtag_is_connected) the board "unplugs" itself
// for 100 ms — the D+ pull-up off — and the computer sees it anew; 3 tries a plugging at most (a charger sends nothing).
// After it the pulls go back as they were at reset (D+ up) before the override is let go: let go with D+ still off, the
// pad stayed off — the board gone for good, even for a cable put in by hand (1 Dec 2026, the 2.06)
#include <hal/usb_serial_jtag_ll.h>
#include <driver/usb_serial_jtag.h>
#define USB_LOOK_MS 3000  // (20 s, then 10, now 3: the dock as the watch is put on it; a look — one read of two bytes, ~1 ms)
static void dr_tick(bool usb);  // (drain, below)
static void sb_tick(bool usb);  // (sbench, below)
static void ds_tick(bool usb);  // (dsleep, below)
static void ds_go();
void hp_usb_kick() {  // as if unplugged a moment: the computer sees the board anew (usb_watch; "usbkick" by hand)
  usb_serial_jtag_pull_override_vals_t off = {}, as_reset = {};  // (all four pulls off: as if unplugged)
  as_reset.dp_pu = true;
  usb_serial_jtag_ll_phy_enable_pull_override(&off);
  delay(100);
  usb_serial_jtag_ll_phy_enable_pull_override(&as_reset);  // (D+ up again — then hands off)
  usb_serial_jtag_ll_phy_disable_pull_override();
}
static volatile bool usb_rearm;  // (a real sleep just ended: the cable may be a new one — tries anew)
// A charger or the dock (power only: VBUS and ground, no data lines — 10 Dec 2026, the user's dock on the back's pins)
// looks the same to the power chip: the 3 tries go by (~11 s, each a 100-ms pull-up off — nothing else changes), then
// one line says so and nothing more is done till the cable goes. Nothing on the watch waits for a computer: the port's
// writes are dropped when no one reads (HWCDC), and "on USB" elsewhere means power — the dock, the hours' log
bool hp_usb_computer() {  // a computer on the cable (its frames come): not a charger (power.h, the dock)
  return usb_serial_jtag_is_connected();
}
static void usb_watch() {
  static uint32_t since, kicked;
  static uint8_t kicks;
  static bool told;
  if (usb_rearm) usb_rearm = false, since = 0, kicks = 0, told = false;
  const HaloBattery b = halo_battery();
  if (b.ok) dr_tick(b.usb), sb_tick(b.usb), ds_tick(b.usb);
  if (!b.ok || !b.usb) return (void)(since = 0, kicks = 0, told = false);
  if (usb_serial_jtag_is_connected()) {
    if (kicks) LOG("usb: the computer answered (after %d tries)\n", kicks);
    return (void)(since = 0, kicks = 0, told = false);
  }
  const uint32_t now = millis();
  if (!since) return (void)(since = now | 1);
  if (kicks >= 3 && !told && now - kicked >= 5000)
    told = true, LOG("usb: power only, no computer — a charger or the dock (no more tries on this cable)\n");
  if (now - since < 1500 || kicks >= 3 || (kicks && now - kicked < 5000)) return;
  if (!ht_usb_now()) return (void)(since = 0);  // (the cable just pulled: the 2-s old reading still said USB)
  kicks++, kicked = now;
  hp_usb_kick();
  LOG("usb: power, no computer yet — calling it again (%d of 3)\n", kicks);
}

// The current while really asleep, read off the battery (1 Dec 2026: the 2.06 asleep 98 % of a night and still ~40 mA).
// drain S M — armed on USB; unplugged, 20 s later the run starts: every S s of real sleep the board wakes by itself for
// ~0.3 s, takes the battery's mean voltage (pbench's VBAT, 0x34/0x35) and logs it. Three parts of M minutes: 1 — as it
// is, 2 — the audio as at that night (the microphone on and off, the bus kept up), 3 — the bus off again (the fix). Each
// part's slope (mV a minute) against the others' — what the audio costs asleep. The cable back ends it; drain — the
// result; drain stop. Only asleep: the screen dark (aod still N) or Always On
#define DR_MAX 120
static volatile int dr_state;  // 0 — off, 1 — armed, 2 — running, 3 — done
static uint32_t dr_every_ms = 60000, dr_part_ms = 15 * 60000;
static int64_t dr_t0_us, dr_gone_us, dr_next_us;
static int dr_part, dr_n;
static struct {
  float min, mv;
  uint8_t part, pct;
} dr_s[DR_MAX];
static const char *const DR_NAME[] = {"", "as it is", "audio as at night", "audio off (the fix)"};

static void dr_report() {
  if (!dr_n) return (void)LOG("drain: no samples%s\n", dr_state == 1 ? " (armed: unplug the cable)" : "");
  LOG("drain: %d samples, every %u s, parts of %u min%s\n", dr_n, (unsigned)(dr_every_ms / 1000),
      (unsigned)(dr_part_ms / 60000), dr_state == 2 ? " (running)" : "");
  float slope[4] = {0, 0, 0, 0};
  for (int p = 1; p <= 3; p++) {
    double n = 0, sx = 0, sy = 0, sxx = 0, sxy = 0;
    int first = -1, last = -1;
    for (int i = 0; i < dr_n; i++)
      if (dr_s[i].part == p) {
        const double x = dr_s[i].min, y = dr_s[i].mv;
        n++, sx += x, sy += y, sxx += x * x, sxy += x * y;
        if (first < 0) first = i;
        last = i;
      }
    if (n < 2) continue;
    slope[p] = (float)((n * sxy - sx * sy) / (n * sxx - sx * sx));
    LOG("drain: part %d (%s): %d samples, %.2f mV a minute; %.1f -> %.1f mV, %d%% -> %d%% over %.1f min\n", p, DR_NAME[p],
        (int)n, slope[p], dr_s[first].mv, dr_s[last].mv, dr_s[first].pct, dr_s[last].pct, dr_s[last].min - dr_s[first].min);
  }
  if (slope[1] < 0 && slope[2] < 0)
    LOG("drain: the audio as at night drains %.1fx as fast as part 1; part 3 — %.1fx\n", slope[2] / slope[1], slope[3] / slope[1]);
}

static void dr_switch(int part) {  // (in sleep_real, between two sleeps: the board up a moment)
  dr_part = part;
  if (part == 2) {
    halo_audio_keep(true);
    halo_mic_begin(16000);  // (the agent's hold, as at 02:29 that night)
    vTaskDelay(pdMS_TO_TICKS(600));
    halo_mic_end();
    vTaskDelay(pdMS_TO_TICKS(100));
  } else if (part == 3) {
    halo_audio_keep(false);
    halo_audio_park();
    vTaskDelay(pdMS_TO_TICKS(100));
  }
  LOG("drain: part %d — %s (audio: %s)\n", part, DR_NAME[part],
      halo_audio_state() == 1 ? "on" : halo_audio_state() == 2 ? "off" : "never started");
}

static void dr_sample() {
  const int64_t now = esp_timer_get_time();
  const int part = 1 + (int)((now - dr_t0_us) / 1000 / dr_part_ms);
  if (part > 3) {
    dr_state = 3;
    LOG("drain: done\n");
    return dr_report();
  }
  if (part != dr_part) dr_switch(part);
  const float mv = ht_vbat_uv(300) / 1000.0f, min = (esp_timer_get_time() - dr_t0_us) / 6e7f;
  const HaloBattery b = halo_battery();
  if (dr_n < DR_MAX) dr_s[dr_n++] = {min, mv, (uint8_t)part, (uint8_t)b.percent};
  LOG("drain: part %d, %.1f min, %.1f mV, %d%%\n", part, min, mv, b.percent);
  dr_next_us = now + dr_every_ms * 1000ll;
}

static void dr_tick(bool usb) {  // (awake: each frame; asleep: each look) — the run begins 20 s after the cable goes
  if (dr_state == 1) {
    if (usb) dr_gone_us = 0;
    else if (!dr_gone_us) dr_gone_us = esp_timer_get_time() | 1, LOG("drain: on battery — starting in 20 s\n");
    else if (esp_timer_get_time() - dr_gone_us > 20000000) {
      dr_state = 2, dr_n = 0, dr_part = 0, dr_t0_us = dr_next_us = esp_timer_get_time();
      LOG("drain: running — 3 parts of %u min, a sample every %u s asleep\n", (unsigned)(dr_part_ms / 60000),
          (unsigned)(dr_every_ms / 1000));
    }
  } else if (dr_state == 2 && usb) {
    dr_state = 3, halo_audio_keep(false);
    LOG("drain: the cable — ended\n");
    dr_report();
  }
}

static uint32_t dr_due_ms() {  // the next sample, ms from now (0 — none)
  if (dr_state != 2) return 0;
  const int64_t d = (dr_next_us - esp_timer_get_time()) / 1000;
  return d > 50 ? (uint32_t)d : 50;  // (not less: a sleep that short is a pause — sleep_now)
}

void hp_drain_cmd(const char *a) {
  while (*a == ' ') a++;
  if (!*a) return dr_report();
  if (!strcmp(a, "stop")) return (void)(dr_state = 0, halo_audio_keep(false), LOG("drain: stopped\n"));
  int s = 60, m = 15;
  sscanf(a, "%d %d", &s, &m);
  dr_every_ms = (uint32_t)constrain(s, 10, 600) * 1000, dr_part_ms = (uint32_t)constrain(m, 1, 120) * 60000;
  dr_n = 0, dr_part = 0, dr_gone_us = 0, dr_state = 1;
  LOG("drain: armed — unplug the cable; 3 parts of %d min, a sample every %d s asleep\n", (int)(dr_part_ms / 60000),
      (int)(dr_every_ms / 1000));
}

// Motion only noted, no wake-up for the sketch (halo_motion_listen(false) — power.h's Always On with Raise off: its
// "lying still" timer needs to know the watch moved, not to be woken by every move of the wrist; 30 Nov 2026). In a
// real sleep a motion wake-up counts its edge (halo_motion_count) and the board sleeps on, deaf to motion 30 s: two
// short wake-ups a minute at most on a moving wrist. On USB or held the edges are counted by their interrupt
static volatile bool motion_listen = true;
void halo_motion_listen(bool on) {
  motion_listen = on;
}
#define NOTED_DEAF_US 30000000
#endif

// One light sleep; motion — whether INT1 may wake it. The log line is the caller's: some wake-ups are internal
// The CPU's own power off in light sleep (29 Nov 2026, the Always On research: ~0.65 mA less by Espressif's numbers): its
// state kept in retention memory (~8.6 KB internal, taken at the first sleep — Wi-Fi is off then). The command sleepcpu
// on|off — to compare
#if defined(ESP_SLEEP_POWER_DOWN_CPU) && ESP_SLEEP_POWER_DOWN_CPU
static volatile bool cpu_pd_want = true;
static bool cpu_pd_on;
static void cpu_pd_apply() {
  if (cpu_pd_want == cpu_pd_on) return;
  const esp_err_t e = cpu_pd_want ? esp_sleep_cpu_retention_init() : esp_sleep_cpu_retention_deinit();
  // A failure (no memory: the copy is taken again after every visit) no longer gives the wish up for good — until a
  // restart the CPU slept powered (~+0.65 mA; the review of 9 Dec 2026): the next sleep tries again
  static bool failed;
  if (e == ESP_OK) cpu_pd_on = cpu_pd_want;
#ifdef HALO_BOARD_AMOLED206
  static bool told;  // (taken again after every visit to the phone: said once, and when it fails — once a streak)
  if (e == ESP_OK) {
    const bool say = !told || failed;
    told = true, failed = false;
    if (!say) return;
  } else {
    if (failed) return;
    failed = true;
  }
#else
  if (e != ESP_OK) {
    if (failed) return;
    failed = true;
  } else failed = false;
#endif
  LOG("sleep: the CPU %s in sleep%s (internal %u KB free)\n", cpu_pd_on ? "off" : "on", e == ESP_OK ? "" : " — not changed: no memory",
      (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024));
}
#if defined(HALO_BOARD_AMOLED206) || defined(HALO_BOARD_AMOLED175G)  // (the round G with the map: 21 Dec 2026)
// The CPU's copy for its sleep (~13 KB of internal memory, measured 1 Dec 2026: 101 -> 88 KB) let go for a visit to the
// phone: Bluetooth needs ~74 KB and with the copy held it was left 8 KB — "BLE_INIT: Malloc failed" mid-exchange, no
// visit on battery at all (on USB the board never really sleeps: the copy was never taken there). The two never meet —
// the visit holds the board up; the next sleep takes the copy again (cpu_pd_apply)
void hp_cpu_pd_release() {
  if (cpu_pd_on && esp_sleep_cpu_retention_deinit() == ESP_OK) cpu_pd_on = false;
}
#endif
void hp_cpu_pd(bool off) {  // (the command sleepcpu, halo_touch.cpp) applied at the next sleep
  cpu_pd_want = off;
  LOG("sleep: the CPU will be %s in sleep\n", off ? "off" : "on");
}
#else
static void cpu_pd_apply() {}
void hp_cpu_pd(bool) {}
#if defined(HALO_BOARD_AMOLED206) || defined(HALO_BOARD_AMOLED175G)
void hp_cpu_pd_release() {}
#endif
#endif

#ifdef HALO_BOARD_AMOLED206
// ---------- the radio alive through the sleep (3 Dec 2026, experiments/BeaconLab) ----------
// A Bluetooth controller that advertises all the time ("I am here" for the phone and for the trackers in the rooms)
// must keep its clock and wake the chip for every packet. The sketch starts the controller in its modem sleep on the
// main crystal and says so (hp_radio_alive); the sleep then keeps the crystal powered, lets the controller's own timer
// wake the chip (the Bluetooth wake-up), waits the few ms the controller works (halo_radio_busy — the sketch's: "not
// asleep yet") and sleeps on. A pin or the sleep's own timer end it as always. Nothing of it runs without the sketch's
// halo_radio_busy (a weak reference: the firmware has none)
extern "C" bool halo_radio_busy() __attribute__((weak));
extern "C" void halo_radio_state(int variant, bool on) __attribute__((weak));  // (sbench's states 1000…F000)
// A connection (experiments/LinkLab): the controller wakes the chip ~2.5 ms before its event, and the chip's way out of
// the sleep takes longer — advertising does not care, a connection event is missed (3 Dec 2026: the link was lost 6 s
// into the sleep, every time). The sketch knows the beat: µs till the chip must be up for the next event (<= 0 — stay
// up now; INT64_MAX — no beat, the controller's own wake-up does). The sleep's timer then ends before the event
extern "C" int64_t halo_radio_next_us() __attribute__((weak));
// The sketch's word after every sleep of the radio's kind, from the same task that asked halo_radio_busy: what the
// sketch held from "not busy" on — its lock on the controller — is let go here. (4 Dec 2026, the core dump of a watch
// reset by the task watchdog: loop() on core 1 sent the controller a command in the very moment the chip went to sleep
// on core 0 — the controller's task then span for ever in its clock's sync, IDLE0 starved. Twice in 4 hours on a wrist)
extern "C" void halo_radio_slept() __attribute__((weak));
static volatile bool radio_on, radio_xtal = true;  // radio_xtal: the controller's sleep clock is the main crystal
static bool rs_xtal, rs_timer;
static volatile uint32_t rs_wakes, rs_rejects, rs_spins, rs_beats;
// A controller that sleeps on the chip's slow clock (no main crystal in the sleep) takes the slow RC oscillator itself
// and measures it once, at its start. The port's sleep clock — the fast oscillator / 256 — is not it: started before the
// port's first sleep the controller ran 2.4 times slow; started after the change of the source the chip hung at once,
// deaf even to a reset over USB (3 Dec 2026). So for such a controller the sleep's clock is the slow RC oscillator too
// (as sbench's state 008): on — before it starts, off — after it stops
void hp_radio_clock(bool rc) {
  if (rc) {
    clock_prepare();
    rtc_clk_slow_src_set(SOC_RTC_SLOW_CLK_SRC_RC_SLOW);
    esp_rom_delay_us(1000);
    esp_clk_slowclk_cal_set(rtc_clk_cal(RTC_CAL_RTC_MUX, 1024));
    esp_sleep_pd_config(ESP_PD_DOMAIN_RC_FAST, ESP_PD_OPTION_OFF);
    rtc_clk_8m_enable(true, false);
    sb_rc_slow = true;
  } else {
    sb_rc_slow = false, clock_ready = false;  // (the next sleep sets the fast one up again)
  }
}
void hp_radio_alive(bool on, bool xtal) {  // xtal — keep the main crystal on in the sleep (the controller's clock)
  radio_xtal = xtal, radio_on = on;
}
uint32_t hp_radio_beats() {  // the sleeps ended by the sketch's beat (halo_radio_next_us)
  return rs_beats;
}
void hp_radio_stats(uint32_t *wakes, uint32_t *rejects, uint32_t *spins) {
  *wakes = rs_wakes, *rejects = rs_rejects, *spins = rs_spins;
}
// The sleep itself goes from a task of core 0, the controller's core, below its task: the controller is then never in
// the middle of its work when the chip is put to sleep. (3 Dec 2026: put to sleep from core 1 — the frame task — while
// core 0 was just waking the radio for a packet, the chip hung in the sleep and the sleep's watchdog reset it: every
// third try of a few seconds)
static SemaphoreHandle_t rs_go, rs_done;
static volatile int rs_result;  // 0 — slept, 1 — the radio is at work, 2 — the chip refused
static void rs_task(void *) {
  for (;;) {
    xSemaphoreTake(rs_go, portMAX_DELAY);
    // (holds: someone took the board up since this sleep began — 9 Dec 2026, the core dump of the 2.06: loop() ran in
    // the 1-ms gap after a radio wake-up and started the phone's visit, the beacon stepped aside — "not busy" — and the
    // chip was put to sleep while the visit's controller started: the slow clock's calibration read 0, assert in
    // rtc_time_us_to_slowclk. Held — as the radio at work: up, the pins and the timer still looked at)
    if (holds || halo_radio_busy()) {
      rs_result = 1;
    } else {
      esp_sleep_enable_bt_wakeup();
      const int64_t a = esp_timer_get_time();
      const esp_err_t e = esp_light_sleep_start();
      slept_us += esp_timer_get_time() - a;
      if (halo_radio_slept) halo_radio_slept();
      rs_result = e == ESP_OK ? 0 : 2;
    }
    xSemaphoreGive(rs_done);
  }
}
// true — the sleep is done here (the caller reads who woke it); rs_timer — its time ran out between two radio wake-ups
static bool radio_sleep(uint32_t ms, int64_t t0, gpio_num_t tp, gpio_num_t boot, bool motion, gpio_num_t mo, int mo_was) {
  rs_timer = false;
  const bool on = radio_on && halo_radio_busy;
  const bool xt = on && radio_xtal;
  if (xt != rs_xtal) esp_sleep_pd_config(ESP_PD_DOMAIN_XTAL, xt ? ESP_PD_OPTION_ON : ESP_PD_OPTION_AUTO), rs_xtal = xt;
  if (!on) return false;
  if (!rs_go) {
    rs_go = xSemaphoreCreateBinary(), rs_done = xSemaphoreCreateBinary();
    xTaskCreatePinnedToCore(rs_task, "radio_sleep", 4096, nullptr, 2, nullptr, 0);
  }
  for (bool first = true;; first = false) {
    // (a pin while the radio worked: its level wakes nothing when nobody sleeps)
    if (!first && (!gpio_get_level(tp) || !gpio_get_level(boot) || (motion && gpio_get_level(mo) != mo_was))) return true;
    int64_t left = ms ? (int64_t)ms * 1000 - (esp_timer_get_time() - t0) : INT64_MAX;
    if (ms && left < 3000) return rs_timer = true;
    bool beat = false;
    if (halo_radio_next_us) {
      const int64_t n = halo_radio_next_us();
      if (n < 3000) {  // (the event is about to come: up through it)
        rs_spins = rs_spins + 1;
        vTaskDelay(1);
        continue;
      }
      if (n < left) left = n, beat = true;
    }
    if (left != INT64_MAX) esp_sleep_enable_timer_wakeup(left);
    else if (halo_radio_next_us) esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_TIMER);
    xSemaphoreGive(rs_go);
    xSemaphoreTake(rs_done, portMAX_DELAY);
    if (rs_result) {  // (the radio at work, or the chip refused: it is about to be)
      if (rs_result == 1) rs_spins = rs_spins + 1;
      else rs_rejects = rs_rejects + 1;
      vTaskDelay(1);
      continue;
    }
    if (beat && esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_TIMER) {  // (up before the radio's event: not the sleep's end)
      rs_beats = rs_beats + 1;
      continue;
    }
    if (esp_sleep_get_wakeup_cause() != ESP_SLEEP_WAKEUP_BT) return true;
    rs_wakes = rs_wakes + 1;
    vTaskDelay(1);
  }
}
#endif

static bool wake_tp_low;
static int sleep_palm_skips;  // touches that came while a palm lay: asleep again (the log)
#ifdef HALO_PIN_CHG
// The 1.43C: no pin tells of USB, but its charger pulls STAT low when it starts to charge — and so, asleep, a cable put
// in wakes the chip: up for USB (the computer finds the board), no wake-up for the sketch. A battery too full to be
// charged gives no such sign: then the board stays asleep till it is touched (nothing else on the board knows of USB)
#define WAKE_CHG 0x80  // sleep_now's own answer: the charger's pin (not a HALO_WAKE_*)
#endif
static uint8_t sleep_now(uint32_t ms, bool motion) {
  // (a sleep of a few ms is refused by the chip — ESP_ERR_SLEEP_TOO_SHORT_SLEEP_DURATION, the cause UNDEFINED — and was
  // read as a touch: the screen woke. 1 Dec 2026: drain's sample due — a 1-ms sleep, refused, "woke by touch", the
  // sample never taken: the screen woke every ~11 s for 4.5 minutes. Too short — a plain pause)
  if (ms && ms < 20) return vTaskDelay(pdMS_TO_TICKS(ms) + 1), HALO_WAKE_TIMER;
#ifdef HALO_IMU_POLLED  // (no pin: a timer wakes the chip to look at the sensor's flag instead)
  const bool poll = motion && !imu_steps;
  motion = false;
  if (poll && (!ms || ms > MOTION_POLL_MS)) ms = MOTION_POLL_MS;
#endif
  clock_prepare();
  cpu_pd_apply();
  ht_bus_lock();  // the touch task is not in the middle of an I2C transfer
  const gpio_num_t tp = (gpio_num_t)HALO_PIN_TP_INT, boot = (gpio_num_t)HALO_PIN_BOOT,
                   mo = (gpio_num_t)HALO_PIN_IMU_INT1;
  // The pins' own interrupts are off for the sleep. Their wake-up is by level, and so would be their interrupt: a
  // level that stays (INT1 after one motion event, when the board is then held still) fired it again and again —
  // core 1 frozen, the interrupt watchdog rebooted the board, and the level setting, which survives the reboot,
  // crashed the next start too: safe mode, a black screen (experiments/SleepLab: storm 0). The wake-up itself does
  // not need the interrupt
  gpio_intr_disable(tp);
  if (motion) gpio_intr_disable(mo);
  gpio_wakeup_enable(tp, GPIO_INTR_LOW_LEVEL);
  gpio_wakeup_enable(boot, GPIO_INTR_LOW_LEVEL);
  const int mo_was = motion ? gpio_get_level(mo) : 0;
  if (motion) gpio_wakeup_enable(mo, mo_was ? GPIO_INTR_LOW_LEVEL : GPIO_INTR_HIGH_LEVEL);
#ifdef HALO_PIN_CHG
  const gpio_num_t chg = (gpio_num_t)HALO_PIN_CHG;
  const bool chg_armed = gpio_get_level(chg);  // (not charging now: its start wakes; charging already — nothing to wait for)
  if (chg_armed) gpio_wakeup_enable(chg, GPIO_INTR_LOW_LEVEL);
#endif
#ifdef HALO_PIN_PWR  // (the 2.06: high while PWR is held — held already, nothing to wait for)
  const gpio_num_t pwr = (gpio_num_t)HALO_PIN_PWR;
  const bool pwr_armed = !gpio_get_level(pwr);
  if (pwr_armed) gpio_wakeup_enable(pwr, GPIO_INTR_HIGH_LEVEL);
#endif
  esp_sleep_enable_gpio_wakeup();
  if (ms) esp_sleep_enable_timer_wakeup(ms * 1000ull);
  const uint32_t e0 = imu_edges;
  const int64_t t0 = esp_timer_get_time();
#ifdef HALO_BOARD_AMOLED206
  if (!radio_sleep(ms, t0, tp, boot, motion, mo, mo_was))
#endif
  {
    esp_light_sleep_start();
    slept_us += esp_timer_get_time() - t0;  // (esp_timer counts the sleep: the slow clock's time is added on waking)
  }
  // Who woke us — at once (a touch pulse is short; INT1 may be back where it was, its interrupt has counted it)
  const int lb = gpio_get_level(boot), lm = motion ? gpio_get_level(mo) : mo_was;
  wake_tp_low = !gpio_get_level(tp);  // (the log: the touch's pulse still on when the board was up — or already over)
#ifdef HALO_BOARD_AMOLED206
  const esp_sleep_wakeup_cause_t c = rs_timer ? ESP_SLEEP_WAKEUP_TIMER : esp_sleep_get_wakeup_cause();
#else
  const esp_sleep_wakeup_cause_t c = esp_sleep_get_wakeup_cause();
#endif
  esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);
  // gpio_wakeup_disable also switches the pin interrupt off: give the touch and the sensor back their edges
  gpio_wakeup_disable(tp), gpio_set_intr_type(tp, GPIO_INTR_NEGEDGE), gpio_intr_enable(tp);
  gpio_wakeup_disable(boot);
#ifdef HALO_PIN_PWR
  const bool pwr_woke = pwr_armed && gpio_get_level(pwr);
  if (pwr_armed) gpio_wakeup_disable(pwr);
#else
  const bool pwr_woke = false;
#endif
  if (motion) gpio_wakeup_disable(mo), gpio_set_intr_type(mo, GPIO_INTR_ANYEDGE), gpio_intr_enable(mo);
#ifdef HALO_PIN_CHG
  const bool chg_woke = chg_armed && !gpio_get_level(chg);
  if (chg_armed) gpio_wakeup_disable(chg);
#endif
  ht_bus_unlock();
  const bool none = c == ESP_SLEEP_WAKEUP_UNDEFINED && lb && wake_tp_low == false;  // (refused: no pin is down — not a touch)
  uint8_t w = c == ESP_SLEEP_WAKEUP_TIMER || none                ? HALO_WAKE_TIMER
              : !lb                                            ? HALO_WAKE_BOOT
              : pwr_woke                                       ? HALO_WAKE_PWR
              : motion && (lm != mo_was || imu_edges != e0) ? HALO_WAKE_MOTION
                                                               : HALO_WAKE_TOUCH;
#ifdef HALO_IMU_POLLED
  if (w == HALO_WAKE_TIMER && poll) {  // woke to look at the sensor: nothing — 0, asleep again (sleep_real)
    const uint32_t e1 = imu_edges;
    hp_motion_poll();
    if (imu_edges == e1) return 0;
    w = HALO_WAKE_MOTION;
  }
#endif
#ifdef HALO_PIN_CHG
  if (chg_woke && w == HALO_WAKE_TOUCH && !wake_tp_low) return WAKE_CHG;  // (no button, no touch pulse: the charger)
#endif
  if (w == HALO_WAKE_MOTION && imu_edges == e0) imu_edge_now();
  if (w != HALO_WAKE_TIMER) ht_kick();  // the report whose pulse woke the board: its interrupt was off
  // A finger moves the board too: give the touch task a moment to read a report — a finger there means a touch
  if (w == HALO_WAKE_MOTION) {
    vTaskDelay(pdMS_TO_TICKS(4));
    if (finger_down()) w = HALO_WAKE_TOUCH;
  }
  return w;
}


#ifdef HALO_BOARD_AMOLED206
// ---------- sbench: what each part of the sleep costs, by the battery's own voltage (1 Dec 2026) ----------
// A night asleep still cost ~40 mA; a night per guess is too slow. sbench D N F1,F2,… — armed on USB; unplugged, 20 s
// later, once really asleep, the board goes N rounds through the states (forward, then backward: the drift cancels),
// D seconds in each, and at its end reads the battery's voltage 96 times in a row (~60 ms): the first readings are the
// nearest to the voltage it had in that state (asleep nobody can read it), the later ones sag under the woken board.
// The panel is put to Sleep In for the run. A state — hex flags over the firmware's own sleep (0):
//   001 awake, idle (no sleep)      002 with 001: both cores busy (~+40 mA by the datasheet — the scale)
//   004 the CPU not powered down    008 the slow RC oscillator as the sleep's clock (RC_FAST off)
//   010 a bare sleep: only the timer wakes it (no pins)       020 the motion sensor off
//   040 the touch chip off          080 ALDO1 off (the codecs' analog supply)
//   100 the panel on (as Always On keeps it)                  200 the USB pads off
//   400 the audio left on after the microphone (the bus and both codecs up — as in the night of 1 Dec 2026)
//   800 the microphones' ES7210 as its reset leaves it (all four channels powered; the start powers it down)
//   1000…F000 the sketch's radio, variant 1…15 (halo_radio_state — experiments/BeaconLab: a beacon alive in the sleep)
// The cable back (or BOOT) ends it; sbench — the result: each state's voltage over the first state's
#include <soc/rtc_cntl_reg.h>
enum { SB_AWAKE = 1, SB_BUSY = 2, SB_NOCPUPD = 4, SB_RCSLOW = 8, SB_BARE = 0x10, SB_IMUOFF = 0x20, SB_TOUCHOFF = 0x40,
       SB_ALDO1 = 0x80, SB_PANEL = 0x100, SB_USBPADS = 0x200, SB_AUDIO = 0x400, SB_MICRAW = 0x800 };
#define SB_MAXS 12
#define SB_MAXR 40
#define SB_BURST 96
struct SbOne {
  float early, late;
  uint16_t first;
  uint8_t slept;
};
static volatile int sb_state;  // 0 — off, 1 — armed, 2 — due (runs at the next real sleep), 3 — done
static int sb_ns, sb_want, sb_rounds, sb_dwell_s;
static uint16_t sb_flags[SB_MAXS];
static int64_t sb_gone_us;
static SbOne *sb_r;  // [round][state], PSRAM
static volatile bool sb_spin;
static bool sb_dry;  // sbench now …: a dry run on the cable (aod test puts it to a real sleep) — the code's check, not a measure

static void sb_spin_task(void *) {
  while (sb_spin) {
    const uint32_t t = millis();
    volatile uint32_t x = 0;
    while (millis() - t < 400 && sb_spin) x = x + 1;
    vTaskDelay(1);
  }
  vTaskDelete(nullptr);
}

static void sb_apply(uint16_t f, bool on) {
  if ((f & SB_IMUOFF) && imu) {
    if (on) halo_i2c_write(imu, 0x08, 0x00);
    else if (imu_mg) imu_rest(20, 1), imu_last_us = esp_timer_get_time();
  }
  if (f & SB_AUDIO) {
    if (on) halo_audio_keep(true), halo_mic_begin(16000), vTaskDelay(pdMS_TO_TICKS(600)), halo_mic_end();
    else halo_audio_keep(false), halo_audio_park();
    vTaskDelay(pdMS_TO_TICKS(100));
  }
  if ((f >> 12) && halo_radio_state) {  // (the sketch's beacon, variant 1…15: BeaconLab)
    halo_radio_state(f >> 12, on);
    vTaskDelay(pdMS_TO_TICKS(on ? 400 : 100));
  }
  if (f & SB_MICRAW) ht_mic_chip_down(!on);
  if (f & SB_TOUCHOFF) ht_touch_hibernate(on);
  if (f & SB_ALDO1) {
    const int v = ht_pmu_rw(0x90, -1);
    if (v >= 0) ht_pmu_rw(0x90, on ? v & ~1 : v | 1);
  }
  if (f & SB_PANEL) {
    hd_set_power(on);
    if (on) vTaskDelay(pdMS_TO_TICKS(150));
  }
  if (f & SB_USBPADS) {
    usb_serial_jtag_pull_override_vals_t off = {}, as_reset = {};
    as_reset.dp_pu = true;
    if (on) usb_serial_jtag_ll_phy_enable_pull_override(&off), usb_serial_jtag_ll_phy_enable_pad(false);
    else usb_serial_jtag_ll_phy_enable_pad(true), usb_serial_jtag_ll_phy_enable_pull_override(&as_reset),
         usb_serial_jtag_ll_phy_disable_pull_override();
  }
  if (f & SB_RCSLOW) {
    if (on) {
      clock_prepare();  // (so that its ON is counted once, and taken back here)
      rtc_clk_slow_src_set(SOC_RTC_SLOW_CLK_SRC_RC_SLOW);
      esp_rom_delay_us(1000);
      esp_clk_slowclk_cal_set(rtc_clk_cal(RTC_CAL_RTC_MUX, 1024));
      esp_sleep_pd_config(ESP_PD_DOMAIN_RC_FAST, ESP_PD_OPTION_OFF);
      rtc_clk_8m_enable(true, false);
      sb_rc_slow = true;
    } else {
      sb_rc_slow = false, clock_ready = false;  // (the next sleep sets the fast one up again)
    }
  }
#if defined(ESP_SLEEP_POWER_DOWN_CPU) && ESP_SLEEP_POWER_DOWN_CPU
  if (f & SB_NOCPUPD) cpu_pd_want = !on;
#endif
}

// D seconds in the state; false — BOOT (the run ends). slept — % of it really asleep; woke_us — when it was up again
static bool sb_hold(uint16_t f, uint32_t ms, int *slept, int64_t *woke_us) {
  const int64_t t0 = esp_timer_get_time();
  const uint64_t s0 = slept_us;
  bool ok = true;
  if (f & SB_AWAKE) {
    if (f & SB_BUSY) {
      sb_spin = true;
      xTaskCreatePinnedToCore(sb_spin_task, "sb_spin", 2048, nullptr, 1, nullptr, 0);
      while ((esp_timer_get_time() - t0) / 1000 < ms) {
        const uint32_t t = millis();
        volatile uint32_t x = 0;
        while (millis() - t < 400) x = x + 1;
        vTaskDelay(1);
      }
      sb_spin = false;
    } else {
      vTaskDelay(pdMS_TO_TICKS(ms));
    }
  } else {
    for (;;) {
      const int64_t left = (int64_t)ms - (esp_timer_get_time() - t0) / 1000;
      if (left < 25) break;
      if (f & SB_BARE) {
        clock_prepare();
        cpu_pd_apply();
        ht_bus_lock();
        esp_sleep_enable_timer_wakeup(left * 1000ull);
        const int64_t a = esp_timer_get_time();
        esp_light_sleep_start();
        slept_us += esp_timer_get_time() - a;
        esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);
        ht_bus_unlock();
      } else if (sleep_now((uint32_t)left, imu_on && !imu_live && !(f & SB_IMUOFF)) == HALO_WAKE_BOOT) {
        ok = false;
        break;
      }
    }
  }
  *woke_us = esp_timer_get_time();
  *slept = (int)((slept_us - s0) / (ms * 10ull));
  return ok;
}

static void sb_report() {
  if (!sb_r || !sb_rounds) return (void)LOG("sbench: no rounds%s\n", sb_state == 1 ? " (armed: unplug the cable)" : "");
  LOG("sbench: %d rounds of %d states, %d s each%s; over the first state, mV (mean +- error): first reading / first 4 ms / 30-60 ms\n",
      sb_rounds, sb_ns, sb_dwell_s, sb_state == 2 ? " (running)" : "");
  for (int i = 0; i < sb_ns; i++) {
    double m[3] = {0, 0, 0}, q[3] = {0, 0, 0}, abs1 = 0, sl = 0;
    for (int r = 0; r < sb_rounds; r++) {
      const SbOne &a = sb_r[r * SB_MAXS + i], &z = sb_r[r * SB_MAXS];
      const double d[3] = {(double)a.first - z.first, (double)a.early - z.early, (double)a.late - z.late};
      for (int k = 0; k < 3; k++) m[k] += d[k], q[k] += d[k] * d[k];
      abs1 += a.early, sl += a.slept;
    }
    const double n = sb_rounds;
    float e[3];
    for (int k = 0; k < 3; k++) {
      m[k] /= n;
      const double var = n > 1 ? (q[k] / n - m[k] * m[k]) * n / (n - 1) : 0;
      e[k] = var > 0 ? (float)sqrt(var / n) : 0;
    }
    LOG("sbench: %03x: %+7.2f +-%.2f / %+7.2f +-%.2f / %+7.2f +-%.2f   (%.1f mV, asleep %d%%)\n", sb_flags[i], (float)m[0],
        e[0], (float)m[1], e[1], (float)m[2], e[2], (float)(abs1 / n), (int)(sl / n));
  }
}

static bool sb_run() {  // false — BOOT ended it: a wake-up for the sketch
  static uint16_t mv[SB_BURST], at[SB_BURST];
  const bool lit = !hd_dark();
  if (lit) hd_set_power(false);
  vTaskDelay(pdMS_TO_TICKS(300));
  LOG("sbench: running — %d rounds of %d states, %d s each; the panel %s\n", sb_want, sb_ns, sb_dwell_s,
      lit ? "put to sleep for it" : "was dark");
  bool ok = true, usb = false;
  sb_rounds = 0;
  for (int r = 0; r < sb_want && ok && !usb; r++) {
    for (int k = 0; k < sb_ns && ok && !usb; k++) {
      const int i = r & 1 ? sb_ns - 1 - k : k;
      const uint16_t f = sb_flags[i];
      int slept = 0;
      int64_t woke = 0;
      sb_apply(f, true);
      ok = sb_hold(f, sb_dwell_s * 1000u, &slept, &woke);
      const int n = ht_vbat_burst(mv, at, SB_BURST, woke);
      const uint32_t regs[5] = {REG_READ(RTC_CNTL_OPTIONS0_REG), REG_READ(RTC_CNTL_DIG_PWC_REG), REG_READ(RTC_CNTL_PWC_REG),
                                REG_READ(RTC_CNTL_BIAS_CONF_REG), REG_READ(RTC_CNTL_CLK_CONF_REG)};
      sb_apply(f, false);
      float se = 0, sl = 0;
      int ne = 0, nl = 0;
      for (int j = 0; j < n; j++) {
        if (at[j] <= 40) se += mv[j], ne++;
        if (at[j] >= 300) sl += mv[j], nl++;
      }
      SbOne &o = sb_r[r * SB_MAXS + i];
      o.first = n ? mv[0] : 0, o.early = ne ? se / ne : 0, o.late = nl ? sl / nl : 0, o.slept = (uint8_t)constrain(slept, 0, 255);
      LOG("sbench: r%d %03x asleep %d%% first %u early %.1f late %.1f\n", r, f, slept, o.first, o.early, o.late);
      if (r < 2) {
        LOG("sbench: rtc %03x: opt0 %08lx dig_pwc %08lx pwc %08lx bias %08lx clk %08lx\n", f, (unsigned long)regs[0],
            (unsigned long)regs[1], (unsigned long)regs[2], (unsigned long)regs[3], (unsigned long)regs[4]);
        for (int j = 0; j < 48 && j < n; j += 12)
          LOG("sbench: raw %03x: %u:%u %u:%u %u:%u %u:%u %u:%u %u:%u %u:%u %u:%u %u:%u %u:%u %u:%u %u:%u\n", f, at[j], mv[j],
              at[j + 1], mv[j + 1], at[j + 2], mv[j + 2], at[j + 3], mv[j + 3], at[j + 4], mv[j + 4], at[j + 5], mv[j + 5],
              at[j + 6], mv[j + 6], at[j + 7], mv[j + 7], at[j + 8], mv[j + 8], at[j + 9], mv[j + 9], at[j + 10], mv[j + 10],
              at[j + 11], mv[j + 11]);
      }
      usb = ht_usb_now() && !sb_dry;
    }
    if (ok && !usb) sb_rounds = r + 1;
  }
  if (lit) hd_set_power(true), halo_damage_all();
  sb_state = 3;
  LOG("sbench: %s\n", usb ? "the cable — ended" : ok ? "done" : "BOOT — ended");
  sb_report();
  return ok;
}

static void sb_tick(bool usb) {  // (awake: each frame; asleep: each look) — due 20 s after the cable goes
  if (sb_state != 1) return;
  if (usb) sb_gone_us = 0;
  else if (!sb_gone_us) sb_gone_us = esp_timer_get_time() | 1, LOG("sbench: on battery — starting in 20 s, at the next sleep\n");
  else if (esp_timer_get_time() - sb_gone_us > 20000000) sb_state = 2;
}

void hp_sbench_cmd(const char *a) {
  while (*a == ' ') a++;
  if (!*a) return sb_report();
  if (!strcmp(a, "stop")) return (void)(sb_state = 0, LOG("sbench: stopped\n"));
  sb_dry = !strncmp(a, "now ", 4);
  if (sb_dry) a += 4;
  int d = 6, n = 10, used = 0;
  if (sscanf(a, "%d %d %n", &d, &n, &used) < 2) return (void)LOG("sbench D N F1,F2,... (hex flags)\n");
  sb_ns = 0;
  for (const char *p = a + used; *p && sb_ns < SB_MAXS;) {
    char *end;
    const unsigned long v = strtoul(p, &end, 16);
    if (end == p) break;
    sb_flags[sb_ns++] = (uint16_t)v;
    p = *end == ',' ? end + 1 : end;
  }
  if (!sb_ns) return (void)LOG("sbench: no states\n");
  if (!sb_r) sb_r = (SbOne *)heap_caps_malloc(sizeof(SbOne) * SB_MAXR * SB_MAXS, MALLOC_CAP_SPIRAM);
  if (!sb_r) return (void)LOG("sbench: no memory\n");
  sb_dwell_s = constrain(d, 2, 120), sb_want = constrain(n, 1, SB_MAXR), sb_rounds = 0, sb_gone_us = 0, sb_state = sb_dry ? 2 : 1;
  LOG("sbench: armed — unplug the cable; %d rounds of %d states, %d s each (~%d min)\n", sb_want, sb_ns, sb_dwell_s,
      (sb_want * sb_ns * sb_dwell_s + 59) / 60);
}

// ---------- dsleep: the chip's deep sleep as the zero for the sleep's cost (2 Dec 2026) ----------
// Dark and lying still, the watch takes ~6 mA (13.6 mV an hour by vlog). Whose are they — the chip's light sleep or the
// rest of the board (rails, the panel asleep, codecs, touch, memory)? dsleep M N — armed on USB; unplugged, 20 s later,
// at the next real sleep: the panel to Sleep In, the pins that must not float held, and the chip into deep sleep
// (~10 µA of its own) N times for M minutes. Each wake-up, before anything else of the start (hp_dsleep_boot — the
// first line of halo_begin), reads the battery's voltage — always at the same moment of the start, so its sag is the
// same every time — and sleeps again; the cable (seen at a wake-up) or the Nth note ends it: a usual start. dsleep —
// the notes and their slope; compare with vlog's slope of the usual dark sleep.
// dsleep M N F1,F2 B — whose are the milliamps that stay: the sleeps go in blocks of B, each block with its own set of
// hex flags (forth, then back: A B B A …; the very first sleep is always as it is): 1 — the motion sensor off (CTRL7 0,
// its oscillator off), 4 — the microphones' ES7210 powered down, 2 — the touch chip in its hibernate instead of its monitor mode, 8 — ALDO1 off (the codec's
// analog supply). The report: the fall of each sleep by its flags, mV an hour — of all the sleeps and "clean", without
// the first of each block (the battery's answer to a change of the load is a step, not a slope)
#include <driver/i2c_master.h>
#define DS_MAGIC 0xD51EE902u
#define DS_MAX 60
RTC_DATA_ATTR static uint32_t ds_magic;
RTC_DATA_ATTR static uint16_t ds_mv[DS_MAX];
RTC_DATA_ATTR static uint8_t ds_n, ds_want, ds_min, ds_end;  // ds_end: 1 — all the notes, 2 — the cable
RTC_DATA_ATTR static uint8_t ds_fl[4], ds_nf, ds_blk, ds_cur, ds_imu1, ds_imu7;  // sets of flags, the one in force
enum { DS_IMU = 1, DS_TOUCH = 2, DS_MIC = 4, DS_ALDO1 = 8 };
static volatile int ds_state;                                // 0 — off, 1 — armed, 2 — due
static int64_t ds_gone_us;
static const gpio_num_t DS_HOLD[] = {(gpio_num_t)HALO_PIN_RST, (gpio_num_t)HALO_PIN_TP_RST, (gpio_num_t)HALO_PIN_CS,
                                     (gpio_num_t)HALO_PIN_PA, (gpio_num_t)HALO_PIN_MOTOR};

static uint8_t ds_flags(int sleep) {  // (the flags of the sleep before note [sleep]; the first one — as it is)
  if (sleep < 1 || ds_nf < 2) return ds_nf == 1 && sleep >= 1 ? ds_fl[0] : 0;
  const int k = (sleep - 1) / ds_blk % (2 * ds_nf);
  return ds_fl[k < ds_nf ? k : 2 * ds_nf - 1 - k];
}

static void ds_reg(i2c_master_bus_handle_t b, uint8_t addr, uint8_t reg, uint8_t val) {
  i2c_device_config_t dc = {};
  dc.dev_addr_length = I2C_ADDR_BIT_LEN_7, dc.device_address = addr, dc.scl_speed_hz = 400000;
  i2c_master_dev_handle_t d = nullptr;
  if (i2c_master_bus_add_device(b, &dc, &d) != ESP_OK) return;
  const uint8_t w[2] = {reg, val};
  i2c_master_transmit(d, w, 2, 20);
  i2c_master_bus_rm_device(d);
}

static void ds_apply(i2c_master_bus_handle_t b, i2c_master_dev_handle_t pm, uint8_t f) {  // (at a start: nothing is up yet)
  const uint8_t ch = f ^ ds_cur;
  if (!b || !ch) return;
  if (ch & DS_IMU) {
    if (f & DS_IMU) ds_reg(b, 0x6B, 0x08, 0x00), ds_reg(b, 0x6B, 0x02, 0x41);  // sensors off, the oscillator off
    else ds_reg(b, 0x6B, 0x02, ds_imu1), ds_reg(b, 0x6B, 0x08, ds_imu7);
  }
  if (ch & DS_TOUCH) {  // (as it is — alive, in its monitor mode: its reset pin is held high)
    if (f & DS_TOUCH) ds_reg(b, 0x38, 0xA5, 0x03);
    else {  // only its reset brings it back; then as ht_touch_hibernate(false)
      const gpio_num_t g = (gpio_num_t)HALO_PIN_TP_RST;
      gpio_set_direction(g, GPIO_MODE_OUTPUT), gpio_set_level(g, 0), gpio_hold_dis(g);
      esp_rom_delay_us(10000), gpio_set_level(g, 1), gpio_hold_en(g), esp_rom_delay_us(200000);
      ds_reg(b, 0x38, 0xA4, 0x01), ds_reg(b, 0x38, 0x89, 10);
    }
  }
  if (ch & DS_MIC) {  // the ES7210 as mic_codec_off (es7210_stop) / as its reset leaves it (a start without the microphone)
    const uint8_t v = f & DS_MIC ? 0xFF : 0x00;
    for (int i = 0; i < 4; i++) ds_reg(b, 0x40, 0x47 + i, v);
    ds_reg(b, 0x40, 0x4B, 0xFF), ds_reg(b, 0x40, 0x4C, 0xFF);
    ds_reg(b, 0x40, 0x01, f & DS_MIC ? 0x7F : 0x20), ds_reg(b, 0x40, 0x06, f & DS_MIC ? 0x07 : 0x00);
  }
  if ((ch & DS_ALDO1) && pm) {
    uint8_t r = 0x90, v = 0;
    if (i2c_master_transmit_receive(pm, &r, 1, &v, 1, 20) == ESP_OK) {
      const uint8_t w[2] = {0x90, (uint8_t)(f & DS_ALDO1 ? v & ~1 : v | 1)};
      i2c_master_transmit(pm, w, 2, 20);
    }
  }
  ds_cur = f;
}

static void ds_sleep() {
  gpio_deep_sleep_hold_en();
  esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);
  esp_sleep_enable_timer_wakeup(ds_min * 60000000ull);
  esp_deep_sleep_start();
}

static void ds_go() {  // (from sleep_real: the board was about to sleep)
  LOG("dsleep: deep sleep — %d times %d min; the cable ends it at the next wake-up\n", ds_want, ds_min);
  hd_set_power(false);
  vTaskDelay(pdMS_TO_TICKS(300));
  gpio_set_level((gpio_num_t)HALO_PIN_PA, 0), gpio_set_level((gpio_num_t)HALO_PIN_MOTOR, 0);
  for (gpio_num_t g : DS_HOLD) gpio_hold_en(g);
  ds_imu1 = 0x40, ds_imu7 = 0, ds_cur = 0;
  if (imu) halo_i2c_read(imu, 0x02, &ds_imu1, 1), halo_i2c_read(imu, 0x08, &ds_imu7, 1);
  ds_magic = DS_MAGIC, ds_n = 0, ds_end = 0, ds_state = 0;
  ds_sleep();
}

void hp_dsleep_boot() {
  if (ds_magic != DS_MAGIC) return;
  if (esp_reset_reason() != ESP_RST_DEEPSLEEP) return (void)(ds_magic = 0);
  uint32_t sum = 0;
  int got = 0;
  bool usb = false;
  i2c_master_bus_config_t bc = {};
  bc.i2c_port = I2C_NUM_0, bc.sda_io_num = (gpio_num_t)HALO_PIN_SDA, bc.scl_io_num = (gpio_num_t)HALO_PIN_SCL;
  bc.clk_source = I2C_CLK_SRC_DEFAULT, bc.glitch_ignore_cnt = 7, bc.flags.enable_internal_pullup = 1;
  i2c_master_bus_handle_t b = nullptr;
  i2c_master_dev_handle_t pm = nullptr;
  i2c_device_config_t dc = {};
  dc.dev_addr_length = I2C_ADDR_BIT_LEN_7, dc.device_address = 0x34, dc.scl_speed_hz = 400000;
  if (i2c_new_master_bus(&bc, &b) == ESP_OK && i2c_master_bus_add_device(b, &dc, &pm) == ESP_OK) {
    for (int i = 0; i < 16; i++) {
      uint8_t r = 0x34, v[2] = {0, 0};
      if (i2c_master_transmit_receive(pm, &r, 1, v, 2, 20) == ESP_OK) sum += (v[0] & 0x3F) << 8 | v[1], got++;
      esp_rom_delay_us(500);
    }
    uint8_t r = 0x00, st = 0;
    if (i2c_master_transmit_receive(pm, &r, 1, &st, 1, 20) == ESP_OK) usb = st & 0x20;  // (VBUS good)
  }
  if (ds_n < DS_MAX) ds_mv[ds_n++] = got ? (uint16_t)((sum * 10 + got / 2) / got) : 0;  // (0.1 mV)
  const bool more = !usb && ds_n < ds_want;
  ds_apply(b, pm, more ? ds_flags(ds_n) : 0);  // (the end: all as it was)
  if (pm) i2c_master_bus_rm_device(pm);
  if (b) i2c_del_master_bus(b);
  if (more) ds_sleep();
  ds_magic = 0, ds_end = usb ? 2 : 1;
  gpio_deep_sleep_hold_dis();
  for (gpio_num_t g : DS_HOLD) gpio_hold_dis(g);
}

static void ds_tick(bool usb) {  // (as sb_tick: due 20 s after the cable goes)
  if (ds_state != 1) return;
  if (usb) ds_gone_us = 0;
  else if (!ds_gone_us) ds_gone_us = esp_timer_get_time() | 1, LOG("dsleep: on battery — starting in 20 s, at the next sleep\n");
  else if (esp_timer_get_time() - ds_gone_us > 20000000) ds_state = 2;
}

void hp_dsleep_cmd(const char *a) {
  int m = 0, n = 0, blk = 3, at = 0;
  if (sscanf(a, "%d %d %n", &m, &n, &at) >= 2) {
    ds_nf = 0;
    const char *q = at ? a + at : "";
    while (ds_nf < 4 && isxdigit((unsigned char)*q)) {
      char *end;
      ds_fl[ds_nf++] = (uint8_t)strtol(q, &end, 16);
      q = *end == ',' ? end + 1 : end;
    }
    if (*q) blk = atoi(q);
    ds_blk = (uint8_t)constrain(blk, 1, 20);
    ds_min = (uint8_t)constrain(m, 1, 60), ds_want = (uint8_t)constrain(n, 2, DS_MAX), ds_gone_us = 0, ds_state = 1;
    return (void)LOG("dsleep: armed — unplug the cable; %d times %d min (~%d min), %d sets of flags in blocks of %d\n", ds_want,
                     ds_min, ds_want * ds_min, ds_nf, ds_blk);
  }
  if (!strcmp(a, "stop")) return (void)(ds_state = 0, LOG("dsleep: stopped\n"));
  if (!ds_end) return (void)LOG("dsleep M N [F1,F2 B] — N deep sleeps of M min%s\n", ds_state ? " (armed)" : "");
  LOG("dsleep: %d notes, %d min apart, ended by %s (0.1 mV, each at the same moment of the start; the flags of the sleep before)\n",
      ds_n, ds_min, ds_end == 2 ? "the cable" : "the count");
  for (int i = 0; i < ds_n; i++) LOG("dsleep %d %u %x\n", (i + 1) * ds_min, ds_mv[i], ds_flags(i));
  for (int k = 0; k < (ds_nf ? ds_nf : 1); k++) {  // the fall by the flags: all the sleeps / without the first of a block
    const uint8_t f = ds_nf ? ds_fl[k] : 0;
    bool dup = false;
    for (int j = 0; j < k; j++) dup |= ds_fl[j] == f;
    if (dup) continue;
    double sum[2] = {0, 0}, sq[2] = {0, 0};
    int cnt[2] = {0, 0};
    for (int i = 1; i < ds_n; i++) {
      if (ds_flags(i) != f || !ds_mv[i] || !ds_mv[i - 1]) continue;
      const double d = (ds_mv[i - 1] - ds_mv[i]) * 6.0 / ds_min;  // mV an hour
      const bool clean = ds_nf < 2 || (i - 1) % ds_blk;
      sum[0] += d, sq[0] += d * d, cnt[0]++;
      if (clean) sum[1] += d, sq[1] += d * d, cnt[1]++;
    }
    double mean[2], err[2];
    for (int c = 0; c < 2; c++) {
      mean[c] = cnt[c] ? sum[c] / cnt[c] : 0;
      err[c] = cnt[c] > 1 ? sqrt(fmax(0, sq[c] / cnt[c] - mean[c] * mean[c]) / (cnt[c] - 1)) : 0;
    }
    LOG("dsleep: flags %x — %.1f +-%.1f mV/h of %d sleeps; clean %.1f +-%.1f of %d\n", f, mean[0], err[0], cnt[0], mean[1],
        err[1], cnt[1]);
  }
  LOG("dsleep: end\n");
}

// vlog: the battery's voltage at every look of a real sleep (each 20 s) and at every wake-up — the first reading, the one
// from the sleep itself: a consumer that comes or goes while asleep shows as a step (17 mA of audio — 8 mV), the slope —
// the mean current. Kept in PSRAM (4096 notes: ~22 h); vlog — all of it (s since start, mV, d — dark, w — woke), vlog clear
struct VlOne {
  uint32_t s;
  uint16_t mv;
  uint8_t kind;
};
#define VL_MAX 4096
static VlOne *vl;
static int vl_n;
static void vl_note(bool woke) {
  if (!vl) vl = (VlOne *)heap_caps_malloc(sizeof(VlOne) * VL_MAX, MALLOC_CAP_SPIRAM);
  if (!vl) return;
  uint16_t mv = 0, at = 0;
  if (!ht_vbat_burst(&mv, &at, 1, esp_timer_get_time()) || mv < 2500) return;
  if (vl_n == VL_MAX) memmove(vl, vl + VL_MAX / 4, sizeof(VlOne) * (VL_MAX - VL_MAX / 4)), vl_n -= VL_MAX / 4;
  vl[vl_n++] = {(uint32_t)(esp_timer_get_time() / 1000000), mv, (uint8_t)((hd_dark() ? 1 : 0) | (woke ? 2 : 0))};
}
uint16_t hp_vlog_last() {  // (the last note's voltage, 0 — none yet: BeaconLab's packet)
  return vl && vl_n ? vl[vl_n - 1].mv : 0;
}
uint16_t hp_vlog_rest(uint32_t max_age_s) {  // the last note if not older than max_age_s — the battery at rest (0 — none)
  if (!vl || !vl_n) return 0;
  return (uint32_t)(esp_timer_get_time() / 1000000) - vl[vl_n - 1].s <= max_age_s ? vl[vl_n - 1].mv : 0;
}
void hp_vlog_cmd(const char *a) {
  if (strstr(a, "clear")) return (void)(vl_n = 0, LOG("vlog: cleared\n"));
  LOG("vlog: %d notes\n", vl_n);
  for (int i = 0; i < vl_n; i++) {
    LOG("vlog %lu %u %s%s\n", (unsigned long)vl[i].s, vl[i].mv, vl[i].kind & 1 ? "d" : "-", vl[i].kind & 2 ? "w" : "-");
    if (i % 50 == 49) vTaskDelay(pdMS_TO_TICKS(20));
  }
  LOG("vlog: end\n");
}
#endif

// Asleep for real until a wake-up the sketch should see. Motion that is not new (the board still moving since it
// was put to sleep) — 300 ms deaf to motion, then listen again: ~3 short wake-ups a second while it is carried
#if !defined(HALO_PIN_PWR) && !defined(HALO_BATTERY_ADC)
// PWR has no wire to the ESP32 here, but the power chip keeps a press (its flags): asleep it is asked this often — a press
// was read only at the next wake-up, up to a minute later (25 Dec 2026: "the buttons don't work half the time")
#define PWR_LOOK_MS 1000
#endif
static uint8_t sleep_real() {
  static int64_t deaf_until;
#ifdef PWR_LOOK_MS
  int64_t pwr_at = esp_timer_get_time();
#endif
  int quiet = 0;
#ifdef HALO_BOARD_AMOLED206
  int noted = 0, looks = 0;  // motion only noted (halo_motion_listen); looks for USB
  // A look 1.5 s after motion: a watch set down on its charger is seen in ~1.5 s (10 Dec 2026, the dock came late: the
  // next 20-s look). Noted motion is deaf 30 s after (NOTED_DEAF_US) — at most one such look in 30 s while worn
  static int64_t settle_look;  // (kept across sleeps: a minute's wake-up between the motion and its look lost it — 10 Dec)
#endif
  for (;;) {
#ifdef HALO_BOARD_AMOLED206
    // (someone took the board up since — the phone's visit from loop(): up for it, no wake-up for the sketch, as for USB;
    // the sleep goes on once the hold is let go — hp_frame_end. 9 Dec 2026: see rs_task)
    if (holds) return 0;
    if (sb_state == 2 && !sb_run()) return HALO_WAKE_BOOT;
    if (ds_state == 2) ds_go();
#endif
    const int64_t now = esp_timer_get_time(), gone_ms = (now - asleep_at_us) / 1000;
    if (sleep_ms && gone_ms >= sleep_ms) return HALO_WAKE_TIMER;
    uint32_t ms = sleep_ms ? (uint32_t)(sleep_ms - gone_ms) : 0;
#ifdef PWR_LOOK_MS
    if (now - pwr_at >= PWR_LOOK_MS * 1000 - 20000) {
      pwr_at = now;
      if (ht_pwr_look()) return HALO_WAKE_PWR;
    }
    const uint32_t pms = PWR_LOOK_MS - (uint32_t)((now - pwr_at) / 1000);  // (till the next look)
    const bool plook = !ms || pms < ms;
    if (plook) ms = pms;
#endif
    const bool deaf = now < deaf_until;
    if (deaf) {
      const uint32_t d = (uint32_t)((deaf_until - now) / 1000) + 1;
      ms = ms ? min(ms, d) : d;
    }
#ifdef HALO_BOARD_AMOLED206
    bool look = false;  // (this sleep ends for a look at USB)
    if (!on_usb_ok && (!ms || ms > USB_LOOK_MS)) ms = USB_LOOK_MS, look = true;
    if (!on_usb_ok && settle_look) {
      const uint32_t d = settle_look > now ? (uint32_t)((settle_look - now) / 1000) + 1 : 1;
      if (!ms || d <= ms) ms = d, look = true;
    }
    const uint32_t dms = dr_due_ms();  // (drain: the next sample)
    const bool sample = dms && (!ms || dms <= ms);
    if (sample) ms = dms;
#endif
    const uint8_t w = sleep_now(ms, IMU_WATCHED && !imu_live && !deaf);  // accel + gyro data: INT1 is off
#ifdef HALO_IMU_POLLED
    if (!w) continue;  // (a look at the sensor: nothing moved)
#endif
#ifdef HALO_PIN_CHG
    if (w == WAKE_CHG) {  // (the charger began: a cable — up for USB if it still says so; else asleep again)
      if (ht_usb_now()) return 0;
      continue;
    }
#endif
    if (w == HALO_WAKE_TIMER && !(sleep_ms && (esp_timer_get_time() - asleep_at_us) / 1000 >= sleep_ms)) {
#ifdef HALO_BOARD_AMOLED206
      if (look || sample) {
        settle_look = 0;
        static int64_t vl_at;  // (vlog: a note each ~20 s as it was — the looks come every 10 s now, and after motion)
        if (esp_timer_get_time() - vl_at >= 19000000) vl_at = esp_timer_get_time(), vl_note(false);
        const bool usb = ht_usb_quick();
        dr_tick(usb), sb_tick(usb), ds_tick(usb);
        if (usb) return 0;  // (USB: up for it — no wake-up for the sketch)
        if (sample && dr_state == 2) dr_sample();
        looks++;
        continue;
      }
#endif
#ifdef PWR_LOOK_MS
      if (plook) continue;  // (up to look at PWR)
#endif
      quiet++;
      continue;  // the end of a deaf spell, not the sketch's timer
    }
#ifdef HALO_BOARD_AMOLED206
    if (w == HALO_WAKE_MOTION && !motion_listen) {  // (noted — its edge counted — new or not: deaf a while)
      deaf_until = esp_timer_get_time() + NOTED_DEAF_US, noted++;
      settle_look = esp_timer_get_time() + 1500000;
      continue;
    }
#endif
    if (w == HALO_WAKE_MOTION && !motion_new()) {
      deaf_until = esp_timer_get_time() + 300000, quiet++;
#ifdef HALO_BOARD_AMOLED206
      settle_look = esp_timer_get_time() + 1500000;
#endif
      continue;
    }
    if (w == HALO_WAKE_TOUCH && ht_palm_wake()) {  // a palm still on the screen: it wakes nothing
      sleep_palm_skips++;
      continue;
    }
    if (quiet) LOG("sleep: %d wake-ups on motion that was not new (still moving since sleep)\n", quiet);
#ifdef HALO_BOARD_AMOLED206
    if (noted) LOG("sleep: motion noted %d times (not a wake-up)\n", noted);
#endif
    return w;
  }
}

void hp_frame_end() {
#ifdef HALO_BOARD_AMOLED206
  usb_watch();  // (USB power and no word from the computer: connected again)
#endif
  woke = 0;
  if (wake_req) wake_req = req = asleep = false;  // the sketch woke up by itself: no sleep, asked or going on
  if (req) {
    req = false;
    if (!asleep) asleep_at_us = esp_timer_get_time(), boot_armed = touch_armed = false, downs_at = ht_touch_downs();
    sleep_ms = req_ms, asleep = true;
  }
  if (!asleep) return;
  const int64_t gone_ms = (esp_timer_get_time() - asleep_at_us) / 1000;
  // BOOT and a touch count once released: the press or tap that put the board to sleep is not a wake-up
  const bool boot_up = gpio_get_level((gpio_num_t)HALO_PIN_BOOT), finger = finger_down();
  if (boot_up) boot_armed = true;
  if (!finger) touch_armed = true;
  uint8_t w = 0;
  // (a touch or BOOT before the timer: a tap right on the minute's wake-up was lost — the timer took the frame, the
  // board slept again with the finger still down; 26 Nov 2026, the 2.06's log)
  if (boot_armed && !boot_up) w = HALO_WAKE_BOOT;
  // (a touch begun since — even one already gone: a quick tap is ~13 ms down, between two frames; 29 Nov 2026 — on USB
  // a light tap, seen by the chip, woke nothing)
  else if (touch_armed && (finger || ht_touch_downs() != downs_at)) w = HALO_WAKE_TOUCH;
  else if (sleep_ms && gone_ms >= sleep_ms) w = HALO_WAKE_TIMER;
#ifdef HALO_BOARD_AMOLED206
  else if (motion_new() && motion_listen) w = HALO_WAKE_MOTION;
#else
  else if (motion_new()) w = HALO_WAKE_MOTION;
#endif
  if (w) {
    LOG("sleep: %.1f s up (USB or held), woke by %s\n", gone_ms / 1000.0f, wake_name(w));
  } else {
    const HaloBattery b = halo_battery();
    const bool usb = !b.ok || b.usb;  // no data yet — as on USB: stay up
#ifdef HALO_BOARD_AMOLED206
    // (the cable just gone: one more frame up — the sketch sees it first, its own frame before this one may have read
    // the plug still in: taken off the dock, it wakes the screen — power.h. 10 Dec 2026)
    static bool usb_prev;
    const bool usb_was = usb_prev;
    usb_prev = usb;
#else
    const bool usb_was = false;
#endif
    // Really asleep: nobody holds the board up, it is not on USB (or allowed), BOOT and the finger are up
    if (!holds && (!usb || on_usb_ok) && !(usb_was && !on_usb_ok) && boot_up && !finger) {
      sleep_palm_skips = 0;
      w = sleep_real();
#ifdef HALO_BOARD_AMOLED206
      vl_note(true);
      usb_rearm = true;
      if (!w) LOG("sleep: %.1f s, %s — up for it (asleep for the screen)\n", (esp_timer_get_time() - asleep_at_us) / 1e6f,
                  holds ? "held up (a visit)" : "USB put in");
      else
#endif
#ifdef HALO_PIN_CHG
      if (!w) LOG("sleep: %.1f s, the charger began — up for USB (asleep for the screen)\n", (esp_timer_get_time() - asleep_at_us) / 1e6f);
      else
#endif
      LOG("sleep: %.1f s, woke by %s%s%s\n", (esp_timer_get_time() - asleep_at_us) / 1e6f, wake_name(w),
          w != HALO_WAKE_TOUCH ? "" : wake_tp_low ? " (its pulse still on)" : " (its pulse already over)",
          sleep_palm_skips ? "; touches skipped before it — a palm lay" : "");
    } else if (usb && !on_usb_ok && !told_usb) {
      told_usb = true;
      LOG("sleep: on USB power — staying up, waking the same way (halo_sleep_on_usb to really sleep)\n");
    }
  }
  if (!w) return;
  asleep = false, woke = w;
  if (w == HALO_WAKE_TOUCH) hu_swallow_touch();
  if (w == HALO_WAKE_BOOT) hf_swallow_boot();
}

#endif  // CONFIG_IDF_TARGET_ESP32S3
