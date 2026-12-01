"""charred copy of alien_craft_onebody.nif for the destroyed craft, lying on its belly.

usage: python3 tools/build_alien_craft_wreck.py
the gear sequences go (a wreck keeps one frozen pose), the legs, jet plumes, beam and lights are hidden.
"""
import time
from pathlib import Path

if not hasattr(time, "clock"):
	time.clock = time.perf_counter
from pyffi.formats.nif import NifFormat

ROOT = Path(__file__).resolve().parents[1]
SRC = ROOT / "mod/meshes/drivables/alien_craft/alien_craft_onebody.nif"
DST = ROOT / "mod/meshes/drivables/alien_craft/alien_craft_wreck.nif"
HIDDEN = ("LegFMount", "LegLMount", "LegRMount", "##JetVentL", "##JetVentR", "##TractorBeam", "##RimLights",
	"##RimLightsWarp", "##BellyGlow")


def main():
	data = NifFormat.Data()
	with open(SRC, "rb") as stream:
		data.read(stream)
	for root in data.roots:
		root.controller = None
		for extra in root.extra_data_list:
			if isinstance(extra, NifFormat.BSXFlags):
				extra.integer_data &= ~(1 | 8)
	charred = hidden = 0
	seen = set()
	for root in data.roots:
		for block in root.tree():
			if id(block) in seen:
				continue
			seen.add(id(block))
			if isinstance(block, NifFormat.NiMaterialProperty):
				for c in (block.diffuse_color, block.ambient_color, block.specular_color):
					c.r *= 0.18; c.g *= 0.16; c.b *= 0.15
				block.emissive_color.r = block.emissive_color.g = block.emissive_color.b = 0
				charred += 1
			label = getattr(block, "name", b"")
			if isinstance(block, NifFormat.NiAVObject) and label and label.decode() in HIDDEN:
				block.flags |= 1
				hidden += 1
	if hidden != len(HIDDEN):
		raise SystemExit(f"expected {len(HIDDEN)} hidden nodes, found {hidden}")
	with open(DST, "wb") as stream:
		data.write(stream)
	print(f"wreck: {charred} materials charred, {hidden} nodes hidden -> {DST}")


if __name__ == "__main__":
	main()
