#!/usr/bin/env python3
"""The Thunderdome skatepark: every piece's mesh, collision body and record against its build report, and the park as
placed in the embedded world."""
import json
import math
import struct
import sys
from pathlib import Path

from pyffi.formats.nif import NifFormat

sys.path.insert(0, str(Path(__file__).resolve().parent))
from add_skatepark import PIECES
from validate_mega_ramps import find_record, subrecords

ROOT = Path(__file__).resolve().parents[1]
REPORT = ROOT / "assets/work/skatepark/build_report.json"
ESP = ROOT / "dist/New Vegas Drivables.esm"
WORLD = ROOT / "dist/world_blobs/thunderdome_WRLD.bin"
GRINDS = ROOT / "mod/config/drivables/grinds/thunderdome.txt"
#the rides left at the park's edge, on their DrivablesNVSE records
RIDES = {"TDSkateparkBoardREF": 0x01000AEF, "TDSkateparkBicycleREF": 0x01000AE6, "TDSkateparkBmxREF": 0x01000E4B}
#the tallest rail a board can come down onto from a ramp's lip or a charged ollie, game units over the slab
RAIL_REACH = 260.0
#game units between the points under a grind line that are checked for an open gap, how near its ends they start,
#and the lowest height and the rise between the heights looked across at
UNDER_STEP = 12.0
UNDER_ENDS = 8.0
UNDER_FIRST = 3.0
UNDER_RISE = 3.0
#game units from the line within which a wall counts as under it, a flat top's line runs along its edge
UNDER_ON = 2.0
MESHES = ROOT / "mod/meshes/drivables/skatepark"
TEXTURES = {
	"textures\\architecture\\wood shack\\boards.dds", "textures\\architecture\\wood shack\\boards_n.dds",
	"textures\\architecture\\trainstation\\stationwoodply.dds", "textures\\architecture\\trainstation\\stationwoodply_n.dds",
	"textures\\drivables\\skatepark\\skatepark_steel.dds", "textures\\drivables\\skatepark\\skatepark_steel_n.dds",
	"textures\\drivables\\skatepark\\skatepark_rail.dds", "textures\\drivables\\skatepark\\skatepark_rail_n.dds",
	"textures\\architecture\\wasteland\\concreteslab01.dds", "textures\\architecture\\wasteland\\concreteslab01_n.dds",
}
#the engine's material numbers, a board rolls freely on stone and wood and drags on soil
HAVOK = {"FO_HAV_MAT_STONE": 0, "FO_HAV_MAT_METAL": 5, "FO_HAV_MAT_WOOD": 9}
SLAB = "skatepark_slab"
#the Thunderdome's floor is level at 0 inside these lines
FLAT = (13500.0, 52036.0)


def check_under(mesh, entry, data):
	"""nothing is open under a grind line: from every height under it, level with the ground across the line, something
	solid stands each way before the piece ends. a board alone fits under a bar a rider does not, and wedges there"""
	points = [(v.x * 7, v.y * 7, v.z * 7) for v in data.vertices]
	triangles = [(points[t.triangle.v_1], points[t.triangle.v_2], points[t.triangle.v_3]) for t in data.triangles]
	lo, hi = entry["bounds"]
	reach = math.hypot(hi[0] - lo[0], hi[1] - lo[1])
	for a, b in entry["rails"]:
		length = math.hypot(b[0] - a[0], b[1] - a[1])
		along = ((b[0] - a[0]) / length, (b[1] - a[1]) / length)
		across = (-along[1], along[0])
		for step in range(1, int(length // UNDER_STEP)):
			s = step * UNDER_STEP
			if s < UNDER_ENDS or s > length - UNDER_ENDS:
				continue
			origin = (a[0] + along[0] * s, a[1] + along[1] * s)
			top = a[2] + (b[2] - a[2]) * s / length
			#what crosses the upright plane through this point square to the line, as runs across it
			cuts = []
			for tri in triangles:
				side = [(p[0] - origin[0]) * along[0] + (p[1] - origin[1]) * along[1] for p in tri]
				if min(side) > 0 or max(side) < 0:
					continue
				ends = []
				for i in range(3):
					j = (i + 1) % 3
					if (side[i] <= 0) != (side[j] <= 0):
						w = side[i] / (side[i] - side[j])
						p, q = tri[i], tri[j]
						ends.append(((p[0] + (q[0] - p[0]) * w - origin[0]) * across[0] + (p[1] + (q[1] - p[1]) * w - origin[1]) * across[1],
							p[2] + (q[2] - p[2]) * w))
				if len(ends) == 2:
					cuts.append(ends)
			height = UNDER_FIRST
			while height < top - UNDER_FIRST:
				blocked = [False, False]
				for (u0, z0), (u1, z1) in cuts:
					if (z0 - height) * (z1 - height) > 0 or z0 == z1:
						continue
					u = u0 + (u1 - u0) * (height - z0) / (z1 - z0)
					if abs(u) <= reach:
						blocked[0 if u <= 0 else 1] = True
						if abs(u) <= UNDER_ON:
							blocked = [True, True]
				if not all(blocked):
					raise RuntimeError(f"{mesh}: {height:.0f} units up under its grind line at {origin[0]:.0f}, {origin[1]:.0f} "
						f"nothing stands {'either way' if not any(blocked) else 'one way'} across it, a board rolls under")
				height += UNDER_RISE


def check_mesh(mesh, entry):
	nif = NifFormat.Data()
	with (MESHES / f"{mesh}.nif").open("rb") as stream:
		nif.read(stream)
	blocks = list(nif.get_global_iterator())
	shapes = [b for b in blocks if isinstance(b, NifFormat.NiTriShape)]
	bodies = [b for b in blocks if isinstance(b, NifFormat.bhkRigidBody)]
	flags = [b for b in blocks if isinstance(b, NifFormat.BSXFlags)]
	if len(shapes) != len(entry["shapes"]) or sum(s.data.num_triangles for s in shapes) != entry["visual_triangles"]:
		raise RuntimeError(f"{mesh}: render shapes or triangles changed")
	if len(bodies) != 1 or type(bodies[0].shape).__name__ != "bhkMoppBvTreeShape":
		raise RuntimeError(f"{mesh}: expected one fixed MOPP body")
	body = bodies[0]
	if body.havok_col_filter.layer != 1 or body.motion_system != 7 or body.quality_type != 1 or body.mass != 0:
		raise RuntimeError(f"{mesh}: collision body is not fixed static layer 1")
	if type(nif.roots[0]).__name__ != "BSFadeNode":
		raise RuntimeError(f"{mesh}: root is not a BSFadeNode, the console cannot pick it")
	if not flags or flags[0].integer_data & 2 == 0:
		raise RuntimeError(f"{mesh}: BSX havok flag missing")
	materials = {int(sub.material.material) for sub in body.shape.shape.data.sub_shapes}
	if materials != {HAVOK[entry["havok"]]}:
		raise RuntimeError(f"{mesh}: collision material {sorted(materials)} is not {entry['havok']}")
	data = body.shape.shape.data
	if body.shape.mopp_data_size == 0 or data.num_triangles != entry["collision_triangles"]:
		raise RuntimeError(f"{mesh}: collision triangles or MOPP changed")
	lo, hi = entry["bounds"]
	#havok units are game units over 7, nothing collides outside what is drawn
	for v in data.vertices:
		point = (v.x * 7, v.y * 7, v.z * 7)
		if any(point[k] < lo[k] - 2 or point[k] > hi[k] + 2 for k in range(2)) or point[2] > hi[2] + 2:
			raise RuntimeError(f"{mesh}: collision reaches {point}, outside its drawn bounds")
	check_under(mesh, entry, data)
	textures = set()
	for block in blocks:
		if isinstance(block, NifFormat.BSShaderTextureSet):
			textures.update(t.decode().lower() for t in block.textures if t)
	if not textures or not textures <= TEXTURES:
		raise RuntimeError(f"{mesh}: unexpected textures {sorted(textures - TEXTURES)}")
	#the game draws one side of a face, whatever is uppermost over a patch of ground must show its top
	uppermost = {}
	for shape in shapes:
		vertices, normals = shape.data.vertices, shape.data.normals
		for tri in shape.data.triangles:
			a, b, c = (vertices[i] for i in (tri.v_1, tri.v_2, tri.v_3))
			u, v = (b.x - a.x, b.y - a.y, b.z - a.z), (c.x - a.x, c.y - a.y, c.z - a.z)
			face = (u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0])
			normal = normals[tri.v_1]
			if face[0] * normal.x + face[1] * normal.y + face[2] * normal.z < 0:
				raise RuntimeError(f"{mesh}: a drawn triangle faces away from its normal")
			size = math.sqrt(face[0] ** 2 + face[1] ** 2 + face[2] ** 2)
			if size < 1e-6 or abs(face[2]) < 1e-9:
				continue
			#every point of a 16 unit grid under the triangle: its height there, kept when it is the highest so far
			for gx in range(math.ceil((min(a.x, b.x, c.x) - 5.3) / 16), math.floor((max(a.x, b.x, c.x) - 5.3) / 16) + 1):
				for gy in range(math.ceil((min(a.y, b.y, c.y) - 5.3) / 16), math.floor((max(a.y, b.y, c.y) - 5.3) / 16) + 1):
					x, y = gx * 16 + 5.3, gy * 16 + 5.3
					w1 = ((b.y - c.y) * (x - c.x) + (c.x - b.x) * (y - c.y)) / face[2]
					w2 = ((c.y - a.y) * (x - c.x) + (a.x - c.x) * (y - c.y)) / face[2]
					if w1 < 0 or w2 < 0 or w1 + w2 > 1:
						continue
					height = w1 * a.z + w2 * b.z + (1 - w1 - w2) * c.z
					best = uppermost.get((gx, gy))
					if best is None or height > best[0] + 0.05:
						uppermost[(gx, gy)] = (height, face[2] / size)
					elif height > best[0] - 0.05:
						#a sheet drawn from both sides shows its top
						uppermost[(gx, gy)] = (best[0], max(best[1], face[2] / size))
	down = sum(1 for _, up in uppermost.values() if up < -0.2)
	if down:
		raise RuntimeError(f"{mesh}: {down} of {len(uppermost)} patches of its top face downward, the game will not draw them")


def placed(world):
	"""every persistent reference in the world blob by editor id: form id, base, position and turn"""
	out = {}

	def walk(start, end):
		pos = start
		while pos < end:
			tag = world[pos:pos + 4]
			size = struct.unpack_from("<I", world, pos + 4)[0]
			if tag == b"GRUP":
				walk(pos + 24, pos + size)
				pos += size
				continue
			if tag == b"REFR" and struct.unpack_from("<I", world, pos + 8)[0] & 0x400:
				subs = subrecords(world[pos + 24:pos + 24 + size])
				if b"EDID" in subs:
					out[subs[b"EDID"].rstrip(b"\0").decode()] = (struct.unpack_from("<I", world, pos + 12)[0],
						struct.unpack("<I", subs[b"NAME"])[0], struct.unpack("<6f", subs[b"DATA"]))
			pos += 24 + size
	walk(0, len(world))
	return out


def main():
	report = json.loads(REPORT.read_text(encoding="utf-8"))
	esp = ESP.read_bytes()
	refs = placed(WORLD.read_bytes())
	if set(report) != {mesh for *_, mesh in PIECES}:
		raise RuntimeError("the build report and the records name different pieces")
	slab_ref = refs.get("TDSkateparkSlabREF")
	if not slab_ref:
		raise RuntimeError("the slab is not placed in the Thunderdome")
	turn = slab_ref[2][5]
	c, s = math.cos(turn), math.sin(turn)
	origin = (slab_ref[2][0] - (report[SLAB]["position"][0] * c + report[SLAB]["position"][1] * s),
		slab_ref[2][1] - (-report[SLAB]["position"][0] * s + report[SLAB]["position"][1] * c))
	slab_lo, slab_hi = report[SLAB]["bounds"]
	top = slab_hi[2]
	if not 1.0 <= top <= 6.0 or slab_ref[2][2] != 0:
		raise RuntimeError(f"the slab's top is {top} over the floor")
	for form_id, edid, _, mesh in PIECES:
		entry = report[mesh]
		check_mesh(mesh, entry)
		subs = subrecords(find_record(esp, b"STAT", form_id))
		lo, hi = entry["bounds"]
		bounds = struct.pack("<6h", *([math.floor(v) for v in lo] + [math.ceil(v) for v in hi]))
		if (subs.get(b"EDID") != edid.encode() + b"\0" or subs.get(b"MODL") != f"drivables\\skatepark\\{mesh}.nif\0".encode()
				or subs.get(b"OBND") != bounds):
			raise RuntimeError(f"{mesh}: esp record is wrong")
		ref = refs.get(f"TD{edid[3:]}REF")
		if not ref or ref[1] != form_id:
			raise RuntimeError(f"{mesh}: not placed once in the Thunderdome on its own record")
		x, y, z, _, _, rz = ref[2]
		px, py, pz = entry["position"]
		want = (origin[0] + px * c + py * s, origin[1] - px * s + py * c, pz)
		if abs(x - want[0]) > 0.5 or abs(y - want[1]) > 0.5 or abs(z - want[2]) > 0.01 or abs(rz - turn) > 1e-4:
			raise RuntimeError(f"{mesh}: placed at {x:.1f} {y:.1f} {z:.1f}, its report says {want}")
		#corners on the ground plan, a reference's local +x runs along (cos rz, -sin rz)
		corners = [(x + lx * c + ly * s, y - lx * s + ly * c) for lx in (lo[0], hi[0]) for ly in (lo[1], hi[1])]
		if any(not FLAT[0] < cx < FLAT[1] or not FLAT[0] < cy < FLAT[1] for cx, cy in corners):
			raise RuntimeError(f"{mesh}: reaches off the level floor")
		if mesh != SLAB:
			if abs(pz - (top - entry["sink"])) > 0.01 or not 0 <= entry["sink"] < 3.0 or lo[2] < -2.0:
				raise RuntimeError(f"{mesh}: does not stand on the slab's top")
			for lx in (lo[0], hi[0]):
				for ly in (lo[1], hi[1]):
					sx, sy = px + lx - report[SLAB]["position"][0], py + ly - report[SLAB]["position"][1]
					if not slab_lo[0] + 80 < sx < slab_hi[0] - 80 or not slab_lo[1] + 80 < sy < slab_hi[1] - 80:
						raise RuntimeError(f"{mesh}: reaches off the slab's flat top")
		for a, b in entry["rails"]:
			run = math.hypot(b[0] - a[0], b[1] - a[1])
			if run < 36 or abs(b[2] - a[2]) > 0.75 * run:
				raise RuntimeError(f"{mesh}: a rail {run:.0f} long rising {b[2] - a[2]:.0f} is not ground along")
			for p in (a, b):
				if any(p[k] < lo[k] - 1 or p[k] > hi[k] + 1 for k in range(3)) or p[2] > RAIL_REACH:
					raise RuntimeError(f"{mesh}: a rail end at {p} is off the piece or out of reach")
		print(f"{edid} passed: {entry['visual_triangles']} render triangles, {entry['collision_triangles']} collision triangles, "
			f"{(hi[0] - lo[0]) / 70:.1f} by {(hi[1] - lo[1]) / 70:.1f} by {(hi[2] - lo[2]) / 70:.1f} m")
	for name, base in RIDES.items():
		ref = refs.get(name)
		if not ref or ref[1] != base:
			raise RuntimeError(f"{name} is not placed on its ride's record")
		dx, dy = ref[2][0] - slab_ref[2][0], ref[2][1] - slab_ref[2][1]
		lx, ly = dx * c - dy * s, dx * s + dy * c
		if (not slab_lo[0] + 90 < lx < slab_hi[0] - 90 or not slab_lo[1] + 90 < ly < slab_hi[1] - 90
				or not top <= ref[2][2] <= top + 3):
			raise RuntimeError(f"{name} does not stand on the slab's flat top")
		for mesh in report:
			if mesh == SLAB:
				continue
			lo, hi = report[mesh]["bounds"]
			px, py = (report[mesh]["position"][k] - report[SLAB]["position"][k] for k in (0, 1))
			if px + lo[0] - 80 < lx < px + hi[0] + 80 and py + lo[1] - 80 < ly < py + hi[1] + 80:
				raise RuntimeError(f"{name} stands inside {mesh}")
	import add_skatepark_grinds
	if GRINDS.read_text(encoding="utf-8") != add_skatepark_grinds.text(report, refs):
		raise RuntimeError("the grind rails file is not the park's rails where they stand, run tools/add_skatepark_grinds.py")
	park = [name for name in refs if name.startswith("TDSkatepark")]
	if len(park) != len(PIECES) + len(RIDES):
		raise RuntimeError(f"{len(park)} skatepark references placed, {len(PIECES)} pieces and {len(RIDES)} rides authored")
	print(f"skatepark passed: {sum(len(report[mesh]['rails']) for *_, mesh in PIECES)} rails, {len(PIECES)} pieces on a {(slab_hi[0] - slab_lo[0]) / 70:.0f} by {(slab_hi[1] - slab_lo[1]) / 70:.0f} m slab "
		f"at {slab_ref[2][0]:.0f}, {slab_ref[2][1]:.0f}")


if __name__ == "__main__":
	main()
