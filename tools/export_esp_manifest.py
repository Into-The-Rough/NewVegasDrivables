#!/usr/bin/env python3

import argparse
import hashlib
import json
import struct
from pathlib import Path


def subrecords(body):
	result = []
	offset = 0
	while offset < len(body):
		if offset + 6 > len(body):
			raise ValueError("truncated subrecord header")
		name = body[offset:offset + 4].decode("ascii")
		size = struct.unpack_from("<H", body, offset + 4)[0]
		end = offset + 6 + size
		if end > len(body):
			raise ValueError(f"truncated {name} subrecord")
		value = body[offset + 6:end]
		entry = {"type": name}
		if all(byte == 0 or 0x20 <= byte <= 0x7E for byte in value) and b"\0" not in value[:-1]:
			entry["text"] = value.decode("ascii")
		else:
			entry["hex"] = value.hex()
		result.append(entry)
		offset = end
	return result


def record(data, offset):
	signature = data[offset:offset + 4].decode("ascii")
	body_size, flags, form_id, revision, version, unknown = struct.unpack_from("<IIIIHH", data, offset + 4)
	end = offset + 24 + body_size
	if end > len(data):
		raise ValueError(f"truncated {signature} record at 0x{offset:X}")
	body = data[offset + 24:end]
	entry = {
		"signature": signature,
		"form_id": f"{form_id:08X}",
		"flags": f"{flags:08X}",
		"revision": f"{revision:08X}",
		"version": version,
		"unknown": unknown,
		"subrecords": subrecords(body),
	}
	edids = [item for item in entry["subrecords"] if item["type"] == "EDID" and "text" in item]
	if len(edids) == 1:
		entry["editor_id"] = edids[0]["text"].rstrip("\0")
	return entry, end


def export_manifest(path):
	data = path.read_bytes()
	if data[:4] != b"TES4":
		raise ValueError("missing TES4 header")
	header, offset = record(data, 0)
	groups = []
	record_count = 0
	def read_group(offset):
		nonlocal record_count
		if data[offset:offset + 4] != b"GRUP":
			raise ValueError(f"expected GRUP at 0x{offset:X}")
		size = struct.unpack_from("<I", data, offset + 4)[0]
		end = offset + size
		if size < 24 or end > len(data):
			raise ValueError(f"invalid GRUP at 0x{offset:X}")
		kind = struct.unpack_from("<I", data, offset + 12)[0]
		group = {"header_hex": data[offset + 8:offset + 24].hex(), "records": []}
		if kind == 0: group["signature"] = data[offset + 8:offset + 12].decode("ascii")
		pos = offset + 24
		while pos < end:
			if data[pos:pos + 4] == b"GRUP":
				child, pos = read_group(pos)
				parent = group["records"][-1] if group["records"] else group
				parent.setdefault("children" if group["records"] else "groups", []).append(child)
			else:
				entry, pos = record(data, pos)
				if kind == 0 and entry["signature"] != group["signature"]:
					raise ValueError("mixed top-level group")
				group["records"].append(entry)
				record_count += 1
		if pos != end: raise ValueError("child exceeds group")
		return group, end
	while offset < len(data):
		group, offset = read_group(offset)
		groups.append(group)
	return {
		"format": "DrivablesNVSE ESP manifest v1",
		"expected_sha256": hashlib.sha256(data).hexdigest(),
		"record_count": record_count,
		"header": header,
		"groups": groups,
	}


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("esp", type=Path)
	parser.add_argument("output", type=Path)
	args = parser.parse_args()
	manifest = export_manifest(args.esp)
	args.output.write_text(json.dumps(manifest, indent="\t") + "\n", encoding="utf-8")
	print(f"exported {manifest['record_count']} records to {args.output}")


if __name__ == "__main__":
	main()
