#!/usr/bin/env python3
"""build vehicle siren loops from their source recordings.
mono 16-bit 44.1 kHz pcm like the engine loops, peak-normalised, with the
tail crossfaded into the head so the seam carries no step. a cut takes one
rise and fall from a longer recording and a speed below one slows and
deepens it for a heavier rotor.
"""
import subprocess
import sys
import wave
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
RATE = 44100
PEAK = 0.95
CROSSFADE = 0.04
VEHICLES = {
    "patrol": dict(source="assets/source/patrol-siren/siren_wail.mp3",
        output="mod/sound/fx/drivables/patrol/siren_loop.wav"),
    "truck_fire": dict(source="assets/source/truck-siren/675700_old_mechanical_police_siren.mp3",
        output="mod/sound/fx/drivables/truck_fire/siren_loop.wav", cut=(13.95, 19.00)),
    "truck_army": dict(source="assets/source/truck-siren/675700_old_mechanical_police_siren.mp3",
        output="mod/sound/fx/drivables/truck_army/siren_loop.wav", cut=(13.95, 19.00), speed=0.8),
}


def decode(path, speed=1.0):
    #decoded at rate / speed, the samples play back slower and deeper at rate
    raw = subprocess.run(["ffmpeg", "-loglevel", "error", "-i", str(path), "-ac", "1",
        "-ar", str(round(RATE / speed)), "-f", "s16le", "-"], check=True, capture_output=True).stdout
    return np.frombuffer(raw, np.int16).astype(np.float64) / 32768


def build(vehicle):
    spec = VEHICLES[vehicle]
    speed = spec.get("speed", 1.0)
    x = decode(ROOT / spec["source"], speed)
    if "cut" in spec:
        start, end = spec["cut"]
        x = x[int(start * RATE / speed):int(end * RATE / speed)]
    x -= x.mean()
    n = int(RATE * CROSSFADE)
    fade = np.linspace(0, 1, n)
    head = x[:n] * fade + x[-n:] * (1 - fade)
    loop = np.concatenate([head, x[n:-n]])
    loop *= PEAK / np.abs(loop).max()
    output = ROOT / spec["output"]
    output.parent.mkdir(parents=True, exist_ok=True)
    with wave.open(str(output), "wb") as out:
        out.setnchannels(1)
        out.setsampwidth(2)
        out.setframerate(RATE)
        out.writeframes((loop * 32767).round().astype(np.int16).tobytes())
    rms = 20 * np.log10(np.sqrt((loop ** 2).mean()))
    step = abs(loop[-1] - loop[0])
    print(f"{output.relative_to(ROOT)}: {len(loop) / RATE:.3f} s, rms {rms:.1f} dBFS, seam step {step:.4f}")


def main():
    for vehicle in sys.argv[1:] or VEHICLES:
        build(vehicle)


if __name__ == "__main__":
    main()
