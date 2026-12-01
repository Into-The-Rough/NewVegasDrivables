"""Build the bomber's engine audio from the vanilla B-29 flyby recording.

The game ships a real B-29 at fx\\qst\\b29_bomber\\sfx_b29_flyby.wav. Only its approach
is usable: from 3.0 s the blade pass holds 66.6 Hz within 3.3 percent, while the later
half of the file and the bombs variant both carry a foreign 116.5 Hz tone that is not a
harmonic of it and would not track rpm.

Five and a half seconds of donor cannot carry a loop on its own, so each bank layers four
detuned voices over it, one per engine. Their beat rather than the recording sets the
period, which is also where a piston bomber's throb comes from. Every voice runs a whole
number of passes of its own sub-loop inside the output, so however far it is detuned it
lands back where it started at the loop point.
"""
import hashlib
import io
import json
import sys
import wave
from pathlib import Path

import numpy as np
from bsa_archive import BSAReader

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / 'mod/sound/fx/drivables/b29'
SOUND_BSA = Path('/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data/Fallout - Sound.bsa')
FLYBY = 'sound\\fx\\qst\\b29_bomber\\sfx_b29_flyby.wav'
RATE = 22050
#the clean stretch of the approach, before the 116.5 Hz element enters
WINDOW = (3.00, 8.40)
#measured blade pass of the recording, Doppler-raised by the approach
SOURCE_TONE = 66.6
TRUE_TONE = 56.0
#840 prop rpm is 2400 on the crank through the 0.35:1 reduction gear
TONE_RPM = 2400.0
CROSSFADE = 0.35
LOOP_SECONDS = 12.0
#four engines never sit on the same needle, and that mismatch is the throb
VOICES = (0.994, 0.998, 1.002, 1.006)
#a different pass count per voice, so no two return to their own start together
PASSES = (2, 3, 4, 5)
#and a slow surge, which integrates to nothing over the loop so the phase still lands
DRIFT = 0.010
DRIFT_CYCLES = (2, 3, 5, 7)
#rpm, file, top-end lift, saturation
BANKS = ((1000, 'idle_lp.wav', 2.0, 1.0),
	(1800, 'cruise_lp.wav', 1.4, 1.3),
	(2500, 'power_lp.wav', 1.0, 1.8))


def ratio(rpm):
	"""Resample ratio that makes a bank's blade pass true for its own rpm.

	The mixer replays each bank at rpm divided by the bank's rpm, so a bank is only
	interchangeable with its neighbour if its pitch is proportional to that rpm too.
	Get this wrong and the two banks beat against each other through the crossfade.
	"""
	return rpm / TONE_RPM * TRUE_TONE / SOURCE_TONE


def mono(raw):
	with wave.open(io.BytesIO(raw)) as w:
		rate, channels = w.getframerate(), w.getnchannels()
		data = np.frombuffer(w.readframes(w.getnframes()), dtype='<i2').astype(np.float64) / 32768
	if channels > 1: data = data.reshape(-1, channels).mean(1)
	return data, rate


def resample(data, step, rate):
	"""Linear resample by step and land on RATE; a step below one lowers the pitch."""
	index = np.arange(0, len(data) - 1, step * rate / RATE)
	lo = index.astype(int)
	frac = index - lo
	return data[lo] * (1 - frac) + data[lo + 1] * frac


def flatten(data, rate, seconds=0.25):
	"""Divide out the approach's rising level so the loop holds one steady volume."""
	block = max(1, int(rate * seconds))
	pad = -(-len(data) // block) * block
	blocks = np.pad(data, (0, pad - len(data))).reshape(-1, block)
	level = np.sqrt((blocks ** 2).mean(1))
	level = np.maximum(level, level.max() * .05)
	curve = np.interp(np.arange(len(data)), np.arange(len(level)) * block + block / 2, level)
	return data / curve


def shelf(data, rate, gain, corner=2000.0):
	"""Lift or cut everything above a corner, to trade distance for presence."""
	spectrum = np.fft.rfft(data)
	freq = np.fft.rfftfreq(len(data), 1 / rate)
	spectrum *= 1 + (gain - 1) / (1 + (corner / np.maximum(freq, 1)) ** 2)
	return np.fft.irfft(spectrum, len(data))


def drive(data, amount):
	"""Soft saturation, which puts back the upper harmonics distance took off the donor."""
	if amount <= 1: return data
	return np.tanh(data * amount) / np.tanh(amount)


def loop(data, rate, length=None):
	"""Crossfade the tail over the head, then start the result on a zero crossing."""
	fade = int(rate * CROSSFADE)
	if length is not None: data = data[:length + fade]
	assert len(data) > fade * 3
	head, body, tail = data[:fade], data[fade:-fade], data[-fade:]
	ramp = np.linspace(0, 1, fade)
	joined = np.concatenate([tail * (1 - ramp) + head * ramp, body])
	#a loop may be rotated freely, so put the quietest adjacent pair at the seam
	cost = np.abs(joined) + np.abs(np.roll(joined, 1))
	return np.roll(joined, -int(np.argmin(cost)))


def sweep(drone, rates):
	"""Read the drone at a varying rate, wrapping, so the pitch can wind up or die away."""
	index = np.cumsum(rates) % len(drone)
	lo = index.astype(int)
	frac = index - lo
	return drone[lo] * (1 - frac) + drone[(lo + 1) % len(drone)] * frac


def settle(data, rate, window=0.08):
	"""End a one-shot on a zero crossing so handing over to the loop does not click."""
	span = int(rate * window)
	return data[:len(data) - span + int(np.argmin(np.abs(data[-span:]))) + 1]


def stack(drone, seconds):
	"""Lay the four engines over one another, each on its own slice of the donor."""
	total = int(RATE * seconds)
	fade = int(RATE * CROSSFADE)
	clock = np.arange(total + fade) / RATE
	out = np.zeros(total + fade)
	for index, speed in enumerate(VOICES):
		length = int(round(total * speed / PASSES[index]))
		begin = index * len(drone) // len(VOICES)
		piece = loop(np.take(drone, np.arange(begin, begin + length + fade), mode='wrap'), RATE, length)
		rates = speed * (1 + DRIFT * np.sin(2 * np.pi * DRIFT_CYCLES[index] * clock / seconds))
		out += sweep(piece, rates) / len(VOICES)
	return out


def normalise(data, peak=0.86):
	high = np.abs(data).max()
	return data * (peak / high) if high > 0 else data


def write(name, data, report):
	OUT.mkdir(parents=True, exist_ok=True)
	samples = np.clip(np.round(normalise(data) * 32767), -32768, 32767).astype('<i2')
	path = OUT / name
	with wave.open(str(path), 'wb') as w:
		w.setnchannels(1); w.setsampwidth(2); w.setframerate(RATE)
		w.writeframes(samples.tobytes())
	report.append({'file': name, 'seconds': round(len(samples) / RATE, 3),
		'sha256': hashlib.sha256(path.read_bytes()).hexdigest()})
	print(f'{name:16s} {len(samples)/RATE:6.2f}s  seam {abs(int(samples[0])-int(samples[-1]))/32768:.4f}')


def main():
	archive = BSAReader(SOUND_BSA)
	raw = archive.extract(FLYBY)
	source, rate = mono(raw)
	approach = source[int(WINDOW[0] * rate):int(WINDOW[1] * rate)]
	steady = normalise(flatten(approach, rate))

	report = []
	#one recording presented at three power settings: the mixer crossfades them by rpm.
	#the deeper banks lose their top end to the pitch drop, so lift it back
	for rpm, name, presence, grit in BANKS:
		drone = loop(resample(steady, ratio(rpm), rate), RATE)
		voice = shelf(drive(stack(drone, LOOP_SECONDS), grit), RATE, presence)
		write(name, loop(voice, RATE), report)

	#four big radials catch one after another rather than all at once
	drone = loop(resample(steady, ratio(BANKS[0][0]), rate), RATE)
	start = np.zeros(int(RATE * 5.08))
	for index, speed in enumerate(VOICES):
		begin = int((0.35 + index * 0.80) * RATE)
		span = len(start) - begin
		step = np.arange(span) / RATE
		#a radial catches well below idle and winds up
		wind = np.minimum(step / 1.1, 1) ** .7
		catch = np.minimum(step / 1.3, 1) ** 1.6
		start[begin:] += sweep(drone, (.45 + .55 * wind) * speed) * catch / len(VOICES)
	start[:int(RATE * .4)] *= np.linspace(0, 1, int(RATE * .4))
	write('start.wav', settle(start, RATE), report)

	#spinning down, the pitch falls away with the level, and not on all four together
	length = int(RATE * 9.0)
	step = np.arange(length) / RATE
	shutdown = np.zeros(length)
	for index, speed in enumerate(VOICES):
		cut = 6.5 + index * 0.55
		fall = np.clip(1.0 - .58 * step / cut, .42, 1.0) * speed
		shutdown += sweep(drone, fall) * np.clip(1 - step / cut, 0, 1) ** 1.5 / len(VOICES)
	write('shutdown.wav', shutdown, report)

	(OUT / 'build_report.json').write_text(json.dumps({
		'source_archive': str(SOUND_BSA), 'source_file': FLYBY,
		'source_sha256': hashlib.sha256(raw).hexdigest(),
		'source_seconds': round(len(source) / rate, 3), 'source_rate': rate,
		'approach_window': list(WINDOW), 'source_blade_pass_hz': SOURCE_TONE,
		'true_blade_pass_hz': TRUE_TONE, 'tone_rpm': TONE_RPM, 'voices': list(VOICES),
		'banks': [{'file': n, 'rpm': r, 'ratio': round(ratio(r), 5)} for r, n, _, _ in BANKS],
		'outputs': report}, indent=2) + '\n')
	print('built from', FLYBY)


if __name__ == '__main__':
	sys.path.insert(0, str(ROOT / 'tools'))
	main()
