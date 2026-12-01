#!/usr/bin/env python3
"""Check every vehicle's BSBound against its own body mesh.

BSBound is what a parked vehicle's actor collision is built from, and it is
authored in actor space (y forward) while the models are built x forward. An
export that misses the swap leaves the box rotated 90 degrees, which reads as
a car you can walk through from the front and back. That is not visible in
Blender or in game until you walk into it, so it is checked here instead.

Run with no arguments to check the whole fleet.
"""

import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
MESHES = ROOT / "mod" / "meshes" / "drivables"
TOLERANCE = 6.0		# game units, covers export rounding


def blocks(path):
	d = path.read_bytes()
	i = d.index(b"\n") + 1
	i += 4 + 1 + 4
	nblocks = struct.unpack_from("<I", d, i)[0]
	i += 4 + 4
	for _ in range(3):
		i += 1 + d[i]
	ntypes = struct.unpack_from("<H", d, i)[0]
	i += 2
	types = []
	for _ in range(ntypes):
		n = struct.unpack_from("<I", d, i)[0]
		i += 4
		types.append(d[i:i + n].decode("latin1"))
		i += n
	idx = struct.unpack_from("<%dH" % nblocks, d, i)
	i += 2 * nblocks
	sizes = struct.unpack_from("<%dI" % nblocks, d, i)
	i += 4 * nblocks
	nstr = struct.unpack_from("<I", d, i)[0]
	i += 8
	for _ in range(nstr):
		n = struct.unpack_from("<I", d, i)[0]
		i += 4 + n
	ngroups = struct.unpack_from("<I", d, i)[0]
	i += 4 + 4 * ngroups
	out, off = [], i
	for b in range(nblocks):
		out.append((types[idx[b]], off, sizes[b]))
		off += sizes[b]
	return d, out


def bsbound(path):
	d, bl = blocks(path)
	for kind, off, _ in bl:
		if kind == "BSBound":
			return struct.unpack_from("<3f", d, off + 4), struct.unpack_from("<3f", d, off + 16)
	return None, None


def mesh_extent(path):
	"""AABB of the visual geometry, in the model's own x-forward frame."""
	d, bl = blocks(path)
	lo = [1e9] * 3
	hi = [-1e9] * 3
	for kind, off, size in bl:
		if not kind.endswith("Data") or "Tri" not in kind:
			continue
		q = off + 4
		nverts = struct.unpack_from("<H", d, q)[0]
		q += 2 + 2
		if not d[q]:
			continue
		q += 1
		if nverts == 0 or q + nverts * 12 > off + size:
			continue
		vals = struct.unpack_from("<%df" % (nverts * 3), d, q)
		axes = (vals[0::3], vals[1::3], vals[2::3])
		if max(max(map(abs, a)) for a in axes) > 1e5:
			continue
		for k, a in enumerate(axes):
			lo[k] = min(lo[k], min(a))
			hi[k] = max(hi[k], max(a))
	return lo, hi


def body_mesh(folder):
	for nif in sorted(folder.glob("*.nif")):
		if nif.name == "skeleton.nif" or "hulk" in nif.name or "physproxy" in nif.name:
			continue
		return nif
	return None


def main():
	if not MESHES.is_dir():
		print("no mesh tree at %s" % MESHES)
		return 1
	#named vehicles check only those folders, a build chain gates on its own vehicle
	wanted = set(sys.argv[1:])
	failures = []
	print("%-16s %-26s %-26s %s" % ("vehicle", "mesh halfL x halfW", "BSBound halfL x halfW", "result"))
	for folder in sorted(p for p in MESHES.iterdir() if p.is_dir() and (not wanted or p.name in wanted)):
		skeleton = folder / "skeleton.nif"
		body = body_mesh(folder)
		if not skeleton.exists() or not body:
			continue
		centre, ext = bsbound(skeleton)
		if centre is None:
			failures.append("%s has no BSBound" % folder.name)
			print("%-16s %-26s %-26s %s" % (folder.name, "-", "-", "NO BSBOUND"))
			continue
		lo, hi = mesh_extent(body)
		#model is x forward, BSBound is actor space so its y is the length
		half_len = (hi[0] - lo[0]) / 2.0
		half_wid = (hi[1] - lo[1]) / 2.0
		note = "ok"
		if abs(ext[1] - half_len) > TOLERANCE or abs(ext[0] - half_wid) > TOLERANCE:
			if abs(ext[0] - half_len) <= TOLERANCE and abs(ext[1] - half_wid) <= TOLERANCE:
				note = "TRANSPOSED, x and y are swapped"
			else:
				note = "MISMATCH"
			failures.append("%s: %s" % (folder.name, note))
		print("%-16s %10.1f x %-13.1f %10.1f x %-13.1f %s" % (
			folder.name, half_len, half_wid, ext[1], ext[0], note))
	print()
	if failures:
		for f in failures:
			print("FAIL %s" % f)
		return 1
	print("all vehicle bounds agree with their meshes" if not wanted else "bounds agree for " + ", ".join(sorted(wanted)))
	return 0


if __name__ == "__main__":
	sys.exit(main())
