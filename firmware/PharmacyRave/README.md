# PharmacyRave (and MicEQ)

Music visualizers for the round **Waveshare ESP32-S3-Touch-AMOLED-1.43C** that listen through its microphones —
standalone sketches on `lib/Halo` (its display, touch and ES7210 drivers), apart from the studio's own firmware.

**PharmacyRave** — a "European pharmacy sign" rave: the whole round screen is an LED dot-matrix (66 × 66 dots, 7 px
apart; the dark ones show as a faint grid, as on a real panel), the colors cycle with the music. Three scenes change by
themselves — every 16 beats, on a drop, or after 30 s — dissolving one into the next; a tap or BOOT skips:

- **Cross** — a stepped 3D pharmacy cross spinning over a tunnel of nested crosses that rushes outward on each beat,
  or (every other time) a grid of little crosses rippling out
- **Caduceus** — the winged caduceus spinning, rings sent out by each beat, sparkles from the treble
- **ECG** — a heart monitor's sweep whose QRS spike fires on each kick, fading like phosphor, with the BPM

The two 3D models are keyframes (`models.h`, generated): signed distance fields ray-marched offline by
`tools/rave_models.py` — 48 frames of the cross over its half-turn, 72 of the caduceus over a turn, a brightness and a
part's tone per LED. On the board the music plays them: the spin's speed follows the loudness and jumps on each beat,
the size pulses with the kick, neighbouring frames are blended.

The sound: a 1024-point FFT every 256 samples (22 050 Hz) → 32 bands, 60 Hz–10 kHz, with automatic gain; the beats —
the lowest bands' spectral flux over an adaptive threshold (330 ms apart at least); the tempo — the peak of a fading
histogram of the intervals between recent beats, each folded into 80–160 BPM; a drop — the short loudness jumping well
over the long one. 53–56 fps on the board.

**MicEQ** — a radial spectrum: 64 bars (32 bands mirrored, the bass at the bottom), a falling peak dot on each, a ring in
the middle breathing with the bass, three color themes (tap or BOOT); 60 fps.

## Build and flash

arduino-cli with the ESP32 core 3.3.11 (as `install.sh` sets up):

    tools/rave_build.sh PharmacyRave          # or MicEQ; a second argument — the port

The studio's **Load** puts PopkaStudio's own firmware back.

Changed a model? `.venv/bin/python tools/rave_models.py --sheet build/rave` writes `models.h` here and contact sheets
(what the LEDs would show) to `build/rave`.

## Trying it

- `tools/halo_serial.py PORT --cmd "scene 2" --cmd dbg --shot shot.png` — serial commands (`scene 0|1|2`, `dbg`,
  `beats`, `perf`; MicEQ: `eq`, `theme N`, `perf`) and a screenshot. Under the visualizer's load the sketch's `loop()`
  gets little time: a command may run seconds late, a log line may be lost.
- `tools/rave_beats.py FILE.wav` runs the beat and tempo detection on a file, as the board does —
  `--make-test build/beat120.wav` writes a 120 BPM test (it finds 16 beats, 120–121 BPM). A room's noise, and laptop
  speakers without bass, make tuning it by ear at the board unreliable.

Tried on one 1.43C: all three scenes and the EQ on screen, the frame rates above, beats from music in the room.
