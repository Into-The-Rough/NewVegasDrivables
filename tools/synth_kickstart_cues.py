"""Synthesise the kickstart lever strokes and the compression coughs of a kick that misses."""
import wave
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / 'mod/sound/fx/drivables/motorcycle/kickstart'
RATE = 44100


def envelope(n, attack, decay):
	t = np.arange(n) / RATE
	return np.minimum(t / attack, 1) * np.exp(-np.maximum(t - attack, 0) * decay)


def bandpass(x, low, high):
	spectrum = np.fft.rfft(x)
	freqs = np.fft.rfftfreq(len(x), 1 / RATE)
	spectrum[(freqs < low) | (freqs > high)] = 0
	return np.fft.irfft(spectrum, len(x))


def lever(seed):
	rng = np.random.default_rng(seed)
	n = int(RATE * 0.55)
	t = np.arange(n) / RATE
	out = np.zeros(n)
	#ratchet picks up the gear: a run of quickening clicks
	at = 0.0
	gap = .055
	while at < .2:
		i = int(at * RATE)
		m = int(RATE * .012)
		if i + m < n:
			out[i:i + m] += bandpass(rng.normal(size=m), 1800, 7000) * envelope(m, .0008, 600) * rng.uniform(.5, .9)
		at += gap
		gap *= .8
	#the swing of the leg against the return spring
	swish = bandpass(rng.normal(size=n), 300, 2400) * envelope(n, .08, 9) * .35
	out += np.roll(swish, int(.08 * RATE))
	#the lever hits its stop and the crank turns over: a thump with a low compression knock
	i = int(.26 * RATE)
	m = n - i
	thump = np.sin(2 * np.pi * 85 * t[:m] * np.exp(-t[:m] * 6)) * envelope(m, .004, 28)
	knock = bandpass(rng.normal(size=m), 120, 900) * envelope(m, .003, 40) * .8
	out[i:] += thump * .9 + knock
	for k, delay in enumerate((.10, .19)):
		j = i + int(delay * RATE)
		m = n - j
		if m > 0:
			out[j:] += np.sin(2 * np.pi * 70 * t[:m]) * envelope(m, .004, 34) * (.5 - .15 * k)
	return out


def cough(seed):
	rng = np.random.default_rng(seed)
	n = int(RATE * 0.5)
	t = np.arange(n) / RATE
	out = np.zeros(n)
	#two chuffs of compression that fail to light, then a wheeze as it stops
	for k, (delay, decay, gain) in enumerate(((0, 30, 1), (.13, 26, .75), (.27, 18, .45))):
		i = int(delay * RATE)
		m = n - i
		chuff = bandpass(rng.normal(size=m), 90, 700) * envelope(m, .006, decay)
		out[i:] += chuff * gain
		out[i:] += np.sin(2 * np.pi * 55 * t[:m]) * envelope(m, .005, decay * 1.4) * gain * .5
	out += bandpass(rng.normal(size=n), 400, 1800) * envelope(n, .3, 12) * .12
	return out


def write(path, data):
	data = data / np.abs(data).max() * .8
	with wave.open(str(path), 'wb') as w:
		w.setnchannels(1)
		w.setsampwidth(2)
		w.setframerate(RATE)
		w.writeframes((data * 32767).astype('<i2').tobytes())


def main():
	(OUT / 'cough').mkdir(parents=True, exist_ok=True)
	for i in range(1, 4):
		write(OUT / f'kick_{i:02d}.wav', lever(2300 + i))
	for i in range(1, 4):
		write(OUT / 'cough' / f'cough_{i:02d}.wav', cough(2400 + i))
	print('wrote', sorted(str(p.relative_to(OUT)) for p in OUT.rglob('*.wav')))


if __name__ == '__main__':
	main()
