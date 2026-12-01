#!/usr/bin/env python3
"""build the hoverbike repulsor one-shot from its two generated layers.

the concussion gives the body and the zap the mids and highs a bass-only take
lacked. mono 16-bit 44.1 kHz pcm, levelled by a-weighted loudness with the gain
capped so the soft limiter only shaves the opening transient.
"""
import subprocess
import wave
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "assets/source/hoverbike-repulsor"
OUTPUT = ROOT / "mod/sound/fx/drivables/hoverbike/repulsor.wav"
RATE = 44100
TARGET_DBA = -20.0
PEAK = 0.95
HEADROOM = 1.4


def decode(path):
    raw = subprocess.run(["ffmpeg", "-loglevel", "error", "-i", str(path), "-ac", "1",
        "-ar", str(RATE), "-c:a", "pcm_s16le", "-f", "s16le", "-"], check=True, capture_output=True).stdout
    return np.frombuffer(raw, np.int16).astype(np.float64) / 32768


def a_weighted(x):
    power = np.abs(np.fft.rfft(x)) ** 2
    f2 = np.fft.rfftfreq(len(x), 1 / RATE) ** 2
    ra = (12194 ** 2 * f2 ** 2) / ((f2 + 20.6 ** 2) * np.sqrt((f2 + 107.7 ** 2) * (f2 + 737.9 ** 2))
        * (f2 + 12194 ** 2) + 1e-30)
    return 10 * np.log10((power * ra ** 2).sum() / len(x) ** 2 * 2 + 1e-30)


def fade(x, out=0.08, inn=0.003):
    x = x.copy()
    n = int(RATE * out)
    x[-n:] *= np.linspace(1, 0, n)
    m = int(RATE * inn)
    x[:m] *= np.linspace(0, 1, m)
    return x


def main():
    concussion = decode(SOURCE / "repulsor_concussion.mp3")
    zap = decode(SOURCE / "repulsor_zap.mp3")
    x = fade(concussion[:len(zap)] * 0.8 + zap * 1.6)
    x -= x.mean()
    x *= min(10 ** ((TARGET_DBA - a_weighted(x)) / 20), HEADROOM * PEAK / np.abs(x).max())
    if np.abs(x).max() > PEAK:
        x = np.tanh(x / PEAK * 1.2) / np.tanh(1.2) * PEAK
    OUTPUT.parent.mkdir(parents=True, exist_ok=True)
    with wave.open(str(OUTPUT), "wb") as out:
        out.setnchannels(1)
        out.setsampwidth(2)
        out.setframerate(RATE)
        out.writeframes((np.clip(x, -1, 1) * 32767).round().astype(np.int16).tobytes())
    print(f"{OUTPUT.relative_to(ROOT)}: {len(x) / RATE:.3f} s, {a_weighted(x):.1f} dBA")


if __name__ == "__main__":
    main()
