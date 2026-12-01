#!/usr/bin/env python3

import argparse
from pathlib import Path

from pyffi.formats.nif import NifFormat


ROOT = Path(__file__).resolve().parents[1]
PROJECT_TEXTURES = {
	"textures\\drivables\\motorcycle\\fallout_moto_d.dds",
	"textures\\drivables\\motorcycle\\fallout_moto_n.dds",
	"textures\\drivables\\motorcycle\\fallout_moto_m.dds",
	"textures\\drivables\\motorcycle\\fallout_moto_glass.dds",
	"textures\\drivables\\motorcycle\\interior_lod0.dds",
}
VANILLA_TEXTURES = {
	"textures\\effects\\chrome_e.dds",
	"textures\\effects\\shinydull_e.dds",
	"textures\\vehicles\\motorcycle01hulk.dds",
	"textures\\vehicles\\motorcycle01_n.dds",
}
FORBIDDEN_NODES = {
	"CarBody1",
	"70_steering_wheel_plastic_",
	"70_steering_wheel_metal_",
	"70_steering_wheel_bump_stitching_",
	"70_steering_wheel_bump_leather2_",
}


def load_nif(path):
	data = NifFormat.Data()
	with path.open("rb") as stream:
		data.inspect(stream)
		stream.seek(0)
		data.read(stream)
	return data


def text(value):
	return value.decode("ascii") if isinstance(value, bytes) else str(value)


def names(data):
	return {text(block.name) for block in data.get_global_iterator() if hasattr(block, "name")}


def texture_paths(data):
	return {
		text(texture).lower()
		for block in data.get_global_iterator()
		if isinstance(block, NifFormat.BSShaderTextureSet)
		for texture in block.textures
		if texture
	}


def validate_version(data, label):
	version = (int(data.version), int(data.user_version), int(data.user_version_2))
	assert version == (0x14020007, 11, 34), f"{label}: unexpected NIF version {version}"


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--data", default=ROOT / "mod", type=Path)
	args = parser.parse_args()
	meshes = args.data / "meshes/drivables/motorcycle"
	textures = args.data / "textures/drivables/motorcycle"
	expected_files = {
		meshes / "motorcycle.nif",
		meshes / "motorcycle_hulk.nif",
		meshes / "skeleton.nif",
		meshes / "mtidle.kf",
		meshes / "motorcycle_parkedproxy.nif",
		meshes / "motorcycle_physproxy.nif",
		*(textures / path.removeprefix("textures\\drivables\\motorcycle\\")
			for path in PROJECT_TEXTURES),
	}
	missing = sorted(str(path.relative_to(args.data)) for path in expected_files if not path.is_file())
	assert not missing, f"missing motorcycle files: {missing}"

	body = load_nif(meshes / "motorcycle.nif")
	skeleton = load_nif(meshes / "skeleton.nif")
	hulk = load_nif(meshes / "motorcycle_hulk.nif")
	for label, data in (("body", body), ("skeleton", skeleton), ("hulk", hulk)):
		validate_version(data, label)

	body_names = names(body)
	skeleton_names = names(skeleton)
	assert not body_names & FORBIDDEN_NODES, f"body retains donor nodes: {body_names & FORBIDDEN_NODES}"
	assert not skeleton_names & FORBIDDEN_NODES, f"skeleton retains donor nodes: {skeleton_names & FORBIDDEN_NODES}"
	assert {"Moto_Body_Base_", "Moto_Wheel_Front_", "Moto_Wheel_Rear_", "Anims_Steer_base_"} <= body_names
	assert {"Bip01", "WheelFL", "WheelRL", "RearAdjust", "SteerFL"} <= skeleton_names

	body_textures = texture_paths(body)
	hulk_textures = texture_paths(hulk)
	assert PROJECT_TEXTURES <= body_textures, f"body texture set is incomplete: {body_textures}"
	assert body_textures <= PROJECT_TEXTURES | VANILLA_TEXTURES, f"unexpected body textures: {body_textures}"
	assert hulk_textures <= VANILLA_TEXTURES, f"unexpected hulk textures: {hulk_textures}"
	assert not texture_paths(skeleton), "skeleton still contains rendered donor geometry"
	for paths in (body_textures, hulk_textures):
		assert not any("thefrontier" in path or "xrocket" in path or "origin" in path for path in paths)

	legacy_meshes = args.data / "meshes/thefrontier/vehicles/driveables/MotorcycleBase"
	legacy_textures = args.data / "textures/thefrontier/vehicles/MotorcycleBase"
	assert not legacy_meshes.exists(), f"legacy directory remains: {legacy_meshes}"
	assert not legacy_textures.exists(), f"legacy directory remains: {legacy_textures}"
	print("motorcycle assets passed")


if __name__ == "__main__":
	main()
