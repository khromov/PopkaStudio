"""rave_beats.py — firmware/PharmacyRave's beat and tempo detection (analyze + onset), run on a WAV file: the way to
tune it without a room's noise in the microphones (and laptop speakers have no bass).

  .venv/bin/python tools/rave_beats.py FILE.wav [--frame-ms 17] [--flux-bands 6] [--refractory 0.33]
  .venv/bin/python tools/rave_beats.py --make-test build/beat120.wav   (a kick at 120 BPM, off-beat noise, a chord: 8 s)

Prints the detected beats and the tempo the ECG would show (the test: 16 beats, 120–121). Analysis as on the board: 22 050 Hz, 1024-point Hann FFT
every 256 samples (at most 2 per frame of --frame-ms, the rest skipped), 32 log bands 60 Hz–10 kHz, automatic gain.
"""
import argparse
import wave

import numpy as np

NB, N, HOP, RATE = 32, 1024, 256, 22050
F_LO, F_HI, RANGE, TOP_MIN, REF_DB = 60.0, 10000.0, 38.0, -50.0, 140.23
IOI_N = 48


def bands():
    df = RATE / N
    out = []
    for b in range(NB):
        flo, fhi = F_LO * (F_HI / F_LO) ** (b / NB), F_LO * (F_HI / F_LO) ** ((b + 1) / NB)
        lo, hi = flo / df, fhi / df
        k0, k1 = int(np.floor(lo + 0.5)), int(np.floor(hi + 0.5))
        w = np.zeros(N // 2 + 1)
        if k0 == k1:
            w[k0] = hi - lo
        else:
            w[k0], w[k1] = (k0 + 0.5) - lo, hi - (k1 - 0.5)
            w[k0 + 1:k1] = 1
        fc = np.sqrt(flo * fhi)
        out.append((w, 3.0 * np.log2(fc / 1000) if fc > 1000 else 0.0))
    return out


def make_test(path, sr=48000, secs=8):
    """A kick every 0.5 s (a falling sine), a noise burst on each off-beat, a C major chord under it."""
    t = np.arange(sr * secs) / sr
    beat, off = t % 0.5, (t + 0.25) % 0.5
    y = 0.9 * np.sin(2 * np.pi * (50 + 60 * np.exp(-beat * 30)) * beat) * np.exp(-beat * 9)
    y += np.where(off < 0.04, 0.25 * np.random.default_rng(1).uniform(-1, 1, len(t)) * np.exp(-off * 80), 0)
    y += sum(0.09 * np.sin(2 * np.pi * f * t) for f in (261.6, 329.6, 392.0, 523.3))
    k = int(sr * 0.02)
    y *= np.minimum(1, np.minimum(np.arange(len(t)) / k, (len(t) - np.arange(len(t))) / k))
    with wave.open(path, "wb") as w:
        w.setnchannels(1), w.setsampwidth(2), w.setframerate(sr)
        w.writeframes((np.clip(y, -1, 1) * 32767 * 0.5).astype(np.int16).tobytes())
    print("written", path)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("wav", nargs="?")
    ap.add_argument("--make-test", metavar="WAV", help="write the 120 BPM test file and stop")
    ap.add_argument("--frame-ms", type=float, default=17)
    ap.add_argument("--flux-bands", type=int, default=6)
    ap.add_argument("--refractory", type=float, default=0.33)
    ap.add_argument("--gain-db", type=float, default=-30, help="level at the mic relative to the file")
    a = ap.parse_args()
    if a.make_test:
        return make_test(a.make_test)
    if not a.wav:
        ap.error("a WAV file, or --make-test")
    with wave.open(a.wav) as w:
        sr, x = w.getframerate(), np.frombuffer(w.readframes(w.getnframes()), np.int16).astype(np.float64)
    t = np.arange(int(len(x) * RATE / sr)) / RATE
    x = np.interp(t, np.arange(len(x)) / sr, x) * 10 ** (a.gain_db / 20)
    win = 0.5 - 0.5 * np.cos(2 * np.pi * np.arange(N) / N)
    bs = bands()
    top, prev = TOP_MIN, np.zeros(NB)
    fl_mean = fl_var = 0.0
    last_beat, bt, ioi, bpm = -10.0, [], np.zeros(IOI_N), 0.0
    beats = []
    dt = HOP / RATE
    per_frame = a.frame_ms / 1000 * RATE
    runs_in_frame, frame_of = 0, -1
    for i in range(N, len(x), HOP):
        f = int(i / per_frame)
        if f != frame_of:
            frame_of, runs_in_frame = f, 0
        runs_in_frame += 1
        if runs_in_frame > 2:
            continue
        now = (f + 1) * per_frame / RATE  # (the board sees it at the end of the frame's update)
        seg = x[i - N:i]
        X = np.fft.rfft((seg - seg.mean()) * win)
        p = np.abs(X) ** 2
        bp = np.array([np.sum(w * p) for w, _ in bs])
        bdb = 10 * np.log10(bp + 1e-3) - REF_DB + np.array([tl for _, tl in bs])
        want = max(TOP_MIN, bdb.max() + 3)
        top = top + (want - top) * (1 - np.exp(-dt / 0.05)) if want > top else max(want, top - 4 * dt)
        lv = np.clip((bdb - (top - RANGE)) / RANGE, 0, 1)
        flux = np.sum(np.maximum(0, lv[:a.flux_bands] - prev[:a.flux_bands]))
        prev = lv
        loud = 10 * np.log10(bp.sum() + 1e-3) - REF_DB
        sd = np.sqrt(fl_var)
        if flux > fl_mean + 1.5 * sd + 0.06 and now - last_beat > a.refractory and loud > TOP_MIN - 14:
            ioi *= 0.88
            for p_ in bt:
                iv = now - p_
                if iv < 0.2 or iv > 2.0:
                    continue
                while iv < 0.375:
                    iv *= 2
                while iv >= 0.75:
                    iv *= 0.5
                xb = (iv - 0.375) / 0.375 * IOI_N
                for b in range(max(0, int(xb) - 2), min(IOI_N - 1, int(xb) + 2) + 1):
                    ioi[b] += np.exp(-(b + 0.5 - xb) ** 2)
            bt = [now] + bt[:5]
            pk = int(np.argmax(ioi))
            if len(bt) >= 4 and ioi[pk] > 0.8:
                l, r = ioi[max(pk - 1, 0)], ioi[min(pk + 1, IOI_N - 1)]
                den = l - 2 * ioi[pk] + r
                off = 0.5 * (l - r) / den if den < 0 else 0
                bpm = 60 / (0.375 + (pk + 0.5 + off) / IOI_N * 0.375)
            beats.append((now, flux, bpm))
            last_beat = now
        al = dt / 0.8
        fl_mean += (flux - fl_mean) * al
        fl_var += ((flux - fl_mean) ** 2 - fl_var) * al
    print(f"{len(beats)} beats in {len(x) / RATE:.1f} s")
    print(" ".join(f"{b[0]:.2f}" for b in beats))
    print("bpm:", " ".join(f"{b[2]:.0f}" for b in beats))


if __name__ == "__main__":
    main()
