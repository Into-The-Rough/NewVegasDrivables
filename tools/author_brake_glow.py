#!/usr/bin/env python3
"""Give a rig's brake discs a glow map the plugin can light by emissive colour.

Each rig names the wheel shapes that carry a rotor or drum face and how to pick those faces. The
glow map is black everywhere else on the sheet, so driving the wheel material's emissive colour
lights the discs alone. Each wheel gets its own material, named BrakeGlow<XX>, which is also how
the plugin finds the shape at runtime.
"""

import argparse
import math
import subprocess
import tempfile
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw
from pyffi.formats.nif import NifFormat as N

PROJECT = Path(__file__).resolve().parents[1]
MESHES = PROJECT / "mod/meshes/drivables"
TEXTURES = PROJECT / "mod/textures"
SIZE = 1024
MIPS = 11
SIDE_FACING = 0.7


def uv_rect(u0, v0, u1, v1, radius):
	"""Faces inside a uv rectangle of the sheet that also sit inside the hub radius."""
	def pick(uvs, vertices, tri):
		return all(u0 < uvs[i].u < u1 and v0 < uvs[i].v < v1 for i in tri) \
			and all(math.hypot(vertices[i][0], vertices[i][2]) < radius for i in tri)
	return pick


def side_band(r0, r1):
	"""Sideways-facing faces whose mean radius about the axle sits in a band, both sides of the hub."""
	def pick(uvs, vertices, tri):
		a, b, c = (np.array(vertices[i]) for i in tri)
		normal = np.cross(b - a, c - a)
		length = np.linalg.norm(normal)
		if length == 0 or abs(normal[1] / length) < SIDE_FACING:
			return False
		radius = sum(math.hypot(vertices[i][0], vertices[i][2]) for i in tri) / 3
		return r0 <= radius <= r1
	return pick


#glow sheets are shared by every rig whose wheels use the same diffuse layout
RIGS = {
	"formula": dict(
		nif="formula/formula_onebody.nif",
		diffuse="drivables/formula_wheels_d.dds",
		glow="textures\\drivables\\formula_wheels_g.dds",
		wheels={"FL": uv_rect(0.855, 0.06, 1.0, 0.36, 22.0), "FR": uv_rect(0.855, 0.06, 1.0, 0.36, 22.0),
			"RL": uv_rect(0.855, 0.06, 1.0, 0.36, 22.0), "RR": uv_rect(0.855, 0.06, 1.0, 0.36, 22.0)},
	),
	"motorcycle": dict(
		nif="motorcycle/motorcycle_onebody.nif",
		diffuse="drivables/motorcycle/fallout_moto_d.dds",
		glow="textures\\drivables\\motorcycle\\fallout_moto_g.dds",
		wheels={"FL": side_band(5.5, 11.0), "RL": side_band(5.5, 11.0)},
	),
	"motor_chariot": dict(
		nif="motor_chariot/motor_chariot_onebody.nif",
		diffuse="drivables/motorcycle/fallout_moto_d.dds",
		glow="textures\\drivables\\motorcycle\\fallout_moto_g.dds",
		wheels={"FL": side_band(4.7, 9.4), "FR": side_band(4.7, 9.4),
			"RL": side_band(4.7, 9.4), "RR": side_band(4.7, 9.4)},
	),
}


def name_of(block):
	value = getattr(block, "name", b"")
	return value.decode("ascii", "replace") if isinstance(value, bytes) else str(value)


def find(root, wanted):
	for block in root.tree():
		if name_of(block) == wanted and isinstance(block, N.NiNode):
			return block
	return None


def geometry_of(wheel):
	for block in wheel.tree():
		if isinstance(block, N.NiTriBasedGeom):
			return block
	return None


def wheel_frame_vertices(geometry):
	"""Vertices in the wheel node's frame: the shape's own transform applied."""
	r, t, k = geometry.rotation, geometry.translation, geometry.scale
	matrix = np.array([[r.m_11, r.m_12, r.m_13], [r.m_21, r.m_22, r.m_23], [r.m_31, r.m_32, r.m_33]])
	raw = np.array([(v.x, v.y, v.z) for v in geometry.data.vertices])
	return [tuple(v) for v in raw @ matrix * k + np.array([t.x, t.y, t.z])]


def paint(geometry, pick, rotor, others):
	uvs = geometry.data.uv_sets[0]
	vertices = wheel_frame_vertices(geometry)
	faces = 0
	for tri in geometry.data.get_triangles():
		polygon = [(uvs[i].u * SIZE, uvs[i].v * SIZE) for i in tri]
		if pick(uvs, vertices, tri):
			rotor.polygon(polygon, fill=255)
			faces += 1
		else:
			others.polygon(polygon, fill=255, outline=255)
	return faces


def write_glow(diffuse, glow_path, mask):
	source = Image.open(TEXTURES / diffuse).convert("L").resize((SIZE, SIZE))
	lo, hi = source.getextrema()
	#keep the surface detail of the disc, normalised so its brightest pixel is white
	detail = source.point(lambda p: max(0, min(255, int((p - lo) * 255 / max(1, hi - lo)) * 3 // 2)))
	glow = Image.composite(detail, Image.new("L", (SIZE, SIZE), 0), mask)
	rgba = Image.merge("RGBA", (glow, glow, glow, Image.new("L", (SIZE, SIZE), 255)))
	target = TEXTURES / glow_path.replace("textures\\", "").replace("\\", "/")
	target.parent.mkdir(parents=True, exist_ok=True)
	with tempfile.TemporaryDirectory() as work:
		png = Path(work) / "glow.png"
		rgba.save(png)
		subprocess.run(["convert", str(png), "-define", "dds:compression=dxt1",
			"-define", f"dds:mipmaps={MIPS}", str(target)], check=True)
	return target


def own_material(geometry, suffix):
	shared = next(p for p in geometry.properties if isinstance(p, N.NiMaterialProperty))
	own = N.NiMaterialProperty()
	own.name = ("BrakeGlow" + suffix).encode()
	own.flags = shared.flags
	for attr in ("ambient_color", "diffuse_color", "specular_color"):
		src, dst = getattr(shared, attr), getattr(own, attr)
		dst.r, dst.g, dst.b = src.r, src.g, src.b
	own.emissive_color.r = own.emissive_color.g = own.emissive_color.b = 0
	own.glossiness = shared.glossiness
	own.alpha = shared.alpha
	own.emit_multi = 1.0
	for i, prop in enumerate(geometry.properties):
		if prop is shared:
			geometry.properties[i] = own
	return own


def set_glow_slot(geometry, glow_path):
	shader = next(p for p in geometry.properties if isinstance(p, N.BSShaderPPLightingProperty))
	textures = shader.texture_set
	if textures.num_textures < 3:
		textures.num_textures = 6
		textures.textures.update_size()
	textures.textures[2] = glow_path.encode()


def load(path):
	data = N.Data()
	with path.open("rb") as stream:
		data.read(stream)
	return data


def validate(root, spec):
	materials = set()
	for suffix in spec["wheels"]:
		geometry = geometry_of(find(root, "Wheel" + suffix))
		material = next(p for p in geometry.properties if isinstance(p, N.NiMaterialProperty))
		assert material.name == ("BrakeGlow" + suffix).encode(), suffix
		assert (material.emissive_color.r, material.emissive_color.g, material.emissive_color.b) == (0, 0, 0)
		assert material.emit_multi == 1.0
		materials.add(id(material))
		shader = next(p for p in geometry.properties if isinstance(p, N.BSShaderPPLightingProperty))
		assert shader.texture_set.textures[2] == spec["glow"].encode(), suffix
	assert len(materials) == len(spec["wheels"])


def author(names):
	#one sheet per glow path, painted from every rig that shares it before any rig is written
	sheets = {}
	loaded = {}
	for name in names:
		spec = RIGS[name]
		data = load(MESHES / spec["nif"])
		loaded[name] = data
		sheet = sheets.setdefault(spec["glow"], dict(diffuse=spec["diffuse"],
			rotor=Image.new("L", (SIZE, SIZE), 0), others=Image.new("L", (SIZE, SIZE), 0), faces=0))
		rotor, others = ImageDraw.Draw(sheet["rotor"]), ImageDraw.Draw(sheet["others"])
		for suffix, pick in spec["wheels"].items():
			wheel = find(data.roots[0], "Wheel" + suffix)
			geometry = geometry_of(wheel)
			faces = paint(geometry, pick, rotor, others)
			if faces == 0:
				raise RuntimeError(f"{name} Wheel{suffix}: no rotor faces picked")
			sheet["faces"] += faces
			print(f"{name} Wheel{suffix} {name_of(geometry)}: {faces} rotor faces")
	for glow_path, sheet in sheets.items():
		#any face that shares sheet space with a rotor would glow with it, so it takes the pixel
		mask = Image.composite(Image.new("L", (SIZE, SIZE), 0), sheet["rotor"], sheet["others"])
		target = write_glow(sheet["diffuse"], glow_path, mask)
		print(f"wrote {target} from {sheet['faces']} rotor faces")
	for name in names:
		spec = RIGS[name]
		data = loaded[name]
		for suffix in spec["wheels"]:
			geometry = geometry_of(find(data.roots[0], "Wheel" + suffix))
			own_material(geometry, suffix)
			set_glow_slot(geometry, spec["glow"])
		path = MESHES / spec["nif"]
		temporary = path.with_suffix(".nif.tmp")
		with temporary.open("wb") as stream:
			data.write(stream)
		temporary.replace(path)
		check = load(path)
		validate(check.roots[0], spec)
		print(f"{name}: {len(spec['wheels'])} wheel materials on {path} ({len(check.blocks)} blocks)")


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("rigs", nargs="*", choices=list(RIGS))
	parser.add_argument("--check", action="store_true")
	args = parser.parse_args()
	if not args.rigs:
		args.rigs = list(RIGS)
	if args.check:
		for name in args.rigs:
			validate(load(MESHES / RIGS[name]["nif"]).roots[0], RIGS[name])
			print(f"validated {name}")
		return
	author(args.rigs)


if __name__ == "__main__":
	main()
