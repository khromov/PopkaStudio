// music.h — the player's music (HaloWatch's, one to one): tracks packed by tools/halo_music.py (assets/music.conf)
// into the "ffat" data partition — raw, no file system — and decoded on the fly while they play. PopkaStudio's
// firmware reads the same partition: the music written there for HaloWatch plays here too (Load leaves it alone).
// The editor's page has neither the partition nor sound: HaloWatch's four tracks by name, for the player's look.
//
// The image: a 4 KB header ("HWM1", the track count, the sample rate, the block size, samples per block; per track —
// where it is, how long, the title and the artist), then the tracks, each from a 64 KB boundary. A track is IMA ADPCM,
// mono, 22 050 Hz, Microsoft layout: 256-byte blocks — 4 bytes of header (the first sample and the step index), then
// 504 samples, 4 bits each, low nibble first. 11 KB a second; decoding is a few operations a sample.
//
// Halo's audio task (core 0) pulls samples through mu_fill; the player (the frame task) only says what to play —
// through volatile fields (mu_cmd — start that track from its beginning, mu_play), and gets back where it is (mu_pos)
// and that a track ran out (mu_ended). A track is mapped into memory when it starts (esp_partition_mmap: reading goes
// through the flash cache, it does not stop the other core as a flash read call would).
#ifndef __EMSCRIPTEN__
#include <esp_partition.h>
#endif

#if defined(HALO_SD_CS) && !defined(__EMSCRIPTEN__)
#define MU_MAX 48  // a board with a microSD card: its tracks too (music_sd.h); the list in PSRAM
#else
#define MU_MAX 8
#endif
struct MuTrack {
  uint32_t off, bytes, samples;
  char title[57], artist[57];
};
#if defined(HALO_SD_CS) && !defined(__EMSCRIPTEN__)
static MuTrack *mu_tracks;  // MU_MAX (PSRAM, music_begin)
#else
static MuTrack mu_tracks[MU_MAX];
#endif
static int mu_n, mu_rate = 22050, mu_block = 256, mu_spb = 505;
#ifndef __EMSCRIPTEN__
static const esp_partition_t *mu_part;
static esp_partition_mmap_handle_t mu_map;
static const uint8_t *mu_all;       // all the tracks mapped at the start, if the cache reaches them (music_begin)
#endif
static volatile int mu_cmd = -1;    // start this track (from its beginning)
static volatile bool mu_play;       // playing; false — silence, the position stays
static volatile uint32_t mu_pos;    // samples played of the current track
static volatile bool mu_ended;      // the current track ran out
static volatile int mu_cur = -1;    // the track mapped now
#ifndef HALO_ROUND
static volatile int32_t mu_seek = -1;  // go to this sample of the current track (the time line on a rectangle)
#endif
static const uint8_t *mu_data;
static int16_t mu_buf[512];         // the decoded block
static int mu_have, mu_at;          // samples in it and how far it has been played
static uint32_t mu_next_block;
static volatile bool mu_audio_started;

#ifdef __EMSCRIPTEN__
static void music_begin() {
  static const char *const T[4][2] = {{"Gymnopédie No. 1", "Erik Satie"}, {"Goldberg Variations: Aria", "J. S. Bach"},
                                      {"Pathétique: Adagio cantabile", "Ludwig van Beethoven"},
                                      {"Nocturne Op. 15 No. 1", "Frédéric Chopin"}};
  static const int LEN[4] = {190, 270, 300, 290};  // s
  mu_n = 4;
  for (int i = 0; i < 4; i++)
    strlcpy(mu_tracks[i].title, T[i][0], 57), strlcpy(mu_tracks[i].artist, T[i][1], 57),
        mu_tracks[i].samples = LEN[i] * mu_rate;
}
static void music_start_audio() {}
#else
#ifdef HALO_SD_CS
#include "music_sd.h"  // the tracks of a microSD card
#endif
static void music_begin() {
#ifdef HALO_SD_CS
  mu_tracks = (MuTrack *)heap_caps_calloc(MU_MAX, sizeof(MuTrack), MALLOC_CAP_SPIRAM);
  if (!mu_tracks) return;
  // music — the flash's tracks (studio.py: a Load writes the free tracks once when there are none); the card's — sd
  halo_command("music", [](const char *) { LOG("music: %d tracks%s\n", mu_flash_n, mu_sd ? " (the player plays the microSD's: sd)" : ""); });
  struct Then {  // the card is looked at after the flash's tracks are read, whichever way music_begin returns
    ~Then() { mu_flash_n = mu_n, ms_begin(); }
  } then;
#else
  // music — how many tracks the board has (studio.py: a Load writes the free tracks once when there are none)
  halo_command("music", [](const char *) { LOG("music: %d tracks\n", mu_n); });
#endif
#ifdef HALO_ROUND
  mu_part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_FAT, "ffat");
#else
  mu_part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_SPIFFS, "spiffs");  // (the 7″'s table)
  if (!mu_part)  // (an S3 board's table — the 4″ square's app3M_fat9M_16MB: "ffat", as the round board's; read in blocks too)
    mu_part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_FAT, "ffat");
#endif
  const size_t HEAD = 16 + MU_MAX * 128;  // read once at start: a temporary in PSRAM, not static internal RAM
  uint8_t *head = (uint8_t *)heap_caps_malloc(HEAD, MALLOC_CAP_SPIRAM);
  if (!head) return;
  if (!mu_part || esp_partition_read(mu_part, 0, head, HEAD) != ESP_OK || memcmp(head, "HWM1", 4)) return free(head);
  mu_n = min((int)(head[6] | head[7] << 8), MU_MAX);
  memcpy(&mu_rate, head + 8, 4);
  mu_block = head[12] | head[13] << 8, mu_spb = head[14] | head[15] << 8;
  if (mu_spb > 512) mu_n = 0;
  for (int i = 0; i < mu_n; i++) {
    const uint8_t *t = head + 16 + i * 128;
    memcpy(&mu_tracks[i].off, t, 4), memcpy(&mu_tracks[i].bytes, t + 4, 4), memcpy(&mu_tracks[i].samples, t + 8, 4);
    memcpy(mu_tracks[i].title, t + 12, 56), memcpy(mu_tracks[i].artist, t + 68, 56);
    mu_tracks[i].title[56] = mu_tracks[i].artist[56] = 0;
  }
  free(head);
  // All of them mapped once, here: the audio task then never calls the flash — on the 2.06 its stack is in PSRAM, and a
  // flash call from there restarts the watch (24 Dec 2026). Past 16 MB the cache doesn't reach (the 7″): as before
  uint32_t end = 0;
  for (int i = 0; i < mu_n; i++) end = max(end, mu_tracks[i].off + mu_tracks[i].bytes);
  const void *p = nullptr;
  if (end && mu_part->address + end <= 0x1000000 && esp_partition_mmap(mu_part, 0, end, ESP_PARTITION_MMAP_DATA, &p, &mu_map) == ESP_OK)
    mu_all = (const uint8_t *)p;
}

static const int16_t IMA_STEP[89] = {
    7,     8,     9,     10,    11,    12,    13,    14,    16,    17,    19,    21,    23,    25,    28,    31,
    34,    37,    41,    45,    50,    55,    60,    66,    73,    80,    88,    97,    107,   118,   130,   143,
    157,   173,   190,   209,   230,   253,   279,   307,   337,   371,   408,   449,   494,   544,   598,   658,
    724,   796,   876,   963,   1060,  1166,  1282,  1411,  1552,  1707,  1878,  2066,  2272,  2499,  2749,  3024,
    3327,  3660,  4026,  4428,  4871,  5358,  5894,  6484,  7132,  7845,  8630,  9493,  10442, 11487, 12635, 13899,
    15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767};
static const int8_t IMA_INDEX[16] = {-1, -1, -1, -1, 2, 4, 6, 8, -1, -1, -1, -1, 2, 4, 6, 8};

static void mu_decode(const uint8_t *b) {
  int pred = (int16_t)(b[0] | b[1] << 8), idx = min((int)b[2], 88);
  mu_buf[0] = pred;
  const int nb = (mu_spb - 1) / 2;
  for (int i = 0; i < nb; i++) {
    const uint8_t byte = b[4 + i];
    for (int k = 0; k < 2; k++) {
      const int nib = k ? byte >> 4 : byte & 15, step = IMA_STEP[idx];
      int diff = step >> 3;
      if (nib & 1) diff += step >> 2;
      if (nib & 2) diff += step >> 1;
      if (nib & 4) diff += step;
      pred = constrain(nib & 8 ? pred - diff : pred + diff, -32768, 32767);
      idx = constrain(idx + IMA_INDEX[nib], 0, 88);
      mu_buf[1 + 2 * i + k] = pred;
    }
  }
}

#ifdef HALO_ROUND
static bool mu_open(int t) {  // map the track into memory
  if (mu_all) return mu_data = mu_all + mu_tracks[t].off, true;
  if (mu_data) esp_partition_munmap(mu_map), mu_data = nullptr;
  const void *p = nullptr;
  if (esp_partition_mmap(mu_part, mu_tracks[t].off, mu_tracks[t].bytes, ESP_PARTITION_MMAP_DATA, &p, &mu_map) != ESP_OK)
    return false;
  mu_data = (const uint8_t *)p;
  return true;
}
#else
// A music partition above 16 MB of flash (the 7″'s), where the cache can't reach (24-bit mapping): a track is
// read in pieces of 16 blocks (0.37 s of sound) instead of being mapped. mu_data is the piece; a track's blocks stay in it
// until the next piece is needed.
#define MU_PIECE 16
static uint32_t mu_piece_at = UINT32_MAX;

static bool mu_open(int t) {
  if (mu_all) return mu_data = mu_all + mu_tracks[t].off, true;
  if (!mu_data) mu_data = (const uint8_t *)heap_caps_malloc(MU_PIECE * mu_block, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  mu_piece_at = UINT32_MAX;
  return mu_data != nullptr;
}

static const uint8_t *mu_block_at(const MuTrack &t, uint32_t b) {
  if (mu_all) return mu_data + b * mu_block;
  const uint32_t first = b - b % MU_PIECE;
  if (first != mu_piece_at) {
    if (esp_partition_read(mu_part, t.off + first * mu_block, (void *)mu_data, MU_PIECE * mu_block) != ESP_OK) return nullptr;
    mu_piece_at = first;
  }
  return mu_data + (b - first) * mu_block;
}
#endif

// The audio task: n samples of the current track (fewer — it ran out, or nothing is playing)
static int mu_fill(int16_t *out, int n) {
#ifdef HALO_SD_CS
  if (mu_sd) return ms_fill(out, n);
#endif
  const int cmd = mu_cmd;
  if (cmd >= 0 && cmd < mu_n) {
    mu_cmd = -1;
    mu_cur = mu_open(cmd) ? cmd : -1;
    mu_pos = 0, mu_have = mu_at = 0, mu_next_block = 0, mu_ended = false;
  }
#ifndef HALO_ROUND
  const int32_t seek = mu_seek;
  if (seek >= 0 && mu_data) {
    mu_seek = -1;
    mu_next_block = seek / mu_spb, mu_pos = mu_next_block * mu_spb, mu_have = mu_at = 0, mu_ended = false;
  }
#endif
  if (!mu_play || !mu_data || mu_ended) return 0;
  const MuTrack &t = mu_tracks[mu_cur];
  int k = 0;
  while (k < n) {
    if (mu_at >= mu_have) {
      if ((mu_next_block + 1) * mu_block > t.bytes) {
        mu_ended = true;
        break;
      }
#ifdef HALO_ROUND
      mu_decode(mu_data + mu_next_block++ * mu_block);
#else
      const uint8_t *blk = mu_block_at(t, mu_next_block++);
      if (!blk) {
        mu_ended = true;
        break;
      }
      mu_decode(blk);
#endif
      mu_have = mu_spb, mu_at = 0;
    }
    const int m = min(n - k, mu_have - mu_at);
    memcpy(out + k, mu_buf + mu_at, m * 2);
    k += m, mu_at += m;
  }
  mu_pos += k;
  return k;
}

static void music_start_audio() {  // the first play: the speaker (sound.h — shared with the Recorder)
  if (mu_audio_started) return;
  mu_audio_started = true;
  snd_music = mu_fill;
  snd_begin(mu_rate);
}
#endif
