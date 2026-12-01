"""Merges the highwayman visual mesh, drive hull and presentation rig into one NIF.

The visual tree is kept intact, its root NiNode is retyped to BSFadeNode so console
selection works, and the physproxy's bhkCollisionObject (rigid body, list shape and
convex children) is attached to that root. Its Havok/articulated BSX flags are combined
with the skeleton's Addon flag so the engine creates the tyre particle nodes. Both NIFs
share the same object space origin, the script stops if their bounds disagree.

The creature skeleton's Bip01 chain is grafted under the root so the plugin's name
lookups (Bip01, Base, RotControl, SteerFL/FR, WheelFL/FR/RL/RR, tyre FX value nodes)
resolve on the hull. Every visual trishape is skinned one to one against flat bone
nodes the visual NIF carries at the root, so no geometry is reparented, instead each
skin instance is retargeted onto the same named rig node and the orphaned flat bones
are dropped. The rig bone world poses match the flat bind poses to a few microunits,
the validator reloads the output and proves nothing moved.

	python3 tools/merge_highwayman_onebody.py
	python3 tools/unskin_highwayman_onebody.py
"""

import os
import sys
import math

#pyffi writes its string table through set(), so pin hashing before the schema loads
if os.environ.get("PYTHONHASHSEED") != "0":
	env = os.environ.copy()
	env["PYTHONHASHSEED"] = "0"
	os.execve(sys.executable, [sys.executable] + sys.argv, env)

from pyffi.formats.nif import NifFormat

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
HW = os.path.join(ROOT, "mod", "meshes", "drivables", "highwayman")
VISUAL = os.path.join(HW, "highwayman.nif")
PROXY = os.path.join(HW, "highwayman_physproxy.nif")
SKELETON = os.path.join(HW, "skeleton.nif")
OUT = os.path.join(HW, "highwayman_onebody.nif")
UNITS_PER_HAVOK = 7.0
POSE_TOL = 0.1

kRigNames = ("Bip01", "Base", "RotControl", "Body", "SteerFL", "SteerFR",
	"WheelFL", "WheelFR", "WheelRL", "WheelRR",
	"DrvFootrestL", "DrvFootrestR",
	"TireSmokeFL", "TireSmokeFR", "TireSmokeRL", "TireSmokeRR",
	"TireDustFL", "TireDustFR", "TireDustRL", "TireDustRR")
kFlatBones = ("Body", "WheelFL", "WheelFR", "WheelRL", "WheelRR")
kWheelShapes = ("HighwaymanWheelFL", "HighwaymanWheelFR",
	"HighwaymanWheelRL", "HighwaymanWheelRR")
HEADLIGHT_ANCHORS = {
	"HeadlightL": (182.0, 60.6, 69.0),
	"HeadlightR": (182.0, -60.6, 69.0),
}
HEADLIGHT_CONES = {
	"HeadlightL": "HeadlightConeL",
	"HeadlightR": "HeadlightConeR",
}
HEADLIGHT_CONE_TEXTURE = b"textures\\drivables\\headlight_cone.dds"
REAR_LAMP_TEXTURE = b"textures\\drivables\\rear_lamp_d.dds"
REAR_LAMP_GLOW_TEXTURE = b"textures\\drivables\\rear_lamp_glow.dds"
BRAKE_LAMP_CENTERS = ((-239.6, 64.5, 72.0), (-239.6, -64.5, 72.0))
REVERSE_LAMP_CENTERS = ((-235.0, 64.5, 61.0), (-235.0, -64.5, 61.0))


def load(path):
	data = NifFormat.Data()
	with open(path, "rb") as stream:
		data.read(stream)
	if len(data.roots) != 1:
		sys.exit("%s has %d roots, expected one" % (path, len(data.roots)))
	return data


def mat3(r):
	return ((r.m_11, r.m_12, r.m_13), (r.m_21, r.m_22, r.m_23), (r.m_31, r.m_32, r.m_33))


def mat3_mul(a, b):
	return tuple(tuple(sum(a[i][k] * b[k][j] for k in range(3))
		for j in range(3)) for i in range(3))


def mat3_vec(a, v):
	return tuple(sum(a[i][k] * v[k] for k in range(3)) for i in range(3))


def rot_deviation(r):
	ident = ((1, 0, 0), (0, 1, 0), (0, 0, 1))
	return max(abs(r[i][j] - ident[i][j]) for i in range(3) for j in range(3))


#block id -> (world rotation, world translation), scene graph children only
def world_map(root):
	out = {}
	def walk(node, rot, trans, scale):
		local_t = (node.translation.x, node.translation.y, node.translation.z)
		wt = tuple(trans[i] + scale * mat3_vec(rot, local_t)[i] for i in range(3))
		wr = mat3_mul(rot, mat3(node.rotation))
		out[id(node)] = (wr, wt)
		for child in getattr(node, "children", []):
			if child is not None:
				walk(child, wr, wt, scale * node.scale)
	walk(root, ((1, 0, 0), (0, 1, 0), (0, 0, 1)), (0, 0, 0), 1.0)
	return out


def hull_points(body):
	shapes = list(body.shape.sub_shapes) if type(body.shape).__name__ == "bhkListShape" \
		else [body.shape]
	points = []
	for shape in shapes:
		if type(shape).__name__ != "bhkConvexVerticesShape":
			sys.exit("proxy shape tree holds a %s, expected convex children"
				% type(shape).__name__)
		points += [(v.x, v.y, v.z) for v in shape.vertices]
	return points


def check_shared_origin(vroot, body):
	hull = [[c * UNITS_PER_HAVOK for c in p] for p in hull_points(body)]
	verts = [(v.x, v.y, v.z) for block in vroot.tree()
		if isinstance(block, NifFormat.NiTriShape) for v in block.data.vertices]
	for axis in (0, 1):
		for pick in (min, max):
			gap = abs(pick(p[axis] for p in hull) - pick(v[axis] for v in verts))
			if gap > 5.0:
				sys.exit("hull and visual bounds disagree by %.1f units on axis %d, "
					"the NIFs do not share an origin" % (gap, axis))


def body_summary(body):
	i = body.inertia
	return {
		"type": type(body).__name__,
		"mass": body.mass,
		"layer": (body.havok_col_filter.layer, body.havok_col_filter.flags_and_part_number),
		"layer_copy": (body.havok_col_filter_copy.layer,
			body.havok_col_filter_copy.flags_and_part_number),
		"motion_system": body.motion_system,
		"quality_type": body.quality_type,
		"center": (body.center.x, body.center.y, body.center.z),
		"inertia": (i.m_11, i.m_22, i.m_33, i.m_12, i.m_13, i.m_23),
		"translation": (body.translation.x, body.translation.y, body.translation.z),
		"rotation": (body.rotation.w, body.rotation.x, body.rotation.y, body.rotation.z),
		"damping": (body.linear_damping, body.angular_damping),
		"friction": body.friction,
		"restitution": body.restitution,
		"shape": type(body.shape).__name__,
		"hull": hull_points(body),
	}


def node_names(root):
	return [str(block.name.decode()) for block in root.tree()
		if isinstance(block, (NifFormat.NiNode, NifFormat.NiTriShape))]


def find_named(root, name):
	return [block for block in root.tree()
		if isinstance(block, NifFormat.NiAVObject) and block.name.decode() == name]


def set_bound(data):
	vertices = data.vertices
	cx = sum(vertex.x for vertex in vertices) / len(vertices)
	cy = sum(vertex.y for vertex in vertices) / len(vertices)
	cz = sum(vertex.z for vertex in vertices) / len(vertices)
	data.center.x, data.center.y, data.center.z = cx, cy, cz
	data.radius = max(((vertex.x - cx) ** 2 + (vertex.y - cy) ** 2
		+ (vertex.z - cz) ** 2) ** 0.5 for vertex in vertices)


def make_headlight_cone(name):
	shape = NifFormat.NiTriShape()
	shape.name = name.encode()
	shape.flags = 0xF
	shape.rotation.set_identity()
	shape.scale = 1.0
	data = NifFormat.NiTriShapeData()
	shape.data = data
	segments = 16
	rings = (
		(5.0, 2.0, 1.0, 0.00),
		(45.0, 14.0, 8.0, 0.34),
		(620.0, 145.0, 72.0, 0.09),
		(1120.0, 260.0, 125.0, 0.00),
	)
	data.num_vertices = len(rings) * (segments + 1)
	data.has_vertices = True
	data.vertices.update_size()
	data.has_normals = True
	data.normals.update_size()
	data.num_uv_sets = 1
	data.has_uv = True
	data.uv_sets.update_size()
	data.has_vertex_colors = True
	data.vertex_colors.update_size()
	data.consistency_flags = 16384
	for ring_index, (x, radius_y, radius_z, alpha) in enumerate(rings):
		for side in range(segments + 1):
			index = ring_index * (segments + 1) + side
			angle = side * math.tau / segments
			data.vertices[index].x = x
			data.vertices[index].y = math.cos(angle) * radius_y
			data.vertices[index].z = math.sin(angle) * radius_z
			data.normals[index].x = 0
			data.normals[index].y = math.cos(angle)
			data.normals[index].z = math.sin(angle)
			data.uv_sets[0][index].u = side / float(segments)
			data.uv_sets[0][index].v = ring_index / float(len(rings) - 1)
			colour = data.vertex_colors[index]
			colour.r, colour.g, colour.b, colour.a = 1.0, 0.91, 0.66, alpha
	triangles = []
	for ring_index in range(len(rings) - 1):
		row = ring_index * (segments + 1)
		next_row = row + segments + 1
		for side in range(segments):
			triangles.append((row + side, next_row + side, next_row + side + 1))
			triangles.append((row + side, next_row + side + 1, row + side + 1))
	data.num_triangles = len(triangles)
	data.num_triangle_points = len(triangles) * 3
	data.has_triangles = True
	data.triangles.update_size()
	for index, triangle in enumerate(triangles):
		data.triangles[index].v_1, data.triangles[index].v_2, \
			data.triangles[index].v_3 = triangle
	set_bound(data)
	alpha = NifFormat.NiAlphaProperty()
	alpha.flags = 4109
	material = NifFormat.NiMaterialProperty()
	material.emissive_color.r = 1.0
	material.emissive_color.g = 0.91
	material.emissive_color.b = 0.66
	material.glossiness = 10.0
	material.alpha = 1.0
	shader = NifFormat.BSShaderNoLightingProperty()
	shader.shader_type = 33
	shader.shader_flags.sf_vertex_alpha = 1
	shader.shader_flags.sf_empty = 1
	shader.shader_flags.sf_alpha_texture = 1
	shader.shader_flags.sf_remappable_textures = 1
	shader.shader_flags.sf_z_buffer_test = 1
	shader.texture_clamp_mode = 3
	shader.file_name = HEADLIGHT_CONE_TEXTURE
	texture = NifFormat.NiSourceTexture()
	texture.use_external = 1
	texture.file_name = HEADLIGHT_CONE_TEXTURE
	texture.pixel_layout = 6
	texture.use_mipmaps = 1
	texture.alpha_format = 3
	texture.is_static = 1
	texture.direct_render = True
	texturing = NifFormat.NiTexturingProperty()
	texturing.flags = 4
	texturing.texture_count = 9
	texturing.has_base_texture = True
	texturing.base_texture.source = texture
	texturing.base_texture.clamp_mode = 3
	texturing.base_texture.filter_mode = 2
	stencil = NifFormat.NiStencilProperty()
	stencil.flags = 19840
	properties = (alpha, material, shader, texturing, stencil)
	shape.num_properties = len(properties)
	shape.properties.update_size()
	for index, prop in enumerate(properties):
		shape.properties[index] = prop
	return shape


def add_headlight_anchors(body):
	for name, position in HEADLIGHT_ANCHORS.items():
		if any(child and getattr(child, "name", None)
			and child.name.decode() == name for child in body.children):
			sys.exit("Body already contains %s" % name)
		node = NifFormat.NiNode()
		node.name = name.encode()
		node.flags = 0xE
		node.rotation.set_identity()
		node.scale = 1.0
		node.translation.x, node.translation.y, node.translation.z = position
		node.add_child(make_headlight_cone(HEADLIGHT_CONES[name]))
		body.add_child(node)


def lamp_properties(colour, texture_path, translucent):
	material = NifFormat.NiMaterialProperty()
	for field in (material.ambient_color, material.diffuse_color,
			material.emissive_color):
		field.r, field.g, field.b = colour
	material.glossiness = 18.0
	material.alpha = 1.0
	shader = NifFormat.BSShaderNoLightingProperty()
	shader.shader_type = 33
	shader.shader_flags.sf_empty = 1
	shader.shader_flags.sf_remappable_textures = 1
	shader.shader_flags.sf_z_buffer_test = 1
	if translucent:
		shader.shader_flags.sf_vertex_alpha = 1
		shader.shader_flags.sf_alpha_texture = 1
	shader.texture_clamp_mode = 3
	shader.file_name = texture_path
	texture = NifFormat.NiSourceTexture()
	texture.use_external = 1
	texture.file_name = texture_path
	texture.pixel_layout = 6
	texture.use_mipmaps = 1
	texture.alpha_format = 3
	texture.is_static = 1
	texture.direct_render = True
	texturing = NifFormat.NiTexturingProperty()
	texturing.flags = 4
	texturing.texture_count = 9
	texturing.has_base_texture = True
	texturing.base_texture.source = texture
	texturing.base_texture.clamp_mode = 3
	texturing.base_texture.filter_mode = 2
	stencil = NifFormat.NiStencilProperty()
	stencil.flags = 19840
	props = [material, shader, texturing, stencil]
	if translucent:
		alpha = NifFormat.NiAlphaProperty()
		alpha.flags = 4109
		props.insert(0, alpha)
	return props


def set_lamp_vertex(vertex, center, radius_y, radius_z, angle, offset):
	normal = (-0.921982, 0, -0.387233)
	up = (-0.387233, 0, 0.921982)
	circle_y = math.cos(angle) * radius_y
	circle_z = math.sin(angle) * radius_z
	vertex.x = center[0] + normal[0] * offset + up[0] * circle_z
	vertex.y = center[1] + circle_y
	vertex.z = center[2] + normal[2] * offset + up[2] * circle_z


def finish_lamp_shape(shape, data, colour, texture_path, translucent):
	set_bound(data)
	properties = lamp_properties(colour, texture_path, translucent)
	shape.num_properties = len(properties)
	shape.properties.update_size()
	for index, prop in enumerate(properties):
		shape.properties[index] = prop
	return shape


def make_lamp_discs(name, centers, radius_y, radius_z, colour, texture_path,
		offset, translucent=False):
	shape = NifFormat.NiTriShape()
	shape.name = name.encode()
	shape.flags = 0xE
	shape.rotation.set_identity()
	shape.scale = 1.0
	data = NifFormat.NiTriShapeData()
	shape.data = data
	segments = 24
	per_lamp = segments + 1
	data.num_vertices = len(centers) * per_lamp
	data.has_vertices = True
	data.vertices.update_size()
	data.has_normals = True
	data.normals.update_size()
	data.num_uv_sets = 1
	data.has_uv = True
	data.uv_sets.update_size()
	data.has_vertex_colors = True
	data.vertex_colors.update_size()
	data.consistency_flags = 16384
	triangles = []
	for lamp_index, center in enumerate(centers):
		base = lamp_index * per_lamp
		centre = data.vertices[base]
		set_lamp_vertex(centre, center, 0, 0, 0, offset)
		data.uv_sets[0][base].u = data.uv_sets[0][base].v = 0.5
		for side in range(segments):
			index = base + side + 1
			angle = side * math.tau / segments
			set_lamp_vertex(data.vertices[index], center, radius_y, radius_z,
				angle, offset)
			data.uv_sets[0][index].u = 0.5 + math.cos(angle) * 0.5
			data.uv_sets[0][index].v = 0.5 + math.sin(angle) * 0.5
			triangles.append((base, base + (side + 1) % segments + 1, index))
		for index in range(base, base + per_lamp):
			data.normals[index].x = -0.921982
			data.normals[index].y = 0
			data.normals[index].z = -0.387233
			vertex_colour = data.vertex_colors[index]
			vertex_colour.r = vertex_colour.g = vertex_colour.b = 1.0
			vertex_colour.a = 1.0
	data.num_triangles = len(triangles)
	data.num_triangle_points = len(triangles) * 3
	data.has_triangles = True
	data.triangles.update_size()
	for index, triangle in enumerate(triangles):
		data.triangles[index].v_1, data.triangles[index].v_2, \
			data.triangles[index].v_3 = triangle
	return finish_lamp_shape(shape, data, colour, texture_path, translucent)


def make_lamp_rings(name, specs, colour, offset):
	shape = NifFormat.NiTriShape()
	shape.name = name.encode()
	shape.flags = 0xE
	shape.rotation.set_identity()
	shape.scale = 1.0
	data = NifFormat.NiTriShapeData()
	shape.data = data
	segments = 24
	data.num_vertices = len(specs) * segments * 2
	data.has_vertices = True
	data.vertices.update_size()
	data.has_normals = True
	data.normals.update_size()
	data.num_uv_sets = 1
	data.has_uv = True
	data.uv_sets.update_size()
	data.has_vertex_colors = True
	data.vertex_colors.update_size()
	data.consistency_flags = 16384
	triangles = []
	for lamp_index, spec in enumerate(specs):
		center, outer_y, outer_z, inner_y, inner_z = spec
		base = lamp_index * segments * 2
		for side in range(segments):
			angle = side * math.tau / segments
			for ring, radii in enumerate(((outer_y, outer_z), (inner_y, inner_z))):
				index = base + ring * segments + side
				set_lamp_vertex(data.vertices[index], center, radii[0], radii[1],
					angle, offset)
				data.normals[index].x = -0.921982
				data.normals[index].y = 0
				data.normals[index].z = -0.387233
				data.uv_sets[0][index].u = 0.5 + math.cos(angle) * 0.5
				data.uv_sets[0][index].v = 0.5 + math.sin(angle) * 0.5
				vertex_colour = data.vertex_colors[index]
				vertex_colour.r = vertex_colour.g = vertex_colour.b = 1.0
				vertex_colour.a = 1.0
			next_side = (side + 1) % segments
			outer = base + side
			outer_next = base + next_side
			inner = base + segments + side
			inner_next = base + segments + next_side
			triangles.append((outer, inner_next, outer_next))
			triangles.append((outer, inner, inner_next))
	data.num_triangles = len(triangles)
	data.num_triangle_points = len(triangles) * 3
	data.has_triangles = True
	data.triangles.update_size()
	for index, triangle in enumerate(triangles):
		data.triangles[index].v_1, data.triangles[index].v_2, \
			data.triangles[index].v_3 = triangle
	return finish_lamp_shape(shape, data, colour, REAR_LAMP_TEXTURE, False)


def add_rear_lamps(body):
	for name in ("RearLampFixtures", "BrakeLights", "ReverseLights"):
		if any(child and getattr(child, "name", None)
			and child.name.decode() == name for child in body.children):
			sys.exit("Body already contains %s" % name)
	fixtures = NifFormat.NiNode()
	fixtures.name = b"RearLampFixtures"
	fixtures.flags = 0xE
	fixtures.rotation.set_identity()
	fixtures.scale = 1.0
	brake_specs = [(center, 4.0, 8.6, 2.9, 7.3)
		for center in BRAKE_LAMP_CENTERS]
	reverse_specs = [(center, 3.8, 4.2, 2.8, 3.2)
		for center in REVERSE_LAMP_CENTERS]
	fixtures.add_child(make_lamp_rings("RearLampHousing",
		brake_specs + reverse_specs, (0.025, 0.020, 0.016), 0.35))
	fixtures.add_child(make_lamp_discs("RearLampBrakeLens", BRAKE_LAMP_CENTERS,
		2.9, 7.3, (0.12, 0.004, 0.002), REAR_LAMP_TEXTURE, 0.50))
	fixtures.add_child(make_lamp_discs("RearLampReverseLens", REVERSE_LAMP_CENTERS,
		2.8, 3.2, (0.085, 0.078, 0.060), REAR_LAMP_TEXTURE, 0.50))
	body.add_child(fixtures)
	brake = NifFormat.NiNode()
	brake.name = b"BrakeLights"
	brake.flags = 0xF
	brake.rotation.set_identity()
	brake.scale = 1.0
	brake.add_child(make_lamp_discs("RearLampBrakeGlow", BRAKE_LAMP_CENTERS,
		3.3, 7.8, (1.0, 0.018, 0.004), REAR_LAMP_GLOW_TEXTURE, 0.72, True))
	body.add_child(brake)
	reverse = NifFormat.NiNode()
	reverse.name = b"ReverseLights"
	reverse.flags = 0xF
	reverse.rotation.set_identity()
	reverse.scale = 1.0
	reverse.add_child(make_lamp_discs("RearLampReverseGlow", REVERSE_LAMP_CENTERS,
		3.2, 3.6, (1.0, 0.86, 0.60), REAR_LAMP_GLOW_TEXTURE, 0.72, True))
	body.add_child(reverse)


def graft_rig(vroot, skel_root):
	if skel_root.num_children != 1:
		sys.exit("skeleton root has %d children, expected the Bip01 chain"
			% skel_root.num_children)
	bip = skel_root.children[0]
	for name, node in (("Bip01", bip),):
		if node.name.decode() != name:
			sys.exit("skeleton chain starts with %s, expected %s"
				% (node.name.decode(), name))
	if bip.num_children != 1 or bip.children[0].name.decode() != "Base":
		sys.exit("Bip01 does not hold a single Base child")
	base = bip.children[0]
	if base.num_children != 1 or base.children[0].name.decode() != "RotControl":
		sys.exit("Base does not hold a single RotControl child")
	#the creature bind poses Base a quarter turn about z, the actor's animations
	#overwrite that every frame but nothing animates the static hull, and the plugin
	#steers and spins through absolute car frame locals that assume identity at rest,
	#so the graft lands with Base's rotation neutralised
	dev = rot_deviation(mat3(base.rotation))
	if dev < 0.5:
		sys.exit("Base bind rotation deviates only %.2e from identity, the quarter "
			"turn this graft neutralises is gone, re-check the skeleton" % dev)
	base.rotation.set_identity()
	vroot.add_child(bip)
	rig = {}
	for name in kRigNames:
		hits = [b for b in bip.tree() if isinstance(b, NifFormat.NiAVObject)
			and b.name.decode() == name]
		if len(hits) != 1:
			sys.exit("rig name %s occurs %d times under Bip01, expected once"
				% (name, len(hits)))
		rig[name] = hits[0]
	return rig


def retarget_skins(vroot, rig, worlds):
	shapes = [c for c in vroot.children if isinstance(c, NifFormat.NiTriShape)]
	pairs = []
	for shape in shapes:
		si = shape.skin_instance
		if si is None:
			sys.exit("%s is unskinned, the flat bone retarget cannot carry it, "
				"it needs reparenting instead" % shape.name.decode())
		for slot, bone in enumerate(si.bones):
			bname = bone.name.decode()
			if bname not in rig:
				sys.exit("%s is skinned to %s which is not a rig node"
					% (shape.name.decode(), bname))
			old_t = worlds[id(bone)][1]
			new_r, new_t = worlds[id(rig[bname])]
			gap = max(abs(old_t[i] - new_t[i]) for i in range(3))
			rgap = rot_deviation(new_r)
			if gap > POSE_TOL or rgap > 1e-4:
				sys.exit("rig node %s world pose misses the %s bind by %.6f units "
					"(rotation deviation %.2e), retarget would move the mesh"
					% (bname, shape.name.decode(), gap, rgap))
			si.bones[slot] = rig[bname]
			pairs.append((shape.name.decode(), bname, old_t, new_t, gap))
	return pairs


def drop_flat_bones(vroot):
	for name in kFlatBones:
		hits = [c for c in vroot.children if isinstance(c, NifFormat.NiNode)
			and c.name.decode() == name]
		if len(hits) != 1:
			sys.exit("flat bone %s occurs %d times at the root, expected once"
				% (name, len(hits)))
		bone = hits[0]
		if (bone.num_children or bone.num_properties or bone.collision_object
				or list(bone.get_extra_datas()) or bone.controller):
			sys.exit("flat bone %s is not a bare bind node, refusing to drop it" % name)
		vroot.remove_child(bone)


def print_tree(root):
	def walk(block, depth):
		name = block.name.decode() if getattr(block, "name", None) else ""
		print("%s%s %s" % ("  " * depth, type(block).__name__, name))
		for extra in (block.get_extra_datas() if hasattr(block, "get_extra_datas") else []):
			print("%s[extra] %s %s" % ("  " * (depth + 1), type(extra).__name__,
				extra.name.decode() if extra.name else ""))
		if getattr(block, "collision_object", None):
			print("%s[coll] %s body %s" % ("  " * (depth + 1),
				type(block.collision_object).__name__,
				type(block.collision_object.body).__name__))
		for child in getattr(block, "children", []):
			if child is not None:
				walk(child, depth + 1)
	walk(root, 0)


def validate(source_body, source_bsx, source_names, shape_worlds, bind_worlds, bone_map):
	check = load(OUT)
	root = check.roots[0]
	if type(root).__name__ != "BSFadeNode":
		sys.exit("onebody root is a %s, expected BSFadeNode" % type(root).__name__)
	if root.collision_object is None or root.collision_object.target is not root:
		sys.exit("onebody root has no collision object targeting it")
	bodies = [block for block in root.tree()
		if type(block).__name__.startswith("bhkRigidBody")]
	if len(bodies) != 1:
		sys.exit("onebody has %d rigid bodies, expected one" % len(bodies))
	summary = body_summary(bodies[0])
	if summary != source_body:
		sys.exit("onebody rigid body does not match the physproxy source")
	if (summary["mass"] != 1600.0 or summary["motion_system"] != 3
			or summary["quality_type"] != 5
			or summary["layer"] != (35, 0) or summary["layer_copy"] != (35, 0)):
		sys.exit("onebody rigid body values drifted from mass 1600 motion 3 "
			"quality 5 layer 35/35 flags 0")
	bsx = [ed for ed in root.get_extra_datas() if isinstance(ed, NifFormat.BSXFlags)]
	if len(bsx) != 1 or bsx[0].integer_data != source_bsx:
		sys.exit("onebody BSX flags do not match the combined proxy and rig flags")
	if node_names(root) != source_names:
		sys.exit("onebody node names do not match the merged tree")
	for name in kRigNames:
		hits = find_named(root, name)
		if len(hits) != 1:
			sys.exit("lookup for %s finds %d objects, expected exactly one"
				% (name, len(hits)))
	body = find_named(root, "Body")[0]
	for name, expected in HEADLIGHT_ANCHORS.items():
		hits = find_named(root, name)
		if len(hits) != 1 or hits[0] not in body.children:
			sys.exit("%s is not a unique child of Body" % name)
		actual = hits[0].translation
		if max(abs(value - wanted) for value, wanted in
				zip((actual.x, actual.y, actual.z), expected)) > 0.01:
			sys.exit("%s moved from %r to (%.3f, %.3f, %.3f)"
				% (name, expected, actual.x, actual.y, actual.z))
		cone_name = HEADLIGHT_CONES[name]
		cones = find_named(root, cone_name)
		if len(cones) != 1 or cones[0] not in hits[0].children:
			sys.exit("%s is not a unique child of %s" % (cone_name, name))
		cone = cones[0]
		if not isinstance(cone, NifFormat.NiTriShape) or not (cone.flags & 1):
			sys.exit("%s is not a hidden NiTriShape" % cone_name)
		if cone.data.num_vertices != 68 or cone.data.num_triangles != 96:
			sys.exit("%s geometry is %d vertices/%d triangles"
				% (cone_name, cone.data.num_vertices, cone.data.num_triangles))
	for node_name in ("RearLampFixtures", "BrakeLights", "ReverseLights"):
		hits = find_named(root, node_name)
		if len(hits) != 1 or hits[0] not in body.children:
			sys.exit("%s is not a unique child of Body" % node_name)
		if node_name != "RearLampFixtures" and not (hits[0].flags & 1):
			sys.exit("%s is not authored hidden" % node_name)
	for shape_name, vertices, triangles, texture in (
			("RearLampHousing", 192, 192, REAR_LAMP_TEXTURE),
			("RearLampBrakeLens", 50, 48, REAR_LAMP_TEXTURE),
			("RearLampReverseLens", 50, 48, REAR_LAMP_TEXTURE),
			("RearLampBrakeGlow", 50, 48, REAR_LAMP_GLOW_TEXTURE),
			("RearLampReverseGlow", 50, 48, REAR_LAMP_GLOW_TEXTURE)):
		hits = find_named(root, shape_name)
		if len(hits) != 1 or not isinstance(hits[0], NifFormat.NiTriShape):
			sys.exit("%s is not a unique NiTriShape" % shape_name)
		shape = hits[0]
		if shape.data.num_vertices != vertices or shape.data.num_triangles != triangles:
			sys.exit("%s geometry is %d vertices/%d triangles"
				% (shape_name, shape.data.num_vertices, shape.data.num_triangles))
		shaders = [prop for prop in shape.get_properties()
			if isinstance(prop, NifFormat.BSShaderNoLightingProperty)]
		if len(shaders) != 1 or shaders[0].file_name != texture:
			sys.exit("%s has the wrong shader texture" % shape_name)
	worlds = world_map(root)
	for shape in [c for c in root.children if isinstance(c, NifFormat.NiTriShape)]:
		sname = shape.name.decode()
		wt = worlds[id(shape)][1]
		st = shape_worlds[sname]
		if max(abs(wt[i] - st[i]) for i in range(3)) > POSE_TOL:
			sys.exit("%s world translation moved from %r to %r" % (sname, st, wt))
		si = shape.skin_instance
		names = [b.name.decode() for b in si.bones]
		if names != bone_map[sname]:
			sys.exit("%s bone list changed from %r to %r"
				% (sname, bone_map[sname], names))
		for bone in si.bones:
			if id(bone) not in worlds:
				sys.exit("%s bone %s is outside the scene graph"
					% (sname, bone.name.decode()))
			bt = worlds[id(bone)][1]
			bind = bind_worlds[bone.name.decode()]
			gap = max(abs(bt[i] - bind[i]) for i in range(3))
			if gap > POSE_TOL:
				sys.exit("%s bone %s world %r misses its bind %r by %.6f"
					% (sname, bone.name.decode(), bt, bind, gap))
	print_tree(root)


def main():
	visual = load(VISUAL)
	proxy = load(PROXY)
	skeleton = load(SKELETON)
	vroot = visual.roots[0]
	proot = proxy.roots[0]
	co = proot.collision_object
	if co is None or type(co).__name__ != "bhkCollisionObject":
		sys.exit("physproxy root has no bhkCollisionObject")
	if vroot.collision_object is not None:
		sys.exit("visual root already has a collision object")
	check_shared_origin(vroot, co.body)
	#drive proxies are authored born dead (layer 1, no-collision flag) because the
	#mount path configures them the same frame. the onebody hull IS the parked car,
	#so it must be born live and colliding, layer 35 pairs with world, vehicles and
	#charcontrollers but never bipeds. group stays 0 until driving joins it to
	#the player's collision group
	co.body.havok_col_filter.layer = 35
	co.body.havok_col_filter.flags_and_part_number = 0
	co.body.havok_col_filter_copy.layer = 35
	co.body.havok_col_filter_copy.flags_and_part_number = 0
	source_body = body_summary(co.body)

	#skinned world poses before anything moves, the trishapes sit at the root and
	#their geometry rides the flat bind bones, both must read back unchanged
	pre = world_map(vroot)
	shape_worlds = {}
	bone_map = {}
	for c in vroot.children:
		if isinstance(c, NifFormat.NiTriShape):
			shape_worlds[c.name.decode()] = pre[id(c)][1]
			if c.skin_instance is not None:
				bone_map[c.name.decode()] = [b.name.decode()
					for b in c.skin_instance.bones]
	for name in kWheelShapes:
		if name not in shape_worlds:
			sys.exit("visual NIF has no %s trishape" % name)
	bind_worlds = {}
	for name in kFlatBones:
		hits = [c for c in vroot.children if isinstance(c, NifFormat.NiNode)
			and c.name.decode() == name]
		if len(hits) != 1:
			sys.exit("visual flat bone %s occurs %d times, expected once"
				% (name, len(hits)))
		bind_worlds[name] = pre[id(hits[0])][1]

	#BSFadeNode adds no fields over NiNode, the in place retype keeps every
	#skin skeleton_root reference on the same object
	vroot.__class__ = NifFormat.BSFadeNode
	vroot.collision_object = co
	co.target = vroot
	proxy_bsx = [ed for ed in proot.get_extra_datas()
		if isinstance(ed, NifFormat.BSXFlags)]
	skeleton_bsx = [ed for ed in skeleton.roots[0].get_extra_datas()
		if isinstance(ed, NifFormat.BSXFlags)]
	if len(proxy_bsx) != 1:
		sys.exit("physproxy has %d BSX flags, expected one" % len(proxy_bsx))
	if len(skeleton_bsx) != 1:
		sys.exit("skeleton has %d BSX flags, expected one" % len(skeleton_bsx))
	source_bsx = proxy_bsx[0].integer_data | skeleton_bsx[0].integer_data
	proxy_bsx[0].integer_data = source_bsx
	vroot.add_extra_data(proxy_bsx[0])

	rig = graft_rig(vroot, skeleton.roots[0])
	add_headlight_anchors(rig["Body"])
	add_rear_lamps(rig["Body"])
	worlds = world_map(vroot)
	print("pairing (flat bind bone -> rig node, world translations):")
	for name in kFlatBones:
		bt = bind_worlds[name]
		rt = worlds[id(rig[name])][1]
		print("  %-8s bind (%.6f, %.6f, %.6f) rig (%.6f, %.6f, %.6f) gap %.1e"
			% (name, bt[0], bt[1], bt[2], rt[0], rt[1], rt[2],
			max(abs(bt[i] - rt[i]) for i in range(3))))
	pairs = retarget_skins(vroot, rig, worlds)
	drop_flat_bones(vroot)
	source_names = node_names(vroot)

	with open(OUT, "wb") as stream:
		visual.write(stream)
	validate(source_body, source_bsx, source_names, shape_worlds, bind_worlds, bone_map)
	body = source_body
	print("merged %s: mass %.0f layer %d/%d motionsys %d quality %d "
		"centre %.2f/%.2f/%.2f inertia %.0f/%.0f/%.0f bsx %d" % (os.path.basename(OUT),
		body["mass"], body["layer"][0], body["layer_copy"][0], body["motion_system"],
		body["quality_type"], body["center"][0], body["center"][1], body["center"][2],
		body["inertia"][0], body["inertia"][1], body["inertia"][2], source_bsx))
	print("rig grafted: %d nodes, %d skinned trishapes retargeted, worst bind gap %.1e"
		% (len(kRigNames), len(set(p[0] for p in pairs)),
		max(p[4] for p in pairs) if pairs else 0))
	print("written ->", OUT)


if __name__ == "__main__":
	main()
