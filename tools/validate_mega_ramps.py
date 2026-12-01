#!/usr/bin/env python3
import json
import math
import struct
from pathlib import Path

from pyffi.formats.nif import NifFormat

ROOT = Path(__file__).resolve().parents[1]
REPORT = ROOT / "assets/work/mega-ramp/build_report.json"
ESP = ROOT / "dist/New Vegas Drivables.esm"
TEXTURES = {
	"textures\\architecture\\wood shack\\boards.dds",
	"textures\\architecture\\wood shack\\boards_n.dds",
	"textures\\architecture\\trainstation\\stationwoodply.dds",
	"textures\\architecture\\trainstation\\stationwoodply_n.dds",
}
RAMPS = ((0x01000C9B, b"DrvMegaRamp", "mega_ramp"), (0x01000C9C, b"DrvMegaRampTwist", "mega_ramp_twist"),
	(0x01000C9D, b"DrvMegaRampLanding", "mega_ramp_landing"), (0x01000C9E, b"DrvMegaTabletop", "mega_tabletop"),
	(0x01011C5C, b"DrvMegaRampRoll", "mega_ramp_roll"), (0x01011C5D, b"DrvMegaLoop", "mega_loop"),
	(0x01011C5E, b"DrvQuarterPipe", "quarter_pipe"), (0x01011C5F, b"DrvQuarterPipeBig", "quarter_pipe_big"),
	(0x01011C60, b"DrvMegaLoopBig", "mega_loop_big"))


def find_record(data, signature, form_id):
	offset = 0
	while offset < len(data):
		tag = data[offset:offset + 4]
		size = struct.unpack_from("<I", data, offset + 4)[0]
		if tag == b"GRUP":
			offset += 24
			continue
		if tag == signature and struct.unpack_from("<I", data, offset + 12)[0] == form_id:
			return data[offset + 24:offset + 24 + size]
		offset += 24 + size
	raise RuntimeError(f"{signature.decode()} {form_id:08X} missing")


def subrecords(body):
	result, offset = {}, 0
	while offset < len(body):
		tag = body[offset:offset + 4]
		size = struct.unpack_from("<H", body, offset + 4)[0]
		result[tag] = body[offset + 6:offset + 6 + size]
		offset += 6 + size
	return result


def check_collision(mopp, centre, skirt):
	data = mopp.shape.data
	vertices = [(v.x, v.y, v.z) for v in data.vertices]
	inward = 0
	for tri in data.triangles:
		a, b, c = (vertices[i] for i in (tri.triangle.v_1, tri.triangle.v_2, tri.triangle.v_3))
		u = [b[i] - a[i] for i in range(3)]
		v = [c[i] - a[i] for i in range(3)]
		n = (u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0])
		mid = [(a[i] + b[i] + c[i]) / 3 for i in range(3)]
		#walls and caps hang straight down to the skirt, anything not vertical is deck or underside
		if abs(n[2]) > 0.05 * math.sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]):
			out = (0, 0, -1) if max(abs(p[2] - skirt) for p in (a, b, c)) < 0.05 else (0, 0, 1)
		elif abs(n[0]) > abs(n[1]):
			out = (mid[0] - centre[0], 0, 0)
		else:
			out = (0, mid[1] - centre[1], 0)
		if sum(n[i] * out[i] for i in range(3)) < 0:
			inward += 1
	return len(data.triangles), inward


def check_closed(mopp):
	#a closed shell with every edge shared once each way and positive volume faces outward
	data = mopp.shape.data
	vertices = [(round(v.x, 3), round(v.y, 3), round(v.z, 3)) for v in data.vertices]
	edges, volume = {}, 0.0
	for tri in data.triangles:
		ids = [vertices[i] for i in (tri.triangle.v_1, tri.triangle.v_2, tri.triangle.v_3)]
		for k in range(3):
			edge = (ids[k], ids[(k + 1) % 3])
			edges[edge] = edges.get(edge, 0) + 1
		a, b, c = ids
		volume += (a[0] * (b[1] * c[2] - b[2] * c[1]) - a[1] * (b[0] * c[2] - b[2] * c[0])
			+ a[2] * (b[0] * c[1] - b[1] * c[0])) / 6
	open_edges = sum(1 for (a, b), n in edges.items() if n != 1 or edges.get((b, a)) != 1)
	return len(data.triangles), open_edges, volume


def main():
	report = json.loads(REPORT.read_text(encoding="utf-8"))
	esp = ESP.read_bytes()
	for form_id, edid, mesh in RAMPS:
		entry = report[mesh]
		nif = NifFormat.Data()
		with (ROOT / f"mod/meshes/drivables/{mesh}.nif").open("rb") as stream:
			nif.read(stream)
		blocks = list(nif.get_global_iterator())
		shapes = [b for b in blocks if isinstance(b, NifFormat.NiTriShape)]
		bodies = [b for b in blocks if isinstance(b, NifFormat.bhkRigidBody)]
		flags = [b for b in blocks if isinstance(b, NifFormat.BSXFlags)]
		if len(shapes) != 2 or sum(s.data.num_triangles for s in shapes) != entry["visual_triangles"]:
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
		if materials != {9}:
			raise RuntimeError(f"{mesh}: collision material {sorted(materials)} is not wood (9)")
		if body.shape.mopp_data_size == 0:
			raise RuntimeError(f"{mesh}: empty MOPP code")
		lo, hi = entry["bounds"]
		scale = 1.0 / 7.0
		if "radius" in entry:
			count, open_edges, volume = check_closed(body.shape)
			if open_edges or volume <= 0:
				raise RuntimeError(f"{mesh}: collision shell has {open_edges} open edges, volume {volume:.1f}")
		else:
			centre = [0.0, (lo[1] + hi[1]) * 0.5 * scale, (lo[2] + hi[2]) * 0.5 * scale]
			count, inward = check_collision(body.shape, centre, lo[2] * scale)
			if inward:
				raise RuntimeError(f"{mesh}: {inward} of {count} collision triangles face inward")
		textures = set()
		for block in blocks:
			if isinstance(block, NifFormat.BSShaderTextureSet):
				textures.update(t.decode().lower() for t in block.textures if t)
		if textures != TEXTURES:
			raise RuntimeError(f"{mesh}: unexpected textures {sorted(textures)}")
		subs = subrecords(find_record(esp, b"STAT", form_id))
		if subs.get(b"EDID") != edid + b"\0" or subs.get(b"MODL") != f"drivables\\{mesh}.nif\0".encode():
			raise RuntimeError(f"{mesh}: esp record is wrong")
		print(f"{edid.decode()} passed: {entry['visual_triangles']} render triangles, {count} collision "
			f"triangles all outward, top {entry['bounds'][1][2] / 70:.1f} m, length {(entry['bounds'][1][1] - entry['bounds'][0][1]) / 70:.1f} m")


if __name__ == "__main__":
	main()
