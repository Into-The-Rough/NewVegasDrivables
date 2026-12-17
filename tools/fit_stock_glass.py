#!/usr/bin/env python3
"""Fit each car's side and rear window panes into its body model: fit_stock_glass.py [car ...]"""

import io
import sys
from pathlib import Path

from pyffi.formats.nif import NifFormat as N


ROOT = Path(__file__).resolve().parents[1]
MESHES = ROOT / "mod/meshes/drivables"
PANES = ROOT / "assets/source/stock-glass"
#the car's own windscreen, the fixed panes follow it in the body
CARS = {
	"patrol_car": "PatrolCarGlass",
	"old_rusty_car": "OldRustyGlass",
	"death_car": "DeathCarGlass",
	"truck_flatbed": "FlatbedGlass",
	"truck_fire": "FlatbedGlass",
	"truck_army": "FlatbedGlass",
}
PANE = b"KitGlass_"
#a pane sheet holds its door panes in that door's own space
DOORS = {b"KitOn_DoorFL": b"DoorFL", b"KitOn_DoorFR": b"DoorFR"}


def load(path):
	data = N.Data()
	with path.open("rb") as stream:
		data.read(stream)
	return data


def lifted(shape, sheet):
	stream = io.BytesIO()
	roots = sheet.roots
	try:
		sheet.roots = [shape]
		sheet.write(stream)
	finally:
		sheet.roots = roots
	stream.seek(0)
	clone = N.Data()
	clone.read(stream)
	return clone.roots[0]


def rehang(node, children):
	node.num_children = len(children)
	node.children.update_size()
	for i, child in enumerate(children):
		node.children[i] = child


def fit_panes(model, car, windscreen):
	sheet = load(PANES / f"{car}.nif")
	root = model.roots[0]
	nodes = {block.name: block for block in root.tree() if isinstance(block, N.NiNode)}
	assert nodes[b"Body"].get_transform(root).is_identity(), car
	for node in nodes.values():
		kept = [child for child in node.children if child is not None]
		rehang(node, [child for child in kept if not child.name.startswith(PANE)])
	fitted = []
	for entry in sheet.roots[0].children:
		door = isinstance(entry, N.NiNode)
		assert entry.get_transform(sheet.roots[0]).is_identity(), entry.name
		node = nodes[DOORS[entry.name] if door else b"Body"]
		children = [child for child in node.children if child is not None]
		for shape in entry.children if door else [entry]:
			assert shape.name.startswith(PANE) and shape.get_transform(entry).is_identity(), shape.name
			after = [i for i, child in enumerate(children) if child.name == windscreen.encode() or child.name.startswith(PANE)]
			children.insert(after[-1] + 1 if after and not door else len(children), lifted(shape, sheet))
			fitted.append(f"{shape.name.decode()} in {node.name.decode()}")
		rehang(node, children)
	return fitted


def fit(car, windscreen):
	path = MESHES / car / f"{car}_onebody.nif"
	model = load(path)
	fitted = fit_panes(model, car, windscreen)
	with path.open("wb") as stream:
		model.write(stream)
	print(f"{car}: {', '.join(fitted)}")


def main():
	from build_vehicle_door_props import build
	from build_prop_dust import process
	cars = sys.argv[1:] or CARS
	for car in cars:
		fit(car, CARS[car])
	build(cars)
	for car in cars:
		process(MESHES / car)


if __name__ == "__main__":
	main()
