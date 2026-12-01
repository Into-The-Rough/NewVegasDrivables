#!/usr/bin/env python3
#transplants a race world ESM into New Vegas Drivables.esm: every form the ESM owns is renumbered by a
#fixed offset into a reserved block, its top groups become blobs the manifest appends, the ESP
#header gets the ESM flag, the course files follow the new ids and the world's assets move over.
#  python3 tools/embed_world.py --name mojave_cycle --source "D:\...\MojaveCycleCircuit.esm" --offset 0x10000 --routes mojave_cycle mojave_steeplechase
#a source base record whose signature and editor id match a DrivablesNVSE record is a placeholder:
#it is dropped and every reference to it lands on the DrivablesNVSE record
import argparse
import hashlib
import json
import shutil
import struct
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
from make_esp import build_esp, blob_records, update_metadata, write_atomic, DEFAULT_MANIFEST, DEFAULT_DIST, DEFAULT_DEPLOY, NAVI_MASTER

BLOBS = ROOT / "dist/world_blobs"
MOD = ROOT / "mod"
TARGET = "New Vegas Drivables.esm"
COMPRESSED = 0x40000
LABEL_IS_FORM = (1, 6, 7, 8, 9, 10)

#subrecords that hold form ids, as (offset, stride) runs over the data or a parser name
FORM_FIELDS = {
	("GLOB", "FLTV"): [],
	("SCPT", "SCRO"): [(0, 4)], ("SCPT", "SCRV"): [],
	("QUST", "SCRI"): [(0, 4)],
	("LVLC", "LVLO"): [(4, 4)], ("LVLC", "LVLD"): [], ("LVLC", "LVLF"): [],
	("CREA", "SPLO"): [(0, 4)], ("CREA", "EITM"): [(0, 4)],
	("CREA", "SNAM"): [(0, 4)], ("CREA", "INAM"): [(0, 4)],
	("CREA", "VTCK"): [(0, 4)], ("CREA", "TPLT"): [(0, 4)],
	("CREA", "SCRI"): [(0, 4)], ("CREA", "PKID"): [(0, 4)],
	("CREA", "CNTO"): [(0, 4)], ("CREA", "COED"): [(0, 4), (4, 4)],
	("CREA", "ZNAM"): [(0, 4)], ("CREA", "PNAM"): [(0, 4)],
	("CREA", "CSCR"): [(0, 4)], ("CREA", "CNAM"): [(0, 4)], ("CREA", "LNAM"): [(0, 4)],
	("CREA", "NIFZ"): [], ("CREA", "NIFT"): [], ("CREA", "RNAM"): [],
	("CREA", "BNAM"): [], ("CREA", "WNAM"): [],
	("WRLD", "WNAM"): [(0, 4)], ("WRLD", "CNAM"): [(0, 4)], ("WRLD", "NAM2"): [(0, 4)],
	("WRLD", "NAM3"): [(0, 4)], ("WRLD", "ZNAM"): [(0, 4)], ("WRLD", "INAM"): [(0, 4)],
	("CELL", "LTMP"): [(0, 4)], ("CELL", "XCLR"): "array", ("CELL", "XCIM"): [(0, 4)],
	("CELL", "XCCM"): [(0, 4)], ("CELL", "XCWT"): [(0, 4)], ("CELL", "XOWN"): [(0, 4)],
	("CELL", "XCAS"): [(0, 4)], ("CELL", "XCMO"): [(0, 4)],
	("LAND", "BTXT"): [(0, 4)], ("LAND", "ATXT"): [(0, 4)],
	("NAVM", "DATA"): [(0, 4)], ("NAVM", "NVEX"): [(4, 10)], ("NAVM", "NVDP"): [(0, 8)],
	("NAVI", "NVMI"): [(4, 4), (8, 4)], ("NAVI", "NVCI"): "navi_connections",
	("REFR", "NAME"): [(0, 4)], ("REFR", "XTEL"): [(0, 4)], ("REFR", "XESP"): [(0, 4)],
	("REFR", "XOWN"): [(0, 4)], ("REFR", "XLKR"): "array", ("REFR", "XLOC"): [(4, 4)],
	("REFR", "XPWR"): [(0, 4)], ("REFR", "XEMI"): [(0, 4)], ("REFR", "XMBR"): [(0, 4)],
	("REFR", "XRTM"): [(0, 4)], ("REFR", "XNDP"): [(0, 4)], ("REFR", "XAPR"): [(0, 4)],
	("REFR", "XDCR"): [(0, 4)], ("REFR", "XLTW"): "array", ("REFR", "XPOD"): [(0, 4), (4, 4)],
	("REFR", "XRDO"): [(12, 4)], ("REFR", "XLCM"): [], ("REFR", "XRDS"): [],
	("ACHR", "NAME"): [(0, 4)], ("ACHR", "XESP"): [(0, 4)], ("ACHR", "XOWN"): [(0, 4)],
	("ACHR", "XLKR"): "array", ("ACHR", "INAM"): [(0, 4)], ("ACHR", "XMRC"): [(0, 4)],
	("ACHR", "XEZN"): [(0, 4)], ("ACHR", "XRTM"): [(0, 4)],
	("ACRE", "NAME"): [(0, 4)], ("ACRE", "XESP"): [(0, 4)], ("ACRE", "XOWN"): [(0, 4)],
	("ACRE", "XLKR"): "array", ("ACRE", "INAM"): [(0, 4)], ("ACRE", "XMRC"): [(0, 4)],
	("ACRE", "XEZN"): [(0, 4)], ("ACRE", "XRTM"): [(0, 4)],
	("ACTI", "SCRI"): [(0, 4)], ("ACTI", "SNAM"): [(0, 4)], ("ACTI", "VNAM"): [(0, 4)],
	("ACTI", "INAM"): [(0, 4)], ("ACTI", "RNAM"): [(0, 4)], ("ACTI", "WNAM"): [(0, 4)],
	("STAT", "RNAM"): [(0, 4)],
	("NPC_", "TPLT"): [(0, 4)], ("NPC_", "RNAM"): [(0, 4)], ("NPC_", "CNAM"): [(0, 4)],
	("NPC_", "ZNAM"): [(0, 4)], ("NPC_", "HNAM"): [(0, 4)], ("NPC_", "ENAM"): [(0, 4)],
	("NPC_", "PNAM"): "array", ("NPC_", "CNTO"): [(0, 4)], ("NPC_", "SNAM"): [(0, 4)],
	("NPC_", "INAM"): [(0, 4)], ("NPC_", "VTCK"): "array", ("NPC_", "SCRI"): [(0, 4)],
	("NPC_", "PKID"): [(0, 4)], ("NPC_", "SPLO"): [(0, 4)], ("NPC_", "EITM"): [(0, 4)],
	("NPC_", "COED"): [(0, 4), (4, 4)],
	("PACK", "PLDT"): [(4, 4)], ("PACK", "PLD2"): [(4, 4)], ("PACK", "PTDT"): [(4, 4)],
	("PACK", "PTD2"): [(4, 4)], ("PACK", "IDLA"): "array", ("PACK", "CNAM"): [(0, 4)],
	("PACK", "PKPT"): [], ("PACK", "CTDA"): "condition",
	("CSTY", "CSTD"): [],
	("WTHR", "\x00IAD"): [(0, 4)], ("WTHR", "\x01IAD"): [(0, 4)], ("WTHR", "\x02IAD"): [(0, 4)],
	("WTHR", "\x03IAD"): [(0, 4)], ("WTHR", "\x04IAD"): [(0, 4)], ("WTHR", "\x05IAD"): [(0, 4)],
	("WTHR", "SNAM"): [(0, 4)],
	("CLMT", "WLST"): [(0, 12), (8, 12)],
	("WTHR", "CNAM"): [], ("WTHR", "ANAM"): [], ("WTHR", "BNAM"): [], ("WTHR", "LNAM"): [],
	("WTHR", "ONAM"): [], ("WTHR", "PNAM"): [], ("WTHR", "NAM0"): [], ("WTHR", "FNAM"): [],
	("WTHR", "INAM"): [], ("WTHR", "DATA"): [], ("WTHR", "DNAM"): [], ("WTHR", "MODL"): [],
	("WTHR", "MODT"): [], ("CLMT", "FNAM"): [], ("CLMT", "GNAM"): [], ("CLMT", "TNAM"): [],
}
#xEdit wbDefinitionsFNV: image-space curves contain values, only the optional sounds are forms
for tag in ("BNAM", "VNAM", "TNAM", "NAM3", "RNAM", "SNAM", "UNAM", "NAM1", "NAM2", "WNAM", "XNAM", "YNAM", "NAM4"):
	FORM_FIELDS[("IMAD", tag)] = []
for index in range(21):
	for base in (0, 64):
		FORM_FIELDS[("IMAD", chr(base + index) + "IAD")] = []
for tag in ("RDSD", "RDSI"):
	FORM_FIELDS[("IMAD", tag)] = [(0, 4)]
#subrecords any record may carry with no form ids, listed so unknown ones are the only surprise
PLAIN = {"EDID", "FULL", "OBND", "MODL", "MODB", "MODT", "MODS", "MODD", "DATA", "XCLC", "XCLL", "XCLW",
	"XNAM", "LNAM", "DNAM", "MNAM", "NAM0", "NAM9", "NNAM", "ONAM", "OFST", "NAM4", "ICON", "MICO",
	"VNML", "VHGT", "VCLR", "VTXT", "NVER", "NVVX", "NVTR", "NVCA", "NVGD", "XSCL", "XMRK", "FNAM",
	"TNAM", "XRGD", "XRGB", "XPRD", "XPPA", "XCNT", "XHLP", "XRAD", "XIBS", "XACT", "XATO", "XCLP",
	"XPRM", "XTRI", "XMBO", "XSED", "ACBS", "AIDT", "EAMT", "FGGS", "FGGA", "FGTS", "HCLR", "NAM5",
	"NAM6", "NAM7", "PKDT", "PSDT", "PKW3", "PKE2", "PKFD", "PKPT", "PKED", "PKAM", "PUID", "PKDD",
	"POBA", "INAM", "SCHR", "SCDA", "SCTX", "SLSD", "SCVR", "POEA", "POCA", "CSTD", "CSAD", "CSSD",
	"XCET", "XCMT", "IMPF", "XRNK", "XCNT", "XLRT", "XCHG", "XAMT", "XAMC", "XLIB", "XLCM", "XRDS",
	"XMRK", "XSRF", "XSRD", "PNAM", "XCLC", "XCLW", "NAM1", "NAM2", "NAM3", "XLRL", "XLOD"}


def digest(data):
	return hashlib.sha256(data).hexdigest()


class Remapper:
	def __init__(self, own_index, low_min, low_max, offset, adopted=None):
		self.own_index, self.low_min, self.low_max, self.offset = own_index, low_min, low_max, offset
		self.adopted = adopted or {}
		self.unknown = set()
		self.remapped = 0
		self.zero_globals = set()

	def map_id(self, form_id):
		if form_id >> 24 != self.own_index:
			return form_id
		if form_id in self.adopted:
			return self.adopted[form_id]
		low = form_id & 0xFFFFFF
		if not self.low_min <= low <= self.low_max:
			raise ValueError(f"form {form_id:08X} is outside the source's own range")
		self.remapped += 1
		return (self.own_index << 24) | (low + self.offset)

	def map_at(self, data, offset):
		value = struct.unpack_from("<I", data, offset)[0]
		struct.pack_into("<I", data, offset, self.map_id(value))

	def map_sub(self, record_type, sub_type, data):
		data = bytearray(data)
		spec = FORM_FIELDS.get((record_type, sub_type))
		if spec is None:
			if sub_type not in PLAIN:
				self.unknown.add((record_type, sub_type))
			return bytes(data)
		if spec == "array":
			for offset in range(0, len(data) - 3, 4):
				self.map_at(data, offset)
		elif spec == "navi_connections":
			#navmesh id, then three counted lists of navmesh ids
			self.map_at(data, 0)
			pos = 4
			for _ in range(3):
				count = struct.unpack_from("<I", data, pos)[0]
				pos += 4
				for _ in range(count):
					self.map_at(data, pos)
					pos += 4
			if pos != len(data):
				raise ValueError("NVCI layout differs from navmesh, three counted lists")
		elif spec == "condition":
			#CTDA: type, pad, value, function, params. only reference params are forms and the
			#generated worlds carry no conditions, so any present is a stop
			raise ValueError("conditions are not remapped yet")
		else:
			for offset, stride in spec:
				pos = offset
				while pos + 4 <= len(data):
					self.map_at(data, pos)
					if stride <= 4:
						break
					pos += stride
		return bytes(data)


def walk(raw, remap, start, end, out):
	pos = start
	while pos < end:
		signature = raw[pos:pos + 4]
		size = struct.unpack_from("<I", raw, pos + 4)[0]
		if signature == b"GRUP":
			label = bytearray(raw[pos + 8:pos + 12])
			kind = struct.unpack_from("<i", raw, pos + 12)[0]
			if kind in LABEL_IS_FORM:
				remap.map_at(label, 0)
			body = bytearray()
			walk(raw, remap, pos + 24, pos + size, body)
			out += b"GRUP" + struct.pack("<I", 24 + len(body)) + bytes(label) + raw[pos + 12:pos + 24] + body
			pos += size
			continue
		flags, form_id = struct.unpack_from("<II", raw, pos + 8)
		if form_id in remap.adopted:
			pos += 24 + size
			continue
		if flags & COMPRESSED:
			raise ValueError(f"{signature.decode()} {form_id:08X} is compressed")
		record_type = signature.decode("ascii")
		body = raw[pos + 24:pos + 24 + size]
		rebuilt = bytearray()
		sub_pos = 0
		edid = ""
		while sub_pos < len(body):
			sub_type = body[sub_pos:sub_pos + 4].decode("ascii")
			sub_size = struct.unpack_from("<H", body, sub_pos + 4)[0]
			data = body[sub_pos + 6:sub_pos + 6 + sub_size]
			if sub_type == "XXXX":
				raise ValueError("XXXX long subrecords are not handled")
			data = remap.map_sub(record_type, sub_type, data)
			if sub_type == "EDID":
				edid = data.rstrip(b"\0").decode("ascii")
			if record_type == "GLOB" and sub_type == "FLTV" and edid in remap.zero_globals:
				data = struct.pack("<f", 0)
			rebuilt += sub_type.encode("ascii") + struct.pack("<H", len(data)) + data
			sub_pos += 6 + sub_size
		header = bytearray(raw[pos:pos + 24])
		struct.pack_into("<I", header, 4, len(rebuilt))
		struct.pack_into("<I", header, 12, remap.map_id(form_id))
		out += bytes(header) + bytes(rebuilt)
		pos += 24 + size


def split_top_groups(raw):
	#returns {signature: content bytes without the top group header}, tes4 skipped
	pos = 0
	size = struct.unpack_from("<I", raw, 4)[0]
	assert raw[:4] == b"TES4"
	pos += 24 + size
	groups = {}
	while pos < len(raw):
		assert raw[pos:pos + 4] == b"GRUP"
		size = struct.unpack_from("<I", raw, pos + 4)[0]
		signature = raw[pos + 8:pos + 12].decode("ascii")
		assert struct.unpack_from("<i", raw, pos + 12)[0] == 0
		if size > 24:
			groups[signature] = groups.get(signature, b"") + raw[pos + 24:pos + size]
		pos += size
	return groups


def adoptions(raw, manifest):
	#source records whose signature and editor id already exist in the manifest, source id to manifest id
	known = {(r["signature"], r.get("editor_id")): int(r["form_id"], 16) for g in manifest["groups"] for r in g["records"] if r.get("editor_id")}
	out = {}
	pos = 24 + struct.unpack_from("<I", raw, 4)[0]
	while pos < len(raw):
		size = struct.unpack_from("<I", raw, pos + 4)[0]
		end, inner = pos + size, pos + 24
		while inner < end:
			signature, rsize = raw[inner:inner + 4].decode("ascii"), struct.unpack_from("<I", raw, inner + 4)[0]
			if signature == "GRUP":
				break
			form_id = struct.unpack_from("<I", raw, inner + 12)[0]
			body = raw[inner + 24:inner + 24 + rsize]
			if body[:4] == b"EDID":
				edid = body[6:6 + struct.unpack_from("<H", body, 4)[0]].rstrip(b"\0").decode("ascii")
				target = known.get((signature, edid))
				if target is not None:
					out[form_id] = target
			inner += 24 + rsize
		pos = end
	return out


def source_range(raw):
	#the plugin's own records live under index len(masters), ids from the lowest to the highest seen
	size = struct.unpack_from("<I", raw, 4)[0]
	body = raw[24:24 + size]
	masters = []
	pos = 0
	while pos < len(body):
		sub_type, sub_size = body[pos:pos + 4], struct.unpack_from("<H", body, pos + 4)[0]
		if sub_type == b"MAST":
			masters.append(body[pos + 6:pos + 6 + sub_size].rstrip(b"\0").decode())
		pos += 6 + sub_size
	own = len(masters)
	lows = []

	def scan(start, end):
		pos = start
		while pos < end:
			signature = raw[pos:pos + 4]
			size = struct.unpack_from("<I", raw, pos + 4)[0]
			if signature == b"GRUP":
				scan(pos + 24, pos + size)
				pos += size
			else:
				form_id = struct.unpack_from("<I", raw, pos + 12)[0]
				if form_id >> 24 == own:
					lows.append(form_id & 0xFFFFFF)
				#the navmesh generator writes a world's map as an override of the master's, make_esp merges every world's into one
				elif form_id and not (signature == b"NAVI" and form_id == NAVI_MASTER):
					raise ValueError(f"override of a master record {form_id:08X} cannot be embedded")
				pos += 24 + size
	scan(24 + size, len(raw))
	return masters, own, min(lows), max(lows)


def rewrite_route(text, source_plugin, remap):
	out = []
	for line in text.splitlines():
		parts = line.split()
		if not parts:
			out.append(line)
			continue
		key = parts[0]
		if key in ("world", "driver", "player_vehicle", "vehicle") and len(parts) == 3 and parts[1].lower() == source_plugin.lower():
			parts[1] = TARGET
			parts[2] = f"{remap.map_id(0x01000000 | int(parts[2], 16)) & 0xFFFFFF:06X}"
		elif key == "forms":
			parts[1:] = [f"{remap.map_id(0x01000000 | int(v, 16)) & 0xFFFFFF:06X}" if int(v, 16) else v for v in parts[1:]]
		elif key == "graphics":
			parts[1:] = [f"{remap.map_id(0x01000000 | int(v, 16)) & 0xFFFFFF:06X}" if int(v, 16) else v for v in parts[1:]]
		elif key == "course_ref":
			parts[1] = f"{remap.map_id(0x01000000 | int(parts[1], 16)) & 0xFFFFFF:06X}"
			parts[2] = f"{remap.map_id(0x01000000 | int(parts[2], 16)) & 0xFFFFFF:06X}"
		#hazard rows are distance, lateral, half width, half length and tier, no forms
		out.append(" ".join(parts))
	return "\n".join(out) + "\n"


def leftover_scan(data, own_index, low_min, low_max):
	#any old-range id surviving at any byte offset is a missed field or a false positive to review
	hits = []
	pos = 0
	def scan(start, end, path):
		nonlocal pos
		pos = start
		while pos < end:
			signature = data[pos:pos + 4]
			size = struct.unpack_from("<I", data, pos + 4)[0]
			if signature == b"GRUP":
				here = pos
				scan(pos + 24, pos + size, path)
				pos = here + size
				continue
			form_id = struct.unpack_from("<I", data, pos + 12)[0]
			body = data[pos + 24:pos + 24 + size]
			for offset in range(0, len(body) - 3):
				value = struct.unpack_from("<I", body, offset)[0]
				if value >> 24 == own_index and low_min <= (value & 0xFFFFFF) <= low_max:
					hits.append((signature.decode(), form_id, offset, value))
			pos += 24 + size
	scan(0, len(data), "")
	return hits


def game_running():
	try:
		listing = subprocess.check_output(["/mnt/c/Windows/System32/tasklist.exe", "/FI", "IMAGENAME eq FalloutNV.exe"]).decode(errors="replace")
	except (OSError, subprocess.CalledProcessError):
		return False
	return "falloutnv.exe" in listing.lower()


def copy_tree(src, dst, report):
	for path in src.rglob("*"):
		if path.is_file():
			target = dst / path.relative_to(src)
			target.parent.mkdir(parents=True, exist_ok=True)
			shutil.copy2(path, target)
			report[target.relative_to(MOD).as_posix()] = digest(path.read_bytes())


def retire(name, manifest, deploy):
	report = json.loads((BLOBS / f"{name}.json").read_text())
	if deploy and game_running():
		raise SystemExit("close New Vegas before retiring a world")
	files = [f"config/drivables/races/{stem}.txt" for stem in report["routes"]] + list(report["assets"])
	files += [f"config/drivables/stunts/{stem}.txt" for stem in report.get("stunts", {})]
	files += [f"config/drivables/crush/{stem}.txt" for stem in report.get("crush", {})]
	roots = [MOD] + ([DEFAULT_DEPLOY.parent] if deploy else [])
	for root in roots:
		for rel in files:
			(root / rel).unlink(missing_ok=True)
	for g in manifest["groups"]:
		kept = [e for e in g.get("blobs", []) if e.get("name") != name]
		if kept:
			g["blobs"] = kept
		else:
			g.pop("blobs", None)
	for path in BLOBS.glob(f"{name}_*.bin"):
		path.unlink()
	(BLOBS / f"{name}.json").unlink()
	print(f"retired {name}: {len(files)} files")


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--name", required=True)
	parser.add_argument("--source", required=True, type=Path, help="the race world ESM")
	parser.add_argument("--offset", required=True, type=lambda v: int(v, 0), help="added to every own low id")
	parser.add_argument("--routes", nargs="*", default=[], help="course file stems in the source mod folder")
	parser.add_argument("--stunts", nargs="*", default=[], help="set piece file stems in the source mod folder")
	parser.add_argument("--manifest", type=Path, default=DEFAULT_MANIFEST)
	parser.add_argument("--no-deploy", action="store_true")
	parser.add_argument("--zero-global", action="append", default=[], help="editor id of a global disabled in the embedded world")
	parser.add_argument("--replaces", help="an embedded world this one supersedes, its records, routes and assets go")
	args = parser.parse_args()
	raw = args.source.read_bytes()
	source_folder = args.source.parent
	masters, own, low_min, low_max = source_range(raw)
	if masters != ["FalloutNV.esm"]:
		raise ValueError(f"source masters {masters}, only FalloutNV.esm is embeddable")
	manifest = json.loads(args.manifest.read_text(encoding="utf-8"))
	remap = Remapper(own, low_min, low_max, args.offset, adoptions(raw, manifest))
	remap.zero_globals = set(args.zero_global)
	new_min, new_max = low_min + args.offset, low_max + args.offset
	if new_max > 0xFFFFFF:
		raise ValueError("offset pushes ids past the 24-bit range")
	if args.replaces:
		retire(args.replaces, manifest, deploy=not args.no_deploy)
	own_ids = {int(r["form_id"], 16) & 0xFFFFFF for g in manifest["groups"] for r in g["records"] if int(r["form_id"], 16) >> 24 == 1}
	for g in manifest["groups"]:
		for entry in g.get("blobs", []):
			if entry.get("name") == args.name:
				continue
			lo, hi = entry["low_range"]
			if lo <= new_max and new_min <= hi:
				raise ValueError(f"block {new_min:06X}-{new_max:06X} overlaps blob {entry['name']} {lo:06X}-{hi:06X}")
	clash = [i for i in own_ids if new_min <= i <= new_max]
	if clash:
		raise ValueError(f"block overlaps {len(clash)} manifest records, first {min(clash):06X}")

	remapped = bytearray()
	tes4_size = struct.unpack_from("<I", raw, 4)[0]
	walk(raw, remap, 24 + tes4_size, len(raw), remapped)
	if remap.unknown:
		raise ValueError("subrecords without a remap rule: " + ", ".join(f"{r}.{s}" for r, s in sorted(remap.unknown)))
	groups = split_top_groups(b"TES4" + raw[4:24 + tes4_size] + bytes(remapped))
	targets = set(remap.adopted.values())
	hits = [h for h in leftover_scan(bytes(remapped), own, low_min, low_max) if h[3] not in targets]
	BLOBS.mkdir(parents=True, exist_ok=True)
	for old in BLOBS.glob(f"{args.name}_*.bin"):
		old.unlink()
	report = dict(name=args.name, source=str(args.source), source_sha256=digest(raw), offset=args.offset,
		source_low_range=[low_min, low_max], low_range=[new_min, new_max], world_low=None,
		adopted={f"{k:08X}": f"{v:08X}" for k, v in remap.adopted.items()},
		blobs={}, leftover_hits=[f"{t} {f:08X} +{o} {v:08X}" for t, f, o, v in hits], routes={}, stunts={}, assets={})
	blob_entries = {}
	for signature, content in groups.items():
		if args.name == "thunderdome" and signature == "WRLD":
			from add_arena_loans import author
			content = author(content)
		path = BLOBS / f"{args.name}_{signature.replace('_', '')}.bin"
		path.write_bytes(content)
		count = sum(1 for _ in blob_records(content))
		lows = [fid & 0xFFFFFF for _, fid in blob_records(content) if fid >> 24 == 1]
		entry = dict(name=args.name, path=str(path.relative_to(ROOT)).replace("\\", "/"), sha256=digest(content),
			records=count, low_range=[min(lows), max(lows)] if lows else [new_min, new_max])
		blob_entries[signature] = entry
		report["blobs"][signature] = dict(records=count, bytes=len(content), sha256=entry["sha256"])
		if signature == "WRLD":
			report["world_low"] = struct.unpack_from("<I", content, 12)[0] & 0xFFFFFF

	#one top group per signature takes the blob, a signature the manifest lacks gets a new group
	for g in manifest["groups"]:
		kept = [e for e in g.get("blobs", []) if e.get("name") != args.name]
		if kept:
			g["blobs"] = kept
		else:
			g.pop("blobs", None)
	for signature, entry in blob_entries.items():
		host = next((g for g in manifest["groups"] if g["signature"] == signature), None)
		if host is None:
			host = dict(signature=signature, header_hex=signature.encode("ascii").hex() + "00" * 12, records=[])
			manifest["groups"].append(host)
		host.setdefault("blobs", []).append(entry)
	manifest["header"]["flags"] = "00000001"
	update_metadata(manifest)
	output = build_esp(manifest)
	args.manifest.write_text(json.dumps(manifest, indent="\t") + "\n", encoding="utf-8")
	write_atomic(DEFAULT_DIST, output)

	#course files follow the ids, assets move under mod/
	races = MOD / "config/drivables/races"
	races.mkdir(parents=True, exist_ok=True)
	for stem in args.routes:
		text = (source_folder / f"config/drivables/races/{stem}.txt").read_text()
		rewritten = rewrite_route(text, args.source.name, remap)
		(races / f"{stem}.txt").write_text(rewritten)
		report["routes"][stem] = digest(rewritten.encode())
	stunts = MOD / "config/drivables/stunts"
	for stem in args.stunts:
		stunts.mkdir(parents=True, exist_ok=True)
		text = (source_folder / f"config/drivables/stunts/{stem}.txt").read_text()
		rewritten = rewrite_route(text, args.source.name, remap)
		(stunts / f"{stem}.txt").write_text(rewritten)
		report["stunts"][stem] = digest(rewritten.encode())
		#a world's car crush pieces share its set piece stem
		crush = source_folder / f"config/drivables/crush/{stem}.txt"
		if crush.is_file():
			(MOD / "config/drivables/crush").mkdir(parents=True, exist_ok=True)
			rewritten = rewrite_route(crush.read_text(), args.source.name, remap)
			(MOD / f"config/drivables/crush/{stem}.txt").write_text(rewritten)
			report.setdefault("crush", {})[stem] = digest(rewritten.encode())
	for folder in ("meshes", "textures", "lodsettings"):
		if (source_folder / folder).is_dir():
			copy_tree(source_folder / folder, MOD / folder, report["assets"])
	#facegen textures are found by plugin name and 8-digit low id, so the racers' files follow the ids
	for kind in ("facemods", "bodymods"):
		old = MOD / "textures/characters" / kind / args.source.name.lower()
		if not old.is_dir():
			continue
		new = MOD / "textures/characters" / kind / TARGET.lower()
		new.mkdir(parents=True, exist_ok=True)
		for path in old.glob("*"):
			#the first eight hex digits are the low id, the rest is the face or body suffix
			low = remap.map_id(0x01000000 | int(path.name[:8], 16)) & 0xFFFFFF
			target = new / f"{low:08x}{path.name[8:]}"
			shutil.move(str(path), target)
			report["assets"].pop(path.relative_to(MOD).as_posix(), None)
			report["assets"][target.relative_to(MOD).as_posix()] = digest(target.read_bytes())
		shutil.rmtree(old)
	for png in source_folder.glob("*-map.png"):
		(MOD / "docs").mkdir(exist_ok=True)
		shutil.copy2(png, MOD / "docs" / png.name)
		report["assets"][f"docs/{png.name}"] = digest(png.read_bytes())

	deployed = False
	if not args.no_deploy:
		if game_running():
			print("game running, deploy skipped", file=sys.stderr)
		else:
			write_atomic(DEFAULT_DEPLOY, output)
			deploy = DEFAULT_DEPLOY.parent
			for stem in args.routes:
				target = deploy / f"config/drivables/races/{stem}.txt"
				target.parent.mkdir(parents=True, exist_ok=True)
				shutil.copy2(races / f"{stem}.txt", target)
			for stem in args.stunts:
				target = deploy / f"config/drivables/stunts/{stem}.txt"
				target.parent.mkdir(parents=True, exist_ok=True)
				shutil.copy2(stunts / f"{stem}.txt", target)
			for stem in report.get("crush", {}):
				target = deploy / f"config/drivables/crush/{stem}.txt"
				target.parent.mkdir(parents=True, exist_ok=True)
				shutil.copy2(MOD / f"config/drivables/crush/{stem}.txt", target)
			for rel in report["assets"]:
				if rel.startswith("docs/"):
					continue
				target = deploy / rel
				target.parent.mkdir(parents=True, exist_ok=True)
				shutil.copy2(MOD / rel, target)
			deployed = True
	report["deployed"] = deployed
	report["esp_sha256"] = digest(output)
	report["esp_bytes"] = len(output)
	report["record_count"] = manifest["record_count"]
	(BLOBS / f"{args.name}.json").write_text(json.dumps(report, indent=1) + "\n")
	print(json.dumps({k: report[k] for k in ("low_range", "world_low", "adopted", "blobs", "leftover_hits", "record_count", "esp_bytes", "deployed")}, indent=1))


if __name__ == "__main__":
	main()
