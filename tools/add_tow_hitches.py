"""Give every tow-capable car a visible ball hitch at its profile's hitch point.

The drawbar runs forward from the hitch point into the bumper, the ball sits on a plate
at its end, exactly where Trailer.cpp pulls the trailer's lunette eye. The node is
authored hidden and the runtime shows it only near a trailer. Re-running
replaces the previous hitch. --check reports without writing."""
import configparser
import os
import sys
from pathlib import Path

if os.environ.get('PYTHONHASHSEED') != '0':
	os.execve(sys.executable, [sys.executable] + sys.argv, dict(os.environ, PYTHONHASHSEED='0'))

import numpy as np
from pyffi.formats.nif import NifFormat as N
from build_alien_craft import Mesh, make_shape, load, clone_block
from add_tire_fx_nodes import make_node

ROOT = Path(__file__).resolve().parents[1]
INI = ROOT / 'config/NewVegasDrivables.ini'
FOLDERS = {'Vehicle7': 'old_rusty_car', 'Vehicle10': 'corvega', 'Vehicle11': 'truck_flatbed',
	'Vehicle13': 'highwayman', 'Vehicle14': 'patrol_car', 'Vehicle16': 'death_car',
	'Vehicle43': 'interceptor', 'Vehicle44': 'desoto', 'Vehicle55': 'truck_army', 'Vehicle56': 'truck_fire',
	'Vehicle58': 'jeep_army'}
NODE = 'TowHitch'
SHANK_LENGTH = 24.0		#the last 4 u sit inside the bumper hull
SHANK_HALF = 3.5
SHANK_TOP = -6.0		#below the ball centre
SHANK_BOTTOM = -12.0
PLATE_HALF_X = 4.0
PLATE_HALF_Y = 5.5
BALL_RADIUS = 4.5
TEXTURE_SCALE = 1.0 / 16.0


def box(low, high, scale):
	low, high = np.array(low, float), np.array(high, float)
	positions, normals, uvs, tris = [], [], [], []
	faces = (((0, -1, 0), (1, 2)), ((0, 1, 0), (1, 2)), ((-1, 0, 0), (0, 2)), ((1, 0, 0), (0, 2)),
		((0, 0, -1), (0, 1)), ((0, 0, 1), (0, 1)))
	for normal, (ua, va) in faces:
		normal = np.array(normal, float)
		axis = int(np.argmax(np.abs(normal)))
		corners = []
		for s in ((0, 0), (1, 0), (1, 1), (0, 1)):
			p = low.copy()
			p[axis] = high[axis] if normal[axis] > 0 else low[axis]
			p[ua] = high[ua] if s[0] else low[ua]
			p[va] = high[va] if s[1] else low[va]
			corners.append(p)
		base = len(positions)
		for p in corners:
			positions.append(p); normals.append(normal); uvs.append((p[ua] * scale, p[va] * scale))
		a, b, c, d = base, base + 1, base + 2, base + 3
		#outward winding
		if np.dot(np.cross(corners[1] - corners[0], corners[2] - corners[0]), normal) > 0:
			tris += [(a, b, c), (a, c, d)]
		else:
			tris += [(a, c, b), (a, d, c)]
	return positions, normals, uvs, tris


def sphere(centre, radius, rings=8, segments=16):
	centre = np.array(centre, float)
	positions, normals, uvs, tris = [], [], [], []
	for i in range(rings + 1):
		theta = np.pi * i / rings
		for j in range(segments + 1):
			phi = 2 * np.pi * j / segments
			n = np.array((np.sin(theta) * np.cos(phi), np.sin(theta) * np.sin(phi), np.cos(theta)))
			positions.append(centre + n * radius); normals.append(n); uvs.append((j / segments, i / rings))
	for i in range(rings):
		for j in range(segments):
			a = i * (segments + 1) + j
			b = a + segments + 1
			tris += [(a, b, a + 1), (a + 1, b, b + 1)]
	return positions, normals, uvs, tris


def hitch_mesh(x, z, properties):
	parts = [
		box((x + 2, -SHANK_HALF, z + SHANK_BOTTOM), (x + SHANK_LENGTH, SHANK_HALF, z + SHANK_TOP), TEXTURE_SCALE),
		box((x - PLATE_HALF_X, -PLATE_HALF_Y, z + SHANK_BOTTOM), (x + PLATE_HALF_X, PLATE_HALF_Y, z + SHANK_TOP), TEXTURE_SCALE),
		sphere((x, 0, z + SHANK_TOP + BALL_RADIUS - 1.5), BALL_RADIUS),
	]
	positions, normals, uvs, tris = [], [], [], []
	for p, n, u, t in parts:
		base = len(positions)
		positions += p; normals += n; uvs += u; tris += [tuple(i + base for i in tri) for tri in t]
	return Mesh(NODE, np.array(positions), np.array(normals), None, np.array(uvs), np.array(tris), properties)


def donor_properties(root):
	for geom in root.tree():
		if not isinstance(geom, N.NiTriBasedGeom): continue
		if any(isinstance(p, N.NiAlphaProperty) for p in geom.properties): continue
		shader = next((p for p in geom.properties if isinstance(p, N.BSShaderPPLightingProperty)), None)
		if not shader or not shader.texture_set or shader.texture_set.textures[4]: continue
		props = []
		for source in geom.properties:
			if isinstance(source, N.BSShaderPPLightingProperty):
				prop = clone_block(source)
				prop.texture_set = clone_block(source.texture_set)
				for i in range(prop.texture_set.num_textures): prop.texture_set.textures[i] = b''
				prop.texture_set.textures[0] = b'textures\\drivables\\tow_hitch_d.dds'
				prop.texture_set.textures[1] = b'textures\\drivables\\tow_hitch_n.dds'
				prop.shader_flags.sf_skinned = 0
				props.append(prop)
			elif isinstance(source, N.NiMaterialProperty):
				prop = clone_block(source)
				prop.name = NODE.encode(); prop.alpha = 1; prop.glossiness = 28
				prop.specular_color.r = prop.specular_color.g = prop.specular_color.b = .2
				props.append(prop)
		if props: return props
	raise RuntimeError('no plain lit shape to borrow a material from')


def rot_control(root):
	node = root
	for name in (b'Bip01', b'Base', b'RotControl'):
		node = next(c for c in node.children if c is not None and getattr(c, 'name', None) == name)
	return node


def apply(folder, x, z, check):
	path = ROOT / 'mod/meshes/drivables' / folder / (folder + '_onebody.nif')
	data = load(path)
	root = data.roots[0]
	control = rot_control(root)
	existing = [c for c in control.children if c is not None and c.name == NODE.encode()]
	if check:
		print('%-16s hitch node %s at %.0f/%.0f' % (folder, 'present' if existing else 'MISSING', x, z))
		return bool(existing)
	kept = [c for c in control.children if c is not None and c.name != NODE.encode()]
	node = make_node(NODE, (0, 0, 0))
	#authored hidden, Trailer.cpp shows it while a trailer is near or hitched
	node.flags = 15
	shape = make_shape(NODE, hitch_mesh(x, z, donor_properties(root)))
	node.add_child(shape)
	control.num_children = len(kept) + 1
	control.children.update_size()
	for i, child in enumerate(kept + [node]): control.children[i] = child
	with path.open('wb') as stream:
		data.write(stream)
	print('%-16s hitch at %.0f/%.0f, %d triangles, replaced %d' % (folder, x, z, len(shape.data.get_triangles()), len(existing)))
	return True


def main():
	check = '--check' in sys.argv
	parser = configparser.ConfigParser(interpolation=None, strict=False)
	parser.optionxform = str
	parser.read(INI, encoding='utf-8')
	ok = True
	for section, folder in FOLDERS.items():
		if parser[section].get('bTowHitch', '0') != '1':
			print(section, folder, 'has no tow hitch'); continue
		ok &= apply(folder, float(parser[section]['fHitchX']), float(parser[section]['fHitchZ']), check)
	sys.exit(0 if ok else 1)


if __name__ == '__main__':
	main()
