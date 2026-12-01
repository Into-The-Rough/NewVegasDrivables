"""Project a donor wheel onto the Highwayman wheel's sheet mapping.

Runs inside Blender: blender -b -P bake_highwayman_wheels.py -- <donor> <out.npz> <size> [flip] [warp]

Every texel of the wheel sheet is a point on the cross-section profile
highwayman_wheel_profile.PROFILE describes, at an angle around the axle. A ray
is cast from just outside that point inward along the profile normal at the
donor, scaled to the Highwayman's diameter and turned so its axle lies along
y with its hub face at +y. What the ray hits is written out per texel: the hit
normal in the sheet's tangent frame, the donor's material index, and the donor
uv at the hit, so make_highwayman_wheels.py can colour the sheet without
Blender. The hub side of a donor is guessed from where its centre disc sits
against its rim and can be forced with flip. warp lists donor radius to wheel
radius pairs, "19.4:16.5,27:27", so a donor with a smaller rim and a taller
tyre is stretched until its rim edge meets the Highwayman's lip."""

import math
import os
import sys

import bpy
import numpy as np
from mathutils import Vector
from mathutils.bvhtree import BVHTree

argv = sys.argv[sys.argv.index("--") + 1:]
donor_path, out_path, size = argv[0], argv[1], int(argv[2])
flip = argv[3] if len(argv) > 3 else "auto"
warp = [tuple(float(x) for x in pair.split(":")) for pair in argv[4].split(",")] if len(argv) > 4 else []
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from highwayman_wheel_profile import profile_lengths

DIAMETER = 54.0
START = 4.0
REACH = 20.0

for o in list(bpy.data.objects):
	bpy.data.objects.remove(o, do_unlink=True)
before = set(bpy.data.objects)
ext = os.path.splitext(donor_path)[1].lower()
if ext in (".glb", ".gltf"):
	bpy.ops.import_scene.gltf(filepath=donor_path)
elif ext == ".fbx":
	bpy.ops.import_scene.fbx(filepath=donor_path)
else:
	bpy.ops.wm.obj_import(filepath=donor_path)
meshes = [o for o in set(bpy.data.objects) - before if o.type == "MESH"]
for o in set(bpy.data.objects) - before:
	if o.type != "MESH":
		for child in o.children:
			keep = child.matrix_world.copy()
			child.parent = None
			child.matrix_world = keep
		bpy.data.objects.remove(o, do_unlink=True)
bpy.ops.object.select_all(action="DESELECT")
for o in meshes:
	o.select_set(True)
bpy.context.view_layer.objects.active = meshes[0]
bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)
if len(meshes) > 1:
	bpy.ops.object.join()
donor = bpy.context.view_layer.objects.active
materials = [m.name if m else "" for m in donor.data.materials]

#orient: axle along y, hub face at +y, diameter matched, centred
verts = [v.co.copy() for v in donor.data.vertices]
lo = Vector((min(v.x for v in verts), min(v.y for v in verts), min(v.z for v in verts)))
hi = Vector((max(v.x for v in verts), max(v.y for v in verts), max(v.z for v in verts)))
extent = hi - lo
axle = min(range(3), key=lambda i: extent[i])
centre = (lo + hi) / 2
for v in donor.data.vertices:
	v.co -= centre
if axle == 2:
	donor.rotation_euler = (math.radians(-90), 0, 0)
elif axle == 0:
	donor.rotation_euler = (0, 0, math.radians(90))
bpy.ops.object.select_all(action="DESELECT"); donor.select_set(True); bpy.context.view_layer.objects.active = donor
bpy.ops.object.transform_apply(rotation=True)
verts = [v.co for v in donor.data.vertices]
diameter = max(max(v.x for v in verts) - min(v.x for v in verts), max(v.z for v in verts) - min(v.z for v in verts))
scale = DIAMETER / diameter
for v in donor.data.vertices:
	v.co *= scale
verts = [v.co for v in donor.data.vertices]
inner = [v for v in verts if math.hypot(v.x, v.z) < DIAMETER * 0.12]
rim = [v for v in verts if DIAMETER * 0.28 < math.hypot(v.x, v.z) < DIAMETER * 0.34]
hub_side = (sum(v.y for v in inner) / max(len(inner), 1)) - (sum(v.y for v in rim) / max(len(rim), 1))
want_flip = (hub_side < 0) if flip == "auto" else (flip == "1")
if want_flip:
	for v in donor.data.vertices:
		v.co = Vector((-v.co.x, -v.co.y, v.co.z))
if warp:
	source = [0.0] + [a for a, _ in warp]
	target = [0.0] + [b for _, b in warp]
	for v in donor.data.vertices:
		r = math.hypot(v.co.x, v.co.z)
		if r > 1e-6:
			factor = float(np.interp(r, source, target)) / r
			v.co = Vector((v.co.x * factor, v.co.y, v.co.z * factor))
donor.data.update()
print("BAKE donor extent", tuple(round(x, 3) for x in extent), "axle", "xyz"[axle], "scale", round(scale, 3), "hub offset", round(hub_side, 2), "flip", want_flip, "materials", materials)

me = donor.data
me.calc_loop_triangles()
triangles = me.loop_triangles
tree = BVHTree.FromPolygons([v.co for v in me.vertices], [tuple(t.vertices) for t in triangles], all_triangles=True)
uv_layer = me.uv_layers.active.data if me.uv_layers.active else None
tri_material = np.array([me.polygons[t.polygon_index].material_index for t in triangles], np.int16)
tri_uv = np.zeros((len(triangles), 3, 2), np.float32)
if uv_layer:
	for i, t in enumerate(triangles):
		for k, loop in enumerate(t.loops):
			tri_uv[i, k] = uv_layer[loop].uv
tri_verts = np.array([[me.vertices[v].co for v in t.vertices] for t in triangles], np.float32)

#the profile: position and outward normal along the cross-section
points, cumulative = profile_lengths()
total = float(cumulative[-1])
s_axis = (np.arange(size) + 0.5) / size * total
u_axis = (np.arange(size) + 0.5) / size
radius = np.interp(s_axis, cumulative, points[:, 0])
offset = np.interp(s_axis, cumulative, points[:, 1])
direction = np.stack([np.gradient(radius, s_axis), np.gradient(offset, s_axis)], 1)
direction /= np.maximum(np.linalg.norm(direction, axis=1, keepdims=True), 1e-6)
#outward is the profile tangent turned a quarter turn, pointing away from the wheel's middle
normal_r, normal_y = direction[:, 1], -direction[:, 0]
flip_side = np.sign(normal_r * (radius - 16) + normal_y * offset) < 0
normal_r = np.where(flip_side, -normal_r, normal_r)
normal_y = np.where(flip_side, -normal_y, normal_y)
hub = s_axis < 1.0
normal_r[hub], normal_y[hub] = 0.0, 1.0

hit = np.zeros((size, size), bool)
face = np.full((size, size), -1, np.int32)
bary = np.zeros((size, size, 3), np.float32)
normal_out = np.zeros((size, size, 3), np.float32)
for row in range(size):
	r, y, nr, ny = float(radius[row]), float(offset[row]), float(normal_r[row]), float(normal_y[row])
	for col in range(size):
		phi = float(u_axis[col]) * math.pi
		c, s = math.cos(phi), math.sin(phi)
		p = Vector((r * c, y, r * s))
		n = Vector((nr * c, ny, nr * s))
		location, hit_normal, index, distance = tree.ray_cast(p + n * START, -n, REACH)
		if index is None:
			continue
		hit[row, col] = True
		face[row, col] = index
		a, b, d = (Vector(v) for v in tri_verts[index])
		v0, v1, v2 = b - a, d - a, location - a
		d00, d01, d11, d20, d21 = v0.dot(v0), v0.dot(v1), v1.dot(v1), v2.dot(v0), v2.dot(v1)
		denom = d00 * d11 - d01 * d01
		wb = (d11 * d20 - d01 * d21) / denom if denom else 0.0
		wc = (d00 * d21 - d01 * d20) / denom if denom else 0.0
		bary[row, col] = (1 - wb - wc, wb, wc)
		#hit normal into the sheet frame: x along u, y along s, z outward from the profile
		along = Vector((-s, 0, c))
		across = n.cross(along)
		hn = hit_normal if hit_normal.dot(n) >= 0 else -hit_normal
		normal_out[row, col] = (hn.dot(along), hn.dot(across), hn.dot(n))
	if row % 256 == 0:
		print("BAKE row", row, "hits so far", int(hit.sum()))
uv = np.einsum("ijk,ijkl->ijl", bary, tri_uv[np.maximum(face, 0)]) if uv_layer else np.zeros((size, size, 2), np.float32)
np.savez_compressed(out_path, hit=hit, material=tri_material[np.maximum(face, 0)], uv=uv.astype(np.float32), normal=normal_out, materials=np.array(materials))
print("BAKE wrote", out_path, "hits", int(hit.sum()), "of", size * size)
