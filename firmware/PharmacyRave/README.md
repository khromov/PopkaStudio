# PharmacyRave (and MicEQ)

Music visualizers for the round **Waveshare ESP32-S3-Touch-AMOLED-1.43C** that listen through its microphones —
standalone sketches on `lib/Halo` (its display, touch and ES7210 drivers), apart from the studio's own firmware.

**PharmacyRave** — a European pharmacy sign at a rave: the whole round screen is an LED dot-matrix (66 × 66 dots, 7 px
apart; the dark ones show as a faint grid, as on a real panel), the colors cycle with the music. Eleven scenes; the
show moves on every 16 beats (or 30 s), dissolving one into the next; a tap or BOOT skips. A drop plays out in the scene
that is on — its build-up (a countdown, a defibrillator charging, pills gathering) pays off there.

| Scene | What |
|---|---|
| cross | a stepped 3D pharmacy cross spinning (keyframes) |
| dna | a DNA helix whose base-pair rungs are a live EQ; a drop unzips it |
| ecg | a heart monitor's sweep, the QRS on each kick, the BPM |
| pills | two-tone capsules tumbling; kicks crack them open and spill granules |
| caduceus | the winged caduceus spinning (keyframes) |
| marquee | pharmacy-sign messages and big readouts (BPM, a fever thermometer), a countdown into the drop |
| heart | a 3D heart pumping on each kick, pulses racing out along the arteries |
| kaleido | the cross in an 8-fold kaleidoscope over a feedback tunnel of nested crosses |
| vitals | a bedside monitor: flatline in the breakdown, the defib charges, "CLEAR!" on the drop |
| molecules | serotonin and dopamine in ball-and-stick, atoms pulsing with their bands |
| xray | a scanner bar reveals a skeleton dancing to the beat, electrocuted on the drop |

Under every scene: a shared heavy background (tunnel, grid of plus signs, rays, beat rings, checker, plasma, radial
spectrum — switching every 8 beats, flooding on strong kicks, strobing on drops) and a distortion of the main picture
(the bass sways it, beats tear it into slices, the kick bulges it and splits off ghosts, drops twist it).

The sound: a 1024-point FFT every 256 samples (22 050 Hz) → 32 bands, 60 Hz–10 kHz, with automatic gain; beats from the
lowest bands' spectral flux; the tempo from a histogram of folded intervals between beats; a drop when the beat comes
back strong after a breakdown, or the loudness jumps. The 3D models are signed distance fields ray-marched offline into
keyframes (`tools/rave_models.py`, `tools/rave_model_<name>.py` → `models*.h`); the music plays them. 51–57 fps on the
board with music (both cores render half the LEDs each; the analysis runs in its own task).

**MicEQ** — a radial spectrum: 64 bars (32 bands mirrored, the bass at the bottom), falling peak dots, a ring breathing
with the bass, three color themes (tap or BOOT); 60 fps.

## Build and flash

arduino-cli with the ESP32 core 3.3.11 (as `install.sh` sets up):

    tools/rave_build.sh PharmacyRave          # or MicEQ; a second argument — the port

The studio's **Load** puts PopkaStudio's own firmware back. Serial commands (115200): `scene NAME`, `auto` (hold /
resume switching), `bg N`, `dbg`, `beats`, `perf`, `bench` (each building block's cycles per LED), and Halo's `shot`.
`tools/halo_serial.py PORT --cmd dbg --shot shot.png` sends them and saves a screenshot. Under the show's load the
sketch's `loop()` gets little time: a command may run seconds late.

## Without the board

`.venv/bin/python tools/rave_sim.py --scene dna --sheet build/rave/dna.png` builds the show's own code for this
computer, runs it on a test track (or `--wav` any WAV) through the board's analysis and lays the panel's frames out on
a contact sheet. `tools/rave_beats.py FILE.wav` runs the beat and tempo detection alone. A room's noise and laptop
speakers without bass make tuning it by ear at the board unreliable — tune on files.

## A new scene

`SCENES.md`: the contract (enter / step / render by rows), what the music gives (`A`), the shared background and
distortion, keyframes, the budgets and the simulator. Measured on the board (cycles per LED): `bg_at` 110–140,
`warp_uv` 50–65, `kf_at` ~90, `motif_at` ~200, the show's compose 60–110; the cross's whole render ~450.

Tried on one 1.43C.
