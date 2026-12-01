#!/usr/bin/env python3
#the race crowd from the clips picked on the audition page: two looping beds placed at the
#finish and the stands, the finish cheer, and the near shouts and clapping
#  python3 tools/build_race_crowd_audio.py
import hashlib
import json
import subprocess
import wave
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
AUDITION = ROOT.parent / '_specs/DrivablesNVSE/crowd_audition/wav'
OUTPUT = ROOT / 'mod/sound/fx/drivables/race/crowd'
RATE = 44100
PICKS = {
	'bed_finish.wav': ('bed_01.wav', 'loop', 0.13),
	'bed_stand.wav': ('bed_02.wav', 'loop', 0.13),
	'cheer.wav': ('cheer_03.wav', 'shot', 0.20),
	'shout.wav': ('near_02.wav', 'shot', 0.17),
	'clap.wav': ('near_04.wav', 'shot', 0.15),
}


def read(path):
	result = subprocess.run(['ffmpeg', '-v', 'error', '-i', str(path), '-f', 'f32le', '-ar', str(RATE), '-ac', '1', '-'],
		capture_output=True, check=True)
	return np.frombuffer(result.stdout, dtype='<f4').astype(float)


def level(data, rms):
	current = float(np.sqrt(np.mean(data * data)))
	assert current > 1e-5
	data = data * (rms / current)
	peak = float(np.max(np.abs(data)))
	return data * (0.85 / peak) if peak > 0.85 else data


def loop_seam(data, seconds=0.12):
	#fold the tail onto the head so the wrap has no step, the clip shortens by the overlap
	n = int(seconds * RATE)
	ramp = np.linspace(0, 1, n)
	head = data[:n] * ramp + data[-n:] * (1 - ramp)
	return np.concatenate((head, data[n:-n]))


def fades(data, attack=0.01, release=0.35):
	data = data.copy()
	a, r = int(attack * RATE), int(release * RATE)
	data[:a] *= np.linspace(0, 1, a)
	data[-r:] *= np.linspace(1, 0, r)
	return data


def write(path, data):
	pcm = np.rint(np.clip(data, -1, 1) * 32767).astype('<i2')
	with wave.open(str(path), 'wb') as w:
		w.setnchannels(1)
		w.setsampwidth(2)
		w.setframerate(RATE)
		w.writeframes(pcm.tobytes())
	return pcm


def main():
	OUTPUT.mkdir(parents=True, exist_ok=True)
	report = {}
	for name, (source, kind, rms) in PICKS.items():
		data = read(AUDITION / source)
		data = loop_seam(data) if kind == 'loop' else fades(data)
		data = level(data, rms)
		pcm = write(OUTPUT / name, data)
		if kind == 'loop':
			assert abs(int(pcm[-1]) - int(pcm[0])) < 2500, f'{name} loop seam step'
		else:
			assert pcm[-1] == 0
		report[name] = dict(source=source, kind=kind, seconds=round(len(pcm) / RATE, 3),
			rms=round(float(np.sqrt(np.mean((pcm / 32767.0) ** 2))), 4),
			sha256=hashlib.sha256((OUTPUT / name).read_bytes()).hexdigest())
	(ROOT / 'docs/audio/race_crowd_manifest.json').write_text(json.dumps(report, indent='\t') + '\n')
	print(json.dumps(report, indent=1))


if __name__ == '__main__':
	main()
