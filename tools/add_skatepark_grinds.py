#!/usr/bin/env python3
"""Write the Thunderdome skatepark's grind rails: each piece's rail tops from its build report, carried to where the
piece stands in the embedded world.

usage: python3 tools/add_skatepark_grinds.py
run after tools/embed_world.py has placed the park. writes mod/config/drivables/grinds/thunderdome.txt and the deployed copy.
"""
import json
import math
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from add_skatepark import PIECES
from make_esp import DEFAULT_DEPLOY, write_atomic

ROOT = Path(__file__).resolve().parents[1]
REPORT = ROOT / "assets/work/skatepark/build_report.json"
WORLD = ROOT / "dist/world_blobs/thunderdome_WRLD.bin"
OUTPUT = ROOT / "mod/config/drivables/grinds/thunderdome.txt"
#the Thunderdome worldspace in the built plugin
WORLD_LINE = "world New Vegas Drivables.esm 030801"


def rails(report, refs):
	"""(name, start, end) in world units for every rail of every placed piece"""
	out = []
	for _, edid, _, mesh in PIECES:
		ref = refs.get(f"TD{edid[3:]}REF")
		if not ref:
			raise RuntimeError(f"{mesh} is not placed in the Thunderdome")
		x, y, z, _, _, rz = ref[2]
		c, s = math.cos(rz), math.sin(rz)
		#a reference's local +x runs along (cos rz, -sin rz)
		place = lambda p: (x + p[0] * c + p[1] * s, y - p[0] * s + p[1] * c, z + p[2])
		for index, (a, b) in enumerate(report[mesh]["rails"]):
			out.append((f"{mesh[len('skatepark_'):]}_{index + 1}", place(a), place(b)))
	return out


def text(report, refs):
	lines = ["DRV_GRIND 1", WORLD_LINE]
	for name, a, b in rails(report, refs):
		lines.append(f"rail {name} {a[0]:.1f} {a[1]:.1f} {a[2]:.1f} {b[0]:.1f} {b[1]:.1f} {b[2]:.1f}")
	return "\n".join(lines) + "\n"


def main():
	from validate_skatepark import placed
	report = json.loads(REPORT.read_text(encoding="utf-8"))
	content = text(report, placed(WORLD.read_bytes())).encode()
	OUTPUT.parent.mkdir(parents=True, exist_ok=True)
	write_atomic(OUTPUT, content)
	deployed = DEFAULT_DEPLOY.parent / "config/drivables/grinds/thunderdome.txt"
	if DEFAULT_DEPLOY.parent.is_dir():
		deployed.parent.mkdir(parents=True, exist_ok=True)
		write_atomic(deployed, content)
	print(f"{content.count(b'rail ')} rails written to {OUTPUT.relative_to(ROOT)}")


if __name__ == "__main__":
	main()
