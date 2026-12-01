"""Spool the hovercraft's own fan loop down into its engine shutdown."""

import subprocess
import wave
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "mod/sound/fx/drivables/smallplane/idle_lp.ogg"
OUT = ROOT / "mod/sound/fx/drivables/hovercraft/shutdown.wav"
RATE = 22050
SECONDS = 6.0
#[AudioProfile.hovercraft] plays its loops at fEngineMainGainDb -9 and fEngineOffLoadGain 0.85, a lifecycle sample plays at unity
LOOP_GAIN = 10 ** (-9 / 20) * 0.85
FLOOR_SPEED = 0.22
SPIN_DOWN = 1.7


def read(path):
    raw = subprocess.run(["ffmpeg", "-v", "error", "-i", str(path), "-ac", "1", "-ar", str(RATE), "-f", "f32le", "-"],
        capture_output=True, check=True).stdout
    return np.frombuffer(raw, dtype=np.float32).astype(float)


def main():
    loop = read(SOURCE)
    t = np.arange(int(SECONDS * RATE)) / RATE
    #the fan loses speed quickly at first, then coasts towards a stop
    speed = FLOOR_SPEED + (1 - FLOOR_SPEED) * np.exp(-t / SPIN_DOWN)
    position = np.concatenate(([0.0], np.cumsum(speed[:-1])))
    index = np.floor(position).astype(int)
    frac = position - index
    voice = loop[index % len(loop)] * (1 - frac) + loop[(index + 1) % len(loop)] * frac
    #a slowing fan loses its top end first
    cutoff = 300 + 7700 * ((speed - FLOOR_SPEED) / (1 - FLOOR_SPEED)) ** 1.5
    alpha = 1 - np.exp(-2 * np.pi * cutoff / RATE)
    out = np.empty_like(voice)
    state = 0.0
    for i, x in enumerate(voice):
        state += alpha[i] * (x - state)
        out[i] = state
    #keep the loop's loudness through the cut so the handover is level
    out *= np.sqrt(np.mean(voice[:RATE // 4] ** 2) / max(np.mean(out[:RATE // 4] ** 2), 1e-12))
    level = ((speed - FLOOR_SPEED) / (1 - FLOOR_SPEED)) ** 0.9
    level *= np.clip((SECONDS - t) / 1.5, 0, 1)
    level *= np.clip(t / 0.04, 0, 1)
    out *= level * LOOP_GAIN
    peak = np.max(np.abs(out))
    assert peak < 0.99, peak
    OUT.parent.mkdir(parents=True, exist_ok=True)
    with wave.open(str(OUT), "wb") as wav:
        wav.setnchannels(1)
        wav.setsampwidth(2)
        wav.setframerate(RATE)
        wav.writeframes((out * 32767).round().astype("<i2").tobytes())
    print(OUT, f"{SECONDS:.1f}s peak {20 * np.log10(peak):.1f} dBFS")


if __name__ == "__main__":
    main()
