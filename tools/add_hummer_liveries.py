#!/usr/bin/env python3
"""Author the H1's Nuka-Cola and Sunset Sarsaparilla livery containers in the ESP manifest.

Each livery is the H1 one-body model under another container whose MODS entries point
every shape painted with hummer_paint_d at the livery's texture set. The engine applies
a swap by the shape's index in a depth-first walk of the model's geometry, so the
shapes and indices are read from the built one-body NIF."""

import json
import os
import struct
import sys
from copy import deepcopy
from pathlib import Path

if os.environ.get("PYTHONHASHSEED") != "0":
	env = os.environ.copy()
	env["PYTHONHASHSEED"] = "0"
	os.execve(sys.executable, [sys.executable] + sys.argv, env)

from pyffi.formats.nif import NifFormat

from add_formula_liveries import texture_set
from make_esp import update_metadata


ROOT = Path(__file__).resolve().parents[1]
MANIFEST = ROOT / "tools/esp_manifest.json"
ONEBODY = ROOT / "mod/meshes/drivables/hummer/hummer_onebody.nif"
BASE = 0x01000CDA
PAINT = "textures\\drivables\\hummer_paint_d.dds"
#container form, editor id, diffuse stem, texture set form, texture set editor id
LIVERIES = (
	(0x0124BA71, "DrvHummerNukaCola", "hummer_nuka_paint_d", 0x0124BA73, "DrvHummerNukaColaPaintTXST"),
	(0x0124BA72, "DrvHummerSunset", "hummer_sunset_paint_d", 0x0124BA74, "DrvHummerSunsetPaintTXST"),
)


def painted_shapes():
	data = NifFormat.Data()
	with ONEBODY.open("rb") as stream:
		data.read(stream)
	shapes = []

	def visit(node):
		if isinstance(node, NifFormat.NiGeometry):
			diffuse = next((p.texture_set.textures[0].decode() for p in node.properties
				if isinstance(p, NifFormat.BSShaderPPLightingProperty)), "")
			if diffuse.lower() == PAINT:
				shapes.append((len(shapes_seen), node.name.decode()))
			shapes_seen.append(node)
		for child in getattr(node, "children", []):
			if child is not None:
				visit(child)

	shapes_seen = []
	visit(data.roots[0])
	return shapes


def alternate_textures(shapes, form_id):
	payload = struct.pack("<I", len(shapes))
	for index, name in shapes:
		payload += struct.pack("<I", len(name)) + name.encode("ascii") + struct.pack("<Ii", form_id, index)
	return payload.hex()


def add_records(manifest):
	shapes = painted_shapes()
	assert shapes and any(name == "HummerPaint" for _, name in shapes), shapes
	groups = {group["signature"]: group for group in manifest["groups"]}
	containers = groups["CONT"]["records"]
	texture_sets = groups["TXST"]["records"]
	base = next(record for record in containers if int(record["form_id"], 16) == BASE)
	added_containers, added_sets = [], []
	for form_id, edid, diffuse, set_id, set_edid in LIVERIES:
		added_sets.append(texture_set(texture_sets[0], set_id, set_edid, diffuse, "hummer_paint_n"))
		record = deepcopy(base)
		record["form_id"] = f"{form_id:08X}"
		record["editor_id"] = edid
		subrecords = []
		for entry in base["subrecords"]:
			if entry["type"] == "EDID":
				subrecords.append({"type": "EDID", "text": edid + "\0"})
				continue
			if entry["type"] == "FULL":
				name = "Nuka-Cola Monster Truck" if edid == "DrvHummerNukaCola" else "Sunset Sarsaparilla Monster Truck"
				subrecords.append({"type": "FULL", "text": name + "\0"})
				continue
			subrecords.append(deepcopy(entry))
			if entry["type"] == "MODL":
				subrecords.append({"type": "MODS", "hex": alternate_textures(shapes, set_id)})
		record["subrecords"] = subrecords
		added_containers.append(record)
	replaced = {int(record["form_id"], 16) for record in added_containers + added_sets}
	containers[:] = [entry for entry in containers if int(entry["form_id"], 16) not in replaced] + added_containers
	containers.sort(key=lambda entry: int(entry["form_id"], 16))
	texture_sets[:] = [entry for entry in texture_sets if int(entry["form_id"], 16) not in replaced] + added_sets
	texture_sets.sort(key=lambda entry: int(entry["form_id"], 16))
	update_metadata(manifest)
	return shapes


def main():
	manifest = json.loads(MANIFEST.read_text(encoding="utf-8"))
	shapes = add_records(manifest)
	MANIFEST.write_text(json.dumps(manifest, indent="\t") + "\n", encoding="utf-8")
	print(f"{MANIFEST.name}: liveries " + ", ".join(f"{edid} {form_id & 0xFFFFFF:06X}" for form_id, edid, *_ in LIVERIES)
		+ f", painted shapes {shapes}")


if __name__ == "__main__":
	main()
