#!/usr/bin/env python3
"""Author the town anchors, persistent XMarker refs with an XRDS radius collected in DrvTownAnchors, and remove
the retired placement 1 test markers and their console quest. Each anchor is the smallest circle holding its settlement's vanilla map region area points and map markers, read
from FalloutNV.esm on every run. Safe to rerun, records keep their form ids."""
import json
import math
import struct
import zlib
from pathlib import Path

import add_encounter_records as records
from add_encounter_records import ESM, MANIFEST, formsub, hexsub, split_subrecords, textsub
from make_esp import manifest_blob_records, manifest_records, update_metadata, write_atomic

ROOT = Path(__file__).resolve().parents[1]
WASTELAND, MINI, WASTELAND_PERSISTENT = 0x000DA726, 0x00148C05, 0x000846EA
XMARKER = 0x0000003B

#(key, map marker refs, map regions), a settlement with no map region takes the smallest regioned radius
ANCHORS = (
	("Goodsprings", (0x000CDF51,), ("VMapGoodspringsRegion",)),
	("Primm", (0x000CDF46,), ("MapPrimm",)),
	("Novac", (0x0009289B,), ("VMapNovacRegion",)),
	("Nipton", (0x000CDF13,), ("vMapNiptonRegion",)),
	("Sloan", (0x000E62DF,), ("VMapSloanRegion",)),
	("BoulderCity", (0x000CDF06,), ("VMapBoulderCityRegion",)),
	("Jacobstown", (0x000CDF57,), ("VMapJacobstownRegion",)),
	("CrimsonCaravan", (0x000EEC30,), ("VMapCrimsonCaravanRegion",)),
	("CampMcCarran", (0x000F3775,), ("VMapCampMcCarranRegion",)),
	("MojaveOutpost", (0x000CDF4F,), ("vMapMojaveOutpostRegion",)),
	("TradingPost188", (0x000E7795,), ()),
	("FreesideEastGate", (0x0015E8AC,), ()),
	("FreesideNorthGate", (0x0013A66A,), ()),
	("Westside", (0x0015EC5A, 0x0015EC59), ("VMapWestside",)),
	("CampGolf", (0x000CDF05,), ("vMapRegionCampGolf",)),
	("BitterSprings", (0x000CDF0A,), ("VMAPBitterSpringsRegion",)),
)
#this region's WNAM names WastelandNV but its points are WastelandNVmini coordinates, only there does its
#area reach CrimsonCaravanMapMarker
MINI_POINTS = {"VMapCrimsonCaravanRegion"}
#a map marker sits on or just past the edge of its region's area points
MARKER_SLACK = 1000.0

#placement 1 test content no release carries, a rerun removes it from the plugin
RETIRED = {"DrvTestMarkers", "DrvMarkerTestEncounterScript", "DrvMarkerTestEncounter"} | {f"DrvTestMarker{i}" for i in range(1, 5)}


def esm_body(data, pos, size, flags):
	body = data[pos + 24:pos + 24 + size]
	if not flags & 0x00040000:
		return body
	try:
		return zlib.decompress(body[4:])
	except zlib.error:
		return zlib.decompressobj(-15).decompress(body[6:])


#map regions by editor id, WRLD ONAM offsets and every WastelandNV ref position by form id
def read_esm():
	data = ESM.read_bytes()
	regions, onam, refs = {}, {}, {}

	def walk(start, end, world):
		pos = start
		while pos < end:
			signature = data[pos:pos + 4]
			size = struct.unpack_from("<I", data, pos + 4)[0]
			if signature == b"GRUP":
				label, kind = data[pos + 8:pos + 12], struct.unpack_from("<i", data, pos + 12)[0]
				if kind == 0 and label not in (b"REGN", b"WRLD"):
					pos += size
					continue
				walk(pos + 24, pos + size, struct.unpack("<I", label)[0] if kind == 1 else world)
				pos += size
				continue
			flags, form_id = struct.unpack_from("<II", data, pos + 8)
			if signature == b"REGN" or signature == b"WRLD" or (signature == b"REFR" and world == WASTELAND):
				subs = split_subrecords(esm_body(data, pos, size, flags))
				fields = {}
				for kind, value in subs:
					fields.setdefault(kind, value)
				if signature == b"REGN":
					areas, area = [], None
					for kind, value in subs:
						if kind == "RPLI":
							area = []
							areas.append(area)
						elif kind == "RPLD":
							area += [struct.unpack_from("<2f", value, i) for i in range(0, len(value), 8)]
					world_id = struct.unpack("<I", fields["WNAM"])[0] if "WNAM" in fields else 0
					regions[fields["EDID"].rstrip(b"\0").decode()] = (world_id, areas)
				elif signature == b"WRLD" and "ONAM" in fields:
					onam[form_id] = struct.unpack("<3f", fields["ONAM"][:12])
				elif signature == b"REFR" and "DATA" in fields:
					refs[form_id] = struct.unpack("<6f", fields["DATA"])[:3]
			pos += 24 + size

	walk(0, len(data), 0)
	return regions, onam, refs


def enclosing_circle(points):
	def two(a, b):
		centre = ((a[0] + b[0]) / 2, (a[1] + b[1]) / 2)
		return centre, math.dist(a, centre)

	def three(a, b, c):
		d = 2 * (a[0] * (b[1] - c[1]) + b[0] * (c[1] - a[1]) + c[0] * (a[1] - b[1]))
		if abs(d) < 1e-6:
			return None
		sa, sb, sc = (p[0] ** 2 + p[1] ** 2 for p in (a, b, c))
		centre = ((sa * (b[1] - c[1]) + sb * (c[1] - a[1]) + sc * (a[1] - b[1])) / d,
			(sa * (c[0] - b[0]) + sb * (a[0] - c[0]) + sc * (b[0] - a[0])) / d)
		return centre, math.dist(centre, a)

	best = None
	n = len(points)
	for i in range(n):
		for j in range(i + 1, n):
			candidates = [two(points[i], points[j])] + [three(points[i], points[j], points[k]) for k in range(j + 1, n)]
			for circle in candidates:
				if circle and all(math.dist(circle[0], p) <= circle[1] + 1e-3 for p in points) and (not best or circle[1] < best[1]):
					best = circle
	return best


def derive_anchors(regions, onam, refs):
	scale, dx, dy = onam[MINI]
	assert abs(scale - 1.0) < 1e-6, "WastelandNVmini maps onto WastelandNV at scale 1"
	derived = []
	for key, markers, names in ANCHORS:
		at = [refs[form_id] for form_id in markers]
		points, notes = [], []
		for name in names:
			world, areas = regions[name]
			shift = world == MINI or name in MINI_POINTS
			assert world in (WASTELAND, MINI), f"{name} is in world {world:08X}"
			area = [(x + dx, y + dy) if shift else (x, y) for poly in areas for x, y in poly]
			lo = (min(p[0] for p in area), min(p[1] for p in area))
			hi = (max(p[0] for p in area), max(p[1] for p in area))
			for marker in at:
				gap = math.hypot(max(lo[0] - marker[0], 0, marker[0] - hi[0]), max(lo[1] - marker[1], 0, marker[1] - hi[1]))
				assert gap <= MARKER_SLACK, f"{key}: map marker lies {gap:.0f} outside {name}"
			points += area
			notes.append(name + (" shifted by the WastelandNVmini ONAM" if shift else ""))
		derived.append({"key": key, "markers": markers, "points": points + [m[:2] for m in at], "z": at[0][2],
			"note": ", ".join(notes) if notes else "no map region"})
	for anchor in derived:
		if len(anchor["points"]) > len(anchor["markers"]):
			anchor["centre"], anchor["radius"] = enclosing_circle(anchor["points"])
	smallest = min(anchor["radius"] for anchor in derived if "radius" in anchor)
	for anchor in derived:
		if "radius" not in anchor:
			marker = anchor["points"][0]
			anchor["centre"], anchor["radius"] = marker, smallest
			anchor["note"] += ", the smallest regioned radius"
	return derived


def reference(form_id, editor_id, base, position, heading, radius=None):
	subrecords = [textsub("EDID", editor_id), formsub("NAME", base)]
	if radius is not None:
		subrecords.append(hexsub("XRDS", struct.pack("<f", radius)))
	subrecords.append(hexsub("DATA", struct.pack("<6f", *position, 0.0, 0.0, heading)))
	return {"signature": "REFR", "form_id": f"{form_id:08X}", "editor_id": editor_id, "flags": "00000400",
		"revision": "00000000", "version": 15, "unknown": 0, "subrecords": subrecords}


def apply(manifest, anchors):
	existing = {item.get("editor_id"): item for item in manifest_records(manifest) if item.get("editor_id")}
	edids = records.editor_ids(manifest)
	own = [int(item["form_id"], 16) for item in manifest_records(manifest)] + [fid for _, fid in manifest_blob_records(manifest)]
	next_id = [max(fid for fid in own if fid >> 24 == 1) + 1]

	def claim(editor_id):
		if editor_id in existing:
			return int(existing[editor_id]["form_id"], 16)
		next_id[0] += 1
		return next_id[0] - 1

	def place(records_list, record):
		records_list[:] = [item for item in records_list if item["form_id"] != record["form_id"]]
		records_list.append(record)

	cell = next(item for item in manifest_records(manifest) if int(item["form_id"], 16) == WASTELAND_PERSISTENT)
	persistent = cell["children"][0]["groups"][0]
	assert struct.unpack_from("<I", bytes.fromhex(persistent["header_hex"]), 4)[0] == 8, "persistent cell children"
	anchor_ids = []
	for anchor in anchors:
		name = f"DrvTownAnchor{anchor['key']}"
		form_id = claim(name)
		place(persistent["records"], reference(form_id, name, XMARKER, (*anchor["centre"], anchor["z"]), 0.0, anchor["radius"]))
		anchor_ids.append(form_id)
	lists = records.group(manifest, "FLST")["records"]
	place(lists, records.form_list(claim("DrvTownAnchors"), "DrvTownAnchors", anchor_ids))
	for group in (persistent["records"], lists, records.group(manifest, "SCPT")["records"], records.group(manifest, "QUST")["records"]):
		group[:] = [item for item in group if item.get("editor_id") not in RETIRED]
	update_metadata(manifest)


def main():
	regions, onam, refs = read_esm()
	anchors = derive_anchors(regions, onam, refs)
	print(f"{'anchor':18} {'centre x':>9} {'centre y':>9} {'z':>7} {'radius':>7}  derivation")
	for anchor in anchors:
		x, y = anchor["centre"]
		print(f"DrvTownAnchor{anchor['key']:18} {x:9.0f} {y:9.0f} {anchor['z']:7.0f} {anchor['radius']:7.0f}  {anchor['note']}")
	manifest = json.loads(MANIFEST.read_text(encoding="utf-8"))
	apply(manifest, anchors)
	write_atomic(MANIFEST, (json.dumps(manifest, indent="\t") + "\n").encode("utf-8"))
	print(f"record_count {manifest['record_count']}, sha256 {manifest['expected_sha256']}")


if __name__ == "__main__":
	main()
