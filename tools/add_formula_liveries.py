#!/usr/bin/env python3
"""Author the Formula racer's livery containers and texture sets in the ESP manifest.

Each livery is the same one-body model with alternate textures: a container
record carrying MODS entries that point body, wheel and interior shapes at
texture set records. The engine applies a swap by the shape's index in a
depth-first walk of the model's geometry, so the indices are read from the
built one-body NIF rather than typed."""

import hashlib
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

from add_formula_records import BOUNDS, FORM_ID, MODEL, NAME, walk_records
from make_esp import update_metadata


ROOT = Path(__file__).resolve().parents[1]
MANIFEST = ROOT / "tools/esp_manifest.json"
ONEBODY = ROOT / "mod/meshes/drivables/formula/formula_onebody.nif"
#texture set paths are relative to Data\textures, unlike the paths inside a nif
TEXTURES = "drivables\\"
BODY_SHAPES = ("FormulaBody", "FormulaArmFL", "FormulaArmFR", "FormulaArmRL", "FormulaArmRR",
	"FormulaKnuckleFL", "FormulaKnuckleFR")
WHEEL_SHAPES = ("WheelFL", "WheelFR", "WheelRL", "WheelRR")
INTERIOR_SHAPES = ("FormulaInterior",)
#livery: container form, editor id, then per material (diffuse stem, normal stem, texture set form, editor id)
LIVERIES = {
	"red": (0x01000BBD, "DrvFormulaRed", {
		"body": ("formula_red_body_d", "formula_body_n", 0x01000BC0, "DrvFormulaRedBodyTXST"),
	}),
	"green": (0x01000BBE, "DrvFormulaGreen", {
		"body": ("formula_green_body_d", "formula_body_n", 0x01000BC1, "DrvFormulaGreenBodyTXST"),
	}),
	"rust": (0x01000BBF, "DrvFormulaRust", {
		"body": ("formula_rust_body_d", "formula_rust_body_n", 0x01000BC2, "DrvFormulaRustBodyTXST"),
		"wheels": ("formula_rust_wheels_d", "formula_rust_wheels_n", 0x01000BC3, "DrvFormulaRustWheelsTXST"),
		"interior": ("formula_rust_interior_d", "formula_rust_interior_n", 0x01000BC4, "DrvFormulaRustInteriorTXST"),
	}),
}
SHAPES = {"body": BODY_SHAPES, "wheels": WHEEL_SHAPES, "interior": INTERIOR_SHAPES}


def geometry_order():
	data = NifFormat.Data()
	with ONEBODY.open("rb") as stream:
		data.read(stream)
	order = []

	def visit(node):
		if isinstance(node, NifFormat.NiGeometry):
			order.append(node.name.decode())
		for child in getattr(node, "children", []):
			if child is not None:
				visit(child)

	visit(data.roots[0])
	return order


def texture_set(donor, form_id, edid, diffuse, normal):
	record = deepcopy(donor)
	record["form_id"] = f"{form_id:08X}"
	record["editor_id"] = edid
	record["subrecords"] = [
		{"type": "EDID", "text": edid + "\0"},
		{"type": "OBND", "hex": "00" * 12},
		{"type": "TX00", "text": f"{TEXTURES}{diffuse}.dds\0"},
		{"type": "TX01", "text": f"{TEXTURES}{normal}.dds\0"},
		{"type": "DNAM", "hex": "0000"},
	]
	return record


def alternate_textures(order, swaps):
	entries = []
	for material, form_id in swaps:
		for name in SHAPES[material]:
			entries.append((order.index(name), name, form_id))
	entries.sort()
	payload = struct.pack("<I", len(entries))
	for index, name, form_id in entries:
		payload += struct.pack("<I", len(name)) + name.encode("ascii") + struct.pack("<Ii", form_id, index)
	return payload.hex()


def add_records(manifest):
	order = geometry_order()
	groups = {group["signature"]: group for group in manifest["groups"]}
	containers = groups["CONT"]["records"]
	texture_sets = groups["TXST"]["records"]
	base = next(record for record in containers if int(record["form_id"], 16) == FORM_ID)
	txst_donor = texture_sets[0]
	added_containers = []
	added_sets = []
	for livery, (form_id, edid, materials) in LIVERIES.items():
		swaps = []
		for material, (diffuse, normal, set_id, set_edid) in materials.items():
			added_sets.append(texture_set(txst_donor, set_id, set_edid, diffuse, normal))
			swaps.append((material, set_id))
		record = deepcopy(base)
		record["form_id"] = f"{form_id:08X}"
		record["editor_id"] = edid
		record["subrecords"] = [
			{"type": "EDID", "text": edid + "\0"},
			{"type": "OBND", "hex": struct.pack("<6h", *BOUNDS).hex()},
			{"type": "FULL", "text": NAME + "\0"},
			{"type": "MODL", "text": MODEL + "\0"},
			{"type": "MODS", "hex": alternate_textures(order, swaps)},
			next(deepcopy(entry) for entry in base["subrecords"] if entry["type"] == "DATA"),
		]
		added_containers.append(record)
	replaced = {int(record["form_id"], 16) for record in added_containers + added_sets}
	containers[:] = [entry for entry in containers if int(entry["form_id"], 16) not in replaced] + added_containers
	containers.sort(key=lambda entry: int(entry["form_id"], 16))
	texture_sets[:] = [entry for entry in texture_sets if int(entry["form_id"], 16) not in replaced] + added_sets
	texture_sets.sort(key=lambda entry: int(entry["form_id"], 16))
	update_metadata(manifest)
	return order


def main():
	manifest = json.loads(MANIFEST.read_text(encoding="utf-8"))
	order = add_records(manifest)
	MANIFEST.write_text(json.dumps(manifest, indent="\t") + "\n", encoding="utf-8")
	print(f"{MANIFEST.name}: liveries " + ", ".join(f"{edid} {form_id:06X}" for form_id, edid, _ in LIVERIES.values())
		+ f", swap order {order}")


if __name__ == "__main__":
	main()
