#!/usr/bin/env python3
"""Ogg twins for the audio profiles' samples. A wav only the audio ini names is encoded as an ogg of the same sample
count, so a loop keeps its length, the ogg takes its place in the mod and the wav goes to a backup folder outside the
repo."""

import argparse
import re
import shutil
import struct
import subprocess
import sys
import tempfile
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
INI = ROOT / "config/NewVegasDrivablesAudio.ini"
SOURCE = ROOT / "mod"
DEPLOYED = Path("/mnt/d/Modding/VNV/mods/New Vegas Drivables")
#the wavs taken out of the repo, in the mod's own layout
BACKUP = Path("/mnt/d/plugins/_backups/DrivablesNVSE-sound-wav")
#libvorbis quality, 6 is about 100 kbit/s for 44.1 kHz mono
QUALITY = 6
SAMPLE = re.compile(r"Data\\(Sound\\[^,;\r\n]+?\.wav)", re.IGNORECASE)
#source that asks the game for sounds by path, outside the profile voices these requests carry no ogg flag
CALLERS = ("audio", "drivables", "src", "commands", "camera", "dynamics")


def profiles():
	"""Every profile's name with the mod-relative wav paths its section names, in order, once each."""
	found, section = {}, None
	for line in INI.read_text(encoding="utf-8", errors="ignore").splitlines():
		header = re.match(r"\s*\[AudioProfile\.(.+?)\]", line)
		if header:
			section = found.setdefault(header.group(1), [])
			continue
		if re.match(r"\s*\[", line):
			section = None
		if section is None:
			continue
		for match in SAMPLE.finditer(line):
			path = match.group(1).replace("\\", "/")
			if path.lower() not in (known.lower() for known in section):
				section.append(path)
	return found


def profile_samples(name):
	return profiles().get(name, [])


def other_requests():
	"""Lower case text of everything besides the audio ini that can name a sound file."""
	text = []
	for folder in CALLERS:
		for path in (ROOT / folder).rglob("*"):
			if path.suffix in (".cpp", ".h"):
				text.append(path.read_text(encoding="utf-8", errors="ignore").lower())
	for folder in ("config", "mod/config"):
		for path in (ROOT / folder).rglob("*.ini"):
			if path != INI:
				text.append(path.read_text(encoding="utf-8", errors="ignore").lower())
	return "\n".join(text).replace("\\\\", "\\").replace("/", "\\")


def only_profile(samples):
	"""The samples nothing but the audio ini names, by folder and file or by a folder another setting plays from."""
	text = other_requests()

	def elsewhere(path):
		parts = path.lower().split("/")
		folder = re.escape("\\".join(parts[-3:-1]) + "\\") + r"[ \t]*$"
		return "\\".join(parts[-2:]) in text or re.search(folder, text, re.M) is not None

	return [path for path in samples if not elsewhere(path)]


def on_disk(root, relative):
	"""The file under root whatever the case of its folders, None when it is not there."""
	path = root
	for part in relative.split("/"):
		match = [entry for entry in path.iterdir() if entry.name.lower() == part.lower()] if path.is_dir() else []
		if not match:
			return None
		path = match[0]
	return path


def twin_of(relative):
	return relative[:-4] + ".ogg"


def master(relative, backup=BACKUP):
	"""A sample's wav, in the repo while it ships as one, in the backup once its twin does."""
	return on_disk(SOURCE, relative) or on_disk(backup, relative)


def shipped_master(relative):
	"""The wav of a sample the mod ships once, as itself or as a twin of the same length."""
	wav, twin = on_disk(SOURCE, relative), on_disk(SOURCE, twin_of(relative))
	if bool(wav) == bool(twin):
		raise ValueError(f"{relative} ships once, as a wav or as its twin")
	source = master(relative)
	if twin and (not source or ogg_frames(twin) != wav_frames(source)):
		raise ValueError(f"{relative} and its twin differ in length")
	return source


def wav_frames(path):
	data = path.read_bytes()
	position, block, size = 12, 0, 0
	while position + 8 <= len(data):
		chunk, length = data[position:position + 4], struct.unpack_from("<I", data, position + 4)[0]
		if chunk == b"fmt ":
			block = struct.unpack_from("<H", data, position + 20)[0]
		elif chunk == b"data":
			size = min(length, len(data) - position - 8)
		position += 8 + length + (length & 1)
	if not block or not size:
		raise ValueError(f"{path.name}: no pcm data")
	return size // block


def ogg_frames(path):
	"""The stream's length as the game's decoder reads it, the last page's position."""
	data = path.read_bytes()
	position, last = 0, None
	while True:
		page = data.find(b"OggS", position)
		if page < 0 or page + 27 > len(data):
			break
		segments = data[page + 26]
		last = struct.unpack_from("<q", data, page + 6)[0], data[page + 5]
		position = page + 27 + segments + sum(data[page + 27:page + 27 + segments])
	if not last or not last[1] & 4:
		raise ValueError(f"{path.name}: no end of stream page")
	return last[0]


def encode(source, target):
	subprocess.run(["ffmpeg", "-v", "error", "-y", "-i", str(source), "-map_metadata", "-1", "-c:a", "libvorbis",
		"-q:a", str(QUALITY), str(target)], check=True)
	frames = wav_frames(source)
	decoded = ogg_frames(target)
	if decoded != frames:
		raise ValueError(f"{source.name}: {frames} frames in, {decoded} out")


def place(root, relative):
	"""Where a mod-relative path lives under root, on its existing folders whatever their case."""
	folder = on_disk(root, relative.rsplit("/", 1)[0])
	return (folder if folder else root / relative.rsplit("/", 1)[0]) / relative.rsplit("/", 1)[1]


def restore(samples, backup):
	count = 0
	for relative in samples:
		saved = on_disk(backup, relative)
		if not saved:
			print(f"not in the backup: {relative}", file=sys.stderr)
			continue
		for root in (SOURCE, DEPLOYED):
			target = place(root, relative)
			target.parent.mkdir(parents=True, exist_ok=True)
			shutil.copy2(saved, target)
			place(root, twin_of(relative)).unlink(missing_ok=True)
		count += 1
	print(f"restored {count} wavs")
	return 0 if count == len(samples) else 1


def main():
	parser = argparse.ArgumentParser(description=__doc__)
	parser.add_argument("profile", nargs="*", help="audio profile names, the part after AudioProfile. in the audio ini")
	parser.add_argument("--all", action="store_true", help="every profile in the audio ini")
	parser.add_argument("--apply", action="store_true", help="replace the repo's wavs with their ogg twins")
	parser.add_argument("--backup", type=Path, default=BACKUP, help="folder that keeps each wav taken out of the repo")
	parser.add_argument("--deploy", action="store_true", help="put the twins in the mod folder and take its wavs out")
	parser.add_argument("--restore", action="store_true", help="put the backed up wavs back and take the twins out")
	args = parser.parse_args()
	known = profiles()
	names = list(known) if args.all else args.profile
	samples = []
	for name in names:
		if name not in known:
			print(f"no AudioProfile.{name} in the audio ini", file=sys.stderr)
			return 1
		samples += [path for path in known[name] if path.lower() not in (seen.lower() for seen in samples)]
	if not samples:
		print("no samples named", file=sys.stderr)
		return 1
	kept = len(samples)
	samples = only_profile(samples)
	kept -= len(samples)
	if args.restore:
		return restore(samples, args.backup)
	before = after = encoded = 0
	missing = []
	with tempfile.TemporaryDirectory() as scratch:
		for index, relative in enumerate(samples):
			wav = on_disk(SOURCE, relative)
			twin = place(SOURCE, twin_of(relative))
			if wav:
				built = Path(scratch) / f"{index}.ogg"
				encode(wav, built)
				before += wav.stat().st_size
				after += built.stat().st_size
				encoded += 1
				if args.apply:
					saved = place(args.backup, relative)
					#a wav already saved is never replaced
					if not saved.exists():
						saved.parent.mkdir(parents=True, exist_ok=True)
						shutil.copy2(wav, saved)
					shutil.copy2(built, twin)
					wav.unlink()
			elif not twin.exists():
				missing.append(relative)
				continue
			if args.deploy and twin.exists():
				live = place(DEPLOYED, twin_of(relative))
				live.parent.mkdir(parents=True, exist_ok=True)
				shutil.copy2(twin, live)
				place(DEPLOYED, relative).unlink(missing_ok=True)
	verb = "encoded" if args.apply else "would encode"
	print(f"{verb} {encoded} of {len(samples)} samples, {before >> 20} MB of wav to {after >> 20} MB of ogg")
	if kept:
		print(f"{kept} samples keep their wav, other code or config asks for them by name")
	for relative in missing:
		print(f"neither wav nor ogg in the repo: {relative}", file=sys.stderr)
	return 1 if missing else 0


if __name__ == "__main__":
	sys.exit(main())
