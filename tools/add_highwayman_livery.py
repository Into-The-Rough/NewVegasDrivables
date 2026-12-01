#!/usr/bin/env python3
"""Author the clean Highwayman livery container in the ESP manifest.

The livery is the Highwayman one-body model under another container whose MODS
entries point every body shape at the clean body texture set, the three trim
shapes on atlas 1 at the clean trim set, the number plate faces at the clean
plate set, the atlas 2 and 3 bodies at copies with chrome pipes and blower and
the wheels at the showroom wheel sheet and the glass at an uncracked pane. A swap rebuilds the shape's whole shader
texture set from the record, so each set carries the environment map and its
mask as well as the diffuse and normal. Paint takes the bright sheen map, chrome parts
the chrome map, the rest keep the dull one the model ships with. The engine applies a swap by the shape's
index in a depth-first walk of the model's geometry, so the indices are read from
the built one-body NIF."""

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

from make_esp import update_metadata


ROOT = Path(__file__).resolve().parents[1]
MANIFEST = ROOT / "tools/esp_manifest.json"
ONEBODY = ROOT / "mod/meshes/drivables/highwayman/highwayman_onebody.nif"
BASE = 0x01000B03
CONTAINER = (0x0124BA75, "DrvHighwaymanClean")
FULL_NAME = "Supercharged Highwayman"
DULL = "effects\\shinydull_e.dds"
CHROME = "effects\\chrome_e.dds"
BRIGHT = "effects\\ShinyBright_e.dds"
#texture set form, editor id, the diffuse the shapes carry now, then diffuse, normal, mask, environment to swap in
SETS = (
	(0x0124BA76, "DrvHighwaymanCleanBodyTXST", "textures\\drivables\\highwayman_body_d.dds",
		("drivables\\highwayman_clean_body_d.dds", "drivables\\highwayman_clean_body_n.dds",
			"drivables\\highwayman_clean_body_m.dds", BRIGHT)),
	(0x0124BA77, "DrvHighwaymanCleanTrimTXST", "textures\\drivables\\highwayman_1_d.dds",
		("drivables\\highwayman_clean_1_d.dds", "drivables\\highwayman_1_n.dds", "drivables\\highwayman_1_m.dds", DULL)),
	(0x0124BA78, "DrvHighwaymanCleanPlateTXST", "textures\\drivables\\highwayman_plate_d.dds",
		("drivables\\highwayman_plate_clean_d.dds", "drivables\\highwayman_plate_n.dds", "drivables\\highwayman_plate_m.dds", DULL)),
	(0x0124BA79, "DrvHighwaymanCleanPipesTXST", "textures\\drivables\\highwayman_2_d.dds",
		("drivables\\highwayman_clean_2_d.dds", "drivables\\highwayman_clean_2_n.dds", "drivables\\highwayman_clean_2_m.dds", CHROME)),
	(0x0124BA7A, "DrvHighwaymanCleanBlowerTXST", "textures\\drivables\\highwayman_3_d.dds",
		("drivables\\highwayman_clean_3_d.dds", "drivables\\highwayman_clean_3_n.dds", "drivables\\highwayman_clean_3_m.dds", CHROME)),
	(0x0124BA7B, "DrvHighwaymanCleanWheelTXST", "textures\\drivables\\highwayman_wheel_d.dds",
		("drivables\\highwayman_wheel_clean_d.dds", "drivables\\highwayman_wheel_clean_n.dds", "drivables\\highwayman_wheel_clean_m.dds", CHROME)),
	(0x0124BA7C, "DrvHighwaymanCleanGlassTXST", "textures\\drivables\\highwayman_glass_d.dds",
		("drivables\\highwayman_glass_clean_d.dds", "drivables\\highwayman_glass_clean_n.dds", "drivables\\highwayman_glass_clean_m.dds", BRIGHT)),
)
#atlas 1 shapes that keep their paint: the wheels do not touch the interior cell
TRIM_PREFIX = "HighwaymanBody1_"


def shapes_by_diffuse():
	data = NifFormat.Data()
	with ONEBODY.open("rb") as stream:
		data.read(stream)
	found = {}
	index = 0

	def visit(node):
		nonlocal index
		if isinstance(node, NifFormat.NiGeometry):
			diffuse = next((p.texture_set.textures[0].decode() for p in node.properties
				if isinstance(p, NifFormat.BSShaderPPLightingProperty) and p.texture_set), "")
			found.setdefault(diffuse.lower(), []).append((index, node.name.decode()))
			index += 1
		for child in getattr(node, "children", []):
			if child is not None:
				visit(child)

	visit(data.roots[0])
	return found


def texture_set(donor, form_id, edid, diffuse, normal, mask, environment):
	record = deepcopy(donor)
	record["form_id"] = f"{form_id:08X}"
	record["editor_id"] = edid
	record["subrecords"] = [
		{"type": "EDID", "text": edid + "\0"},
		{"type": "OBND", "hex": "00" * 12},
		{"type": "TX00", "text": diffuse + "\0"},
		{"type": "TX01", "text": normal + "\0"},
		{"type": "TX02", "text": mask + "\0"},
		{"type": "TX05", "text": environment + "\0"},
		{"type": "DNAM", "hex": "0000"},
	]
	return record


def alternate_textures(entries):
	payload = struct.pack("<I", len(entries))
	for index, name, form_id in sorted(entries):
		payload += struct.pack("<I", len(name)) + name.encode("ascii") + struct.pack("<Ii", form_id, index)
	return payload.hex()


def add_records(manifest):
	by_diffuse = shapes_by_diffuse()
	groups = {group["signature"]: group for group in manifest["groups"]}
	containers = groups["CONT"]["records"]
	texture_sets = groups["TXST"]["records"]
	base = next(record for record in containers if int(record["form_id"], 16) == BASE)
	entries = []
	added_sets = []
	for set_id, set_edid, current, (diffuse, normal, mask, environment) in SETS:
		shapes = by_diffuse.get(current.lower(), [])
		if current.endswith("highwayman_1_d.dds"):
			shapes = [(index, name) for index, name in shapes if name.startswith(TRIM_PREFIX)]
		if current.endswith(("highwayman_2_d.dds", "highwayman_3_d.dds")):
			shapes = [(index, name) for index, name in shapes if name.startswith("HighwaymanBody")]
		assert shapes, current
		entries += [(index, name, set_id) for index, name in shapes]
		added_sets.append(texture_set(texture_sets[0], set_id, set_edid, diffuse, normal, mask, environment))
	form_id, edid = CONTAINER
	record = deepcopy(base)
	record["form_id"] = f"{form_id:08X}"
	record["editor_id"] = edid
	subrecords = []
	for entry in base["subrecords"]:
		if entry["type"] == "EDID":
			subrecords.append({"type": "EDID", "text": edid + "\0"})
			continue
		if entry["type"] == "FULL":
			subrecords.append({"type": "FULL", "text": FULL_NAME + "\0"})
			continue
		subrecords.append(deepcopy(entry))
		if entry["type"] == "MODL":
			subrecords.append({"type": "MODS", "hex": alternate_textures(entries)})
	record["subrecords"] = subrecords
	replaced = {int(entry["form_id"], 16) for entry in added_sets} | {form_id}
	containers[:] = [entry for entry in containers if int(entry["form_id"], 16) not in replaced] + [record]
	containers.sort(key=lambda entry: int(entry["form_id"], 16))
	texture_sets[:] = [entry for entry in texture_sets if int(entry["form_id"], 16) not in replaced] + added_sets
	texture_sets.sort(key=lambda entry: int(entry["form_id"], 16))
	update_metadata(manifest)
	return entries


def main():
	manifest = json.loads(MANIFEST.read_text(encoding="utf-8"))
	entries = add_records(manifest)
	MANIFEST.write_text(json.dumps(manifest, indent="\t") + "\n", encoding="utf-8")
	print(f"{MANIFEST.name}: {CONTAINER[1]} {CONTAINER[0] & 0xFFFFFF:06X}, {len(entries)} swapped shapes: "
		+ ", ".join(f"{index} {name}" for index, name, _ in sorted(entries)))


if __name__ == "__main__":
	main()
