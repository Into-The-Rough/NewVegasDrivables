#!/usr/bin/env python3
"""Give the Pershing's steel a faint reflection.

Every live tank shape samples the one atlas, so each shader gets the vanilla
shinydull cube map in the environment slot and the bake's mask sheet in the
mask slot with environment mapping on, the motorcycle's slot layout. The mask
comes from the source metalness and roughness, so bare steel reflects and the
matte paint barely does."""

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
FOLDER = ROOT / "mod/meshes/drivables/pershing"
LIVE = ("pershing.nif", "pershing_onebody.nif")
ENVIRONMENT = b"textures\\effects\\shinydull_e.dds"
MASK = b"textures\\drivables\\pershing_m.dds"
DIFFUSE = b"textures\\drivables\\pershing_d.dds"
ENVIRONMENT_SCALE = 0.8


def apply(path, check):
	data = NifFormat.Data()
	with path.open("rb") as stream:
		data.read(stream)
	touched = 0
	for block in data.roots[0].tree():
		if not isinstance(block, NifFormat.BSShaderPPLightingProperty) or block.texture_set is None:
			continue
		textures = block.texture_set.textures
		if bytes(textures[0]) != DIFFUSE:
			continue
		wanted = (ENVIRONMENT, MASK, True, ENVIRONMENT_SCALE)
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
		textures[5] = MASK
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
