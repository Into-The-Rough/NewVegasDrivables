"""Build the invisible collision the player walks into where an aircraft's gear is.

The aircraft's own hull stops at the wing roots because the gear retracts and a hull
cannot follow it, which leaves the wheels and legs walk-through. This proxy carries
that collision instead. It is a static-layer body placed on the aircraft while it is
parked with the gear down, so nothing of it reaches the flight model.
"""
import hashlib
import json
import os
import subprocess
import sys
import tempfile

#pyffi writes its string table through set(), so pin hashing before the schema loads.
#only when writing: an importer must not be relaunched out from under itself
if __name__ == "__main__" and os.environ.get("PYTHONHASHSEED") != "0":
	env = os.environ.copy()
	env["PYTHONHASHSEED"] = "0"
	os.execve(sys.executable, [sys.executable] + sys.argv, env)

import numpy as np
from pyffi.formats.nif import NifFormat as N

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "tools"))
from build_phys_proxy import UNITS_PER_HAVOK, LAYER_STATIC
from build_b29 import fitted_hulls

TEMPLATE = os.path.join(ROOT, "mod/meshes/drivables/bicycle/bicycle_physproxy.nif")
#everything hanging below the airframe hull that a person on foot can walk into.
#the authored pose is gear down, which is the only pose this proxy ever stands in for
AIRCRAFT = {
	"fighter_jet": {"folder": "fighter_jet", "source": "fighter_jet_onebody.nif",
		"parts": ["wheel0", "wheel1", "wheel2", "gear0", "gear1", "gear2"]},
	"b29": {"folder": "b29", "source": "b29_onebody.nif",
		"parts": ["wheel0", "wheel1", "wheel2", "strut0", "strut1", "strut2",
			"gearDoor0", "gearDoor1", "gearDoor2"]},
	"small": {"folder": "smallplane", "source": "smallplane_onebody.nif",
		"parts": ["wheel0", "wheel1", "wheel2", "gear0", "gear1", "gear2"]},
	#fixed gear, the proxy keeps the legs solid while the hull only covers the airframe
	"stunt_biplane": {"folder": "stunt_biplanes", "source": "rusty_biplane_onebody.nif",
		"parts": ["wheel0", "wheel1", "wheel2", "gear0", "gear1", "gear2"]},
	"vertibird": {"folder": "vertibird", "source": "vertibird_onebody.nif"},
	#the leg bind pose is the deployed pose, every shape under a leg mount is gear
	"alien_craft": {"folder": "alien_craft", "source": "alien_craft_onebody.nif", "mounts": "Leg"},
}
#4 is nif.xml's MO_SYS_BOX_INERTIA but the engine reads it as keyframed, so it spawns frozen
MO_SYS_KEYFRAMED = 4
MO_QUAL_FIXED = 1
MATERIAL_METAL = 5


def spec(which):
	out = os.path.join(tempfile.mkdtemp(), "dump")
	subprocess.run(["g++", "-std=c++17", "-O2", "-I", ROOT,
		os.path.join(ROOT, "tools/dump_plane_spec.cpp"), "-o", out], check=True)
	return json.loads(subprocess.run([out, which], check=True, capture_output=True, text=True).stdout)


def gear_geometry(which="b29"):
	"""The gear's own vertices, in the aircraft's frame, taken from the model it belongs to."""
	plan = AIRCRAFT[which]
	source = N.Data()
	with open(os.path.join(ROOT, "mod/meshes/drivables",
			plan["folder"], plan["source"]), "rb") as stream: source.read(stream)
	if which == "vertibird":
		from build_vertibird_gear import scene, name, pose, geometry
		root = source.roots[0]
		nodes = {name(n): n for n in scene(root) if isinstance(n, N.NiNode)}
		sequence = next(s for s in root.controller.controller_sequences if name(s) == "Left")
		tracks = {c.get_node_name().decode(): c for c in sequence.controlled_blocks}
		return {n: v for n, v, _, _ in geometry(root, pose(tracks, nodes, 0), gear_only=True)}

	def walk(node, place=np.zeros(3), turn=np.eye(3), size=1.0):
		local = np.array([node.translation.x, node.translation.y, node.translation.z])
		rows = node.rotation
		spin = np.array([[rows.m_11, rows.m_12, rows.m_13],
			[rows.m_21, rows.m_22, rows.m_23], [rows.m_31, rows.m_32, rows.m_33]])
		here = place + turn @ (local * size)
		aim = turn @ spin
		scale = size * node.scale
		yield node, here, aim, scale
		for child in getattr(node, "children", None) or []:
			if child is not None: yield from walk(child, here, aim, scale)

	found = {}
	if "mounts" in plan:
		#row-vector pyffi transforms, as build_vertibird_gear.geometry reads them
		def gather(node, parent, inside):
			label = str(getattr(node, "name", b"") or b"")[2:-1]
			matrix = np.array(node.get_transform().as_list()) @ parent
			inside = inside or (label.startswith(plan["mounts"]) and label.endswith("Mount"))
			data = getattr(node, "data", None)
			if inside and data is not None and getattr(data, "vertices", None):
				points = np.array([[v.x, v.y, v.z, 1.0] for v in data.vertices]) @ matrix
				found[label] = points[:, :3]
			for child in getattr(node, "children", None) or []:
				if child is not None: gather(child, matrix, inside)
		gather(source.roots[0], np.identity(4), False)
		if not found: sys.exit("no gear shapes under the leg mounts")
		return found
	for node, place, aim, scale in walk(source.roots[0]):
		name = str(getattr(node, "name", b"") or b"")[2:-1]
		if not name.startswith("PlaneMesh_"): continue
		part = name[len("PlaneMesh_"):]
		if part not in plan["parts"]: continue
		data = getattr(node, "data", None)
		if data is None or not getattr(data, "vertices", None): continue
		local = np.array([[v.x, v.y, v.z] for v in data.vertices])
		found[part] = place + (aim @ (local * scale).T).T
	missing = [p for p in plan["parts"] if p not in found]
	if missing: sys.exit("gear parts missing from the model: " + ", ".join(missing))
	return found


def build(which, model):
	data = N.Data()
	with open(TEMPLATE, "rb") as stream: data.read(stream)
	root = data.roots[0]
	body = next(b for b in root.tree() if type(b).__name__.startswith("bhkRigidBody"))

	shape = N.bhkListShape()
	shape.material.material = MATERIAL_METAL
	geometry = gear_geometry(which)
	parts, lowest = [], None
	for name in AIRCRAFT[which].get("parts", geometry):
		points = geometry[name]
		for child in fitted_hulls(points, name, parts):
			child.material.material = MATERIAL_METAL
			shape.add_shape(child)
		floor = float(points[:, 2].min())
		lowest = floor if lowest is None else min(lowest, floor)
	for i in range(6): shape.unknown_floats[i] = -0.0 if i in (2, 5) else 0.0
	for i in range(shape.num_unknown_ints): shape.unknown_ints[i] = 0

	body.shape = shape
	body.translation.x = body.translation.y = body.translation.z = 0.0
	body.rotation.w, body.rotation.x, body.rotation.y, body.rotation.z = 1.0, 0.0, 0.0, 0.0
	body.center.x = body.center.y = body.center.z = 0.0
	body.mass = 0.0
	body.motion_system = MO_SYS_KEYFRAMED
	body.quality_type = MO_QUAL_FIXED
	body.linear_damping = body.angular_damping = 0.0
	body.havok_col_filter.layer = LAYER_STATIC
	body.havok_col_filter_copy.layer = LAYER_STATIC
	#the vehicle proxies spawn collision-dead and wait to be let in, this one is live at once
	body.havok_col_filter.flags_and_part_number &= ~0x40
	body.havok_col_filter_copy.flags_and_part_number &= ~0x40
	for field in ("m_11", "m_22", "m_33", "m_12", "m_13", "m_14",
			"m_21", "m_23", "m_24", "m_31", "m_32", "m_34"):
		setattr(body.inertia, field, 0.0)

	keep = [c for c in root.children if c and type(c).__name__ not in ("NiTriShape", "NiTriStrips")]
	root.num_children = len(keep)
	root.children.update_size()
	for slot in range(len(keep)): root.children[slot] = keep[slot]
	root.name = model.split("/")[-1].split(".")[0].encode()

	out = os.path.join(ROOT, "mod/meshes/drivables", model)
	with open(out, "wb") as stream: data.write(stream)
	every = np.vstack([[[v.x, v.y, v.z] for v in c.vertices] for c in shape.sub_shapes]) * UNITS_PER_HAVOK
	bounds = [int(x) for x in np.floor(every.min(0))] + [int(x) for x in np.ceil(every.max(0))]
	verify(out, shape.num_sub_shapes, lowest)
	report = {"aircraft": which, "model": model, "sub_shapes": shape.num_sub_shapes,
		"floor": round(lowest, 2), "bounds": bounds, "parts": parts,
		"sha256": hashlib.sha256(open(out, "rb").read()).hexdigest()}
	with open(os.path.join(os.path.dirname(out), "gear_collision_report.json"), "w") as stream:
		stream.write(json.dumps(report, indent=1) + "\n")
	print(json.dumps({k: report[k] for k in ("model", "sub_shapes", "floor", "bounds")}))
	for entry in parts: print("   ", entry)
	print("written ->", out)
	return report


def verify(path, count, floor):
	check = N.Data()
	with open(path, "rb") as stream: check.read(stream)
	bodies = [b for r in check.roots for b in r.tree() if type(b).__name__.startswith("bhkRigidBody")]
	assert len(bodies) == 1, len(bodies)
	body = bodies[0]
	assert body.motion_system == MO_SYS_KEYFRAMED and body.mass == 0
	assert body.havok_col_filter.layer == LAYER_STATIC
	assert not (body.havok_col_filter.flags_and_part_number & 0x40)
	assert type(body.shape).__name__ == "bhkListShape" and body.shape.num_sub_shapes == count
	assert not [b for r in check.roots for b in r.tree()
		if type(b).__name__ in ("NiTriShape", "NiTriStrips")], "proxy must carry no visible mesh"
	seen = min(v.z * UNITS_PER_HAVOK for c in body.shape.sub_shapes for v in c.vertices)
	assert abs(seen - floor) < .05, (seen, floor)


MODELS = {"fighter_jet": "fighter_jet/fighter_jet_gear_collision.nif", "b29": "b29/b29_gear_collision.nif", "small": "smallplane/smallplane_gear_collision.nif",
	"stunt_biplane": "stunt_biplanes/rusty_biplane_gear_collision.nif"}


if __name__ == "__main__":
	for which in sys.argv[1:] or ("b29", "small"):
		build(which, MODELS[which])
