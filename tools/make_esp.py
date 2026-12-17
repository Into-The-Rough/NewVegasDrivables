#!/usr/bin/env python3

import argparse
import hashlib
import json
import struct
import subprocess
import sys
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
DEFAULT_MANIFEST = ROOT / "tools/esp_manifest.json"
DEFAULT_DIST = ROOT / "dist/New Vegas Drivables.esm"
DEFAULT_DEPLOY = Path("/mnt/d/Modding/VNV/mods/New Vegas Drivables/New Vegas Drivables.esm")
#top-level group order of FalloutNV.esm
ENGINE_GROUP_ORDER = (
	"GMST", "TXST", "MICN", "GLOB", "CLAS", "FACT", "HDPT", "HAIR", "EYES", "RACE", "SOUN", "ASPC",
	"MGEF", "SCPT", "LTEX", "ENCH", "SPEL", "ACTI", "TACT", "TERM", "ARMO", "BOOK", "CONT", "DOOR",
	"INGR", "LIGH", "MISC", "STAT", "SCOL", "MSTT", "PWAT", "GRAS", "TREE", "FURN", "WEAP", "AMMO",
	"NPC_", "CREA", "LVLC", "LVLN", "KEYM", "ALCH", "IDLM", "NOTE", "COBJ", "PROJ", "LVLI", "WTHR",
	"CLMT", "REGN", "NAVI", "CELL", "WRLD", "DIAL", "QUST", "IDLE", "PACK", "CSTY", "LSCR", "ANIO",
	"WATR", "EFSH", "EXPL", "DEBR", "IMGS", "IMAD", "FLST", "PERK", "BPTD", "ADDN", "AVIF", "RADS",
	"CAMS", "CPTH", "VTYP", "IPCT", "IPDS", "ARMA", "ECZN", "MESG", "RGDL", "DOBJ", "LGTM", "MUSC",
	"IMOD", "REPU", "RCPE", "RCCT", "CHIP", "CSNO", "LSCT", "MSET", "ALOC", "CHAL", "AMEF", "CCRD",
	"CMNY", "CDCK", "DEHY", "HUNG", "SLPD",
)
#fnvedit wbDefinitionsFNV.pas wbEDIDReq record signatures
EDID_REQUIRED = frozenset((
	"ACTI", "ARMO", "BPTD", "CLMT", "CONT", "CREA", "CSTY", "EXPL", "FACT", "GLOB", "LIGH", "LVLC",
	"LVLI", "LVLN", "MESG", "MGEF", "MISC", "MSTT", "NPC_", "PACK", "PROJ", "QUST", "RCPE", "RGDL",
	"SCPT", "SOUN", "SPEL", "STAT", "TXST", "WEAP", "WRLD", "WTHR",
))
#fnvedit canonical subrecord schemas for authored records (strict and unsorted)
SUBRECORD_ORDER = {
	"ACTI": ("EDID", "OBND", "FULL", "MODL", "MODB", "MODT", "MODS", "MODD", "SCRI", "DEST", "DSTD", "DMDL", "DMDT", "DSTF", "SNAM", "VNAM", "INAM", "RNAM", "WNAM", "XATO"),
	"STAT": ("EDID", "OBND", "MODL", "MODB", "MODT", "MODS", "MODD", "BRUS", "RNAM"),
	"EXPL": ("EDID", "OBND", "FULL", "MODL", "MODB", "MODT", "MODS", "MODD", "EITM", "MNAM", "DATA", "INAM"),
	"IDLE": ("EDID", "MODL", "MODB", "MODT", "MODS", "MODD", "CTDA", "ANAM", "DATA"),
	"GLOB": ("EDID", "FNAM", "FLTV"),
	"LVLI": ("EDID", "OBND", "LVLD", "LVLF", "LVLG", "LVLO", "COED"),
	"QUST": ("EDID", "SCRI", "FULL", "ICON", "MICO", "DATA", "CTDA"),
	"CONT": ("EDID", "OBND", "FULL", "MODL", "MODB", "MODT", "MODS", "MODD", "SCRI", "CNTO", "COED", "DEST", "DSTD", "DMDL", "DMDT", "DSTF", "DATA", "SNAM", "QNAM", "RNAM"),
	"CREA": ("EDID", "OBND", "FULL", "MODL", "MODB", "MODT", "MODS", "MODD", "SPLO", "EITM", "EAMT", "NIFZ", "NIFT", "ACBS", "SNAM", "INAM", "VTCK", "TPLT", "DEST", "DSTD", "DMDL", "DMDT", "DSTF", "SCRI", "CNTO", "COED", "AIDT", "PKID", "KFFZ", "DATA", "RNAM", "ZNAM", "PNAM", "TNAM", "BNAM", "WNAM", "NAM4", "NAM5", "CSCR", "CSDT", "CSDI", "CSDC", "CNAM", "LNAM"),
	"NPC_": ("EDID", "OBND", "FULL", "MODL", "MODB", "MODT", "MODS", "MODD", "ACBS", "SNAM", "INAM", "VTCK", "TPLT", "RNAM", "SPLO", "EITM", "EAMT", "DEST", "DSTD", "DMDL", "DMDT", "DSTF", "SCRI", "CNTO", "COED", "AIDT", "PKID", "KFFZ", "CNAM", "DATA", "DNAM", "PNAM", "HNAM", "LNAM", "ENAM", "HCLR", "ZNAM", "NAM4", "FGGS", "FGGA", "FGTS", "NAM5", "NAM6", "NAM7"),
	"WEAP": ("EDID", "OBND", "FULL", "MODL", "MODB", "MODT", "MODS", "MODD", "ICON", "MICO", "SCRI", "EITM", "EAMT", "NAM0", "DEST", "DSTD", "DMDL", "DMDT", "DSTF", "REPL", "ETYP", "BIPL", "YNAM", "ZNAM", "MOD2", "MO2T", "MO2S", "MOD3", "MO3T", "MO3S", "EFSD", "MOD4", "MO4T", "MO4S", "MWD1", "MWD2", "MWD3", "MWD4", "MWD5", "MWD6", "MWD7", "VANM", "NNAM", "INAM", "WNAM", "WNM1", "WNM2", "WNM3", "WNM4", "WNM5", "WNM6", "WNM7", "WMI1", "WMI2", "WMI3", "SNAM", "XNAM", "NAM7", "TNAM", "NAM6", "UNAM", "NAM9", "NAM8", "WMS1", "WMS2", "DATA", "DNAM", "CRDT", "VATS", "VNAM"),
}
REPEATABLE_GROUPS = {
	"ACTI": (("DSTD", "DMDL", "DMDT", "DSTF"),),
	"CONT": (("CNTO", "COED"), ("DSTD", "DMDL", "DMDT", "DSTF")),
	"CREA": (("DSTD", "DMDL", "DMDT", "DSTF"), ("CNTO", "COED"), ("CSDT", "CSDI", "CSDC")),
	"LVLI": (("LVLO", "COED"),),
	"NPC_": (("DSTD", "DMDL", "DMDT", "DSTF"), ("CNTO", "COED")),
	"WEAP": (("DSTD", "DMDL", "DMDT", "DSTF"),),
}


def validate_record_subrecords(item, strict_refr=True):
	sig = item["signature"]
	subs = [sub["type"] for sub in item["subrecords"]]
	if sig in EDID_REQUIRED and (not subs or subs[0] != "EDID"):
		raise ValueError(f"{sig} {item['form_id']} must start with EDID")
	if sig == "REFR":
		if "EDID" in subs and subs[0] != "EDID":
			raise ValueError(f"REFR {item['form_id']} has out-of-order subrecord EDID")
		name_at = 1 if subs and subs[0] == "EDID" else 0
		if "NAME" in subs and subs.index("NAME") != name_at:
			raise ValueError(f"REFR {item['form_id']} has out-of-order subrecord NAME")
		if strict_refr and "DATA" in subs and subs[-1] != "DATA":
			raise ValueError(f"REFR {item['form_id']} has subrecord after DATA")
		if "XESP" in subs and "XSCL" in subs and subs.index("XSCL") < subs.index("XESP"):
			raise ValueError(f"REFR {item['form_id']} has XSCL before XESP")
		return
	order = SUBRECORD_ORDER.get(sig)
	if not order:
		return
	repeat_range = {}
	for group in REPEATABLE_GROUPS.get(sig, ()):
		lo, hi = order.index(group[0]), order.index(group[-1])
		for tag in group:
			repeat_range[tag] = (lo, hi)
	pos = -1
	for kind in subs:
		if sig == "QUST" and kind in ("INDX", "QOBJ"):
			break
		if kind not in order:
			raise ValueError(f"{sig} {item['form_id']} has unexpected subrecord {kind}")
		idx = order.index(kind)
		if kind in repeat_range:
			lo, hi = repeat_range[kind]
			if lo <= pos <= hi:
				pos = idx
				continue
		if idx < pos:
			raise ValueError(f"{sig} {item['form_id']} has out-of-order subrecord {kind}")
		pos = idx


def value_bytes(item):
	if ("text" in item) == ("hex" in item):
		raise ValueError(f"{item.get('type', 'subrecord')} must contain exactly one value")
	if "text" in item:
		return item["text"].encode("ascii")
	return bytes.fromhex(item["hex"])


def build_subrecords(items):
	result = []
	for item in items:
		name = item["type"].encode("ascii")
		if len(name) != 4:
			raise ValueError(f"invalid subrecord signature {item['type']!r}")
		value = value_bytes(item)
		if len(value) > 0xFFFF:
			raise ValueError(f"{item['type']} exceeds the short subrecord limit")
		result.append(name + struct.pack("<H", len(value)) + value)
	return b"".join(result)


def build_record(item):
	signature = item["signature"].encode("ascii")
	if len(signature) != 4:
		raise ValueError(f"invalid record signature {item['signature']!r}")
	body = build_subrecords(item["subrecords"])
	header = struct.pack(
		"<4sIIIIHH",
		signature,
		len(body),
		int(item["flags"], 16),
		int(item["form_id"], 16),
		int(item["revision"], 16),
		item["version"],
		item["unknown"],
	)
	return header + body


def hedr_values(header):
	values = [value_bytes(item) for item in header["subrecords"] if item["type"] == "HEDR"]
	if len(values) != 1 or len(values[0]) != 12:
		raise ValueError("manifest must contain one 12-byte HEDR")
	return struct.unpack("<fII", values[0])


def manifest_records(manifest):
	def walk(group):
		for record in group["records"]:
			yield record
			for child in record.get("children", []):
				yield from walk(child)
		for child in group.get("groups", []):
			yield from walk(child)
	for group in manifest["groups"]:
		yield from walk(group)


#a blob is raw record and group bytes a world builder emitted, kept beside the manifest and
#appended inside one group. the walk yields (signature, form_id) for every record in it
def blob_bytes(entry):
	data = (ROOT / entry["path"]).read_bytes()
	digest = hashlib.sha256(data).hexdigest()
	if digest != entry["sha256"]:
		raise ValueError(f"blob {entry['path']} hash {digest} does not match manifest {entry['sha256']}")
	return data


def blob_records(data, with_depth=False):
	def walk(start, end, depth):
		pos = start
		while pos < end:
			signature = data[pos:pos + 4]
			size = struct.unpack_from("<I", data, pos + 4)[0]
			if signature == b"GRUP":
				yield from walk(pos + 24, pos + size, depth + 1)
				pos += size
			else:
				form_id = struct.unpack_from("<I", data, pos + 12)[0]
				yield (signature.decode("ascii"), form_id, depth) if with_depth else (signature.decode("ascii"), form_id)
				pos += 24 + size
		if pos != end:
			raise ValueError("blob group sizes do not add up")
	yield from walk(0, len(data), 0)


#FalloutNV.esm's NavMeshInfoMap. a NAVI record of a new form replaces the engine's only map (TESDataHandler
#0x45AFB0 "AI: Multiple NavMeshInfoMaps loaded"), an override of this one merges its entries in
NAVI_MASTER = 0x00014B92


def merged_navi(entries):
	#every world's navmesh entries as one override of the master map, entries first then connections, as the DLCs do
	import zlib
	version, infos, connections = None, [], []
	for entry in entries:
		data = blob_bytes(entry)
		pos = 0
		while pos < len(data):
			signature, size, flags = data[pos:pos + 4], *struct.unpack_from("<II", data, pos + 4)
			if signature != b"NAVI":
				raise ValueError(f"blob {entry['path']} carries {signature!r} in the NAVI group")
			body = data[pos + 24:pos + 24 + size]
			if flags & 0x40000:
				body = zlib.decompress(body[4:])
			at = 0
			while at < len(body):
				kind, length = body[at:at + 4], struct.unpack_from("<H", body, at + 4)[0]
				sub = body[at:at + 6 + length]
				if kind == b"NVER":
					version = version or sub
				elif kind == b"NVMI":
					infos.append(sub)
				elif kind == b"NVCI":
					connections.append(sub)
				at += 6 + length
			pos += 24 + size
	if version is None:
		raise ValueError("NAVI blobs without a version")
	body = version + b"".join(infos) + b"".join(connections)
	return struct.pack("<4sIIIIHH", b"NAVI", len(body), 0, NAVI_MASTER, 0, 15, 0) + body


def is_navi(group):
	return group.get("signature") == "NAVI"


def manifest_blob_records(manifest):
	def walk(group):
		if is_navi(group) and group.get("blobs"):
			yield ("NAVI", NAVI_MASTER)
		for entry in [] if is_navi(group) else group.get("blobs", []):
			yield from blob_records(blob_bytes(entry))
		for record in group["records"]:
			for child in record.get("children", []):
				yield from walk(child)
		for child in group.get("groups", []):
			yield from walk(child)
	for group in manifest["groups"]:
		yield from walk(group)


def update_metadata(manifest):
	records = list(manifest_records(manifest))
	blobs = list(manifest_blob_records(manifest))
	manifest["record_count"] = len(records) + len(blobs)
	own = [int(record["form_id"], 16) & 0xFFFFFF for record in records if int(record["form_id"], 16) >> 24 == 1]
	own += [form_id & 0xFFFFFF for _, form_id in blobs if form_id >> 24 == 1]
	next_id = max(own) + 1
	for sub in manifest["header"]["subrecords"]:
		if sub["type"] == "HEDR":
			sub["hex"] = struct.pack("<fII", 1.34, manifest["record_count"], next_id).hex()
	manifest.pop("expected_sha256", None)
	manifest["expected_sha256"] = hashlib.sha256(build_esp(manifest)).hexdigest()


def build_esp(manifest):
	if manifest.get("format") != "DrivablesNVSE ESP manifest v1":
		raise ValueError("unsupported ESP manifest format")
	header = manifest["header"]
	if header["signature"] != "TES4" or int(header["form_id"], 16) != 0:
		raise ValueError("manifest header is not TES4")
	parts = [build_record(header)]
	form_ids = set()
	record_count = 0
	def build_group(group, top=False, strict_refr=True):
		nonlocal record_count
		header_tail = bytes.fromhex(group["header_hex"])
		if len(header_tail) != 16:
			raise ValueError("invalid group header length")
		kind = struct.unpack_from("<I", header_tail, 4)[0]
		if top and (kind != 0 or header_tail[:4] != group["signature"].encode("ascii")):
			raise ValueError("invalid top-level group")
		if not top and kind not in (1, 2, 3, 4, 5, 6, 7, 8, 9, 10):
			raise ValueError("unsupported child group")
		records = []
		for record in group["records"]:
			if top and record["signature"] != group["signature"]:
				raise ValueError(f"mixed signature in {group['signature']} group")
			form_id = int(record["form_id"], 16)
			if form_id == 0 or form_id in form_ids:
				raise ValueError(f"invalid or duplicate FormID {form_id:08X}")
			form_ids.add(form_id)
			validate_record_subrecords(record, strict_refr=strict_refr)
			records.append(build_record(record))
			record_count += 1
			#custom worldspace blobs unpacked by export_manifest carry unsorted blob REFRs
			child_strict = strict_refr and not (record["signature"] == "WRLD" and (form_id >> 24) == 1 and (form_id & 0xFFFFFF) >= 0x10000)
			for child in record.get("children", []):
				records.append(build_group(child, strict_refr=child_strict))
		for child in group.get("groups", []):
			records.append(build_group(child, strict_refr=strict_refr))
		if top and is_navi(group) and group.get("blobs"):
			if NAVI_MASTER in form_ids:
				raise ValueError("the NAVI override appears twice")
			for entry in group["blobs"]:
				data = blob_bytes(entry)
				if sum(1 for _ in blob_records(data)) != entry["records"]:
					raise ValueError(f"blob {entry['path']} record count does not match the manifest")
			form_ids.add(NAVI_MASTER)
			record_count += 1
			records.append(merged_navi(group["blobs"]))
		for entry in [] if (top and is_navi(group)) else group.get("blobs", []):
			data = blob_bytes(entry)
			count = 0
			for signature, form_id, depth in blob_records(data, True):
				if top and depth == 0 and signature != group["signature"]:
					raise ValueError(f"blob {entry['path']} carries {signature} inside the {group['signature']} group")
				if form_id == 0 or form_id in form_ids:
					raise ValueError(f"blob {entry['path']} has an invalid or duplicate FormID {form_id:08X}")
				form_ids.add(form_id)
				count += 1
			if count != entry["records"]:
				raise ValueError(f"blob {entry['path']} holds {count} records, manifest says {entry['records']}")
			record_count += count
			records.append(data)
		body = b"".join(records)
		if top and not body:
			raise ValueError(f"empty top-level group {group['signature']}")
		return b"GRUP" + struct.pack("<I", 24 + len(body)) + header_tail + body
	#persistent world refs are built while the file is read, so their bases must already be loaded
	rank = {signature: index for index, signature in enumerate(ENGINE_GROUP_ORDER)}
	seen_top = set()
	for group in sorted(manifest["groups"], key=lambda g: rank.get(g["signature"], len(rank))):
		sig = group["signature"]
		if sig in seen_top:
			raise ValueError(f"duplicate top-level group {sig}")
		seen_top.add(sig)
		parts.append(build_group(group, True))

	if record_count != manifest["record_count"]:
		raise ValueError(f"manifest record count is {record_count}, expected {manifest['record_count']}")
	version, header_count, next_id = hedr_values(header)
	if (abs(version - 1.34) > 0.001 or header_count != record_count
			or next_id <= max(form_id & 0xFFFFFF for form_id in form_ids if form_id >> 24 == 1)):
		raise ValueError("HEDR metadata does not match the authored records")
	output = b"".join(parts)
	if b"thefrontier" in output.lower():
		raise ValueError("standalone ESP contains a Frontier path")
	expected_hash = manifest.get("expected_sha256")
	actual_hash = hashlib.sha256(output).hexdigest()
	if expected_hash and actual_hash != expected_hash:
		raise ValueError(f"built ESP hash {actual_hash} does not match manifest {expected_hash}")
	return output


def write_atomic(path, data):
	path.parent.mkdir(parents=True, exist_ok=True)
	temporary = path.with_suffix(path.suffix + ".tmp")
	temporary.write_bytes(data)
	temporary.replace(path)


def game_running():
	try:
		listing = subprocess.check_output(["/mnt/c/Windows/System32/tasklist.exe", "/FI", "IMAGENAME eq FalloutNV.exe"]).decode(errors="replace")
	except (OSError, subprocess.CalledProcessError):
		return False
	return "falloutnv.exe" in listing.lower()


def deploy(data, path=None):
	"""the plugin into the mod folder, left alone while the game has it open"""
	path = path or DEFAULT_DEPLOY
	if not path.parent.is_dir():
		return False
	if game_running():
		print("game running, deploy skipped", file=sys.stderr)
		return False
	write_atomic(path, data)
	return True


def compare(path, data):
	if not path.is_file():
		raise ValueError(f"missing output {path}")
	if path.read_bytes() != data:
		raise ValueError(f"output differs from manifest: {path}")


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--manifest", type=Path, default=DEFAULT_MANIFEST)
	parser.add_argument("--dist", type=Path, default=DEFAULT_DIST)
	parser.add_argument("--deploy", type=Path, default=DEFAULT_DEPLOY)
	parser.add_argument("--no-deploy", action="store_true")
	parser.add_argument("--check", action="store_true")
	args = parser.parse_args()
	manifest = json.loads(args.manifest.read_text(encoding="utf-8"))
	output = build_esp(manifest)
	if args.check:
		compare(args.dist, output)
		if not args.no_deploy:
			compare(args.deploy, output)
		print(f"standalone ESP outputs match ({len(output)} bytes, {manifest['record_count']} records)")
		return
	write_atomic(args.dist, output)
	if not args.no_deploy:
		write_atomic(args.deploy, output)
	print(f"wrote {args.dist}" + ("" if args.no_deploy else f" and {args.deploy}")
		+ f" ({len(output)} bytes, {manifest['record_count']} records)")


if __name__ == "__main__":
	main()
