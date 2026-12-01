#!/usr/bin/env python3
"""Converts the merged hull's rigid single-bone skins into parented trishapes.

Every visual trishape is weighted 1.0 to exactly one bone, so skinning carries
no deformation. The engine's activation rollover refines the pick against the
model's triangles in world space; skinned triangles live in bind space and
poison the reported distance, which suppresses the prompt. Parenting each shape
under its bone with the skin's shape-to-bone transform renders identically and
gives every geometry query real triangles.
"""

import os
import sys

#pyffi writes its string table through set(), so pin hashing before the schema loads
if os.environ.get("PYTHONHASHSEED") != "0":
	env = os.environ.copy()
	env["PYTHONHASHSEED"] = "0"
	os.execve(sys.executable, [sys.executable] + sys.argv, env)

from pyffi.formats.nif import NifFormat

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PATH = os.path.join(ROOT, 'mod', 'meshes', 'drivables', 'highwayman',
	'highwayman_onebody.nif')
PRESERVED_SKINS = {
	'HighwaymanBody0': ['Body', 'DoorFL', 'DoorFR'],
	'HighwaymanBody1': ['Body', 'DoorFL', 'DoorFR'],
}
GLASS_PARENTS = {
	'HighwaymanGlassFront': 'Body',
	'HighwaymanGlassLeft': 'Body',
	'HighwaymanGlassRight': 'Body',
}
REAR_LAMP_SHAPES = {
	'RearLampHousing': (192, 192, b'textures\\drivables\\rear_lamp_d.dds'),
	'RearLampBrakeLens': (50, 48, b'textures\\drivables\\rear_lamp_d.dds'),
	'RearLampReverseLens': (50, 48, b'textures\\drivables\\rear_lamp_d.dds'),
	'RearLampBrakeGlow': (50, 48, b'textures\\drivables\\rear_lamp_glow.dds'),
	'RearLampReverseGlow': (50, 48, b'textures\\drivables\\rear_lamp_glow.dds'),
}

def is_identity(m):
	return m.is_identity()


def validate():
	check = NifFormat.Data()
	with open(PATH, 'rb') as stream:
		check.read(stream)
	if len(check.roots) != 1 or not isinstance(check.roots[0], NifFormat.BSFadeNode):
		sys.exit('onebody output must have one BSFadeNode root')
	root = check.roots[0]
	blocks = list(check.get_global_iterator())
	collisions = [block for block in blocks
		if isinstance(block, NifFormat.bhkNiCollisionObject)]
	bodies = [block for block in blocks
		if type(block).__name__.startswith('bhkRigidBody')]
	if len(collisions) != 1 or len(bodies) != 1:
		sys.exit('onebody output has %d collision objects and %d rigid bodies'
			% (len(collisions), len(bodies)))
	if root.collision_object is not collisions[0] or collisions[0].target is not root:
		sys.exit('onebody collision object does not target the root')
	body = bodies[0]
	if body.havok_col_filter.layer != 35 or body.havok_col_filter_copy.layer != 35:
		sys.exit('onebody rigid body is not layer 35/35')
	named = {block.name.decode(): block for block in blocks
		if isinstance(block, NifFormat.NiAVObject) and block.name}
	nodes = {name: block for name, block in named.items()
		if isinstance(block, NifFormat.NiNode)}
	parents = {id(child): parent for parent in blocks
		if isinstance(parent, NifFormat.NiNode) for child in parent.children if child}
	body_node = nodes.get('Body')
	if not body_node:
		sys.exit('onebody output has no Body node')
	for shape_name, parent_name in GLASS_PARENTS.items():
		shape = named.get(shape_name)
		parent = nodes.get(parent_name)
		if not isinstance(shape, NifFormat.NiTriShape) or not parent:
			sys.exit('%s or its %s parent is missing' % (shape_name, parent_name))
		if parents.get(id(shape)) is not parent or shape.skin_instance is not None:
			sys.exit('%s is not an unskinned child of %s'
				% (shape_name, parent_name))
		if not is_identity(shape.rotation) or shape.scale != 1.0:
			sys.exit('%s carries a non-trivial local rotation or scale' % shape_name)
		expected = (0.0, 0.0, 0.0) if parent_name == 'Body' else tuple(
			-getattr(parent.translation, axis) for axis in 'xyz')
		actual = tuple(getattr(shape.translation, axis) for axis in 'xyz')
		if max(abs(value - wanted) for value, wanted in zip(actual, expected)) > 1e-4:
			sys.exit('%s local translation is %r, expected %r'
				% (shape_name, actual, expected))
	for name in ('HeadlightL', 'HeadlightR'):
		if name not in nodes or nodes[name] not in body_node.children:
			sys.exit('%s is not a child of Body' % name)
	for anchor_name, cone_name in (('HeadlightL', 'HeadlightConeL'),
			('HeadlightR', 'HeadlightConeR')):
		cone = named.get(cone_name)
		if not isinstance(cone, NifFormat.NiTriShape) or cone not in nodes[anchor_name].children:
			sys.exit('%s is not a trishape child of %s' % (cone_name, anchor_name))
		if not (cone.flags & 1) or cone.data.num_vertices != 68 \
				or cone.data.num_triangles != 96 or not cone.data.has_normals \
				or cone.data.consistency_flags != 16384:
			sys.exit('%s is not the hidden 68 vertex/96 triangle beam' % cone_name)
		shaders = [prop for prop in cone.get_properties()
			if isinstance(prop, NifFormat.BSShaderNoLightingProperty)]
		if len(shaders) != 1 or shaders[0].file_name \
				!= b'textures\\drivables\\headlight_cone.dds':
			sys.exit('%s does not use the Drivables beam texture' % cone_name)
	for node_name in ('RearLampFixtures', 'BrakeLights', 'ReverseLights'):
		node = nodes.get(node_name)
		if not node or node not in body_node.children:
			sys.exit('%s is not a child of Body' % node_name)
		if node_name != 'RearLampFixtures' and not (node.flags & 1):
			sys.exit('%s is not authored hidden' % node_name)
	for shape_name, expected in REAR_LAMP_SHAPES.items():
		shape = named.get(shape_name)
		if not isinstance(shape, NifFormat.NiTriShape):
			sys.exit('%s is not a trishape' % shape_name)
		if shape.data.num_vertices != expected[0] \
				or shape.data.num_triangles != expected[1] \
				or shape.skin_instance is not None:
			sys.exit('%s is not the expected unskinned lamp geometry' % shape_name)
		shaders = [prop for prop in shape.get_properties()
			if isinstance(prop, NifFormat.BSShaderNoLightingProperty)]
		if len(shaders) != 1 or shaders[0].file_name != expected[2]:
			sys.exit('%s does not use its authored lamp texture' % shape_name)
	geometries = [block for block in blocks if isinstance(block, NifFormat.NiGeometry)]
	skinned = {shape.name.decode(): [bone.name.decode()
		for bone in shape.skin_instance.bones] for shape in geometries
		if shape.skin_instance}
	if not geometries or skinned != PRESERVED_SKINS:
		sys.exit('onebody skinned geometry is %r, expected %r'
			% (skinned, PRESERVED_SKINS))
	print('validated one collision object, one rigid body, %d geometries, '
		'%d door skins' % (len(geometries), len(skinned)))

def main():
	data = NifFormat.Data()
	with open(PATH, 'rb') as stream:
		data.read(stream)
	root = data.roots[0]
	nodes = {block.name.decode(): block for block in data.get_global_iterator()
		if isinstance(block, NifFormat.NiNode) and block.name}
	converted = 0
	for shape in list(root.children):
		if not shape or not isinstance(shape, NifFormat.NiTriShape):
			continue
		si = shape.skin_instance
		if not si:
			continue
		shape_name = shape.name.decode()
		if shape_name in PRESERVED_SKINS:
			names = [bone.name.decode() for bone in si.bones]
			if names != PRESERVED_SKINS[shape_name]:
				sys.exit('%s uses bones %r, expected %r'
					% (shape_name, names, PRESERVED_SKINS[shape_name]))
			continue
		sd = si.data
		if len(si.bones) != 1:
			sys.exit('%s has %d bones, expected a rigid single-bone skin'
				% (shape.name.decode(), len(si.bones)))
		overall = sd.skin_transform
		if not is_identity(overall.rotation) or overall.scale != 1.0:
			sys.exit('%s has a non-trivial overall skin transform'
				% shape.name.decode())
		if abs(overall.translation.x) > 1e-4 or abs(overall.translation.y) > 1e-4 \
				or abs(overall.translation.z) > 1e-4:
			sys.exit('%s has a translated overall skin transform'
				% shape.name.decode())
		bone = si.bones[0]
		bt = sd.bone_list[0].skin_transform
		if not is_identity(shape.rotation) or shape.scale != 1.0:
			sys.exit('%s carries its own transform, composition not implemented'
				% shape.name.decode())
		#the renderer routes sf_skinned shapes through the skinning pipeline,
		#with no skin data left they draw nothing at all
		for prop in shape.get_properties():
			if 'ShaderPPLighting' in type(prop).__name__ and prop.shader_flags.sf_skinned:
				prop.shader_flags.sf_skinned = 0
		root.remove_child(shape)
		parent_name = GLASS_PARENTS.get(shape_name)
		parent = nodes.get(parent_name) if parent_name else bone
		if parent is None:
			sys.exit('%s parent %s is missing' % (shape_name, parent_name))
		parent.add_child(shape)
		if parent_name and parent is not bone:
			if bone.name != b'Body' or not is_identity(bt.rotation) or bt.scale != 1.0 \
					or max(abs(getattr(bt.translation, axis)) for axis in 'xyz') > 1e-4:
				sys.exit('%s no longer has an identity Body bind' % shape_name)
			shape.rotation.set_identity()
			shape.translation.x = -parent.translation.x
			shape.translation.y = -parent.translation.y
			shape.translation.z = -parent.translation.z
			shape.scale = 1.0
		else:
			shape.rotation = bt.rotation
			shape.translation.x = bt.translation.x
			shape.translation.y = bt.translation.y
			shape.translation.z = bt.translation.z
			shape.scale = bt.scale
		shape.skin_instance = None
		converted += 1
		print('%-24s -> %s local (%.2f %.2f %.2f)' % (shape.name.decode(),
			parent.name.decode(), shape.translation.x, shape.translation.y,
			shape.translation.z))
	if not converted:
		validate()
		print('already unskinned')
		return
	with open(PATH, 'wb') as stream:
		data.write(stream)
	validate()
	print('converted %d shapes' % converted)

if __name__ == '__main__':
	main()
