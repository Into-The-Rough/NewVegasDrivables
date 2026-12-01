#!/usr/bin/env python3

import argparse
import shutil
from pathlib import Path
from reduce_environment_masks import reduce_masks

from pyffi.formats.nif import NifFormat


ROOT = Path(__file__).resolve().parents[1]
MESHES = ROOT / "mod/meshes/drivables/motorcycle"
TEXTURES = ROOT / "mod/textures/drivables/motorcycle"
TEXTURE_FILES = {
	"FalloutMoto_Base_color.dds": "fallout_moto_d.dds",
	"FalloutMoto_N.dds": "fallout_moto_n.dds",
	"FalloutMoto_M.dds": "fallout_moto_m.dds",
	"FalloutMoto_glass.dds": "fallout_moto_glass.dds",
	"interior_lod0.dds": "interior_lod0.dds",
}
TEXTURE_PATHS = {
	f"textures\\thefrontier\\vehicles\\motorcyclebase\\{source.lower()}":
		f"textures\\drivables\\motorcycle\\{target}"
	for source, target in TEXTURE_FILES.items()
}
DONOR_NODES = {
	b"CarBody1",
	b"70_steering_wheel_plastic_",
	b"70_steering_wheel_metal_",
	b"70_steering_wheel_bump_stitching_",
	b"70_steering_wheel_bump_leather2_",
}


def load_nif(path):
	data = NifFormat.Data()
	with path.open("rb") as stream:
		data.inspect(stream)
		stream.seek(0)
		data.read(stream)
	return data


def remove_donor_nodes(data):
	removed = set()
	for block in data.get_global_iterator():
		if not isinstance(block, NifFormat.NiNode):
			continue
		children = [child for child in block.children if child and child.name not in DONOR_NODES]
		removed.update(child.name for child in block.children if child and child.name in DONOR_NODES)
		if len(children) == len(block.children):
			continue
		block.num_children = len(children)
		block.children.update_size()
		for index, child in enumerate(children):
			block.children[index] = child
	return removed


def repath_textures(data):
	changed = 0
	for block in data.get_global_iterator():
		if not isinstance(block, NifFormat.BSShaderTextureSet):
			continue
		for index, value in enumerate(block.textures):
			path = value.decode("ascii") if isinstance(value, bytes) else str(value)
			replacement = TEXTURE_PATHS.get(path.lower())
			if replacement is None:
				continue
			block.textures[index] = replacement.encode("ascii")
			changed += 1
	return changed


def write_nif(source, output, expected_removed, repath):
	data = load_nif(source)
	removed = remove_donor_nodes(data)
	if removed != expected_removed:
		raise RuntimeError(f"{source.name}: removed {sorted(removed)}, expected {sorted(expected_removed)}")
	changed = repath_textures(data) if repath else 0
	if repath and changed == 0:
		raise RuntimeError(f"{source.name}: no motorcycle texture paths found")
	with output.open("wb") as stream:
		data.write(stream)
	print(f"{source.name}: removed {len(removed)} donor nodes, repathed {changed} texture slots")


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--meshes", required=True, type=Path)
	parser.add_argument("--textures", required=True, type=Path)
	args = parser.parse_args()
	MESHES.mkdir(parents=True, exist_ok=True)
	TEXTURES.mkdir(parents=True, exist_ok=True)
	write_nif(args.meshes / "MotorcycleBase.nif", MESHES / "motorcycle.nif",
		DONOR_NODES, True)
	write_nif(args.meshes / "skeleton.nif", MESHES / "skeleton.nif", {b"CarBody1"}, False)
	shutil.copy2(args.meshes / "MotorcycleHulk.nif", MESHES / "motorcycle_hulk.nif")
	shutil.copy2(args.meshes / "mtidle.kf", MESHES / "mtidle.kf")
	for source, target in TEXTURE_FILES.items():
		shutil.copy2(args.textures / source, TEXTURES / target)
	reduce_masks(TEXTURES.parent, TEXTURES.parent, ('motorcycle/fallout_moto_m.dds',))


if __name__ == "__main__":
	main()
