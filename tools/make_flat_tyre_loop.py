#!/usr/bin/env python3
"""Synthesise the flat tyre flap loop.

Two flaps a second at 100 percent pitch, each a low thud with a muted rubber
slap and a short scuff behind it, on a very quiet rolling bed. The runtime pitches
the loop to the flat wheel's revolutions, so the flap rate follows road speed."""

import wave
from pathlib import Path

import numpy as np


ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "mod/sound/fx/drivables/foley/tyres/flat_lp.wav"
RATE = 44100
SECONDS = 2.0
FLAPS = 4
SEED = 3


def envelope(length, attack, decay):
	t = np.arange(length) / RATE
	return np.minimum(t / attack, 1.0) * np.exp(-t / decay)


def bandpass(noise, low, high):
	spectrum = np.fft.rfft(noise)
	freq = np.fft.rfftfreq(len(noise), 1 / RATE)
	spectrum *= (freq > low) & (freq < high)
	return np.fft.irfft(spectrum, len(noise))


def main():
	rng = np.random.default_rng(SEED)
	length = int(RATE * SECONDS)
	out = np.zeros(length)
	#a quiet bed of rubber dragging on grit, loopable because it is the same noise wrapped
	bed = bandpass(rng.standard_normal(length), 200, 1200) * 0.02
	out += bed
	for flap in range(FLAPS):
		start = int(flap * length / FLAPS) + int(rng.uniform(-0.01, 0.01) * RATE)
		thud_len = int(0.12 * RATE)
		t = np.arange(thud_len) / RATE
		thud = np.sin(2 * np.pi * (58 - 20 * t / 0.12) * t) * envelope(thud_len, 0.006, 0.045) * 0.7
		slap_len = int(0.06 * RATE)
		slap = bandpass(rng.standard_normal(slap_len), 300, 2200) * envelope(slap_len, 0.003, 0.014) * 0.2
		scuff_len = int(0.16 * RATE)
		scuff = bandpass(rng.standard_normal(scuff_len), 500, 3000) * envelope(scuff_len, 0.02, 0.05) * 0.07
		for sample, offset in ((thud, 0), (slap, int(0.004 * RATE)), (scuff, int(0.03 * RATE))):
			index = (np.arange(len(sample)) + start + offset) % length
			out[index] += sample
	out /= np.max(np.abs(out)) / 0.6
	data = (out * 32767).astype("<i2")
	OUT.parent.mkdir(parents=True, exist_ok=True)
	with wave.open(str(OUT), "wb") as handle:
		handle.setnchannels(1)
		handle.setsampwidth(2)
		handle.setframerate(RATE)
		handle.writeframes(data.tobytes())
	print(f"{OUT.relative_to(ROOT)}: {SECONDS:.1f} s, {FLAPS / SECONDS:.0f} flaps per second")


if __name__ == "__main__":
	main()
