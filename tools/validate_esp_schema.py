#!/usr/bin/env python3
"""Validate binary ESP/ESM top-level GRUP layout and FNVEdit subrecord schemas."""
import argparse
import collections
import json
import struct
import zlib
from pathlib import Path

from make_esp import (
	DEFAULT_DIST,
	EDID_REQUIRED,
	ENGINE_GROUP_ORDER,
	SUBRECORD_ORDER,
	manifest_records,
	validate_record_subrecords,
)

ROOT = Path(__file__).resolve().parents[1]
DEFAULT_MANIFEST = ROOT / "tools/esp_manifest.json"
DEFAULT_LONG15_MANIFEST = ROOT / "tools/industrial_long15_manifest.json"
DEFAULT_LONG15_PATCH = ROOT / "optional/Long15/New Vegas Drivables - Long15.esp"
DEFAULT_FNV_ESM = Path("/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data/FalloutNV.esm")


def iter_binary_records(data, start=0, end=None, skip_bad_zlib=False):
	if end is None:
		end = len(data)
	pos = start
	while pos < end:
		sig = data[pos:pos + 4].decode("ascii", "replace")
		size = struct.unpack_from("<I", data, pos + 4)[0]
		if sig == "GRUP":
			yield from iter_binary_records(data, pos + 24, pos + size, skip_bad_zlib)
			pos += size
		else:
			flags, form_id = struct.unpack_from("<II", data, pos + 8)
			body = data[pos + 24:pos + 24 + size]
			if (flags & 0x40000) and sig != "TES4" and size > 4:
				try:
					body = zlib.decompress(body[4:])
				except zlib.error:
					if skip_bad_zlib:
						pos += 24 + size
						continue
					raise
			subs = []
			at = 0
			extended = None
			while at < len(body):
				kind = body[at:at + 4].decode("ascii", "replace")
				length = struct.unpack_from("<H", body, at + 4)[0]
				if kind == "XXXX":
					extended = struct.unpack_from("<I", body, at + 6)[0]
					at += 6 + length
					continue
				if extended is not None:
					length, extended = extended, None
				subs.append({"type": kind, "size": length})
				at += 6 + length
			if at != len(body):
				raise ValueError(f"{sig} {form_id:08X} has truncated subrecords")
			yield sig, form_id, flags, subs
			pos += 24 + size


def check_top_groups(data, label):
	if data[:4] != b"TES4":
		raise ValueError(f"{label}: missing TES4 header")
	pos = 24 + struct.unpack_from("<I", data, 4)[0]
	rank = {sig: idx for idx, sig in enumerate(ENGINE_GROUP_ORDER)}
	seen = set()
	last_rank = -1
	count = 0
	while pos < len(data):
		if data[pos:pos + 4] != b"GRUP":
			raise ValueError(f"{label}: expected GRUP at 0x{pos:X}")
		size = struct.unpack_from("<I", data, pos + 4)[0]
		sig = data[pos + 8:pos + 12].decode("ascii", "replace")
		gtype = struct.unpack_from("<I", data, pos + 12)[0]
		if gtype != 0:
			raise ValueError(f"{label}: top-level group {sig} has type {gtype}")
		if size <= 24:
			raise ValueError(f"{label}: empty top-level group {sig}")
		if sig in seen:
			raise ValueError(f"{label}: duplicate top-level group {sig}")
		seen.add(sig)
		r = rank.get(sig, len(rank))
		if r < last_rank:
			raise ValueError(f"{label}: top-level group {sig} is out of engine order")
		last_rank = r
		pos += size
		count += 1
	if pos != len(data):
		raise ValueError(f"{label}: trailing bytes after top-level groups")
	return count


def check_binary_plugin(path, check_refr=False):
	data = path.read_bytes()
	groups = check_top_groups(data, path.name)
	checked = 0
	for sig, form_id, _, subs in iter_binary_records(data):
		if sig == "TES4":
			continue
		checked += 1
		if sig == "REFR" and not check_refr:
			continue
		if sig in EDID_REQUIRED or sig in SUBRECORD_ORDER or sig == "REFR":
			validate_record_subrecords({"signature": sig, "form_id": f"{form_id:08X}", "subrecords": subs})
	return groups, checked


def check_manifest_records(path):
	manifest = json.loads(path.read_text(encoding="utf-8"))
	count = 0
	for rec in manifest_records(manifest):
		validate_record_subrecords(rec)
		count += 1
	return count


def check_against_fnv(plugin_path, fnv_path):
	fnv = fnv_path.read_bytes()
	valid = collections.defaultdict(set)
	pairs = collections.defaultdict(set)
	for sig, _, _, subs in iter_binary_records(fnv, skip_bad_zlib=True):
		seen = []
		for sub in subs:
			kind = sub["type"]
			valid[sig].add(kind)
			for prev in seen:
				if prev != kind:
					pairs[sig].add((prev, kind))
			if kind not in seen:
				seen.append(kind)
	#valid in fnvedit wbDefinitionsFNV.pas even if unused in base FalloutNV.esm
	valid["CONT"].add("MODS")
	valid["NAVM"].add("EDID")

	data = plugin_path.read_bytes()
	for sig, form_id, _, subs in iter_binary_records(data):
		if sig == "TES4":
			continue
		seq = [s["type"] for s in subs]
		for kind in seq:
			if kind not in valid[sig]:
				raise ValueError(f"{plugin_path.name}: {sig} {form_id:08X} has unknown subrecord {kind}")
		if sig == "REFR":
			continue
		for i in range(len(seq)):
			for j in range(i + 1, len(seq)):
				a, b = seq[i], seq[j]
				if a != b and (b, a) in pairs[sig] and (a, b) not in pairs[sig]:
					raise ValueError(f"{plugin_path.name}: {sig} {form_id:08X} has reversed subrecords {a} before {b}")


def self_test():
	cases = [
		("STAT FULL", {"signature": "STAT", "form_id": "01000B1B", "subrecords": [{"type": "EDID"}, {"type": "OBND"}, {"type": "FULL"}, {"type": "MODL"}]}),
		("QUST order", {"signature": "QUST", "form_id": "01000B53", "subrecords": [{"type": "EDID"}, {"type": "FULL"}, {"type": "SCRI"}, {"type": "DATA"}]}),
		("ACTI order", {"signature": "ACTI", "form_id": "01000D48", "subrecords": [{"type": "EDID"}, {"type": "OBND"}, {"type": "MODL"}, {"type": "FULL"}]}),
		("IDLE order", {"signature": "IDLE", "form_id": "01000D4A", "subrecords": [{"type": "ANAM"}, {"type": "DATA"}, {"type": "EDID"}, {"type": "MODL"}]}),
		("EXPL order", {"signature": "EXPL", "form_id": "01000B39", "subrecords": [{"type": "EDID"}, {"type": "OBND"}, {"type": "MODL"}, {"type": "DATA"}, {"type": "MNAM"}]}),
		("GLOB missing EDID", {"signature": "GLOB", "form_id": "01000E81", "subrecords": [{"type": "FNAM"}, {"type": "FLTV"}]}),
		("LVLI missing EDID", {"signature": "LVLI", "form_id": "01000E80", "subrecords": [{"type": "OBND"}, {"type": "LVLD"}]}),
		("CONT order", {"signature": "CONT", "form_id": "01000B24", "subrecords": [{"type": "EDID"}, {"type": "OBND"}, {"type": "MODL"}, {"type": "DATA"}, {"type": "FULL"}]}),
		("WEAP NNAM after DATA", {"signature": "WEAP", "form_id": "01000C74", "subrecords": [{"type": "EDID"}, {"type": "OBND"}, {"type": "INAM"}, {"type": "DATA"}, {"type": "NNAM"}]}),
		("CREA BNAM before TNAM", {"signature": "CREA", "form_id": "01000E84", "subrecords": [{"type": "EDID"}, {"type": "DATA"}, {"type": "BNAM"}, {"type": "TNAM"}]}),
		("NPC_ SNAM after DATA", {"signature": "NPC_", "form_id": "0147B478", "subrecords": [{"type": "EDID"}, {"type": "ACBS"}, {"type": "DATA"}, {"type": "SNAM"}]}),
		("NPC_ CNTO after DATA", {"signature": "NPC_", "form_id": "0147B480", "subrecords": [{"type": "EDID"}, {"type": "ACBS"}, {"type": "DATA"}, {"type": "CNTO"}]}),
		("REFR XESP after DATA", {"signature": "REFR", "form_id": "00157C91", "subrecords": [{"type": "NAME"}, {"type": "DATA"}, {"type": "XESP"}]}),
		("REFR XSCL before XESP", {"signature": "REFR", "form_id": "010078EB", "subrecords": [{"type": "NAME"}, {"type": "XSCL"}, {"type": "XESP"}, {"type": "DATA"}]}),
	]
	for label, item in cases:
		try:
			validate_record_subrecords(item)
		except ValueError:
			continue
		raise AssertionError(f"guard accepted bad record: {label}")
	return len(cases)


def main():
	parser = argparse.ArgumentParser(description=__doc__)
	parser.add_argument("--esp", type=Path, default=DEFAULT_DIST)
	parser.add_argument("--manifest", type=Path, default=DEFAULT_MANIFEST)
	parser.add_argument("--long15", type=Path, default=DEFAULT_LONG15_PATCH)
	parser.add_argument("--long15-manifest", type=Path, default=DEFAULT_LONG15_MANIFEST)
	parser.add_argument("--against-fnv", type=Path, nargs="?", const=DEFAULT_FNV_ESM, default=None)
	parser.add_argument("--self-test", action="store_true")
	args = parser.parse_args()

	groups, checked = check_binary_plugin(args.esp, check_refr=False)
	man_count = check_manifest_records(args.manifest)
	l15_groups, l15_checked = check_binary_plugin(args.long15, check_refr=True)
	l15_man = check_manifest_records(args.long15_manifest)
	if args.against_fnv is not None:
		check_against_fnv(args.esp, args.against_fnv)
		check_against_fnv(args.long15, args.against_fnv)
	rejected = self_test() if args.self_test else 0
	print(
		f"schema passed: {args.esp.name} ({groups} groups, {checked} binary / {man_count} manifest records), "
		f"{args.long15.name} ({l15_groups} groups, {l15_checked} binary / {l15_man} manifest records)"
		+ (f", cross-checked vs {args.against_fnv.name}" if args.against_fnv else "")
		+ (f", {rejected} negative self-tests rejected" if args.self_test else "")
	)


if __name__ == "__main__":
	main()
