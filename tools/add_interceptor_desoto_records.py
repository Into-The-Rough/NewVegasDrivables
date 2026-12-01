#!/usr/bin/env python3

import argparse
from copy import deepcopy
import json
import math
import struct

from add_fo4_vehicle_records import container
from build_vehicle_onebody import load, transform_point, world_map, NifFormat as N
from make_esp import (DEFAULT_DIST, DEFAULT_MANIFEST, build_esp, manifest_records,
	manifest_blob_records, update_metadata, write_atomic, ROOT)


VEHICLES = (
	(0x01000C8A, 0x01000ADF, "DrvInterceptor", "Ford Falcon Interceptor",
		"drivables\\interceptor\\interceptor_onebody.nif"),
	(0x01000C8B, 0x01000AE0, "DrvInterceptorHulk", "Ford Falcon Interceptor Wreck",
		"drivables\\interceptor\\interceptor_hulk.nif"),
	(0x01000C8C, 0x01000AF3, "DrvDeSoto", "DeSoto",
		"drivables\\desoto\\desoto_onebody.nif"),
	(0x01000C8D, 0x01000AF4, "DrvDeSotoHulk", "DeSoto Wreck",
		"drivables\\desoto\\desoto_hulk.nif"),
)
PARTS = tuple(
	(form + offset, "Drv" + label + suffix, f"drivables\\{car}\\{car}_{filename}.nif")
	for car, label, form in (("interceptor", "Interceptor", 0x01000C8E),
		("desoto", "DeSoto", 0x01000C93))
	for offset, suffix, filename in ((0, "DoorLeft", "door_left"),
		(1, "DoorRight", "door_right"), (2, "Bonnet", "bonnet"),
		(3, "FrontBumper", "bumper_front"), (4, "RearBumper", "bumper_rear"))
) + (
	(0x01000C98, "DrvDeSotoRearDoorLeft", "drivables\\desoto\\desoto_door_rear_left.nif"),
	(0x01000C99, "DrvDeSotoRearDoorRight", "drivables\\desoto\\desoto_door_rear_right.nif"),
	(0x01000C9A, "DrvDeSotoBoot", "drivables\\desoto\\desoto_boot.nif"),
)


def bounds(model):
	root = load(ROOT / "mod/meshes" / model.replace("\\", "/")).roots[0]
	worlds = world_map(root)
	points = []
	for shape in root.tree():
		if not isinstance(shape, N.NiTriShape) or shape.name.startswith(b"HeadlightCone"):
			continue
		if shape.skin_instance:
			vertices, _ = shape.get_skin_deformation()
			frame = worlds[id(shape.skin_instance.skeleton_root)]
		else:
			vertices, frame = shape.data.vertices, worlds[id(shape)]
		points.extend(transform_point(frame, vertex) for vertex in vertices)
	return tuple(math.floor(min(p[i] for p in points)) for i in range(3)) + tuple(
		math.ceil(max(p[i] for p in points)) for i in range(3))


def author(manifest):
	records = {int(r["form_id"], 16): r for r in manifest_records(manifest)}
	blob_ids = {form for _, form in manifest_blob_records(manifest)}
	wanted = {spec[0]: spec[2] for spec in VEHICLES}
	wanted.update({form: edid for form, edid, _ in PARTS})
	for form, edid in wanted.items():
		if form in blob_ids or (form in records and records[form].get("editor_id") != edid):
			raise ValueError(f"{form:08X} is already allocated")
	containers = next(g["records"] for g in manifest["groups"] if g["signature"] == "CONT")
	containers[:] = [r for r in containers if int(r["form_id"], 16) not in wanted]
	for spec in VEHICLES:
		record = container(records[spec[1]], spec)
		next(s for s in record["subrecords"] if s["type"] == "OBND")["hex"] = struct.pack(
			"<6h", *bounds(spec[4])).hex()
		containers.append(record)
	containers.sort(key=lambda r: int(r["form_id"], 16))
	props = next(g["records"] for g in manifest["groups"] if g["signature"] == "MSTT")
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
			raise SystemExit("Interceptor/DeSoto records or ESP need rebuilding")
		print("Interceptor/DeSoto records and ESP match the authored models")
	else:
		if DEFAULT_MANIFEST.read_bytes() != original:
			raise SystemExit("manifest changed during mesh reads; retry")
		write_atomic(DEFAULT_MANIFEST, encoded)
		write_atomic(DEFAULT_DIST, data)
		print("authored Interceptor, DeSoto, wrecks and thirteen detachable parts")


if __name__ == "__main__":
	main()
