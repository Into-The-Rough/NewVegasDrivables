import sys
import time
if not hasattr(time, "clock"):
	time.clock = time.perf_counter
from pyffi.formats.nif import NifFormat

SRC = "mod/meshes/drivables/vertibird/vertibird_onebody.nif"
DST = "mod/meshes/drivables/vertibird/vertibird_wreck.nif"
BSX_ANIMATED = 1
BSX_COMPLEX = 8

data = NifFormat.Data()
with open(SRC, "rb") as f:
	data.read(f)

darkened = 0
hidden = 0
#the intact mesh now has gear sequences; wrecks keep the original frozen pose
for root in data.roots:
	root.controller = None
	for extra in root.extra_data_list:
		if isinstance(extra, NifFormat.BSXFlags):
			extra.integer_data &= ~(BSX_ANIMATED | BSX_COMPLEX)
seen = set()
for root in data.roots:
	for block in root.tree():
		if id(block) in seen:
			continue
		seen.add(id(block))
		if isinstance(block, NifFormat.NiMaterialProperty):
			#charred airframe, near-black diffuse with dead specular
			for c in (block.diffuse_color, block.ambient_color, block.specular_color):
				c.r *= 0.18; c.g *= 0.16; c.b *= 0.15
			block.emissive_color.r = block.emissive_color.g = block.emissive_color.b = 0
			darkened += 1
		if isinstance(block, NifFormat.NiAVObject) and block.name:
			name = block.name.decode() if isinstance(block.name, bytes) else block.name
			if "PropBlur" in name:
				block.flags |= 1	#hidden, a wreck's rotors never blur
				hidden += 1

with open(DST, "wb") as f:
	data.write(f)
print(f"wreck: {darkened} materials charred, {hidden} blur nodes hidden -> {DST}")
