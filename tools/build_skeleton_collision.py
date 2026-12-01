#!/usr/bin/env python3
"""Give a vehicle skeleton real collision, the way the Frontier drivables do.

Without a collision object on the rig the engine falls back to a capsule sized
from BSBound, and a capsule cannot describe a car: it reaches halfWidth from the
centre while the body reaches halfLength, so the nose and tail stand open. That
gap is 222 units on the flatbed truck.

Every Frontier drivable carries a bhkBlendCollisionObject on its Body node
holding a bhkListShape of transformed boxes, keyframed so it follows the rig.
This writes the same structure, with the boxes derived by slicing the vehicle's
own visual mesh along its length so the shape follows the car's profile rather
than swallowing it in one block.

	python3 tools/build_skeleton_collision.py truck_flatbed
	python3 tools/build_skeleton_collision.py --all
"""

import argparse
import os
import struct
import sys

import numpy as np
from pyffi.formats.nif import NifFormat

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
MESHES = os.path.join(ROOT, "mod", "meshes", "drivables")
UNITS_PER_HAVOK = 7.0
MO_SYS_KEYFRAMED = 6
MO_QUAL_MOVING = 2		#what the frontier drivables use for the same shape
LAYER_SPELL = 7			#what the frontier puts its RotControl root box on
LAYER_BIPED = 8			#the vehicle is an actor, its collision belongs where an npc's does.
						#every frontier drivable puts its Body shape here
BSX_ANIMATED = 1
BSX_HAVOK = 2
BSX_DYNAMIC = 64
DEFAULT_SLICES = 3


def visual_extent_slices(path, slices):
	"""AABB per length slice of the body mesh, in the rig's own frame."""
	data = NifFormat.Data()
	with open(path, "rb") as stream:
		data.read(stream)
	pts = []
	for root in data.roots:
		for block in root.tree():
			if not isinstance(block, (NifFormat.NiTriShape, NifFormat.NiTriStrips)):
				continue
			geom = block.data
			if not geom or not geom.num_vertices:
				continue
			m = block.get_transform(root)
			for v in geom.vertices:
				p = v * m
				pts.append((p.x, p.y, p.z))
	if not pts:
		return []
	pts = np.array(pts)
	lo, hi = pts.min(axis=0), pts.max(axis=0)
	edges = np.linspace(lo[0], hi[0], slices + 1)
	boxes = []
	for i in range(slices):
		a, b = edges[i], edges[i + 1]
		sel = pts[(pts[:, 0] >= a - 1e-3) & (pts[:, 0] <= b + 1e-3)]
		if len(sel) < 8:
			continue
		blo, bhi = sel.min(axis=0), sel.max(axis=0)
		#the slice owns its length span exactly so the pieces meet without a seam
		blo[0], bhi[0] = a, b
		boxes.append((blo, bhi))
	return boxes


def box_shape(blo, bhi, material):
	centre = (blo + bhi) * 0.5 / UNITS_PER_HAVOK
	half = (bhi - blo) * 0.5 / UNITS_PER_HAVOK
	box = NifFormat.bhkBoxShape()
	box.material.material = material
	#havok wants a positive convex radius, and a box smaller than it inflates
	box.radius = 0.1
	box.dimensions.x, box.dimensions.y, box.dimensions.z = [float(h) for h in half]
	box.minimum_size = 3.0
	tf = NifFormat.bhkTransformShape()
	tf.material.material = material
	tf.shape = box
	tf.radius = box.radius
	t = tf.transform
	t.m_11 = t.m_22 = t.m_33 = t.m_44 = 1.0
	for f in ("m_12", "m_13", "m_21", "m_23", "m_31", "m_32", "m_41", "m_42", "m_43"):
		setattr(t, f, 0.0)
	t.m_14, t.m_24, t.m_34 = [float(c) for c in centre]
	return tf


def set_body_fields(body, mass):
	"""Every deterministic field a shipping frontier drivable sets on its bodies."""
	for flt in (body.havok_col_filter, body.havok_col_filter_copy):
		flt.flags_and_part_number = 2
	body.unknown_int_2 = 1
	body.collision_response = 1
	body.unknown_byte = 0
	body.process_contact_callback_delay = 65535
	body.rotation.w = 1.0
	body.rotation.x = body.rotation.y = body.rotation.z = 0.0
	body.mass = mass
	body.linear_damping = 1.0
	body.angular_damping = 0.5
	body.friction = 0.3
	body.restitution = 0.2
	body.max_linear_velocity = 5.0
	body.max_angular_velocity = 1.0
	body.penetration_depth = 0.15
	body.motion_system = MO_SYS_KEYFRAMED
	body.deactivator_type = 2
	body.solver_deactivation = 3
	body.quality_type = MO_QUAL_MOVING


def blend_object(node, body):
	co = NifFormat.bhkBlendCollisionObject()
	co.body = body
	co.target = node
	#active | set local | use velocity, the value every frontier drivable carries
	co.flags = 41
	co.unknown_float_1 = 1.0
	co.unknown_float_2 = 1.0
	node.collision_object = co
	return co


def find_node(root, name):
	for block in root.tree():
		if isinstance(block, NifFormat.NiNode):
			nm = block.name
			nm = nm.decode() if isinstance(nm, bytes) else str(nm)
			if nm == name:
				return block
	return None


def build(target, slices, material, force):
	folder = os.path.join(MESHES, target)
	skeleton = os.path.join(folder, "skeleton.nif")
	if not os.path.exists(skeleton):
		return "%s: no skeleton.nif" % target
	body_nif = None
	for f in sorted(os.listdir(folder)):
		if f.endswith(".nif") and f != "skeleton.nif" and "hulk" not in f and "physproxy" not in f:
			body_nif = os.path.join(folder, f)
			break
	if not body_nif:
		return "%s: no body mesh" % target

	data = NifFormat.Data()
	with open(skeleton, "rb") as stream:
		data.read(stream)
	root = data.roots[0]
	node = find_node(root, "Body")
	if node is None:
		return "%s: no Body node" % target
	if node.collision_object is not None and not force:
		return "%s: already has collision, use --force to replace" % target

	boxes = visual_extent_slices(body_nif, slices)
	if not boxes:
		return "%s: body mesh has no geometry" % target

	shape = NifFormat.bhkListShape()
	shape.material.material = 0
	#the -0.0 at 2 and 5 is what the frontier ships and what build_phys_proxy already
	#writes, so it is the shipping convention rather than an accident
	for i in range(6):
		shape.unknown_floats[i] = -0.0 if i in (2, 5) else 0.0
	for blo, bhi in boxes:
		shape.add_shape(box_shape(blo, bhi, material))
	shape.num_unknown_ints = 0
	shape.unknown_ints.update_size()

	body = NifFormat.bhkRigidBody()
	body.shape = shape
	body.havok_col_filter.layer = LAYER_BIPED
	body.havok_col_filter_copy.layer = LAYER_BIPED
	set_body_fields(body, 25.0)
	centre = sum((b[0] + b[1]) * 0.5 for b in boxes) / len(boxes) / UNITS_PER_HAVOK
	body.center.x, body.center.y, body.center.z = [float(c) for c in centre]
	span = [max(b[1][k] for b in boxes) - min(b[0][k] for b in boxes) for k in range(3)]
	x, y, z = [float(v) / UNITS_PER_HAVOK for v in span]
	i = body.inertia
	i.m_11 = body.mass / 12.0 * (y * y + z * z)
	i.m_22 = body.mass / 12.0 * (x * x + z * z)
	i.m_33 = body.mass / 12.0 * (x * x + y * y)
	for f in ("m_12", "m_13", "m_14", "m_21", "m_23", "m_24", "m_31", "m_32", "m_34"):
		setattr(i, f, 0.0)
	blend_object(node, body)

	#the ragdoll the engine builds from these needs its root. the frontier puts a
	#single box on RotControl above the Body list, and without it LoadCharController
	#walks into a null while assembling the hkaRagdollInstance
	rot = find_node(root, "RotControl")
	if rot is not None:
		lo = np.array([min(b[0][k] for b in boxes) for k in range(3)])
		hi = np.array([max(b[1][k] for b in boxes) for k in range(3)])
		rbox = NifFormat.bhkBoxShape()
		rbox.material.material = material
		rbox.radius = 0.1
		rbox.minimum_size = 3.0
		half = (hi - lo) * 0.5 / UNITS_PER_HAVOK
		rbox.dimensions.x, rbox.dimensions.y, rbox.dimensions.z = [float(h) for h in half]
		rbody = NifFormat.bhkRigidBodyT()
		rbody.shape = rbox
		rbody.havok_col_filter.layer = LAYER_SPELL
		rbody.havok_col_filter_copy.layer = LAYER_SPELL
		set_body_fields(rbody, 400.0)
		mid = (lo + hi) * 0.5 / UNITS_PER_HAVOK
		rbody.translation.x, rbody.translation.y, rbody.translation.z = [float(c) for c in mid]
		ri = rbody.inertia
		rx, ry, rz = [float(v) / UNITS_PER_HAVOK for v in (hi - lo)]
		ri.m_11 = rbody.mass / 12.0 * (ry * ry + rz * rz)
		ri.m_22 = rbody.mass / 12.0 * (rx * rx + rz * rz)
		ri.m_33 = rbody.mass / 12.0 * (rx * rx + ry * ry)
		for f in ("m_12", "m_13", "m_14", "m_21", "m_23", "m_24", "m_31", "m_32", "m_34"):
			setattr(ri, f, 0.0)
		blend_object(rot, rbody)

	#bhkWorld::AddObjects at 0xC69E10 tests only the havok bit. animated and dynamic
	#change node ownership before the plugin restores the parked pose
	for block in root.tree():
		if isinstance(block, NifFormat.BSXFlags):
			block.integer_data = (block.integer_data & ~(BSX_ANIMATED | BSX_DYNAMIC)) | BSX_HAVOK

	with open(skeleton, "wb") as stream:
		data.write(stream)
	span = [(b[1] - b[0]) for b in boxes]
	return "%-15s %d boxes, span %s" % (target, len(boxes),
		" ".join("%.0fx%.0fx%.0f" % tuple(s) for s in span))


def main():
	ap = argparse.ArgumentParser()
	ap.add_argument("target", nargs="?")
	ap.add_argument("--all", action="store_true")
	ap.add_argument("--slices", type=int, default=DEFAULT_SLICES)
	ap.add_argument("--material", type=int, default=11)
	ap.add_argument("--force", action="store_true")
	a = ap.parse_args()
	targets = []
	if a.all:
		targets = sorted(d for d in os.listdir(MESHES)
			if os.path.isdir(os.path.join(MESHES, d)))
	elif a.target:
		targets = [a.target]
	else:
		sys.exit("give a vehicle or --all")
	for t in targets:
		print(build(t, a.slices, a.material, a.force))


if __name__ == "__main__":
	main()
