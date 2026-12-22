// voice.h — the Agent's question by voice (talk.h): the watch's microphones to the phone over Bluetooth, the words heard
// back as they come. 7 Dec 2026, the user: "send my voice to the phone app in real time from the moment I start
// dictating — the phone sends it to Soniox and the text comes right back to the screen". Tried on the round 1.75 G
// (its PopkaWatch side, removed 13 Dec 2026) while the 2.06's screen is out.
//
// How: a hold on the face (talk.h tk_listen) — wxv_start: the microphones on (16 kHz, into a ring in PSRAM: nothing is
// lost while the phone is still coming), and a visit of its own (WXB_VOICE: wxble.h) whose service has two more
// characteristics — PL_VOICE (the watch notifies the voice) and PL_TEXT (the phone writes the words). The phone comes
// (0.4–2 s), subscribes; the usual report and answer go as in any visit; meanwhile the voice task sends what the ring
// holds, then the voice as it comes. Let go (wxv_letgo) — the microphones off, the rest sent, 'E'. The phone ends
// Soniox's stream; its last words come, then the answer; then the watch hangs up as after any visit.
//
// The voice: IMA ADPCM, 4 bits a sample (8 KB/s at 16 kHz — a quarter of the raw voice; Bluetooth carries 20+ KB/s).
// Each packet decodes alone (its predictor and step index in its head): a packet lost costs 30 ms of voice, not the rest.
//   'S' [rate u16] [codec u8: 1 — IMA ADPCM]          — the voice begins
//   'a' [seq u16] [predictor i16] [index u8] [nibbles] — 2 samples a byte, the low nibble first
//   'E' [seq u16]                                      — the finger let go: no more voice (seq — packets sent)
//   'P'                                                — a finger pressed (0.12 s): the voice may come — open Soniox
//   'C'                                                — dropped: the press was a tap or a swipe, or the Agent left
// The phone writes pieces [index, count] + a message: [kind] + bytes —
//   'Q' [final bytes u16] [UTF-8] — the question as heard so far (the final part, then the words still guessed)
//   'F'                           — the question is final (Soniox's stream ended)
//   'A' [UTF-8]                   — more of the answer (appended)
//   'Z'                           — the answer is whole
//   'X' [UTF-8]                   — it failed (no key, no network…): the reason, shown as the answer
// Faster (7 Dec 2026, the user: "do A and B"): A — the press arms it (wxv_arm at 0.12 s: the microphones on, the
// phone told 'P'), the hold commits it (wxv_start at 0.45 s: 'S' and the voice); B — while the Agent is on the screen
// and the watch is awake (wxv_standby), a voice visit keeps its link open (wxble.h wxb_visit), so a hold finds the
// phone already there; it ends ~1.5 s after the Agent leaves or the screen goes to Always On.
// Memory: the visit's Bluetooth (~92 KB internal; ~70 before the core 4.0) and the microphones' bus (~15 KB + 3.3 KB
// of DMA) together; the voice's own buffers are PSRAM. Commands: voice — the last session's numbers.
// Included from wxble.h (FN_WXBLE and an Agent layer).
#pragma once
#include <host/ble_hs.h>

#define PL_VOICE "8b3c0104-7a1e-4b5d-9c2f-504f504b5354"  // the watch notifies the voice
#define PL_TEXT "8b3c0105-7a1e-4b5d-9c2f-504f504b5354"   // the phone writes the words
#define WXV_RATE 16000
#define WXV_RING (1 << 18)     // samples kept (16 s at 16 kHz, 512 KB of PSRAM): the voice while the phone comes
#define WXV_WINDOW_S 8         // its visit's advertising
#define WXV_TAIL_S 30          // after letting go: the words and the answer, at most this long
#define WXV_Q_MAX 640          // the question's bytes (UTF-8)
#define WXV_A_MAX 1400         // the answer's
#define WXV_NOPHONE_S 8        // no phone on the voice by then (from the press): said on the screen — open the app
#define WXV_MIN_FREE 2048     // DMA-capable bytes kept free while the voice goes (the controller's room)

static volatile bool wxv_want;   // a session: from the hold till the answer (or it was left)
static volatile bool wxv_mic;    // the finger holds: the microphones wanted
static volatile bool wxv_sub;    // the phone subscribed to the voice
static volatile bool wxv_task_on;
static volatile bool wxv_commit;  // held (0.45 s): the voice goes to the phone; before it — armed only (the press)
static volatile bool wxv_answered;  // 'Z' or 'X' came: nothing to drop on the phone
static volatile uint32_t wxv_agent_ms, wxv_active_ms;  // the Agent last on the screen (talk.h); the watch last awake (wxb_awake)
static uint32_t wxv_sb_next;
static volatile bool wxv_pending;  // a visit was going on: the voice's own starts right after it (wxv_tick)  // the standing link: no new visit for it before this (millis)
static volatile bool wxv_go;     // the phone's answer is in: the voice may take the air (else its packets crowd it out)
static volatile uint32_t wxv_rep_ms;  // the visit's report went out then (no answer in 1.5 s — the voice goes anyway)
static volatile int8_t wxv_fail; // 0, 1 — no phone came, 2 — the link was lost, 3 — no room for Bluetooth, 4 — no microphones
static volatile int wxv_rate;
static int16_t *wxv_ring;
static volatile uint32_t wxv_w, wxv_r;  // samples written (the microphones), sent
static uint32_t wxv_t0;                // the session's start (ms)
static uint32_t wxv_up_ms;             // let go (ms)
static volatile uint16_t wxv_ch;       // the voice's characteristic by its number (0 — nobody listens): read by the voice's task
// What the phone wrote (the Bluetooth task) — read by the frame (talk.h, wxv_read) under wxv_mux
struct WxvText {
  char q[WXV_Q_MAX + 1], a[WXV_A_MAX + 1];
  uint16_t qn, qfinal, an;
  uint16_t qseq, aseq;
  bool qdone, adone;
  char err[96];
};
static WxvText *wxv_tx;
static portMUX_TYPE wxv_mux = portMUX_INITIALIZER_UNLOCKED;
static uint8_t *wxv_in;  // a message being put together from its pieces
static int wxv_in_n;
// The numbers of the last session (the command voice)
static uint32_t wxv_commit_ms;  // held after the press (ms)
static uint32_t wxv_sent, wxv_bytes, wxv_busy_n, wxv_link_ms, wxv_first_word_ms, wxv_final_ms, wxv_answer_ms, wxv_lost;

static void wxb_start(const char *why, int window_s, bool force);  // (wxble.h, below)

// ---------- IMA ADPCM ----------
static const int16_t WXV_STEP[89] = {7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55,
  60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598,
  658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428,
  4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623,
  27086, 29794, 32767};
static const int8_t WXV_IDX[8] = {-1, -1, -1, -1, 2, 4, 6, 8};
static int wxv_pred, wxv_index;
static inline uint8_t wxv_nibble(int s) {
  const int step = WXV_STEP[wxv_index];
  int d = s - wxv_pred, code = 0;
  if (d < 0) code = 8, d = -d;
  int diff = step >> 3;
  if (d >= step) code |= 4, d -= step, diff += step;
  if (d >= step >> 1) code |= 2, d -= step >> 1, diff += step >> 1;
  if (d >= step >> 2) code |= 1, diff += step >> 2;
  wxv_pred += code & 8 ? -diff : diff;
  wxv_pred = wxv_pred > 32767 ? 32767 : wxv_pred < -32768 ? -32768 : wxv_pred;
  wxv_index += WXV_IDX[code & 7];
  wxv_index = wxv_index < 0 ? 0 : wxv_index > 88 ? 88 : wxv_index;
  return (uint8_t)code;
}

// ---------- Bluetooth ----------
static void wxv_subscribed(BLECharacteristic &c, const BLEConnInfo &, uint16_t v) { wxv_ch = c.getHandle(), wxv_sub = v & 1; }
static void wxv_took(const uint8_t *m, int n) {  // a whole message from the phone
  if (n < 1 || !wxv_tx) return;
  WxvText &T = *wxv_tx;
  const uint32_t ms = millis() - wxv_t0;
  portENTER_CRITICAL(&wxv_mux);
  switch (m[0]) {
    case 'Q':
      if (n >= 3) {
        const int k = min(n - 3, WXV_Q_MAX);
        memcpy(T.q, m + 3, k), T.q[k] = 0, T.qn = k, T.qfinal = min<int>(m[1] | m[2] << 8, k), T.qseq++;
        if (!wxv_first_word_ms && k) wxv_first_word_ms = ms;
      }
      break;
    case 'F': T.qdone = true, T.qseq++, wxv_final_ms = ms; break;
    case 'A': {
      const int k = min(n - 1, WXV_A_MAX - T.an);
      if (k > 0) memcpy(T.a + T.an, m + 1, k), T.an += k, T.a[T.an] = 0, T.aseq++;
      if (!wxv_answer_ms) wxv_answer_ms = ms;
      break;
    }
    case 'Z': T.adone = true, T.aseq++; break;
    case 'X': {
      const int k = min(n - 1, (int)sizeof T.err - 1);
      memcpy(T.err, m + 1, k), T.err[k] = 0, T.adone = T.qdone = true, T.aseq++, T.qseq++;
      break;
    }
  }
  portEXIT_CRITICAL(&wxv_mux);
  if (m[0] == 'Z' || m[0] == 'X') wxv_answered = true, wxv_want = false;  // (the session is over: the visit hangs up)
}
static void wxv_text(BLECharacteristic &c, const BLEConnInfo &) {  // pieces [index, count] + bytes; index 0 begins a message
  size_t len = 0;
  const uint8_t *d = c.getValue(&len);
  const int n = len;
  if (!d || n < 2 || !wxv_in) return;
  if (d[0] == 0) wxv_in_n = 0;
  const int k = min(n - 2, WXV_Q_MAX + WXV_A_MAX + 8 - wxv_in_n);
  if (k > 0) memcpy(wxv_in + wxv_in_n, d + 2, k), wxv_in_n += k;
  if (d[0] + 1 >= d[1]) wxv_took(wxv_in, wxv_in_n), wxv_in_n = 0;
}

// (7 Dec 2026: asking the link for 15 ms — 15/15 and 15–30 — iOS kept 30 ms both times: the interval is the phone's)
static void wxv_ble(BLEService &svc) {  // (wxb_ble_on: a voice visit's two more characteristics)
  wxv_sub = false;
  svc.createCharacteristic(PL_VOICE, BLEProperty::Notify, BLEPermission::None).onSubscribe(wxv_subscribed);
  svc.createCharacteristic(PL_TEXT, BLEProperty::Write | BLEProperty::WriteNR, BLEPermission::WriteOpen).onWrite(wxv_text);
}
static void wxv_ble_off() {
  wxv_ch = 0, wxv_sub = false;
}

// One notification; false — the stack had no room now (try again a moment later)
static bool wxv_send(const uint8_t *b, int n) {
  if (!wxv_ch || !wxb_linked) return false;
  os_mbuf *om = ble_hs_mbuf_from_flat(b, n);
  if (!om) return false;
  if (ble_gatts_notify_custom(wxb_conn, wxv_ch, om) != 0) return false;  // (om is the stack's either way)
  wxv_sent++, wxv_bytes += n;
  return true;
}

// ---------- the voice's task: the microphones, the ring, the packets ----------
static void wxv_run() {
  bool mic = false, began = false, ended = false, told = false;
  uint16_t seq = 0;
  static int16_t chunk[256];
  static uint8_t pk[248];
  wxv_pred = 0, wxv_index = 0;
  while (wxv_want) {
    // the microphones: on while the finger holds
    if (wxv_mic && !mic && !wxv_fail) {
      const int r = halo_mic_begin(WXV_RATE);
      if (r > 0) mic = true, wxv_rate = r;
      else wxv_fail = 4, LOG("voice: no microphones\n");
    }
    if (mic) {
      int got;
      while ((got = halo_mic_read(chunk, 256)) > 0)
        for (int i = 0; i < got; i++) wxv_ring[wxv_w++ & (WXV_RING - 1)] = chunk[i];
      if (wxv_w - wxv_r > WXV_RING) wxv_lost += wxv_w - WXV_RING - wxv_r, wxv_r = wxv_w - WXV_RING;  // (the oldest gone)
      if (!wxv_mic) {
        halo_mic_end(), mic = false;
        LOG("voice: let go — %.1f s of voice, %lu samples still to send\n", wxv_w / (float)max(1, (int)wxv_rate),
            (unsigned long)(wxv_w - wxv_r));
      }
    }
    // (7 Dec 2026: the voice right after the report crowded the stack's buffers — the phone's answer, written with a
    // response, got "ble_att_svr_pkt rc=6", iOS waited 30 s for the response and dropped the link)
    if (!wxv_go && wxv_rep_ms && millis() - wxv_rep_ms > 1500) wxv_go = true;
    const bool up = wxb_linked && wxv_sub;
    if (up) {
      wxb_busy_us = esp_timer_get_time();  // (a session going on: wxb_tick's stuck-visit guard counts from here)
      wxv_pending = false;
      if (!wxv_link_ms) {
        wxv_link_ms = max<uint32_t>(1, millis() - wxv_t0);
        ble_gap_conn_desc d;
        if (!ble_gap_conn_find(wxb_conn, &d))
          LOG("voice: the phone at %lu ms — interval %.2f ms, latency %u, timeout %u ms\n", (unsigned long)wxv_link_ms,
              d.conn_itvl * 1.25f, d.conn_latency, d.supervision_timeout * 10);
      }
      if (!told) {  // (the press: the phone opens Soniox now — its ~0.4 s before the voice no longer waited for)
        const uint8_t pp = 'P';
        told = wxv_send(&pp, 1);
      }
    }
    if (up && wxv_go && wxv_commit) {
      if (!began && wxv_rate > 0) {  // (no microphones — no 'S' at 0 Hz: Soniox refuses it; the failure is said instead)
        const uint8_t s[4] = {'S', (uint8_t)wxv_rate, (uint8_t)(wxv_rate >> 8), 1};
        began = wxv_send(s, 4);
      }
      // packets of the link's size
      const int body = constrain((int)wxb_mtu - 3 - 6, 40, (int)sizeof pk - 6), per = body * 2;
      // (one a round, two while more than a second is waiting: ~23–46 KB/s, the voice is 8; three quarters of the
      // stack's buffers kept free — the phone's writes come in through the same pool)
      const int most = wxv_w - wxv_r > (uint32_t)wxv_rate ? 2 : 1;
      for (int k = 0; began && k < most; k++) {
        if (os_msys_num_free() < os_msys_count() * 3 / 4) { wxv_busy_n++; break; }
        // (and internal memory to spare: each packet in flight is ~250 bytes of the controller's. 8 Dec 2026, the 2.06
        // on battery: the link + the microphones left ~6 KB, the voice ran it to 0 — the controller's requests refused,
        // the stack lost ~4 KB for good each time, and from the third question on no voice went at all)
        if (heap_caps_get_free_size(MALLOC_CAP_DMA) < WXV_MIN_FREE || heap_caps_get_largest_free_block(MALLOC_CAP_DMA) < 1024) {
          wxv_busy_n++;
          break;
        }
        const uint32_t have = wxv_w - wxv_r;
        if (!have || (have < (uint32_t)per && mic)) break;  // (a whole packet, unless it is the last)
        const int ns = (int)min<uint32_t>(have, per);
        const int pred0 = wxv_pred, idx0 = wxv_index;
        pk[0] = 'a', pk[1] = (uint8_t)seq, pk[2] = (uint8_t)(seq >> 8);
        pk[3] = (uint8_t)pred0, pk[4] = (uint8_t)(pred0 >> 8), pk[5] = (uint8_t)idx0;
        for (int i = 0; i < ns; i += 2) {
          const uint8_t lo = wxv_nibble(wxv_ring[(wxv_r + i) & (WXV_RING - 1)]);
          const uint8_t hi = i + 1 < ns ? wxv_nibble(wxv_ring[(wxv_r + i + 1) & (WXV_RING - 1)]) : 0;
          pk[6 + i / 2] = lo | hi << 4;
        }
        if (!wxv_send(pk, 6 + (ns + 1) / 2)) {  // (no room in the stack: the coder goes back, the packet again later)
          wxv_pred = pred0, wxv_index = idx0, wxv_busy_n++;
          break;
        }
        wxv_r += ns, seq++;
      }
      if (began && !mic && !wxv_mic && wxv_w == wxv_r && !ended) {
        const uint8_t e[3] = {'E', (uint8_t)seq, (uint8_t)(seq >> 8)};
        if (wxv_send(e, 3)) ended = true, LOG("voice: all sent — %u packets, %lu bytes\n", seq, (unsigned long)wxv_bytes);
      }
    } else if (began && !wxb_linked && !wxv_fail) {
      wxv_fail = 2, LOG("voice: the phone went away\n");
    } else if (!wxv_link_ms && !wxv_fail && millis() - wxv_t0 > WXV_NOPHONE_S * 1000) {
      // (8 Dec 2026: the app swiped away on the iPhone — a visit going on, then the voice's own, each waited its whole
      // window: the Agent "listened" 16 s for nothing. A phone in the background comes in 0.03–1.1 s.)
      wxv_fail = 1, LOG("voice: no phone in %d s\n", WXV_NOPHONE_S);
    } else if (!wxb_busy && !wxv_pending && !wxv_fail && millis() - wxv_t0 > 1500) {  // (the visit is over and nobody came)
      wxv_fail = wxv_link_ms ? 2 : 1, LOG("voice: %s\n", wxv_link_ms ? "the link ended" : "no phone came");
    }
    if (wxv_fail && !wxv_mic) break;
    if (!wxv_mic && wxv_up_ms && millis() - wxv_up_ms > WXV_TAIL_S * 1000) {
      LOG("voice: no answer in %d s — given up\n", WXV_TAIL_S);
      break;
    }
    vTaskDelay(pdMS_TO_TICKS(10));
  }
  if (mic) halo_mic_end();
  if (told && !wxv_answered && wxb_linked) {  // (dropped or left before the answer: the phone closes Soniox)
    const uint8_t c = 'C';
    for (int i = 0; i < 10 && !wxv_send(&c, 1); i++) vTaskDelay(pdMS_TO_TICKS(10));
  }
  const bool dropped = !wxv_commit;
  wxv_want = false, wxv_mic = false, wxv_commit = false;
  if (dropped) {
    LOG("voice: a tap after all — dropped (%lu ms of voice)\n", (unsigned long)(wxv_w * 1000ull / max(1, (int)wxv_rate)));
    wxv_task_on = false;
    return;
  }
  LOG("voice: over (held at %lu ms) — phone at %lu ms, first words %lu, final %lu, answer %lu; %lu packets (%lu bytes, %lu waits), %lu "
      "samples lost%s\n", (unsigned long)wxv_commit_ms, (unsigned long)wxv_link_ms, (unsigned long)wxv_first_word_ms, (unsigned long)wxv_final_ms,
      (unsigned long)wxv_answer_ms, (unsigned long)wxv_sent, (unsigned long)wxv_bytes, (unsigned long)wxv_busy_n,
      (unsigned long)wxv_lost, wxv_fail ? " — failed" : "");
  wxv_task_on = false;
}
// The voice's task stays: parked between holds, woken by a notify. (9 Dec 2026, worn on the hand: a tap that dropped the
// voice → deleting itself with caps hung in IDF's prvTaskDeleteWithCapsTask → the interrupt watchdog, a reboot — the
// same trap as wxble's and audio's tasks, 74512da; the crash line came to the phone, boots_crash.)
static TaskHandle_t wxv_th;
static void wxv_task(void *) {
  for (;;) {
    wxv_run();
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
  }
}

// ---------- talk.h's side ----------
// The press (0.12 s): the microphones on, the phone told — nothing goes to Soniox till the hold (wxv_start)
static bool wxv_arm() {
  if (wxv_task_on) {  // (the last one still ending — a new hold over its answer: it goes)
    wxv_stop();
    for (int i = 0; i < 12 && wxv_task_on; i++) vTaskDelay(pdMS_TO_TICKS(5));
    if (wxv_task_on) return LOG("voice: the last one still ending\n"), false;
  }
  if (!wxv_ring) wxv_ring = (int16_t *)heap_caps_malloc(WXV_RING * 2, MALLOC_CAP_SPIRAM);
  if (!wxv_tx) wxv_tx = (WxvText *)heap_caps_calloc(1, sizeof(WxvText), MALLOC_CAP_SPIRAM);
  if (!wxv_in) wxv_in = (uint8_t *)heap_caps_malloc(WXV_Q_MAX + WXV_A_MAX + 8, MALLOC_CAP_SPIRAM);
  if (!wxv_ring || !wxv_tx || !wxv_in) return LOG("voice: no PSRAM\n"), false;
  portENTER_CRITICAL(&wxv_mux);
  const uint16_t qs = wxv_tx->qseq + 1, as = wxv_tx->aseq + 1;
  memset(wxv_tx, 0, sizeof *wxv_tx);
  wxv_tx->qseq = qs, wxv_tx->aseq = as;
  portEXIT_CRITICAL(&wxv_mux);
  wxv_w = wxv_r = 0, wxv_fail = 0, wxv_t0 = millis(), wxv_up_ms = 0, wxv_in_n = 0;
  wxv_rate = 0;
  wxv_sent = wxv_bytes = wxv_busy_n = wxv_link_ms = wxv_first_word_ms = wxv_final_ms = wxv_answer_ms = wxv_lost = 0;
  wxv_commit_ms = 0, wxv_answered = false, wxv_commit = false;
  wxv_mic = true, wxv_want = true;  // (wxv_go: the visit's — a standing link has had its answer already)
  // (a visit going on: a voice one with its link up — ours at once; else ours right after it — wxv_tick)
  if (wxb_busy) wxv_pending = true;
  else if (wxb_pst == WXB_UNPAIRED) wxv_fail = 1;  // (no phone of its own: Pair first)
  else {
    wxb_start("voice", WXV_WINDOW_S, true);
    if (!wxb_busy) wxv_fail = 3;  // (no room for Bluetooth now)
  }
  // (its stack in PSRAM: the visit's Bluetooth and the microphones' bus leave the internal memory ~15 KB)
  wxv_task_on = true;  // (before the task runs: the press's own checks see it at once)
  if (wxv_th) xTaskNotifyGive(wxv_th);
  else if (xTaskCreatePinnedToCoreWithCaps(wxv_task, "voice", 4096, nullptr, 3, &wxv_th, 0, MALLOC_CAP_SPIRAM) != pdPASS) {
    wxv_th = nullptr, wxv_task_on = false;
    wxv_want = wxv_mic = false, wxv_pending = false;
    return LOG("voice: no task\n"), false;
  }
  LOG("voice: DMA memory %u bytes free (largest %u), RTC %u (largest %u), the visit's stack %s\n",
      (unsigned)heap_caps_get_free_size(MALLOC_CAP_DMA), (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_DMA),
      (unsigned)heap_caps_get_free_size(MALLOC_CAP_RTCRAM), (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_RTCRAM),
      wxb_task_caps ? "in RTC" : "internal");
  LOG("voice: armed%s\n", wxb_busy && wxb_linked && wxb_mode == WXB_VOICE ? " — the phone is here" : wxv_pending ? " (after the visit going on)" : wxv_fail == 3 ? " — no room for Bluetooth" : wxv_fail ? " — no phone paired" : "");
  return true;
}
// The hold (0.45 s): the voice goes to the phone (armed by the press — or now, for the command talk hold)
static bool wxv_start() {
  if (!(wxv_task_on && wxv_want && wxv_mic && !wxv_commit) && !wxv_arm()) return false;
  wxv_commit_ms = max<uint32_t>(1, millis() - wxv_t0), wxv_commit = true;
  LOG("voice: listening — held %lu ms after the press%s\n", (unsigned long)wxv_commit_ms, wxv_link_ms ? ", the phone here" : "");
  return true;
}
static void wxv_disarm() {  // the press was a tap or a swipe: the microphones off, the phone told 'C' (the task)
  if (!wxv_commit) wxv_mic = false, wxv_want = false, wxv_pending = false;
}
// The standing link (B): the Agent on the screen (talk.h, every frame it takes the finger) and the watch awake
// (wxble.h wxb_awake, every frame of PW_ACTIVE) — both within 1.5 s
static void wxv_agent() { wxv_agent_ms = millis(); }
static void wxv_awake() { wxv_active_ms = millis(); }
static bool wxv_standby() {
  const uint32_t now = millis();
  return wxv_agent_ms && wxv_active_ms && now - wxv_agent_ms < 1500 && now - wxv_active_ms < 1500;
}
static void wxv_letgo() {
  if (!wxv_mic) return;
  wxv_mic = false, wxv_up_ms = millis();
}
static void wxv_stop() {  // the Agent left (a tap, Always On): no more of it
  wxv_mic = false, wxv_want = false, wxv_pending = false;
}
static int wxv_failed() { return wxv_fail; }
static bool wxv_linked() { return wxv_link_ms != 0; }
// The words heard and the answer, when they changed (the sequence numbers): copied out under the lock
static bool wxv_read(uint16_t &qseq, char *q, int &qn, bool &qdone, uint16_t &aseq, char *a, int &an, bool &adone) {
  if (!wxv_tx) return false;
  bool changed = false;
  portENTER_CRITICAL(&wxv_mux);
  const WxvText &T = *wxv_tx;
  if (T.qseq != qseq) qseq = T.qseq, memcpy(q, T.q, T.qn + 1), qn = T.qn, qdone = T.qdone, changed = true;
  if (T.aseq != aseq) {
    aseq = T.aseq, adone = T.adone, changed = true;
    if (T.err[0]) {
      const int k = strlen(T.err);
      memcpy(a, T.err, k + 1), an = k;
    } else memcpy(a, T.a, T.an + 1), an = T.an;
  }
  portEXIT_CRITICAL(&wxv_mux);
  return changed;
}
static void wxv_tick() {  // wxb_tick: a voice that waited for a visit to end; the standing link
  if (wxb_busy) return;
  if (wxv_pending) {
    wxv_pending = false;
    if (!wxv_want) return;
    if (wxb_pst == WXB_UNPAIRED) return (void)(wxv_fail = 1);
    wxb_start("voice", WXV_WINDOW_S, true);
    if (!wxb_busy) wxv_fail = 3, LOG("voice: no room for Bluetooth\n");
    return;
  }
  // (the Agent on the screen: a link kept ready — again 3 s after one ended, 60 s after nobody came)
  if (wxv_standby() && wxb_ready && !wxb_boot_at && wxb_pst != WXB_UNPAIRED && !wxb_pair_want &&
      (int32_t)(millis() - wxv_sb_next) >= 0) {
    // (nobody came: 1, 2, then 5 minutes apart — the review of 9 Dec 2026; a hold on the Agent still calls at once)
    wxv_sb_next = millis() + (wxb_fails < 1 ? 60000 : wxb_fails < 3 ? 120000 : 300000);
    wxb_start("standby", WXV_WINDOW_S, true);
  }
}
static void wxv_visit_over(bool linked) {  // wxb_task: a voice visit ended
  wxv_sb_next = millis() + (linked ? 3000 : 60000);
}
static void wxv_command(const char *) {
  LOG("voice: %s%s — held at %lu ms, phone at %lu ms, first words %lu, final %lu, answer %lu; %lu packets (%lu bytes, %lu waits), %lu "
      "samples lost, fail %d; internal %u KB free (largest %u)\n", wxv_want ? "on" : "idle", wxv_standby() ? " (the Agent on the screen: the link stands)" : "",
      (unsigned long)wxv_commit_ms, (unsigned long)wxv_link_ms,
      (unsigned long)wxv_first_word_ms, (unsigned long)wxv_final_ms, (unsigned long)wxv_answer_ms,
      (unsigned long)wxv_sent, (unsigned long)wxv_bytes, (unsigned long)wxv_busy_n, (unsigned long)wxv_lost, wxv_fail,
      (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
      (unsigned)(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) / 1024));
}
