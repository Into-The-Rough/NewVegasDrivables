#!/usr/bin/env python3
"""Vehicle death effects from vanilla explosion meshes and the Leartes particle atlases.

The wreck fire is the generic explosion mesh re-keyed into a twenty second burn: flame
sprites pick random cells of the fire sheet and flicker along their row, the smoke column
picks random cells of the smoke sheet, embers use the vanilla dust sheet. Templates are
read straight from the game's meshes archive so nothing vanilla needs to live in the repo.
"""

import argparse
import struct
import zlib
from io import BytesIO
from pathlib import Path

from pyffi.formats.nif import NifFormat

ROOT = Path(__file__).resolve().parents[1]
DEFAULT_BSA = Path("/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data/Fallout - Meshes.bsa")
FIRE_TEMPLATE = "meshes\\effects\\explosiongenericl01.nif"
FIRE_OUTPUT = ROOT / "mod/meshes/drivables/effects/vehicle_wreck_fire.nif"
BLAST_TEMPLATE = "meshes\\effects\\explosionbigfiry.nif"
BLAST_OUTPUT = ROOT / "mod/meshes/drivables/effects/vehicle_death_blast.nif"
FIREBALL_GRID = 4
FIREBALL_FRAMES = 16
FIREBALL_FPS = 10.0
PARTICLES = "textures\\drivables\\particles\\"
FIRE_LENGTH = 22.0
FIRE_BURN = 17.0
SMOKE_TAIL = 20.0


class Bsa:
	def __init__(self, path):
		self.file = open(path, "rb")
		magic, version, offset, self.flags, folders, files, folder_names, file_names, _ = struct.unpack("<4sIIIIIIII", self.file.read(36))
		if magic != b"BSA\0":
			raise ValueError(f"{path} is not a BSA")
		self.file.seek(offset)
		records = [struct.unpack("<QII", self.file.read(16)) for _ in range(folders)]
		self.file.seek(offset + folders * 16 + folder_names + folders + files * 16)
		names = self.file.read(file_names).split(b"\0")
		self.files = {}
		index = 0
		for _, count, folder_offset in records:
			self.file.seek(folder_offset - file_names)
			length = self.file.read(1)[0]
			folder = self.file.read(length)[:-1].decode("latin1")
			for _ in range(count):
				_, size, data_offset = struct.unpack("<QII", self.file.read(16))
				self.files[(folder + "\\" + names[index].decode("latin1")).lower()] = (size, data_offset)
				index += 1

	def read(self, name):
		size, offset = self.files[name.lower()]
		self.file.seek(offset)
		compressed = bool(self.flags & 4) ^ bool(size & 0x40000000)
		size &= 0x3FFFFFFF
		if self.flags & 0x100:
			length = self.file.read(1)[0]
			self.file.read(length)
			size -= length + 1
		data = self.file.read(size)
		return zlib.decompress(data[4:]) if compressed else data


def load(payload):
	data = NifFormat.Data()
	data.read(BytesIO(payload))
	return data


def name_of(block):
	name = getattr(block, "name", None)
	return name.decode("ascii") if isinstance(name, bytes) else str(name or "")


def blocks_of(data, type_name):
	return [b for b in data.blocks if type(b).__name__ == type_name]


def particle_system(data, name):
	for block in blocks_of(data, "NiParticleSystem"):
		if name_of(block) == name:
			return block
	raise KeyError(name)


def texturing(system):
	for prop in system.properties:
		if isinstance(prop, NifFormat.NiTexturingProperty):
			return prop
	raise KeyError("no texturing property on " + name_of(system))


def modifier(system, type_name):
	for mod in system.modifiers:
		if type(mod).__name__ == type_name:
			return mod
	raise KeyError(type_name + " on " + name_of(system))


def set_texture(system, path, quadrants=0):
	"""Atlas cells are explicit (u offset, u scale, v offset, v scale) entries, one per grid cell."""
	prop = texturing(system)
	prop.base_texture.source.file_name = path.encode("ascii")
	data = system.data
	data.has_uv_quadrants = quadrants > 0
	data.num_uv_quadrants = quadrants
	data.uv_quadrants.update_size()
	side = int(round(quadrants ** 0.5)) if quadrants else 0
	if side * side != quadrants:
		raise ValueError(f"{quadrants} cells is not a square grid")
	for index in range(quadrants):
		cell = data.uv_quadrants[index]
		cell.x = (index % side) / side
		cell.y = 1.0 / side
		cell.z = (index // side) / side
		cell.w = 1.0 / side


def set_keys(interpolator, keys):
	group = interpolator.data.data
	group.num_keys = len(keys)
	group.keys.update_size()
	for index, (time, value) in enumerate(keys):
		group.keys[index].time = time
		group.keys[index].value = value


def text(value):
	return value.decode("ascii") if isinstance(value, bytes) else str(value or "")


def controlled(sequence, node, controller_type, variable=""):
	for block in sequence.controlled_blocks:
		if text(block.node_name) != node or text(block.controller_type) != controller_type:
			continue
		if variable and text(block.variable_1) != variable:
			continue
		yield block


def key_emitter(sequence, node, emitter, active_keys, birth_keys):
	"""Emitter on/off windows and birth rate for one particle system inside the sequence."""
	found = 0
	for block in controlled(sequence, node, "NiPSysEmitterCtlr", emitter):
		interpolator = block.interpolator
		if isinstance(interpolator, NifFormat.NiBoolInterpolator):
			set_keys(interpolator, active_keys)
			found += 1
		elif isinstance(interpolator, NifFormat.NiFloatInterpolator):
			if interpolator.data is None:
				interpolator.data = NifFormat.NiFloatData()
				interpolator.data.data.interpolation = 1
			interpolator.float_value = -3.4028234663852886e38
			set_keys(interpolator, birth_keys)
			found += 1
	if found != 2:
		raise RuntimeError(f"{node} emitter controls not found ({found})")


def key_visibility(sequence, node, keys):
	for block in controlled(sequence, node, "NiVisController"):
		set_keys(block.interpolator, keys)
		return
	raise RuntimeError(node + " visibility not found")


def key_float(sequence, node, controller_type, keys, variable=""):
	for block in controlled(sequence, node, controller_type, variable):
		set_keys(block.interpolator, keys)
		return
	raise RuntimeError(f"{node} {controller_type} not found")


def stretch(data, length):
	"""Every controller and the sequence itself run to the new length."""
	for sequence in blocks_of(data, "NiControllerSequence"):
		sequence.stop_time = length
	for block in data.blocks:
		if isinstance(block, NifFormat.NiTimeController) and block.stop_time > 0:
			block.stop_time = length
	for key in blocks_of(data, "NiTextKeyExtraData"):
		for text_key in key.text_keys:
			if text_key.value.startswith(b"end"):
				text_key.time = length


def cell_transform(desc, columns):
	"""The engine rotates, translates, then scales about the centre, as every vanilla effect is authored."""
	desc.has_texture_transform = True
	desc.tiling.u = 1.0 / columns
	desc.tiling.v = 1.0 / columns
	desc.translation.u = cell_key(0, columns)
	desc.translation.v = cell_key(0, columns)
	desc.w_rotation = 0
	desc.transform_type = 1
	desc.center_offset.u = 0.5
	desc.center_offset.v = 0.5


def cell_key(index, columns):
	"""Translation that lands the scaled window on cell `index` along one axis."""
	return index - (columns / 2.0 - 0.5)


def neutral_transform(system, sequence, node):
	"""The template scales its cloud sheet over time, which throws a finer grid off the atlas."""
	prop = texturing(system)
	desc = prop.base_texture
	desc.tiling.u = 1.0
	desc.tiling.v = 1.0
	desc.translation.u = 0
	desc.translation.v = 0
	for block in controlled(sequence, node, "NiTextureTransformController"):
		set_keys(block.interpolator, [(0.0, 1.0), (12.33, 1.0)])


def flicker(system, columns, fps):
	"""Slide the atlas one column per frame and loop, so a particle plays its own row.

	The particle's own cell already scales the window, so this transform only translates."""
	prop = texturing(system)
	desc = prop.base_texture
	desc.has_texture_transform = True
	desc.tiling.u = 1.0
	desc.tiling.v = 1.0
	desc.translation.u = 0
	desc.translation.v = 0
	desc.w_rotation = 0
	desc.transform_type = 1
	desc.center_offset.u = 0.5
	desc.center_offset.v = 0.5
	controller = NifFormat.NiTextureTransformController()
	controller.flags = 0x48
	controller.frequency = 1.0
	controller.phase = 0.0
	controller.start_time = 0.0
	controller.stop_time = columns / fps
	controller.target = prop
	controller.texture_slot = 0
	controller.operation = 0
	controller.interpolator = NifFormat.NiFloatInterpolator()
	controller.interpolator.float_value = -3.4028234663852886e38
	controller.interpolator.data = NifFormat.NiFloatData()
	controller.interpolator.data.data.interpolation = 5
	set_keys(controller.interpolator, [(frame / fps, frame / columns) for frame in range(columns)] + [(columns / fps, 0.0)])
	controller.next_controller = prop.controller
	prop.controller = controller


def flipbook(system, columns, frames, fps):
	"""Play the sheet once, one cell per frame across rows, for every particle in step."""
	prop = texturing(system)
	desc = prop.base_texture
	cell_transform(desc, columns)
	length = frames / fps
	for operation, value in ((1, lambda f: cell_key(f // columns, columns)), (0, lambda f: cell_key(f % columns, columns))):
		controller = NifFormat.NiTextureTransformController()
		controller.flags = 0x4C
		controller.frequency = 1.0
		controller.phase = 0.0
		controller.start_time = 0.0
		controller.stop_time = length
		controller.target = prop
		controller.texture_slot = 0
		controller.operation = operation
		controller.interpolator = NifFormat.NiFloatInterpolator()
		controller.interpolator.float_value = -3.4028234663852886e38
		controller.interpolator.data = NifFormat.NiFloatData()
		controller.interpolator.data.data.interpolation = 5
		set_keys(controller.interpolator, [(frame / fps, value(frame)) for frame in range(frames)] + [(length, value(frames - 1))])
		controller.next_controller = prop.controller
		prop.controller = controller


def colour(system, colours, fade_in, fade_out, one_end, two_start, two_end, three_start):
	mod = modifier(system, "BSPSysSimpleColorModifier")
	mod.fade_in_percent = fade_in
	mod.fade_out_percent = fade_out
	mod.color_1_end_percent = one_end
	mod.color_2_start_percent = two_start
	mod.color_2_end_percent = two_end
	mod.color_3_start_percent = three_start
	for index, (r, g, b, a) in enumerate(colours):
		mod.colors[index].r = r
		mod.colors[index].g = g
		mod.colors[index].b = b
		mod.colors[index].a = a


def grow_fade(system, grow, fade, base_scale=None):
	mod = modifier(system, "NiPSysGrowFadeModifier")
	mod.grow_time = grow
	mod.fade_time = fade
	if base_scale is not None:
		mod.base_scale = base_scale


def build_fire(template):
	data = load(template)
	sequence = blocks_of(data, "NiControllerSequence")[0]
	stretch(data, FIRE_LENGTH)

	flames = particle_system(data, "pMainExplosionfireFX")
	set_texture(flames, PARTICLES + "leartes_fire.dds", 4)
	emitter = modifier(flames, "NiPSysCylinderEmitter")
	emitter.radius = 55.0
	emitter.height = 30.0
	emitter.speed = 70.0
	emitter.speed_variation = 40.0
	emitter.declination = 0.0
	emitter.declination_variation = 0.35
	emitter.life_span = 1.1
	emitter.life_span_variation = 0.4
	emitter.initial_radius = 38.0
	emitter.initial_radius_variation = 14.0
	flames.data.bs_max_vertices = 120
	grow_fade(flames, 0.25, 0.45)
	colour(flames, [(1.0, 0.92, 0.55, 1.0), (1.0, 0.45, 0.08, 1.0), (0.35, 0.05, 0.0, 0.0)], 0.08, 0.35, 0.3, 0.45, 0.7, 0.85)
	key_emitter(sequence, "pMainExplosionfireFX", "NiPSysCylinderEmitter:0",
		[(0.0, 1), (FIRE_BURN, 1), (FIRE_BURN + 0.05, 0), (FIRE_LENGTH, 0)],
		[(0.0, 70.0), (2.0, 70.0), (10.0, 40.0), (FIRE_BURN, 12.0), (FIRE_LENGTH, 0.0)])

	smoke = particle_system(data, "pMainSmokeFX01")
	set_texture(smoke, PARTICLES + "leartes_smoke.dds", 4)
	emitter = modifier(smoke, "NiPSysCylinderEmitter")
	emitter.radius = 40.0
	emitter.height = 20.0
	emitter.speed = 55.0
	emitter.speed_variation = 30.0
	emitter.declination = 0.0
	emitter.declination_variation = 0.25
	emitter.life_span = 4.5
	emitter.life_span_variation = 1.5
	emitter.initial_radius = 60.0
	emitter.initial_radius_variation = 25.0
	smoke.data.bs_max_vertices = 70
	grow_fade(smoke, 1.2, 1.8, 1.0)
	colour(smoke, [(0.25, 0.22, 0.2, 0.8), (0.12, 0.11, 0.1, 0.65), (0.08, 0.08, 0.08, 0.0)], 0.1, 0.4, 0.25, 0.35, 0.6, 0.75)
	key_emitter(sequence, "pMainSmokeFX01", "NiPSysCylinderEmitter:0",
		[(0.0, 1), (SMOKE_TAIL, 1), (SMOKE_TAIL + 0.05, 0), (FIRE_LENGTH, 0)],
		[(0.0, 10.0), (3.0, 10.0), (12.0, 6.0), (SMOKE_TAIL, 3.0), (FIRE_LENGTH, 0.0)])
	key_float(sequence, "pMainSmokeFX01", "NiPSysGravityStrengthCtlr",
		[(0.0, 90.0), (1.0, 90.0), (6.0, 45.0), (FIRE_LENGTH, 45.0)], "NiPSysGravityModifier:8")

	embers = particle_system(data, "pDebrisSmall")
	set_texture(embers, PARTICLES + "leartes_flare.dds", 0)
	emitter = modifier(embers, "NiPSysBoxEmitter")
	emitter.width = 90.0
	emitter.height = 30.0
	emitter.depth = 90.0
	emitter.speed = 150.0
	emitter.speed_variation = 110.0
	emitter.declination = 0.0
	emitter.declination_variation = 0.7
	emitter.life_span = 1.8
	emitter.life_span_variation = 1.0
	emitter.initial_radius = 3.5
	emitter.initial_radius_variation = 2.0
	embers.data.bs_max_vertices = 90
	colour(embers, [(1.0, 0.85, 0.5, 1.0), (1.0, 0.4, 0.05, 1.0), (0.5, 0.1, 0.0, 0.0)], 0.05, 0.4, 0.3, 0.4, 0.6, 0.8)
	key_emitter(sequence, "pDebrisSmall", "NiPSysBoxEmitter:0",
		[(0.0, 1), (FIRE_BURN, 1), (FIRE_BURN + 0.05, 0), (FIRE_LENGTH, 0)],
		[(0.0, 30.0), (3.0, 30.0), (12.0, 14.0), (FIRE_BURN, 4.0), (FIRE_LENGTH, 0.0)])

	#a wreck fire has no flash, no spark burst and no shock refraction
	key_visibility(sequence, "BigFlash", [(0.0, 0), (FIRE_LENGTH, 0)])
	key_visibility(sequence, "LotsOfSparks", [(0.0, 0), (FIRE_LENGTH, 0)])
	key_visibility(sequence, "Refract", [(0.0, 0), (FIRE_LENGTH, 0)])
	key_visibility(sequence, "GlowSpace", [(0.0, 0), (FIRE_LENGTH, 0)])
	data.roots[0].name = b"VehicleWreckFire"
	return data


def build_blast(template):
	data = load(template)
	sequence = blocks_of(data, "NiControllerSequence")[0]

	fireball = particle_system(data, "pPlasmaCloudBurst01")
	set_texture(fireball, PARTICLES + "leartes_explosion.dds", 0)
	flipbook(fireball, FIREBALL_GRID, FIREBALL_FRAMES, FIREBALL_FPS)
	emitter = modifier(fireball, "NiPSysBoxEmitter")
	emitter.life_span = FIREBALL_FRAMES / FIREBALL_FPS
	emitter.life_span_variation = 0.0
	emitter.initial_radius = 240.0
	emitter.initial_radius_variation = 60.0
	emitter.speed = 90.0
	emitter.speed_variation = 60.0
	fireball.data.bs_max_vertices = 24
	grow_fade(fireball, 0.12, 0.35, 0.55)
	colour(fireball, [(1.0, 1.0, 1.0, 1.0), (1.0, 0.95, 0.9, 1.0), (0.9, 0.7, 0.55, 0.0)], 0.02, 0.2, 0.4, 0.5, 0.75, 0.85)
	key_emitter(sequence, "pPlasmaCloudBurst01", "NiPSysBoxEmitter:0",
		[(0.0, 1), (0.12, 0), (1.0, 0), (12.33, 0)],
		[(0.0, 120.0), (0.12, 120.0), (0.2, 0.0), (12.33, 0.0)])

	tongues = particle_system(data, "pPlasmaCloudBurstFlame02")
	set_texture(tongues, PARTICLES + "leartes_fire.dds", 4)
	emitter = modifier(tongues, "NiPSysBoxEmitter")
	emitter.life_span = 0.75
	emitter.life_span_variation = 0.25
	emitter.initial_radius = 110.0
	emitter.initial_radius_variation = 40.0
	tongues.data.bs_max_vertices = 40
	colour(tongues, [(1.0, 0.95, 0.7, 1.0), (1.0, 0.5, 0.12, 0.9), (0.4, 0.08, 0.0, 0.0)], 0.05, 0.35, 0.3, 0.4, 0.65, 0.8)

	for name, first in (("pCloudGround", (1.0, 0.62, 0.3, 0.0)), ("pCloudSky01", (1.0, 0.75, 0.4, 0.0))):
		cloud = particle_system(data, name)
		set_texture(cloud, PARTICLES + "leartes_smoke.dds", 4)
		neutral_transform(cloud, sequence, name)
		colour(cloud, [first, (0.42, 0.4, 0.38, 0.55), (0.28, 0.28, 0.28, 0.0)], 0.1, 0.35, 0.2, 0.3, 0.6, 0.75)

	data.roots[0].name = b"VehicleDeathBlast"
	return data


def verify(data, expected_root, forbidden=b"thefrontier"):
	buffer = BytesIO()
	data.write(buffer)
	payload = buffer.getvalue()
	if forbidden in payload.lower():
		raise RuntimeError("output carries a Frontier path")
	check = load(payload)
	if name_of(check.roots[0]) != expected_root:
		raise RuntimeError("root name mismatch")
	return payload


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--bsa", type=Path, default=DEFAULT_BSA)
	parser.add_argument("--fire", type=Path, default=FIRE_OUTPUT)
	parser.add_argument("--blast", type=Path, default=BLAST_OUTPUT)
	args = parser.parse_args()
	bsa = Bsa(args.bsa)
	for output, payload in ((args.fire, verify(build_fire(bsa.read(FIRE_TEMPLATE)), "VehicleWreckFire")),
			(args.blast, verify(build_blast(bsa.read(BLAST_TEMPLATE)), "VehicleDeathBlast"))):
		output.parent.mkdir(parents=True, exist_ok=True)
		output.write_bytes(payload)
		print(f"{output}: {len(payload)} bytes, {len(load(payload).blocks)} blocks")


if __name__ == "__main__":
	main()
