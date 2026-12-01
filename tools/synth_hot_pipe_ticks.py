"""Synthesise the cooling exhaust ticks, short damped metallic clicks with a faint ring."""
import struct
import wave
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / 'mod/sound/fx/drivables/motorcycle/hotpipe'
RATE = 44100


def tick(rng, seed):
	rng = np.random.default_rng(seed)
	n = int(RATE * 0.16)
	t = np.arange(n) / RATE
	burst = rng.normal(size=n) * np.exp(-t * 420)
	ring = 0
	for freq, decay, gain in ((rng.uniform(2600, 3400), 70, .5), (rng.uniform(5200, 6800), 110, .35),
		(rng.uniform(8800, 10400), 160, .18)):
		ring = ring + gain * np.sin(2 * np.pi * freq * t + rng.uniform(0, 6.28)) * np.exp(-t * decay)
	click = burst * .9 + ring * .8
	#one pole high pass keeps the thump out of the click
	y = np.zeros(n)
	prev_x = prev_y = 0.0
	alpha = .92
	for i, x in enumerate(click):
		prev_y = alpha * (prev_y + x - prev_x)
		prev_x = x
		y[i] = prev_y
	y /= np.abs(y).max()
	return (y * .7 * 32767).astype('<i2')


def main():
	OUT.mkdir(parents=True, exist_ok=True)
	for i in range(1, 6):
		data = tick(None, 1700 + i)
		with wave.open(str(OUT / f'tick_{i:02d}.wav'), 'wb') as w:
			w.setnchannels(1)
			w.setsampwidth(2)
			w.setframerate(RATE)
			w.writeframes(data.tobytes())
	print('wrote', sorted(p.name for p in OUT.iterdir()))


if __name__ == '__main__':
	main()
