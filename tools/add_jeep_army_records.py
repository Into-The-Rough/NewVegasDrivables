#!/usr/bin/env python3
"""Author the army jeep, its wreck, its three loose panels and its two shell liveries."""

import argparse
import json
import math
import struct
from copy import deepcopy

from pyffi.formats.nif import NifFormat as N

from add_fo4_vehicle_records import container
from add_hummer_liveries import alternate_textures
from build_vehicle_onebody import load, transform_point, world_map
from make_esp import (DEFAULT_DIST, DEFAULT_MANIFEST, build_esp, manifest_records,
	manifest_blob_records, update_metadata, write_atomic, ROOT)


VEHICLES = (
	(0x01000DD0, 0x01000C8C, "DrvJeepArmy", "NCR Army Jeep",
		"drivables\\jeep_army\\jeep_army_onebody.nif"),
	(0x01000DD1, 0x01000C8D, "DrvJeepArmyHulk", "NCR Army Jeep Wreck",
		"drivables\\jeep_army\\jeep_army_hulk.nif"),
	(0x01000DD5, 0x01000C8C, "DrvJeepArmyBattered", "NCR Army Jeep, Battered",
		"drivables\\jeep_army_battered\\jeep_army_battered_onebody.nif"),
	(0x01000DD6, 0x01000C8C, "DrvJeepArmyStripped", "NCR Army Jeep, Stripped",
		"drivables\\jeep_army_stripped\\jeep_army_stripped_onebody.nif"),
)
PARTS = (
	(0x01000DD2, "DrvJeepArmyBonnet", "drivables\\jeep_army\\jeep_army_bonnet.nif"),
	(0x01000DD3, "DrvJeepArmyFrontBumper", "drivables\\jeep_army\\jeep_army_bumper_front.nif"),
	(0x01000DD4, "DrvJeepArmyRearBumper", "drivables\\jeep_army\\jeep_army_bumper_rear.nif"),
)
#worn sheets of the battered and stripped shells, as texture sets a loose panel can be repainted with
SETS = (
	(0x01000DD7, "DrvJeepArmyPaintWornTXST", "jeep_army_paint_worn_d", "jeep_army_paint_n"),
	(0x01000DD8, "DrvJeepArmyPartsWornTXST", "jeep_army_parts_worn_d", "jeep_army_parts_n"),
)
#shapes that leave the car on a loose panel, named alike on the car and on the prop
LOOSE = ("JeepArmyBonnetPanel", "JeepArmyBonnetInner", "JeepArmyBonnetFittings",
	"JeepArmyFrontBumperPanel", "JeepArmyRearBumperPanel")
LIVERIES = (0x01000DD5, 0x01000DD6)
SET_DONOR = 0x0124BA73


def bounds(model):
	root = load(ROOT / "mod/meshes" / model.replace("\\", "/")).roots[0]
	worlds = world_map(root)
	points = []
	for shape in root.tree():
		if not isinstance(shape, N.NiTriShape) or shape.name.startswith((b"HeadlightCone", b"TowHitch")):
			continue
		if shape.skin_instance:
			vertices, _ = shape.get_skin_deformation()
			frame = worlds[id(shape.skin_instance.skeleton_root)]
		else:
			vertices, frame = shape.data.vertices, worlds[id(shape)]
		points.extend(transform_point(frame, vertex) for vertex in vertices)
	return tuple(math.floor(min(p[i] for p in points)) for i in range(3)) + tuple(
		math.ceil(max(p[i] for p in points)) for i in range(3))


def loose_swaps(model):
	"""geometry indices of the loose shapes in one shell, in the engine's depth-first order"""
	root = load(ROOT / "mod/meshes" / model.replace("\\", "/")).roots[0]
	seen, swaps = [], {}

	def visit(node):
		if isinstance(node, N.NiGeometry):
			name = node.name.decode()
			if name in LOOSE:
				diffuse = next(p.texture_set.textures[0].decode().lower() for p in node.properties
					if isinstance(p, N.BSShaderPPLightingProperty))
				worn = next(form for form, _, sheet, _ in SETS if diffuse.endswith(sheet + ".dds"))
				swaps.setdefault(worn, []).append((len(seen), name))
			seen.append(node)
		for child in getattr(node, "children", []):
			if child is not None:
				visit(child)

	visit(root)
	assert sorted(name for rows in swaps.values() for _, name in rows) == sorted(LOOSE), swaps
	return swaps


def mods(model):
	rows = [(index, name, form) for form, shapes in loose_swaps(model).items() for index, name in shapes]
	payload = struct.pack("<I", len(rows))
	for index, name, form in sorted(rows):
		payload += bytes.fromhex(alternate_textures([(index, name)], form))[4:]
	return payload.hex()


def author(manifest):
	records = {int(r["form_id"], 16): r for r in manifest_records(manifest)}
	blob_ids = {form for _, form in manifest_blob_records(manifest)}
	wanted = {spec[0]: spec[2] for spec in VEHICLES}
	wanted.update({form: edid for form, edid, _ in PARTS})
	wanted.update({form: edid for form, edid, _, _ in SETS})
	for form, edid in wanted.items():
		if form in blob_ids or (form in records and records[form].get("editor_id") != edid):
			raise ValueError(f"{form:08X} is already allocated")
	groups = {g["signature"]: g["records"] for g in manifest["groups"]}
	containers, props, sets = groups["CONT"], groups["MSTT"], groups["TXST"]
	containers[:] = [r for r in containers if int(r["form_id"], 16) not in wanted]
	for spec in VEHICLES:
		record = container(records[spec[1]], spec)
		next(s for s in record["subrecords"] if s["type"] == "OBND")["hex"] = struct.pack(
			"<6h", *bounds(spec[4])).hex()
		if spec[0] in LIVERIES:
			at = next(i for i, s in enumerate(record["subrecords"]) if s["type"] == "MODL")
			record["subrecords"].insert(at + 1, {"type": "MODS", "hex": mods(spec[4])})
		containers.append(record)
	containers.sort(key=lambda r: int(r["form_id"], 16))
	donor = next(r for r in records.values() if r.get("editor_id") == "DrvHighwaymanBonnet")
	props[:] = [r for r in props if int(r["form_id"], 16) not in wanted]
	for form, edid, model in PARTS:
		record = deepcopy(donor)
		record.update(form_id=f"{form:08X}", editor_id=edid)
		record["subrecords"] = [
			{"type": "EDID", "text": edid + "\0"},
			{"type": "OBND", "hex": struct.pack("<6h", *bounds(model)).hex()},
			{"type": "MODL", "text": model + "\0"},
			{"type": "DATA", "text": "\0"},
		]
		props.append(record)
	props.sort(key=lambda r: int(r["form_id"], 16))
	sets[:] = [r for r in sets if int(r["form_id"], 16) not in wanted]
	for form, edid, diffuse, normal in SETS:
		record = deepcopy(records[SET_DONOR])
		record.update(form_id=f"{form:08X}", editor_id=edid)
		text = {"EDID": edid, "TX00": f"drivables\\{diffuse}.dds", "TX01": f"drivables\\{normal}.dds"}
		record["subrecords"] = [dict(type=s["type"], text=text[s["type"]] + "\0") if s["type"] in text
			else deepcopy(s) for s in records[SET_DONOR]["subrecords"]]
		sets.append(record)
	sets.sort(key=lambda r: int(r["form_id"], 16))
	update_metadata(manifest)


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--check", action="store_true")
	args = parser.parse_args()
	original = DEFAULT_MANIFEST.read_bytes()
	manifest = json.loads(original)
	author(manifest)
	encoded = (json.dumps(manifest, indent="\t") + "\n").encode()
	data = build_esp(manifest)
	if args.check:
		if encoded != original or data != DEFAULT_DIST.read_bytes():
			raise SystemExit("army jeep records or plugin need rebuilding")
		print("army jeep records and plugin match the authored models")
	else:
		if DEFAULT_MANIFEST.read_bytes() != original:
			raise SystemExit("manifest changed during mesh reads; retry")
		write_atomic(DEFAULT_MANIFEST, encoded)
		write_atomic(DEFAULT_DIST, data)
		print("authored the army jeep, its wreck, two liveries, three loose panels and two texture sets")


if __name__ == "__main__":
	main()
