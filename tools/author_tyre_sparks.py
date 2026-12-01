#!/usr/bin/env python3
"""Author a strip spark shower under each road wheel of a rig, for a rim grinding on a flat.

The donor is the flamer projectile's strip system, the only vanilla strip emitter with a box
emitter and gravity. Each wheel gets a silent emitter at its contact patch, aimed back and up,
that the plugin drives by birth rate when the tyre is flat on a hard surface.
"""

import argparse
import math
from pathlib import Path

from pyffi.formats.nif import NifFormat as N

from bsa_archive import BSAReader
from build_vertibird_wash import BSA, read, node

PROJECT = Path(__file__).resolve().parents[1]
DONOR = r"meshes\projectiles\flamerflame01.nif"
DONOR_SYSTEM = b"FireStrips01"
TEXTURE = b"textures\\drivables\\particles\\leartes_flare.dds"
WHEELS = ("FL", "FR", "RL", "RR", "R2L", "R2R")
CAPACITY = 40
POINTS = 6
SPEED = 320.0
LIFE = 0.34
WIDTH = 1.3
GRAVITY = 900.0
COLOURS = ((1.0, 0.86, 0.45), (1.0, 0.52, 0.12), (0.55, 0.12, 0.02))


def name_of(block):
	value = getattr(block, "name", b"")
	return value.decode("ascii", "replace") if isinstance(value, bytes) else str(value)


def find(root, wanted):
	for block in root.tree():
		if name_of(block) == wanted:
			return block
	return None


def find_parent(root, target):
	for block in root.tree():
		if target in (getattr(block, "children", None) or ()):
			return block
	return None


def wheel_radius(wheel):
	"""Tread radius about the axle (wheel local Y): the tyre rig's outer ring, else the geometry."""
	best = 0.0
	for block in wheel.tree():
		if name_of(block).startswith("DrvTyre") and name_of(block)[7:].isdigit():
			best = max(best, math.hypot(block.translation.x, block.translation.z))
	if best > 0:
		return best
	low, high = math.inf, -math.inf
	for block in wheel.tree():
		if isinstance(block, N.NiTriBasedGeom):
			r, t, k = block.rotation, block.translation, block.scale
			for v in block.data.vertices:
				z = (v.x * r.m_13 + v.y * r.m_23 + v.z * r.m_33) * k + t.z
				low, high = min(low, z), max(high, z)
	return (high - low) / 2 if high > low else 0.0


def world_position(root, target):
	x, y, z = 0.0, 0.0, 0.0
	block = target
	while block is not None:
		x += block.translation.x
		y += block.translation.y
		z += block.translation.z
		block = find_parent(root, block)
	return x, y, z


def spark_system(blob, name, mount):
	donor = read(blob)
	obj = next(b for b in donor.get_global_iterator()
		if isinstance(b, N.NiParticleSystem) and b.name == DONOR_SYSTEM)
	obj.name = name.encode()
	obj.controller = None
	obj.translation.x = obj.translation.y = obj.translation.z = 0
	obj.rotation.set_identity()
	obj.scale = 1
	obj.flags = 14
	obj.world_space = True
	obj.data.bs_max_vertices = CAPACITY
	obj.data.num_active = 0
	obj.data.unknown_short_5 = POINTS
	for prop in obj.properties:
		if isinstance(prop, N.NiTexturingProperty):
			prop.base_texture.source.file_name = TEXTURE
		if isinstance(prop, N.BSShaderNoLightingProperty):
			prop.shader_flags.sf_external_emittance = False
			prop.falloff_start_opacity = prop.falloff_stop_opacity = 1
		if isinstance(prop, N.NiMaterialProperty):
			prop.emissive_color.r, prop.emissive_color.g, prop.emissive_color.b = 1, 0.75, 0.35
	keep = []
	gravity_done = False
	for modifier in obj.modifiers:
		if isinstance(modifier, N.NiPSysEmitter):
			emitter = N.NiPSysBoxEmitter()
			emitter.name = name.encode() + b"Emitter"
			emitter.order = modifier.order
			emitter.target = obj
			emitter.active = True
			emitter.emitter_object = mount
			emitter.width, emitter.height, emitter.depth = 6, 10, 2
			emitter.speed, emitter.speed_variation = SPEED, SPEED * 0.45
			#mount z points back and up along the road, the cone opens sideways a little
			emitter.declination, emitter.declination_variation = 0, 0.28
			emitter.planar_angle, emitter.planar_angle_variation = 0, math.pi
			emitter.initial_radius, emitter.radius_variation = WIDTH, WIDTH * 0.4
			emitter.life_span, emitter.life_span_variation = LIFE, LIFE * 0.5
			emitter.initial_color.r = emitter.initial_color.g = emitter.initial_color.b = emitter.initial_color.a = 1
			keep.append(emitter)
			continue
		if isinstance(modifier, (N.NiPSysSpawnModifier, N.NiPSysDragModifier, N.NiPSysColliderManager, N.NiPSysBombModifier)):
			continue
		if isinstance(modifier, N.NiPSysGravityModifier):
			if gravity_done:
				continue
			gravity_done = True
			modifier.gravity_object = None
			modifier.gravity_axis.x, modifier.gravity_axis.y, modifier.gravity_axis.z = 0, 0, -1
			modifier.strength = GRAVITY
			modifier.decay = 0
			modifier.force_type = 1
			modifier.turbulence = 0
			modifier.turbulence_scale = 1
		modifier.target = obj
		modifier.active = True
		if isinstance(modifier, N.BSPSysStripUpdateModifier):
			modifier.update_delta_time = 0.016
		if isinstance(modifier, N.NiPSysAgeDeathModifier):
			modifier.spawn_on_death = False
			modifier.spawn_modifier = None
		if isinstance(modifier, N.NiPSysGrowFadeModifier):
			modifier.grow_time = 0.02
			modifier.fade_time = LIFE * 0.5
			modifier.base_scale = 1
		if isinstance(modifier, N.BSPSysSimpleColorModifier):
			modifier.fade_in_percent = 0.02
			modifier.fade_out_percent = 0.35
			modifier.color_1_end_percent = 0.25
			modifier.color_2_start_percent = 0.35
			modifier.color_2_end_percent = 0.65
			modifier.color_3_start_percent = 0.8
			for i, colour in enumerate(modifier.colors):
				colour.r, colour.g, colour.b = COLOURS[i]
				colour.a = 1 if i < 2 else 0
		keep.append(modifier)
	keep.sort(key=lambda m: m.order)
	obj.num_modifiers = len(keep)
	obj.modifiers.update_size()
	for i, modifier in enumerate(keep):
		obj.modifiers[i] = modifier
	birth = N.NiPSysEmitterCtlr()
	birth.flags = 72
	birth.frequency = 1
	birth.start_time = 0
	birth.stop_time = 3600
	birth.target = obj
	birth.modifier_name = emitter.name
	birth.interpolator = N.NiFloatInterpolator()
	birth.interpolator.float_value = 0
	birth.visibility_interpolator = N.NiBoolInterpolator()
	birth.visibility_interpolator.bool_value = True
	update = N.NiPSysUpdateCtlr()
	update.flags = 72
	update.frequency = 1
	update.start_time = 0
	update.stop_time = 3600
	update.target = obj
	birth.next_controller = update
	obj.controller = birth
	mount.add_child(obj)
	return obj


def mount_for(root, suffix):
	"""A node at the wheel's contact patch that does not spin with the tyre: same parent as the wheel."""
	wheel = find(root, "Wheel" + suffix)
	if wheel is None or not isinstance(wheel, N.NiNode):
		return None, None
	parent = find_parent(root, wheel)
	radius = wheel_radius(wheel)
	if radius <= 0:
		return None, None
	mount = node("DrvTyreSparks" + suffix)
	mount.translation.x = wheel.translation.x - 4.0
	mount.translation.y = wheel.translation.y
	mount.translation.z = wheel.translation.z - radius + 2.5
	#emitter z along -x and +z of the vehicle: back and up off the road
	r = mount.rotation
	r.m_11, r.m_12, r.m_13 = 0.55, 0.0, -0.835
	r.m_21, r.m_22, r.m_23 = 0.0, 1.0, 0.0
	r.m_31, r.m_32, r.m_33 = 0.835, 0.0, 0.55
	return parent, mount


def remove(root):
	for suffix in WHEELS:
		mount = find(root, "DrvTyreSparks" + suffix)
		if mount is not None:
			find_parent(root, mount).remove_child(mount)


def validate(root):
	found = 0
	for suffix in WHEELS:
		obj = find(root, "TyreSparks" + suffix)
		if obj is None:
			continue
		found += 1
		assert isinstance(obj, N.BSStripParticleSystem), suffix
		assert obj.data.bs_max_vertices == CAPACITY and obj.data.unknown_short_5 == POINTS
		assert obj.controller.target is obj and obj.controller.interpolator.data is None
		assert obj.controller.interpolator.float_value == 0
		assert isinstance(obj.controller.next_controller, N.NiPSysUpdateCtlr)
		kinds = [type(m).__name__ for m in obj.modifiers]
		assert "NiPSysGravityModifier" in kinds and "BSPSysStripUpdateModifier" in kinds, kinds
		emitter, = [m for m in obj.modifiers if isinstance(m, N.NiPSysEmitter)]
		assert emitter.emitter_object is not None and emitter.emitter_object.name == b"DrvTyreSparks" + suffix.encode()
	assert found > 0
	return found


def author(path, blob):
	data = N.Data()
	with path.open("rb") as stream:
		data.read(stream)
	root = data.roots[0]
	remove(root)
	placed = []
	for suffix in WHEELS:
		parent, mount = mount_for(root, suffix)
		if mount is None:
			continue
		#a rig can carry a stand-in wheel on top of a real one, one shower per contact patch
		position = world_position(root, parent)
		position = tuple(a + b for a, b in zip(position, (mount.translation.x, mount.translation.y, mount.translation.z)))
		if any(math.dist(position, other) < 1.0 for other in placed):
			continue
		placed.append(position)
		spark_system(blob, "TyreSparks" + suffix, mount)
		parent.add_child(mount)
	temporary = path.with_suffix(".nif.tmp")
	with temporary.open("wb") as stream:
		data.write(stream)
	temporary.replace(path)
	check = N.Data()
	with path.open("rb") as stream:
		check.read(stream)
	count = validate(check.roots[0])
	print(f"authored {count} tyre spark showers on {path} ({len(check.blocks)} blocks)")


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("targets", nargs="*", default=[PROJECT / "mod/meshes/drivables/hotrod/hotrod_onebody.nif"])
	parser.add_argument("--check", action="store_true")
	args = parser.parse_args()
	blob = None if args.check else BSAReader(BSA).extract(DONOR)
	for target in args.targets:
		path = Path(target)
		if args.check:
			data = N.Data()
			with path.open("rb") as stream:
				data.read(stream)
			print(f"validated {validate(data.roots[0])} showers on {path}")
			continue
		author(path, blob)


if __name__ == "__main__":
	main()
