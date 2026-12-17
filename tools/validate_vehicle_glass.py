#!/usr/bin/env python3

from pathlib import Path
import argparse

from pyffi.formats.nif import NifFormat


ROOT = Path(__file__).resolve().parents[1]
MESH_ROOT = ROOT / "mod" / "meshes" / "drivables"
GLASS_SHAPES = {
	"HummerGlassFront", "HummerGlassLeft", "HummerGlassRight", "HummerGlassRearLeft", "HummerGlassRearRight",
	"InterceptorGlassFront",
	"InterceptorGlassDoorFL", "InterceptorGlassDoorFR", "InterceptorGlassQuarterL", "InterceptorGlassQuarterR",
	"Type73606Glass",
	"HighwaymanGlass",
	"HighwaymanGlassFront",
	"HighwaymanGlassLeft",
	"HighwaymanGlassRight",
	"HighwaymanGlassRear", "HighwaymanGlassRearLeft", "HighwaymanGlassRearRight",
	"HotrodGlass",
	"CorvegaBodyGlass_DoorFL",
	"CorvegaBodyGlass_DoorFR",
	"CorvegaBodyGlass_Body",
	"OldRustyGlass",
	"DeathCarGlass",
	"PatrolCarGlass",
	"FlatbedGlass",
	"DeSotoGlass_Front", "DeSotoGlass_Rear", "DeSotoGlass_DoorFL",
	"DeSotoGlass_DoorFR", "DeSotoGlass_RearLeft", "DeSotoGlass_RearRight",
	"JeepArmyGlass_Front",
	"KitGlass_Left", "KitGlass_Right", "KitGlass_Rear", "KitGlass_RearLeft", "KitGlass_RearRight",
}
#the side and rear panes fit_stock_glass.py puts in a car's body
DOOR_PANES = {"KitGlass_Left", "KitGlass_Right"}
ALL_PANES = DOOR_PANES | {"KitGlass_Rear", "KitGlass_RearLeft", "KitGlass_RearRight"}
EXPECTED = {
	"hummer": {"HummerGlassFront", "HummerGlassLeft", "HummerGlassRight", "HummerGlassRearLeft", "HummerGlassRearRight"},
	"interceptor": {"InterceptorGlassFront", "InterceptorGlassDoorFL", "InterceptorGlassDoorFR", "InterceptorGlassQuarterL", "InterceptorGlassQuarterR"},
	"buggy_736": {"Type73606Glass"},
	"corvega": {
		"CorvegaBodyGlass_DoorFL",
		"CorvegaBodyGlass_DoorFR",
		"CorvegaBodyGlass_Body",
	},
	"highwayman": {
		"HighwaymanGlassFront",
		"HighwaymanGlassLeft",
		"HighwaymanGlassRight",
		"HighwaymanGlassRear", "HighwaymanGlassRearLeft", "HighwaymanGlassRearRight",
	},
	"hotrod": {"HotrodGlass"},
	"old_rusty_car": {"OldRustyGlass"} | ALL_PANES,
	"death_car": {"DeathCarGlass"} | ALL_PANES,
	"patrol_car": {"PatrolCarGlass"} | ALL_PANES,
	"truck_flatbed": {"FlatbedGlass", "KitGlass_Rear"} | DOOR_PANES,
	"truck_army": {"FlatbedGlass", "KitGlass_Rear"} | DOOR_PANES,
	"truck_fire": {"FlatbedGlass"} | DOOR_PANES,
	"desoto": {"DeSotoGlass_Front", "DeSotoGlass_Rear", "DeSotoGlass_DoorFL",
		"DeSotoGlass_DoorFR", "DeSotoGlass_RearLeft", "DeSotoGlass_RearRight"},
	"jeep_army": {"JeepArmyGlass_Front"},
}


def load(path):
	data = NifFormat.Data()
	with path.open("rb") as stream:
		data.read(stream)
	return data


def geometry(data):
	shapes = {}
	duplicates = set()
	for block in data.roots[0].tree():
		if not isinstance(block, NifFormat.NiGeometry) or not block.name:
			continue
		name = block.name.decode()
		if name in shapes:
			duplicates.add(name)
		shapes[name] = block
	return shapes, duplicates


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--vehicle", action="append", choices=EXPECTED)
	args = parser.parse_args()
	failures = []
	paths = sorted(MESH_ROOT.glob("*/*_onebody.nif"))
	if args.vehicle:
		paths = [path for path in paths if path.parent.name in args.vehicle]
	for path in paths:
		vehicle = path.parent.name
		data = load(path)
		shapes, duplicates = geometry(data)
		actual = set(shapes) & GLASS_SHAPES
		expected = EXPECTED.get(vehicle, set())
		duplicate_glass = duplicates & GLASS_SHAPES
		if duplicate_glass:
			failures.append(
				f"{vehicle} duplicates glass names {sorted(duplicate_glass)}")
		if actual != expected:
			failures.append(
				f"{vehicle} glass shapes are {sorted(actual)}, expected {sorted(expected)}")
		if vehicle == "patrol_car" and "PatrolCarBadge" not in shapes:
			failures.append("patrol_car is missing PatrolCarBadge")
		if vehicle in ("old_rusty_car", "death_car", "patrol_car", "truck_flatbed"):
			for pane in sorted(expected):
				shape = shapes.get(pane)
				if shape is None or not any(
						isinstance(prop, NifFormat.NiAlphaProperty)
						for prop in shape.get_properties()):
					failures.append(f"{vehicle} {pane} is missing or has no alpha property")
		if vehicle == "hotrod" and "HotrodGlass" in shapes:
			glass = shapes["HotrodGlass"]
			if glass.data.num_vertices != 29 or glass.data.num_triangles != 26:
				failures.append(
					f"hotrod glass is {glass.data.num_vertices}v/"
					f"{glass.data.num_triangles}t, expected 29v/26t")
			if not any(isinstance(prop, NifFormat.NiAlphaProperty)
					for prop in glass.get_properties()):
				failures.append("hotrod glass has no alpha property")
		if vehicle == "highwayman":
			blocks = list(data.roots[0].tree())
			parents = {id(child): parent for parent in blocks
				if isinstance(parent, NifFormat.NiNode)
				for child in parent.children if child}
			expected_layout = {
				"HighwaymanGlassFront": ("Body", 2016),
				"HighwaymanGlassLeft": ("DoorFL", 408),
				"HighwaymanGlassRight": ("DoorFR", 408),
				"HighwaymanGlassRear": ("Body", 440),
				"HighwaymanGlassRearLeft": ("Body", 168),
				"HighwaymanGlassRearRight": ("Body", 168),
			}
			for shape_name, (parent_name, triangles) in expected_layout.items():
				shape = shapes.get(shape_name)
				parent = parents.get(id(shape)) if shape else None
				if shape is None or parent is None or not parent.name \
						or parent.name.decode() != parent_name \
						or shape.data.num_triangles != triangles:
					failures.append(
						f"highwayman {shape_name} is not {triangles} triangles under {parent_name}")
	if failures:
		for failure in failures:
			print(f"FAIL {failure}")
		raise SystemExit(1)
	print(f"PASS vehicle glass contract across {len(paths)} one-body meshes")


if __name__ == "__main__":
	main()
