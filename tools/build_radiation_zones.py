#!/usr/bin/env python3
"""Write config/drivables/patrols/radiation.ini: the wide radiation sources of every exterior worldspace in
FalloutNV.esm, read from its placed references on every run. A source is a reference carrying XRAD (rads) and XRDS
(radius). The plugin sees a source only while its own cell is loaded, so one wider than the loaded cells reach is
unknown at its edge: those are listed here, each with how it starts and its enable parent, since a quest may switch one
on (the barrels over Cottonwood Cove start disabled). Safe to rerun."""
import struct
import zlib
from pathlib import Path

from add_world_distribution import ESM, ROOT

OUTPUT = ROOT / "config/drivables/patrols/radiation.ini"
#a spawn or an arrival is judged within the loaded cells, two cells of 4096 each way at the least, so a narrower
#source always has its own cell loaded where it matters
WIDE = 3000.0
COMPRESSED = 0x00040000
STARTS_DISABLED = 0x00000800
WORLD_CHILDREN = 1


def subrecords(data):
	pos = 0
	while pos + 6 <= len(data):
		kind, size = data[pos:pos + 4], struct.unpack_from("<H", data, pos + 4)[0]
		yield kind, data[pos + 6:pos + 6 + size]
		pos += 6 + size


def walk(data, start, end, world, out):
	pos = start
	while pos + 24 <= end:
		kind, size = data[pos:pos + 4], struct.unpack_from("<I", data, pos + 4)[0]
		if kind == b"GRUP":
			label, group = struct.unpack_from("<II", data, pos + 8)
			walk(data, pos + 24, pos + size, label if group == WORLD_CHILDREN else world, out)
			pos += size
			continue
		flags, form_id = struct.unpack_from("<II", data, pos + 8)
		body = data[pos + 24:pos + 24 + size]
		pos += 24 + size
		if kind != b"REFR" or not world or b"XRAD" not in body and not flags & COMPRESSED:
			continue
		if flags & COMPRESSED:
			body = zlib.decompress(body[4:])
		fields = dict(subrecords(body))
		if b"XRAD" not in fields or b"XRDS" not in fields or b"DATA" not in fields:
			continue
		rads = struct.unpack("<f", fields[b"XRAD"][:4])[0]
		radius = struct.unpack("<f", fields[b"XRDS"][:4])[0]
		x, y, z = struct.unpack("<3f", fields[b"DATA"][:12])
		parent, opposite = struct.unpack("<IB", fields[b"XESP"][:5]) if b"XESP" in fields else (0, 0)
		if rads > 0 and radius >= WIDE:
			out.append((world, form_id, x, y, z, radius, rads, bool(flags & STARTS_DISABLED), parent, opposite & 1))


def zones():
	data = Path(ESM).read_bytes()
	out = []
	pos = 24 + struct.unpack_from("<I", data, 4)[0]
	while pos + 24 <= len(data):
		size, label = struct.unpack_from("<I4s", data, pos + 4)
		if label == b"WRLD":
			walk(data, pos + 24, pos + size, 0, out)
		pos += size
	return sorted(out)


def text(found):
	lines = ["; wide radiation sources by worldspace, generated from FalloutNV.esm",
		"; a spawn point inside one is refused and a destination under one is reached at its edge",
		"[Zones]", f"iZones={len(found)}"]
	for index, (world, form_id, x, y, z, radius, rads, disabled, parent, opposite) in enumerate(found):
		lines += [f"[Zone{index}]", f"sWorld=FalloutNV.esm|{world:06X}", f"sSource=FalloutNV.esm|{form_id:06X}",
			f"fAt={x:.1f},{y:.1f},{z:.1f}", f"fRadius={radius:.1f}", f"fRads={rads:.1f}", f"bStartsDisabled={int(disabled)}"]
		if parent:
			lines += [f"sEnableParent=FalloutNV.esm|{parent:06X}", f"bParentOpposite={opposite}"]
	return "\r\n".join(lines) + "\r\n"


def main():
	found = zones()
	OUTPUT.write_bytes(text(found).encode("ascii"))
	for world, form_id, x, y, z, radius, rads, disabled, parent, opposite in found:
		print(f"{world:06X} {form_id:08X} {x:9.0f} {y:9.0f} {z:7.0f} radius {radius:6.0f} rads {rads:5.1f}"
			+ (" starts disabled" if disabled else "") + (f" parent {parent:08X} opposite {opposite}" if parent else ""))
	print(f"{len(found)} wide sources written to {OUTPUT}")


if __name__ == "__main__":
	main()
