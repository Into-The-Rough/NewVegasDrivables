"""Install the alien craft's sounds from the Mothership Zeta and New Vegas archives.

usage: python3 tools/build_alien_craft_audio.py [--fo3-data <Fallout 3 goty\\Data>] [--fnv-data <...>]

loops keep their source rate and length so the game's own loop points stay seamless,
only gain changes. the engine ladder is the Zeta reactor's six charge stages, one
fundamental rising in brightness, laid on the drivetrain rpm the hover craft runs.
each stage is 0.83 s with a fixed chug, so it is regrown into a longer loop from grains
read at shuffled points of the original.
a generated theremin rides the same six nodes on the exhaust bank, pitched up the
ladder (assets/source/alien-craft-theremin). its three-note wander is flattened into one
held tone, regrown into a long loop and given a slow glide instead.
"""
import argparse
import hashlib
import io
import subprocess
import sys
import wave
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
from bsa_archive import BSAReader

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "mod/sound/fx/drivables/alien_craft"
FO3 = Path("/mnt/d/SteamLibrary/steamapps/common/Fallout 3 goty/Data")
FNV = Path("/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data")
THEREMIN = ROOT / "assets/source/alien-craft-theremin/theremin_a.mp3"
THEREMIN_PITCH = (0.85, 1.3)
THEREMIN_RATE = 22050
THEREMIN_RMS = -21.0
THEREMIN_FADE = 0.3
THEREMIN_F0 = (300.0, 1100.0)
THEREMIN_SMOOTH = 0.1
THEREMIN_SECONDS = 30.0
THEREMIN_DRIFT = 1.5
THEREMIN_SLICE = 1.2
THEREMIN_SLICE_FADE = 0.2
VARISPEED_BLOCK = 32
#warp cues from Zeta: (path inside, destination, pitch, seconds kept or None, level dBFS, loop)
WARP = (
	("sound\\fx\\amb\\amb_dlc05materialize.wav", "warp\\engage.wav", 1.3, None, -3.0, False),
	("sound\\fx\\amb\\amb_dlc05dematerialize.wav", "warp\\release.wav", 0.85, None, -4.0, False),
	("sound\\fx\\amb\\amb_dlc05tractorbeam_a.wav", "warp\\warp_lp.wav", 1.25, (2.3, 13.7), -22.0, True),
	("sound\\fx\\npc\\dlc05robotdrone\\npc_dlc05robotdrone_unequip.wav", "warp\\spent.wav", 1.0, None, -6.0, False),
	("sound\\fx\\npc\\dlc05robotdrone\\npc_dlc05robotdrone_equip.wav", "warp\\ready.wav", 1.0, None, -8.0, False),
)
WARP_LOOP_FADE = 1.0

#(archive game, archive, path inside, destination, target rms dBFS or peak dBFS for one-shots, loop,
#optional crossfade seconds that turn a long one-shot into a seamless loop)
ZETA = "Zeta - Sounds.bsa"
ENGINE_STAGE = "sound\\fx\\obj\\dlc05generator\\obj_dlc05generator_stage0{}_lp.wav"
ENGINE_RMS = -21.0
ENGINE_SECONDS = 6.0
ENGINE_STAGGER = 0.37
ENGINE_GRAIN = 0.4
SOURCES = [
	("fo3", ZETA, "sound\\fx\\amb\\amb_dlc05materialize.wav", "start\\start_01.wav", -3.0, False),
	("fo3", ZETA, "sound\\fx\\amb\\amb_dlc05dematerialize.wav", "shutdown\\shutdown_01.wav", -3.0, False),
	("fo3", ZETA, "sound\\fx\\drs\\drs_dlc05teledart_idle_lp.wav", "strain\\strain_lp.wav", -24.0, True),
	("fo3", ZETA, "sound\\fx\\drs\\drs_dlc05teleporter_idle_lp.wav", "brake_lp.wav", -26.0, True),
	("fo3", ZETA, "sound\\fx\\obj\\dlc05claw\\obj_dlc05claw_run_lpm.wav", "gear\\travel_lp.wav", -22.0, True),
	("fo3", ZETA, "sound\\fx\\obj\\dlc05claw\\obj_dlc05claw_close.wav", "gear\\lock.wav", -4.0, False),
	("fo3", ZETA, "sound\\fx\\wpn\\dlc05aliencannon\\wpn_dlc05aliencannon_fire_3d.wav", "gun\\fire_01.wav", -2.0, False),
	("fo3", ZETA, "sound\\fx\\amb\\amb_dlc05tractorbeam_b.wav", "beam_lp.wav", -20.0, True, 1.5),
	("fo3", ZETA, "sound\\fx\\amb\\amb_dlc05dematerialize.wav", "abduct.wav", -3.0, False),
	*[("fnv", "Fallout - Sound.bsa", f"sound\\fx\\wpn\\alienblaster\\fire_3d\\wpn_alienblaster_fire_3d_0{i}.wav",
		f"gun\\fire_0{i + 1}.wav", -2.0, False) for i in range(1, 4)],
]


def read_wave(blob):
	with wave.open(io.BytesIO(blob)) as w:
		if w.getsampwidth() != 2:
			raise SystemExit("expected 16-bit pcm")
		frames = np.frombuffer(w.readframes(w.getnframes()), dtype=np.int16).astype(np.float64)
		return frames.reshape(-1, w.getnchannels()), w.getframerate()


def write_wave(path, samples, rate):
	path.parent.mkdir(parents=True, exist_ok=True)
	data = np.clip(np.round(samples), -32768, 32767).astype(np.int16)
	with wave.open(str(path), "wb") as w:
		w.setnchannels(data.shape[1])
		w.setsampwidth(2)
		w.setframerate(rate)
		w.writeframes(data.tobytes())


def crossfade_loop(samples, rate, seconds):
	"""the tail fades into the head with equal power, so the wrap lands on continuous samples"""
	n = int(seconds * rate)
	if n <= 0 or 2 * n >= len(samples):
		raise SystemExit("crossfade longer than the clip")
	t = (np.arange(n) / n)[:, None]
	head, tail, middle = samples[:n], samples[-n:], samples[n:-n]
	blend = tail * np.cos(t * np.pi / 2) + head * np.sin(t * np.pi / 2)
	return np.concatenate([blend, middle])


def regrow(x, length, slice, fade, seed):
	"""a seamless loop of about length samples from slices read at shuffled points of the
	looping source, joined by equal-power crossfades so uncorrelated material keeps its level"""
	n = len(x)
	count = round(length / slice)
	length = count * slice
	t = (np.arange(fade) + 0.5) / fade
	window = np.concatenate([np.sin(t * np.pi / 2), np.ones(slice - fade), np.cos(t * np.pi / 2)])
	out = np.zeros(length)
	rng = np.random.default_rng(seed)
	for k in range(count):
		span = k * slice + np.arange(slice + fade)
		out[span % length] += x[(rng.integers(n) + np.arange(slice + fade)) % n] * window
	return out


def warp_cues(reader):
	for inner, dest, pitch, keep, target, loop in WARP:
		samples, rate = read_wave(reader.extract(inner))
		if keep:
			samples = samples[int(keep[0] * rate):int(keep[1] * rate)]
		if pitch != 1.0:
			at = np.arange(0, len(samples) - 1, pitch)
			samples = np.column_stack([np.interp(at, np.arange(len(samples)), samples[:, c])
				for c in range(samples.shape[1])])
		if loop:
			samples = crossfade_loop(samples, rate, WARP_LOOP_FADE)
		gain = target - level(samples, not loop)
		if not loop:
			gain = min(gain, -0.3 - level(samples, True))
		out = OUT / dest.replace("\\", "/")
		write_wave(out, samples * 10 ** (gain / 20), rate)
		print(f"{dest:28s} {rate:5d} Hz {samples.shape[1]}ch {len(samples) / rate:5.2f}s gain {gain:+5.1f} dB "
			f"{hashlib.sha256(out.read_bytes()).hexdigest()[:12]}")


def engine_ladder(reader):
	for i in range(1, 7):
		samples, rate = read_wave(reader.extract(ENGINE_STAGE.format(i)))
		seconds = ENGINE_SECONDS + ENGINE_STAGGER * (i - 1)
		hop = int(ENGINE_GRAIN * rate) // 2
		samples = regrow(samples[:, 0], seconds * rate, hop, hop, 1000 + i)[:, None]
		gain = ENGINE_RMS - level(samples, False)
		out = OUT / f"engine/stage{i}_lp.wav"
		write_wave(out, samples * 10 ** (gain / 20), rate)
		print(f"engine\\stage{i}_lp.wav         {rate:5d} Hz {len(samples) / rate:5.2f}s "
			f"gain {gain:+5.1f} dB {hashlib.sha256(out.read_bytes()).hexdigest()[:12]}")


def level(samples, peak):
	x = samples / 32768.0
	if peak:
		return 20 * np.log10(np.abs(x).max() + 1e-12)
	return 20 * np.log10(np.sqrt((x ** 2).mean()) + 1e-12)


def pitch_track(x, rate, hop):
	"""log2 f0 every hop samples of a looping tone, autocorrelation peak with parabolic refinement"""
	size = 1024
	looped = np.concatenate([x, x[:size]])
	window = np.hanning(size)
	low, high = int(rate / THEREMIN_F0[1]), int(rate / THEREMIN_F0[0]) + 1
	out = []
	for start in range(0, len(x), hop):
		ac = np.fft.irfft(np.abs(np.fft.rfft(looped[start:start + size] * window, 2 * size)) ** 2)[:size]
		k = low + int(np.argmax(ac[low:high]))
		y0, y1, y2 = ac[k - 1:k + 2]
		bend = y0 - 2 * y1 + y2
		out.append(np.log2(rate / (k + (0.5 * (y0 - y2) / bend if bend else 0.0))))
	return np.array(out)


def circular_smooth(v, sigma):
	k = np.arange(len(v))
	k = np.minimum(k, len(v) - k)
	g = np.exp(-0.5 * (k / sigma) ** 2)
	return np.real(np.fft.ifft(np.fft.fft(v) * np.fft.fft(g / g.sum())))


def flatten_pitch(src, rate):
	"""one pass over the loop at the speed that holds its slow pitch on the median, the vibrato stays"""
	hop = 220
	contour = pitch_track(src, rate, hop)
	n = len(contour)
	spread = (np.arange(n)[:, None] + np.arange(-3, 4)[None, :]) % n
	slow = circular_smooth(np.median(contour[spread], axis=1), THEREMIN_SMOOTH * rate / hop)
	ref = np.median(contour)
	grid = np.arange(len(src) + 1)
	wrapped = np.append(src, src[0])
	out, pos = [], 0.0
	while pos < len(src):
		i = pos / hop
		frac = i - int(i)
		held = slow[int(i) % n] * (1 - frac) + slow[(int(i) + 1) % n] * frac
		step = 2 ** (ref - held)
		out.append(np.interp((pos + step * np.arange(VARISPEED_BLOCK)) % len(src), grid, wrapped))
		pos += step * VARISPEED_BLOCK
	return np.concatenate(out)


def theremin_ladder():
	"""one seamless loop per engine stage, the held tone stepping evenly from the lowest pitch to the
	highest, each gliding on its own slow curve whose five partials all repeat with the loop"""
	pcm = subprocess.run(["ffmpeg", "-v", "error", "-i", str(THEREMIN), "-ac", "1", "-ar", str(THEREMIN_RATE),
		"-f", "s16le", "-"], capture_output=True, check=True).stdout
	source = np.frombuffer(pcm, dtype=np.int16).astype(np.float64)
	held = flatten_pitch(crossfade_loop(source[:, None], THEREMIN_RATE, THEREMIN_FADE)[:, 0], THEREMIN_RATE)
	blocks = round(THEREMIN_SECONDS * THEREMIN_RATE / VARISPEED_BLOCK)
	t = np.arange(blocks) * VARISPEED_BLOCK / THEREMIN_RATE
	low, high = THEREMIN_PITCH
	for i in range(6):
		pitch = low * (high / low) ** (i / 5)
		rng = np.random.default_rng(2000 + i)
		glide = sum(rng.uniform(0.5, 1.0) / k * np.sin(2 * np.pi * k * t / THEREMIN_SECONDS + rng.uniform(0, 2 * np.pi))
			for k in range(1, 6))
		steps = pitch * 2 ** (glide * THEREMIN_DRIFT / np.abs(glide).max() / 12)
		bed = regrow(held, steps.sum() * VARISPEED_BLOCK, int(THEREMIN_SLICE * THEREMIN_RATE),
			int(THEREMIN_SLICE_FADE * THEREMIN_RATE), 3000 + i)
		steps *= len(bed) / (steps.sum() * VARISPEED_BLOCK)
		starts = np.concatenate([[0.0], np.cumsum(steps * VARISPEED_BLOCK)[:-1]])
		at = (starts[:, None] + steps[:, None] * np.arange(VARISPEED_BLOCK)).ravel()
		samples = np.interp(at % len(bed), np.arange(len(bed) + 1), np.append(bed, bed[0]))[:, None]
		gain = THEREMIN_RMS - level(samples, False)
		out = OUT / f"theremin/stage{i + 1}_lp.wav"
		write_wave(out, samples * 10 ** (gain / 20), THEREMIN_RATE)
		print(f"theremin\\stage{i + 1}_lp.wav       {THEREMIN_RATE:5d} Hz pitch {pitch:.3f} {len(samples) / THEREMIN_RATE:5.2f}s "
			f"gain {gain:+5.1f} dB {hashlib.sha256(out.read_bytes()).hexdigest()[:12]}")


def main():
	parser = argparse.ArgumentParser(description=__doc__)
	parser.add_argument("--fo3-data", type=Path, default=FO3)
	parser.add_argument("--fnv-data", type=Path, default=FNV)
	args = parser.parse_args()
	readers = {}
	for game, archive, inner, dest, target, loop, *rest in SOURCES:
		base = args.fo3_data if game == "fo3" else args.fnv_data
		key = (game, archive)
		reader = readers.get(key) or readers.setdefault(key, BSAReader(str(base / archive)))
		blob = reader.extract(inner)
		if blob is None:
			raise SystemExit(f"{archive}: {inner} missing")
		samples, rate = read_wave(blob)
		if rest:
			samples = crossfade_loop(samples, rate, rest[0])
		gain = target - level(samples, not loop)
		if not loop:
			#never clip a one-shot, the peak target is the ceiling
			gain = min(gain, -0.3 - level(samples, True))
		out = OUT / dest.replace("\\", "/")
		write_wave(out, samples * 10 ** (gain / 20), rate)
		print(f"{dest:28s} {rate:5d} Hz {samples.shape[1]}ch {len(samples) / rate:5.2f}s gain {gain:+5.1f} dB "
			f"{hashlib.sha256(out.read_bytes()).hexdigest()[:12]}")
	zeta = readers.get(("fo3", ZETA)) or BSAReader(str(args.fo3_data / ZETA))
	engine_ladder(zeta)
	warp_cues(zeta)
	theremin_ladder()


if __name__ == "__main__":
	main()
