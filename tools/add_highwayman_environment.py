#!/usr/bin/env python3
"""Give the Highwayman's chrome a reflection.

Every live Highwayman NIF shares the four atlases, so each shape that samples an
atlas gets the vanilla shinydull cube map in the environment slot and the atlas's
own mask sheet in the environment mask slot, with the environment mapping flag
set. The mask atlas decides where the reflection shows: the bake writes it from
the source metalness, so chrome reflects and paint barely does. The slot layout
is the motorcycle's: diffuse, normal, glow, parallax, environment, mask."""

import argparse
import os
import sys
from pathlib import Path

if os.environ.get("PYTHONHASHSEED") != "0":
	env = os.environ.copy()
	env["PYTHONHASHSEED"] = "0"
	os.execve(sys.executable, [sys.executable] + sys.argv, env)

from pyffi.formats.nif import NifFormat


ROOT = Path(__file__).resolve().parents[1]
FOLDER = ROOT / "mod/meshes/drivables/highwayman"
LIVE = ("highwayman.nif", "highwayman_onebody.nif", "highwayman_door_left.nif", "highwayman_door_right.nif",
	"highwayman_bonnetprop.nif", "highwayman_bootprop.nif", "highwayman_bumper_front.nif",
	"highwayman_bumper_rear.nif")
ENVIRONMENT = b"textures\\effects\\shinydull_e.dds"
ENVIRONMENT_SCALE = 0.8
ATLAS_PREFIX = b"textures\\drivables\\highwayman"


def mask_for(diffuse):
	#highwayman_d.dds -> highwayman_m.dds, highwayman_2_d.dds -> highwayman_2_m.dds
	if not diffuse.startswith(ATLAS_PREFIX) or not diffuse.endswith(b"_d.dds") or b"_hulk_" in diffuse \
			or b"dust" in diffuse:
		return None
	return diffuse[:-len(b"_d.dds")] + b"_m.dds"


def apply(path, check):
	data = NifFormat.Data()
	with path.open("rb") as stream:
		data.read(stream)
	touched = 0
	for block in data.roots[0].tree():
		if not isinstance(block, NifFormat.BSShaderPPLightingProperty) or block.texture_set is None:
			continue
		textures = block.texture_set.textures
		mask = mask_for(textures[0])
		if mask is None:
			continue
		wanted = (ENVIRONMENT, mask, True, ENVIRONMENT_SCALE)
		current = (bytes(textures[4]), bytes(textures[5]), bool(block.shader_flags.sf_environment_mapping),
			round(block.environment_map_scale, 3))
		if current == wanted:
			continue
		if check:
			raise SystemExit(f"{path.name}: {textures[0].decode()} lacks the environment finish")
		if block.texture_set.num_textures < 6:
			block.texture_set.num_textures = 6
			block.texture_set.textures.update_size()
		textures[4] = ENVIRONMENT
		textures[5] = mask
		block.shader_flags.sf_environment_mapping = True
		block.environment_map_scale = ENVIRONMENT_SCALE
		touched += 1
	if touched:
		with path.open("wb") as stream:
			data.write(stream)
	return touched


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--check", action="store_true")
	args = parser.parse_args()
	for name in LIVE:
		path = FOLDER / name
		if not path.is_file():
			continue
		touched = apply(path, args.check)
		print(f"{name}: {'valid' if args.check else f'{touched} shaders given the environment finish'}")


if __name__ == "__main__":
	main()
