"""Build horse coat state textures with the runtime builder and check them against the recipe.

Unconditional: DDS layout, untouched blocks byte-identical to the clean source, the
builder's block decisions equal the baker's PIL box masks, normal RGB untouched, and
every mip level within RECIPE_PSNR of an independent numpy evaluation of the recipe.
With the baked files present, each result is also compared with its baked file.
Run from the repo root with ~/.venvs/drivables/bin/python. --all builds every state.
"""
import argparse
import json
from pathlib import Path
import struct
import subprocess
import sys
from tempfile import TemporaryDirectory

import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
MOD = ROOT / "mod"
TEXTURES = MOD / "textures/drivables/hap_horse"
FIELDS = TEXTURES / "build"
COATS = ("brown", "black", "gray", "gray2", "palomino", "white", "ghoul", "ghoul2", "ghoul3")
#coats whose normal states build from their own body normal, brown stands for the shared one
NORMAL_COATS = (0, 6, 7, 8)
#coats that never lather, their sweat states are invalid
DRY_COATS = (6, 7, 8)
SIZE, LEVELS = 2048, 12
WATER = ((1, 1), (1, 2), (2, 1), (2, 2), (3, 1), (3, 2))
SWEAT_WATER = ((0, 0), (1, 1), (1, 2), (2, 1), (2, 2))
#on its changed top-level blocks a texconv baked file sits 39.7-42.7 dB from the float recipe, this builder 40.9-45.1 dB
#over all mips the spread measured 40.6-51.6 dB diffuse and 60.9-70.9 dB gloss
RECIPE_PSNR = 38.0
NORMAL_RECIPE_PSNR = 56.0
#two independent encodes of the same recipe, measured 37.1-45.6 dB diffuse and 54.6-63.7 dB gloss
BAKED_PSNR = 35.0
NORMAL_BAKED_PSNR = 52.0
DIRT = (0, .34, .72)
INTENSITY = (0, .4, 1)
DUST = np.array((180, 153, 112), dtype=np.float32)


def compile_builder(out, flags):
	command = ["g++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-Wno-unused-function", "-I", str(ROOT),
		*flags, str(ROOT / "tests/HorseCoatBuildHarness.cpp"), str(ROOT / "drivables/HorseCoatBuild.cpp"), "-o", str(out)]
	subprocess.run(command, check=True)


def run_builder(binary, jobs, out):
	text = "".join(f"{kind} {' '.join(map(str, state))} {baked}\n" for kind, state, baked in jobs)
	result = subprocess.run([str(binary), str(MOD), str(out)], input=text, capture_output=True, text=True)
	if result.returncode:
		raise SystemExit(f"builder failed: {result.stderr}")
	lines = [json.loads(line) for line in result.stdout.splitlines()]
	return lines[0]["fields_ms"], lines[1:]


def levels(data, block):
	offset = 128
	for level in range(LEVELS):
		side = max(1, SIZE >> level)
		count = (side + 3) // 4
		yield level, side, count, offset
		offset += count * count * block


def field(name):
	data = (FIELDS / f"{name}.dds").read_bytes()
	assert len(data) == 128 + SIZE * SIZE, name
	return np.frombuffer(data, dtype=np.uint8, offset=128).reshape(SIZE, SIZE)


class Pyramid:
	def __init__(self, pixels):
		image = Image.fromarray(pixels)
		self.levels = [pixels if level == 0 else
			np.asarray(image.resize((max(1, SIZE >> level),) * 2, Image.Resampling.BOX))
			for level in range(LEVELS)]

	def active(self, level):
		#the baker's block_mask, applied to the shipped bytes
		pixels = self.levels[level]
		side = pixels.shape[0]
		padded = np.pad(pixels, ((0, (-side) % 4), (0, (-side) % 4)))
		return padded.reshape((side + 3) // 4, 4, (side + 3) // 4, 4).max(axis=(1, 3)).ravel() != 0

	def unit(self, level):
		return self.levels[level].astype(np.float32) / 255


def expand(value, bits):
	return ((value << (8 - bits)) | (value >> (2 * bits - 8))).astype(np.float32)


def decode_dxt1(blocks, count, side):
	c0 = blocks[:, 0].astype(np.uint32) | blocks[:, 1].astype(np.uint32) << 8
	c1 = blocks[:, 2].astype(np.uint32) | blocks[:, 3].astype(np.uint32) << 8
	ends = [np.stack((expand(c >> 11, 5), expand(c >> 5 & 63, 6), expand(c & 31, 5)), -1) for c in (c0, c1)]
	four = (c0 > c1)[:, None]
	palette = np.stack((ends[0], ends[1],
		np.where(four, (2 * ends[0] + ends[1]) / 3, (ends[0] + ends[1]) / 2),
		np.where(four, (ends[0] + 2 * ends[1]) / 3, 0)), 1)
	bits = blocks[:, 4:8].astype(np.uint32)
	indices = (bits[:, :, None] >> (2 * np.arange(4, dtype=np.uint32))) & 3
	texels = np.take_along_axis(palette, indices.reshape(-1, 16)[..., None], 1)
	return untile(texels, count, side, 3)


def decode_alpha(blocks, count, side):
	a0, a1 = blocks[:, 0].astype(np.float32), blocks[:, 1].astype(np.float32)
	eight = (a0 > a1)[:, None]
	i = np.arange(1, 7, dtype=np.float32)
	inner8 = ((7 - i) * a0[:, None] + i * a1[:, None]) / 7
	inner6 = ((5 - i[:4]) * a0[:, None] + i[:4] * a1[:, None]) / 5
	inner6 = np.concatenate((inner6, np.zeros_like(a0)[:, None], np.full_like(a0, 255)[:, None]), 1)
	palette = np.concatenate((a0[:, None], a1[:, None], np.where(eight, inner8, inner6)), 1)
	bits = np.zeros(len(blocks), dtype=np.uint64)
	for k in range(6):
		bits |= blocks[:, 2 + k].astype(np.uint64) << np.uint64(8 * k)
	indices = (bits[:, None] >> (3 * np.arange(16, dtype=np.uint64))) & np.uint64(7)
	texels = np.take_along_axis(palette, indices.astype(np.int64), 1)
	return untile(texels[..., None], count, side, 1)[..., 0]


def untile(texels, count, side, channels):
	image = texels.reshape(count, count, 4, 4, channels).transpose(0, 2, 1, 3, 4).reshape(count * 4, count * 4, channels)
	return image[:side, :side]


def block_mask(mask, count, side):
	full = np.repeat(np.repeat(mask.reshape(count, count), 4, 0), 4, 1)
	return full[:side, :side]


def psnr(error, samples):
	return 99.0 if not error else float(10 * np.log10(255 * 255 * samples / error))


class Checker:
	def __init__(self):
		self.fields = {name: Pyramid(field(name)) for name in
			("dust", "mottle", "wet_e1", "wet_e2", "wet_ratio", "sweat_s1", "sweat_s2")}
		self.sources = {}

	def source(self, path, block):
		if path not in self.sources:
			data = path.read_bytes()
			decoded = []
			for level, side, count, offset in levels(data, block):
				blocks = np.frombuffer(data, dtype=np.uint8, count=count * count * block, offset=offset).reshape(-1, block)
				decoded.append(decode_dxt1(blocks, count, side) if block == 8 else decode_alpha(blocks, count, side))
			self.sources[path] = (data, decoded)
		return self.sources[path]

	def decision(self, kind, state, level, count):
		coat, dirt, extent, intensity, sweat = state
		if kind == "diffuse" and extent == 3:
			return np.ones(count * count, dtype=bool)
		names = [f"wet_e{extent}"] if extent in (1, 2) else []
		names += [f"sweat_s{sweat}"] if sweat else []
		names += ["dust"] if kind == "diffuse" and dirt else []
		active = np.zeros(count * count, dtype=bool)
		for name in names:
			active |= self.fields[name].active(level)
		return active

	def reference(self, kind, state, level, clean, wet):
		coat, dirt, extent, intensity, sweat = state
		f = {name: pyramid.unit(level) for name, pyramid in self.fields.items()}
		wetness = f[f"wet_e{extent}"] if extent in (1, 2) else 1
		lather = f[f"sweat_s{sweat}"] if sweat else 0
		if kind == "normal":
			gloss = clean
			if extent in (1, 2):
				gloss = np.rint(np.clip(clean * (1 + .75 * INTENSITY[intensity] * wetness), 0, 255))
			if sweat:
				gloss = np.maximum(gloss, clean * (1 + .80 * lather))
			return np.clip(np.rint(gloss), 0, 255)
		cover = (f["dust"] * DIRT[dirt])[..., None]
		dust = DUST + (f["mottle"][..., None] - .5) * 35
		dry = clean * (1 - cover) + dust * cover
		look = dry
		if extent:
			soaked = wet if coat == 0 else clean * (.36 + f["wet_ratio"] * .66)[..., None]
			amount = (INTENSITY[intensity] * wetness)
			amount = amount[..., None] if np.ndim(amount) else amount
			look = dry * (1 - amount) + (soaked * (1 - cover) + dust * .62 * cover) * amount
		if sweat:
			look = np.minimum(look, dry * (1 - .40 * lather[..., None]))
		return np.clip(np.rint(look), 0, 255)

	def check(self, row, clean_path, baked_path):
		kind, state = row["kind"], tuple(row["state"])
		block = 8 if kind == "diffuse" else 16
		data = Path(row["file"]).read_bytes()
		clean_data, clean = self.source(clean_path, block)
		wet = self.source(TEXTURES / "horse_body_damp_preview_d.dds", 8)[1] if kind == "diffuse" and state[0] == 0 and state[2] else None
		assert len(data) == len(clean_data), "file size"
		assert data[:128] == clean_data[:128], "header differs from the clean source layout"
		baked = baked_path.read_bytes() if baked_path and baked_path.is_file() else None
		if baked is not None:
			assert data[:128] == baked[:128] and len(data) == len(baked), "layout differs from the baked file"
		active_total, error, samples, extra, missed, possible = 0, 0.0, 0, 0, 0, 0
		for level, side, count, offset in levels(data, block):
			out = np.frombuffer(data, dtype=np.uint8, count=count * count * block, offset=offset).reshape(-1, block)
			src = np.frombuffer(clean_data, dtype=np.uint8, count=count * count * block, offset=offset).reshape(-1, block)
			active = self.decision(kind, state, level, count)
			assert np.array_equal(out[~active], src[~active]), (row["file"], level, "untouched block re-encoded")
			if block == 16:
				assert np.array_equal(out[:, 8:], src[:, 8:]), (row["file"], level, "normal rgb changed")
			active_total += int(active.sum())
			if baked is not None:
				old = np.frombuffer(baked, dtype=np.uint8, count=count * count * block, offset=offset).reshape(-1, block)
				changed = np.any(old != src, axis=1)
				missed += int((changed & ~active).sum())
				extra += int((active & ~changed).sum())
				possible += int(active.sum())
			decoded = decode_dxt1(out, count, side) if block == 8 else decode_alpha(out, count, side)
			expected = self.reference(kind, state, level, clean[level], wet[level] if wet else None)
			region = block_mask(active, count, side)
			difference = (decoded - expected)[region]
			error += float(np.sum(difference.astype(np.float64) ** 2))
			samples += difference.size
		assert active_total == row["encoded"], (row["file"], active_total, row["encoded"], "block decisions differ from PIL")
		result = {"recipe_psnr": psnr(error, samples)}
		if baked is not None:
			assert missed == 0, (row["file"], missed, "baker changed blocks this builder kept")
			result["extra_blocks"] = extra / max(1, possible)
		return result


def states(every):
	diffuse, normal = [], []
	for coat in range(len(COATS)):
		looks = [(d, 0, 0, 0) for d in (1, 2)] + [(0, e, i, 0) for e, i in WATER]
		looks += [(1, 1, 2, 0), (2, 2, 1, 0), (1, 3, 1, 0), (2, 3, 2, 0)]
		looks += [(0, 0, 0, 1), (0, 0, 0, 2), (2, 0, 0, 1), (1, 2, 2, 2), (0, 1, 1, 1), (2, 1, 2, 2), (0, 2, 1, 1)]
		if every:
			looks = [(d, e, i, 0) for d in range(3) for e, i in ((0, 0),) + WATER]
			looks += [(d, e, i, s) for d in range(3) for e, i in SWEAT_WATER for s in (1, 2)]
		for d, e, i, s in looks:
			if (d, e, i, s) == (0, 0, 0, 0) or (coat == 0 and (d, e, i, s) == (0, 3, 2, 0)) or (s and coat in DRY_COATS):
				continue
			diffuse.append((coat, d, e, i, s))
	normal = [(coat, 0, e, i, 0) for coat in NORMAL_COATS for e, i in WATER[:4]]
	normal += [(coat, 0, e, i, s) for coat in NORMAL_COATS if coat not in DRY_COATS for e, i in SWEAT_WATER for s in (1, 2)]
	return diffuse, normal


def baked_file(kind, state):
	coat, d, e, i, s = state
	if kind == "normal":
		own = f"{COATS[coat]}_" if coat else ""
		return TEXTURES / (f"sweat/{own}sweat_w{e}_i{i}_s{s}_n.dds" if s else f"coat/{own}wet_e{e}_i{i}_n.dds")
	return TEXTURES / (f"sweat/{COATS[coat]}_d{d}_w{e}_i{i}_s{s}.dds" if s else f"coat/{COATS[coat]}_d{d}_w{e}_i{i}.dds")


def summary(rows, key):
	values = [row[key] for row in rows if key in row]
	return f"{min(values):.2f}..{max(values):.2f}" if values else "skipped"


def main():
	parser = argparse.ArgumentParser(description=__doc__)
	parser.add_argument("--all", action="store_true")
	args = parser.parse_args()
	diffuse, normal = states(args.all)
	jobs = [("diffuse", state, baked_file("diffuse", state)) for state in diffuse]
	jobs += [("normal", state, baked_file("normal", state)) for state in normal]
	have_baked = all(path.is_file() for _, _, path in jobs)
	if not have_baked:
		print("baked state files absent: baked comparison skipped, recipe and layout checks still run")
	jobs = [(kind, state, path if have_baked else "-") for kind, state, path in jobs]
	failures = []
	with TemporaryDirectory() as scratch:
		scratch = Path(scratch)
		checked, timed = scratch / "checked", scratch / "timed"
		checked.mkdir()
		timed.mkdir()
		compile_builder(scratch / "sanitised", ["-O1", "-g", "-fno-omit-frame-pointer", "-fsanitize=address,undefined", "-fno-sanitize-recover=all"])
		compile_builder(scratch / "optimised", ["-O2"])
		_, sanitised = run_builder(scratch / "sanitised", jobs, checked)
		fields_ms, rows = run_builder(scratch / "optimised", jobs, timed)
		rejected = run_builder(scratch / "optimised", [("diffuse", (0, 0, 3, 2, 0), "-"), ("diffuse", (0, 0, 0, 0, 0), "-"),
			("normal", (0, 0, 3, 1, 0), "-"), ("diffuse", (1, 0, 3, 1, 1), "-"),
			("diffuse", (6, 0, 0, 0, 1), "-"), ("normal", (6, 0, 0, 0, 1), "-")], timed)[1]
		assert all(not row["built"] for row in rejected), "shipped or invalid states must not build"
		checker = Checker()
		for row, again, (kind, state, path) in zip(rows, sanitised, jobs):
			assert row["built"] and again["built"], row
			assert Path(row["file"]).read_bytes() == Path(again["file"]).read_bytes(), (row["file"], "optimised and sanitised builds differ")
			suffix = "n" if kind == "normal" else "d"
			clean = TEXTURES / (f"horse_body_{suffix}.dds" if state[0] == 0 else f"horse_body_{COATS[state[0]]}_{suffix}.dds")
			try:
				row.update(checker.check(row, clean, Path(path) if path != "-" else None))
			except AssertionError as error:
				failures.append(f"{kind} {state}: {error}")
				continue
			floor = (RECIPE_PSNR if kind == "diffuse" else NORMAL_RECIPE_PSNR)
			if row["recipe_psnr"] < floor:
				failures.append(f"{kind} {state}: recipe PSNR {row['recipe_psnr']:.2f} < {floor}")
			if have_baked:
				floor = BAKED_PSNR if kind == "diffuse" else NORMAL_BAKED_PSNR
				if row["psnr_all"] < floor:
					failures.append(f"{kind} {state}: baked PSNR {row['psnr_all']:.2f} < {floor}")
	print(f"field load and mip pyramids: {fields_ms:.0f} ms, once per worker session")
	print(f"{'state':<30} {'ms':>7} {'blocks':>8} {'recipe':>7} {'baked':>7} {'top':>7} {'kept':>6}")
	for row in rows:
		coat, d, e, i, s = row["state"]
		name = f"{row['kind'][0]} {COATS[coat] if row['kind'] == 'diffuse' else 'normal'} d{d} w{e} i{i} s{s}"
		print(f"{name:<30} {row['ms']:7.1f} {row['encoded']:8d} {row['recipe_psnr']:7.2f} "
			f"{row.get('psnr_all', float('nan')):7.2f} {row.get('psnr_top', float('nan')):7.2f} {row.get('extra_blocks', float('nan')) * 100:5.1f}%")
	for index, coat in enumerate(COATS):
		subset = [row for row in rows if row["kind"] == "diffuse" and row["state"][0] == index]
		print(f"{coat:<9} recipe {summary(subset, 'recipe_psnr')} dB, baked {summary(subset, 'psnr_all')} dB, "
			f"build {min(r['ms'] for r in subset):.0f}..{max(r['ms'] for r in subset):.0f} ms")
	subset = [row for row in rows if row["kind"] == "normal"]
	print(f"normals   recipe {summary(subset, 'recipe_psnr')} dB, baked {summary(subset, 'psnr_all')} dB, "
		f"build {min(r['ms'] for r in subset):.0f}..{max(r['ms'] for r in subset):.0f} ms")
	if have_baked:
		#texconv often re-emits the clean bytes for a block whose mask barely touches it
		print(f"blocks re-encoded here that the baked file left byte-identical: up to {max(r['extra_blocks'] for r in rows) * 100:.1f}% of re-encoded blocks")
	if failures:
		print("\n".join(failures))
		raise SystemExit(f"{len(failures)} failures")
	print(f"passed: {len(rows)} states, layout, untouched blocks, PIL block decisions, recipe"
		+ (", baked comparison" if have_baked else ""))


if __name__ == "__main__":
	main()
