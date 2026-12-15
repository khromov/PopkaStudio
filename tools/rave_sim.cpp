// rave_sim.cpp — PharmacyRave on a computer: the board's own show (firmware/PharmacyRave: rave.h, rave_audio.h,
// scenes.h, rave_show.h) fed with a WAV file through the same analysis, frame by frame at 60 fps; chosen frames are
// written as the panel would show them (466 × 466, the LEDs' dots exactly as the board draws them).
// Use tools/rave_sim.py (it builds this, runs it and lays the frames out on a contact sheet).
//
//   rave_sim WAV OUTDIR [--scene NAME] [--from S] [--to S] [--count N] [--gain-db DB] [--fps F]
//
// --scene: that scene alone, held (no switching); without it — the whole show. Writes OUTDIR/f_NNNNN.rgb (raw RGB) and
// OUTDIR/index.txt (a line a frame written: file, time, scene, background, E, bass, kick, beat, drop, bpm).
#include "rave.h"
#include "rave_audio.h"
#include "scenes.h"
#include "rave_show.h"

#include <string>
#include <vector>

static std::vector<float> read_wav(const char *path, int &sr) {
  FILE *f = fopen(path, "rb");
  if (!f) fprintf(stderr, "can't open %s\n", path), exit(1);
  std::vector<uint8_t> d;
  uint8_t b[65536];
  size_t n;
  while ((n = fread(b, 1, sizeof b, f)) > 0) d.insert(d.end(), b, b + n);
  fclose(f);
  auto u32 = [&](size_t o) { return d[o] | d[o + 1] << 8 | d[o + 2] << 16 | (uint32_t)d[o + 3] << 24; };
  auto u16 = [&](size_t o) { return d[o] | d[o + 1] << 8; };
  if (d.size() < 12 || memcmp(&d[0], "RIFF", 4) || memcmp(&d[8], "WAVE", 4)) fprintf(stderr, "not a WAV\n"), exit(1);
  int ch = 1, bits = 16;
  std::vector<float> out;
  for (size_t o = 12; o + 8 <= d.size();) {
    const uint32_t len = u32(o + 4);
    if (!memcmp(&d[o], "fmt ", 4)) ch = u16(o + 10), sr = u32(o + 12), bits = u16(o + 22);
    if (!memcmp(&d[o], "data", 4)) {
      if (bits != 16) fprintf(stderr, "16-bit PCM only\n"), exit(1);
      const size_t frames = rmin(len, d.size() - o - 8) / (2 * ch);
      for (size_t i = 0; i < frames; i++) {
        float s = 0;
        for (int c = 0; c < ch; c++) s += (int16_t)u16(o + 8 + (i * ch + c) * 2);
        out.push_back(s / ch);
      }
    }
    o += 8 + len + (len & 1);
  }
  return out;
}

static const uint8_t SPR[5][5] = {{0, 1, 2, 1, 0}, {1, 3, 3, 3, 1}, {2, 3, 3, 3, 2}, {1, 3, 3, 3, 1}, {0, 1, 2, 1, 0}};
static void panel(uint8_t *img) {  // as the board's compose_rows + draw
  memset(img, 0, 466 * 466 * 3);
  const int gh = (int)ghue & 255, fl = (int)(flash * 256);
  for (int j = 0; j < LG; j++)
    for (int i = row_i0[j]; i <= row_i1[j]; i++) {
      const int k = j * LG + i, v = val[k];
      int c[3][3];
      if (v < 8) {
        for (int q = 0; q < 3; q++) c[0][q] = 0, c[1][q] = 0x0A, c[2][q] = 0x16;
      } else {
        int r, g, b;
        rave_rgb(v, hue[k], gh, fl, r, g, b);
        const int lv[3] = {60, 150, 256};
        for (int l = 0; l < 3; l++) c[l][0] = r * lv[l] >> 8, c[l][1] = g * lv[l] >> 8, c[l][2] = b * lv[l] >> 8;
      }
      for (int sy = 0; sy < 5; sy++)
        for (int sx = 0; sx < 5; sx++) {
          const int l = SPR[sy][sx];
          if (!l) continue;
          uint8_t *p = img + ((2 + j * 7 + 1 + sy) * 466 + (2 + i * 7 + 1 + sx)) * 3;
          p[0] = c[l - 1][0] & 0xF8, p[1] = c[l - 1][1] & 0xFC, p[2] = c[l - 1][2] & 0xF8;  // (RGB565, as the panel)
        }
    }
}

int main(int argc, char **argv) {
  if (argc < 3) return fprintf(stderr, "rave_sim WAV OUTDIR [--scene NAME] [--from S] [--to S] [--count N] [--gain-db DB]\n"), 1;
  const char *wav = argv[1];
  std::string out = argv[2];
  const char *scene = nullptr;
  float from = 0, to = -1, gain_db = -30, fps = 60;
  int count = 12;
  for (int a = 3; a + 1 < argc; a += 2) {
    const std::string k = argv[a];
    if (k == "--scene") scene = argv[a + 1];
    else if (k == "--from") from = atof(argv[a + 1]);
    else if (k == "--to") to = atof(argv[a + 1]);
    else if (k == "--count") count = atoi(argv[a + 1]);
    else if (k == "--gain-db") gain_db = atof(argv[a + 1]);
    else if (k == "--fps") fps = atof(argv[a + 1]);
  }
  int sr = 22050;
  const std::vector<float> src = read_wav(wav, sr);
  // To 22 050 Hz (linear), at the level a microphone across the room would hear it
  const float g = powf(10, gain_db / 20), step = (float)sr / 22050;
  std::vector<int16_t> s((size_t)(src.size() / step));
  for (size_t i = 0; i < s.size(); i++) {
    const float x = i * step;
    const size_t a = (size_t)x;
    const float fr = x - a, y = (a + 1 < src.size() ? src[a] + (src[a + 1] - src[a]) * fr : src[a]) * g;
    s[i] = (int16_t)rmax(-32768, rmin(32767, y));
  }
  const float len = s.size() / 22050.0f;
  if (to < 0 || to > len) to = len;
  rave_init();
  audio_init(22050);
  if (scene) {
    const int id = show_find(scene);
    if (id < 0) {
      fprintf(stderr, "no scene \"%s\"; there are:", scene);
      for (int i = 0; i < SCENE_N; i++) fprintf(stderr, " %s", SCENES[i].name);
      return fprintf(stderr, "\n"), 1;
    }
    show_scene = id, show_auto = false;
  }
  const float dt = 1 / fps;
  const int nframes = (int)(len * fps);
  std::vector<int> want;
  for (int c = 0; c < count; c++) want.push_back((int)((from + (to - from) * (count > 1 ? c / (count - 1.0f) : 0)) * fps));
  FILE *idx = fopen((out + "/index.txt").c_str(), "w");
  if (!idx) return fprintf(stderr, "can't write to %s\n", out.c_str()), 1;
  std::vector<uint8_t> img(466 * 466 * 3);
  size_t pos = 0;
  int beats = 0, drops = 0;
  std::vector<float> drop_t;
  for (int f = 0; f < nframes; f++) {
    const size_t end = (size_t)((f + 1) * dt * 22050);
    while (pos < end && pos < s.size()) {
      const int n = (int)rmin(256, rmin(end, s.size()) - pos);
      audio_push(&s[pos], n, (uint32_t)(pos * 1000.0 / 22050));
      pos += n;
    }
    audio_frame(dt, (uint32_t)(f * dt * 1000));
    beats += A.beat, drops += A.drop;
    if (A.drop) drop_t.push_back(f * dt);
    show_step(dt);
    show_render(0, LG - 1);
    bool hit = false;
    for (int w : want) hit |= w == f;
    if (!hit) continue;
    panel(img.data());
    char name[64];
    snprintf(name, sizeof name, "f_%05d.rgb", f);
    FILE *o = fopen((out + "/" + name).c_str(), "wb");
    fwrite(img.data(), 1, img.size(), o);
    fclose(o);
    fprintf(idx, "%s %.2f %s %s E=%.2f bass=%.2f K=%.2f%s%s bpm=%.0f\n", name, f * dt, SCENES[show_to >= 0 ? show_to : show_scene].name,
            BG_NAMES[BG.mode], A.E, A.BASS, A.K, A.beat ? " BEAT" : "", A.drop ? " DROP" : "", A.bpm);
  }
  fclose(idx);
  printf("%d frames, %.1f s, %d beats, %d drops", nframes, len, beats, drops);
  for (size_t i = 0; i < drop_t.size(); i++) printf("%s%.2f", i ? ", " : " at ", drop_t[i]);
  printf("\n");
  return 0;
}
