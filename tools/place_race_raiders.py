#!/usr/bin/env python3
#the roadside raiders of the race courses: a speed the engine lets start a fight, an aggression that
#spares their own, and posts at the roadside in front of the crowd. patches the course blobs and
#route files in place and rebuilds the plugin
#  python3 tools/place_race_raiders.py [--check]
import argparse
import hashlib
import json
import math
import struct
import sys
import zlib
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
sys.path.insert(0, str(ROOT.parent / "esp-mcp-server"))
from make_esp import build_esp, update_metadata, write_atomic, deploy, DEFAULT_MANIFEST, DEFAULT_DIST

COURSES = ("nuka_cola_speedway", "mojave_oval")
VANILLA = Path("/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data/FalloutNV.esm")
#Actor::StartCombat 0x89FCF0 refuses an actor whose speed is zero unless its target is in reach
SPEED = 1
#3 is frenzied and turns a post on its own partner
AGGRESSION = 2
#how far from the centre line a raider stands, nearest first, and how far along a spot may slide
LATERALS = (1130.0, 1290.0, 1450.0)
SLIDES = (0.0, 300.0, -300.0, 600.0, -600.0, 900.0, -900.0, 1200.0, -1200.0)
COVER = 160.0
RAIDER_CLEAR, COVER_CLEAR, PAIR_CLEAR = 60.0, 160.0, 350.0
#nothing taller than this stands between a post and the road
LANE_HEIGHT, LANE_CLEAR, LANE_STEP = 50.0, 60.0, 60.0
#a road piece is a sheet this thin at most, its bounds reach well past the tarmac on a corner
FLAT = 10.0
MAX_RISE = 150.0
COMPRESSED = 0x40000


def u32(data, offset):
	return struct.unpack_from("<I", data, offset)[0]


def walk(data, start=0, end=None, cell=0):
	pos, end = start, len(data) if end is None else end
	while pos < end:
		signature, size = bytes(data[pos:pos + 4]), u32(data, pos + 4)
		if signature == b"GRUP":
			inner = u32(data, pos + 8) if u32(data, pos + 12) in (6, 8, 9, 10) else cell
			yield from walk(data, pos + 24, pos + size, inner)
			pos += size
		else:
			yield signature, u32(data, pos + 12), u32(data, pos + 8), pos, size, cell
			pos += 24 + size
	if pos != end:
		raise ValueError("blob group sizes do not add up")


def fields(data, pos, size, flags):
	"""(name, value, offset of the value in the blob or None when the record is compressed)"""
	body, base = bytes(data[pos + 24:pos + 24 + size]), pos + 24
	if flags & COMPRESSED:
		body, base = zlib.decompress(body[4:]), None
	offset, large = 0, None
	while offset < len(body):
		name, length = body[offset:offset + 4], struct.unpack_from("<H", body, offset + 4)[0]
		if name == b"XXXX":
			large = u32(body, offset + 6)
		else:
			if large is not None:
				length, large = large, None
			yield name, body[offset + 6:offset + 6 + length], None if base is None else base + offset + 6
		offset += 6 + length


def heights(vhgt):
	steps = np.frombuffer(vhgt, np.int8, 1089, 4).reshape(33, 33).astype(float)
	first = struct.unpack_from("<f", vhgt)[0] + np.cumsum(steps[:, 0])
	along = np.concatenate([np.zeros((33, 1)), np.cumsum(steps[:, 1:], axis=1)], axis=1)
	return (first[:, None] + along) * 8


class Course:
	def __init__(self, name, vanilla):
		self.name = name
		self.route_path = ROOT / f"mod/config/drivables/races/{name}.txt"
		self.rows = self.route_path.read_text().splitlines()
		track = next(r for r in self.rows if r.startswith("track ")).split()
		self.length, self.half = float(track[2]), float(track[3])
		self.points = np.array([[float(v) for v in r.split()[1:]] for r in self.rows if r.startswith("point ")])
		self.step = self.length / len(self.points)
		self.posted = {0x01000000 | int(r.split()[1], 16) for r in self.rows
			if r.startswith("course_ref ") and r.split()[3] == "1"}
		self.paths = {kind: ROOT / f"dist/world_blobs/{name}_{kind}.bin" for kind in ("WRLD", "NPC", "STAT")}
		self.blobs = {kind: bytearray(path.read_bytes()) for kind, path in self.paths.items()}
		self.bounds = {}
		for signature, form, flags, pos, size, _ in walk(self.blobs["STAT"]):
			values = {n: v for n, v, _ in fields(self.blobs["STAT"], pos, size, flags)}
			if b"OBND" in values:
				self.bounds[form] = struct.unpack("<6h", values[b"OBND"])
		cells, land, self.placed = {}, {}, {}
		wrld = self.blobs["WRLD"]
		for signature, form, flags, pos, size, cell in walk(wrld):
			if signature == b"CELL":
				values = {n: v for n, v, _ in fields(wrld, pos, size, flags)}
				if b"XCLC" in values:
					cells[form] = struct.unpack_from("<2i", values[b"XCLC"])
			elif signature == b"LAND":
				land[cell] = heights(next(v for n, v, _ in fields(wrld, pos, size, flags) if n == b"VHGT"))
			elif signature in (b"REFR", b"ACHR", b"ACRE"):
				values = {n: (v, at) for n, v, at in fields(wrld, pos, size, flags)}
				if b"DATA" not in values or len(values[b"DATA"][0]) != 24:
					continue
				self.placed[form] = dict(actor=signature == b"ACHR", base=u32(values[b"NAME"][0], 0),
					data=struct.unpack("<6f", values[b"DATA"][0]), at=values[b"DATA"][1],
					scale=struct.unpack("<f", values[b"XSCL"][0])[0] if b"XSCL" in values else 1.0,
					edid=values[b"EDID"][0].rstrip(b"\0").decode() if b"EDID" in values else "")
		self.land = {cells[cell]: grid for cell, grid in land.items() if cell in cells}
		for item in self.placed.values():
			base = item["base"]
			if base not in self.bounds and base < 0x01000000 and base in vanilla.records:
				values = {s.type: s.data for s in vanilla.read_record(base)[1]}
				self.bounds[base] = struct.unpack("<6h", values["OBND"]) if "OBND" in values else None

	def ground(self, x, y):
		cx, cy = math.floor(x / 4096), math.floor(y / 4096)
		fx, fy = x / 128 - cx * 32, y / 128 - cy * 32
		ix, iy = int(fx), int(fy)
		tx, ty = fx - ix, fy - iy
		h = self.land[cx, cy]
		return float(h[iy, ix] * (1 - tx) * (1 - ty) + h[iy, ix + 1] * tx * (1 - ty)
			+ h[iy + 1, ix] * (1 - tx) * ty + h[iy + 1, ix + 1] * tx * ty)

	def locate(self, p):
		"""(index along the route, signed distance right of it)"""
		a = self.points[:, :2]
		d = np.roll(a, -1, axis=0) - a
		t = np.clip(np.einsum("ij,ij->i", p - a, d) / np.einsum("ij,ij->i", d, d), 0, 1)
		off = p - (a + d * t[:, None])
		i = int(np.argmin(np.einsum("ij,ij->i", off, off)))
		forward = d[i] / np.linalg.norm(d[i])
		return i + float(t[i]), float(off[i] @ np.array([forward[1], -forward[0]]))

	def at(self, index, lateral):
		count = len(self.points)
		i = int(math.floor(index)) % count
		a, b = self.points[i], self.points[(i + 1) % count]
		forward = (b - a)[:2] / np.linalg.norm((b - a)[:2])
		right = np.array([forward[1], -forward[0]])
		centre = a + (b - a) * (index - math.floor(index))
		return centre[:2] + right * lateral, right, float(centre[2])

	def gap(self, p, item):
		"""how far a point lies outside a placed reference's footprint"""
		x, y, z, rx, ry, rz = item["data"]
		bound = self.bounds.get(item["base"])
		dx, dy = p[0] - x, p[1] - y
		if not bound:
			return math.hypot(dx, dy)
		lo, hi = np.array(bound[:2]) * item["scale"], np.array(bound[3:5]) * item["scale"]
		if abs(rx) > 0.05 or abs(ry) > 0.05:
			return math.hypot(dx, dy) - float(max(np.linalg.norm(lo), np.linalg.norm(hi)))
		lx, ly = dx * math.cos(rz) - dy * math.sin(rz), dx * math.sin(rz) + dy * math.cos(rz)
		return math.hypot(max(lo[0] - lx, 0, lx - hi[0]), max(lo[1] - ly, 0, ly - hi[1]))

	def flat(self, item):
		bound = self.bounds.get(item["base"])
		return bool(bound) and (bound[5] - bound[2]) * item["scale"] < FLAT

	def top(self, item):
		bound = self.bounds.get(item["base"])
		x, y, z = item["data"][:3]
		return (z + bound[5] * item["scale"] if bound else z) - self.ground(x, y)

	@staticmethod
	def keep(old, new):
		"""the stored floats, and the old ones where the spot has not moved"""
		new = struct.unpack("<6f", struct.pack("<6f", *new))
		same = all(abs(a - b) < 0.05 for a, b in zip(old[:3], new[:3])) and abs(math.remainder(old[5] - new[5], math.tau)) < 1e-3
		return tuple(old) if same else new

	def place(self):
		raiders = sorted(f for f in self.posted if self.placed[f]["actor"])
		covers = [f for f in self.posted if not self.placed[f]["actor"]]
		others = [item for form, item in self.placed.items() if form not in self.posted and not self.flat(item)]
		xy = np.array([item["data"][:2] for item in others])
		moves, taken = {}, []
		for form in raiders:
			old = self.placed[form]
			was = np.array(old["data"][:2])
			cover = min(covers, key=lambda f: math.dist(self.placed[f]["data"][:2], was))
			assert math.dist(self.placed[cover]["data"][:2], was) < COVER + 5 and cover not in {m[0] for m in moves.values()}
			lift = old["data"][2] - self.ground(*was)
			cover_lift = self.placed[cover]["data"][2] - self.ground(*self.placed[cover]["data"][:2])
			index, side = self.locate(was)
			found = None
			for lateral in LATERALS:
				for slide in SLIDES:
					p, right, road = self.at(index + slide / self.step, math.copysign(lateral, side))
					inward = -right if side > 0 else right
					shield = p + inward * COVER
					if float(np.min(np.linalg.norm(self.points[:, :2] - p, axis=1))) < lateral - 30:
						continue
					if abs(self.ground(*p) - road) > MAX_RISE or abs(self.ground(*shield) - road) > MAX_RISE:
						continue
					if any(math.dist(p, q) < PAIR_CLEAR for q in taken):
						continue
					near = [others[j] for j in np.nonzero(np.linalg.norm(xy - p, axis=1) < 6000)[0]]
					if any(self.gap(p, item) < RAIDER_CLEAR or self.gap(shield, item) < COVER_CLEAR for item in near):
						continue
					lane = [shield + inward * s for s in np.arange(0, lateral - COVER - self.half, LANE_STEP)]
					if any(self.top(item) > LANE_HEIGHT and any(self.gap(q, item) < LANE_CLEAR for q in lane) for item in near):
						continue
					found = p, shield, inward, lateral, slide
					break
				if found:
					break
			assert found, ("no clear roadside post", self.name, old["edid"])
			p, shield, inward, lateral, slide = found
			taken.append(p)
			yaw = math.atan2(inward[0], inward[1])
			raider = self.keep(old["data"], (p[0], p[1], self.ground(*p) + lift, 0.0, 0.0, yaw))
			shield = self.keep(self.placed[cover]["data"],
				(shield[0], shield[1], self.ground(*shield) + cover_lift, 0.0, 0.0, yaw + math.pi / 2))
			moves[form] = (cover, raider, shield, lateral, slide)
		assert len(moves) == len(covers) == len(raiders)
		return moves

	def apply(self, moves):
		"""patches the blobs and the route rows, true when anything changed"""
		before = {kind: bytes(blob) for kind, blob in self.blobs.items()}
		wrld, npc = self.blobs["WRLD"], self.blobs["NPC"]
		for form, (cover, raider_data, cover_data, _, _) in moves.items():
			for target, data in ((form, raider_data), (cover, cover_data)):
				at = self.placed[target]["at"]
				assert at is not None, "a compressed reference cannot be moved in place"
				struct.pack_into("<6f", wrld, at, *data)
		bases = {self.placed[form]["base"] for form in moves}
		armed = 0
		for signature, form, flags, pos, size, _ in walk(npc):
			if form not in bases:
				continue
			values = {n: (v, at) for n, v, at in fields(npc, pos, size, flags)}
			speed_at, mood_at = values[b"ACBS"][1] + 14, values[b"AIDT"][1]
			assert struct.unpack_from("<H", npc, speed_at)[0] in (0, SPEED) and npc[mood_at] in (3, AGGRESSION)
			struct.pack_into("<H", npc, speed_at, SPEED)
			npc[mood_at] = AGGRESSION
			armed += 1
		assert armed == len(bases) == 2
		rows = [r for r in self.rows if not r.startswith("post ")]
		for form in sorted(moves):
			_, raider, shield, lateral, _ = moves[form]
			reach = (lateral - self.half) / COVER
			edge = [raider[i] + (shield[i] - raider[i]) * reach for i in range(2)]
			rows.append(f"post {raider[0]:.2f} {raider[1]:.2f} {edge[0]:.2f} {edge[1]:.2f}")
		changed = rows != self.rows or any(before[kind] != bytes(self.blobs[kind]) for kind in before)
		self.rows = rows
		return changed

	def write(self):
		for kind in ("WRLD", "NPC"):
			write_atomic(self.paths[kind], bytes(self.blobs[kind]))
		self.route_path.write_text("\n".join(self.rows) + "\n")
		report_path = ROOT / f"dist/world_blobs/{self.name}.json"
		report = json.loads(report_path.read_text())
		digests = {}
		for kind, key in (("WRLD", "WRLD"), ("NPC", "NPC_")):
			digest = hashlib.sha256(self.blobs[kind]).hexdigest()
			report["blobs"][key]["sha256"] = digest
			digests[self.paths[kind].relative_to(ROOT).as_posix()] = digest
		report_path.write_text(json.dumps(report, indent=1) + "\n")
		return digests


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--check", action="store_true")
	args = parser.parse_args()
	from espfmt.parser import PluginFile
	vanilla = PluginFile(str(VANILLA))
	digests, stale = {}, []
	for name in COURSES:
		course = Course(name, vanilla)
		moves = course.place()
		changed = course.apply(moves)
		spread = sorted({(lateral, slide) for _, _, _, lateral, slide in moves.values()})
		print(f"{name}: {len(moves)} raiders posted, lateral and slide {spread}, {'changed' if changed else 'already in place'}")
		if args.check:
			if changed:
				stale.append(name)
			continue
		if changed:
			digests.update(course.write())
	if args.check:
		if stale:
			raise SystemExit(f"raider posts are stale: {stale}")
		return
	if not digests:
		return
	manifest = json.loads(DEFAULT_MANIFEST.read_text(encoding="utf-8"))
	for group in manifest["groups"]:
		for entry in group.get("blobs", []):
			if entry["path"] in digests:
				entry["sha256"] = digests[entry["path"]]
	update_metadata(manifest)
	output = build_esp(manifest)
	write_atomic(DEFAULT_DIST, output)
	DEFAULT_MANIFEST.write_text(json.dumps(manifest, indent="\t") + "\n", encoding="utf-8")
	print(f"wrote {DEFAULT_DIST} ({len(output)} bytes), deployed {deploy(output)}")


if __name__ == "__main__":
	main()
