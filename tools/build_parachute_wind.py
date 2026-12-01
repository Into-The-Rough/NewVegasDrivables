import io
import json
import math
import shutil
import subprocess
from pathlib import Path

from bsa_archive import BSAReader
from build_small_plane_effects import BSA, N, node, read, system


ROOT = Path(__file__).resolve().parents[1]
MESH = ROOT / "mod/meshes/drivables/parachute/parachute.nif"
DEPLOY = Path("/mnt/d/Modding/VNV/mods/New Vegas Drivables/meshes/drivables/parachute/parachute.nif")
REPORT = ROOT / "assets/work/parachute-animation-pack/retargeted/Parachute_Wind/report.json"
BRANCHES = (b"ChuteWindL", b"ChuteWindR")
MAX_BIRTH_RATE = 5.0
CAPACITY = 24
HISTORY_POINTS = 24


def game_running():
	try:
		out = subprocess.run(["tasklist.exe", "/FI", "IMAGENAME eq FalloutNV.exe"],
			capture_output=True, text=True, timeout=15).stdout
		return "FalloutNV.exe" in out
	except Exception:
		return False


def remove(root):
	for child in list(root.children):
		if child and child.name in BRANCHES:
			root.remove_child(child)


def install(data):
	root = data.roots[0]
	remove(root)
	donor = BSAReader(BSA).extract(r"meshes\effects\ambient\fxwaterspray01.nif")
	if not donor:
		raise RuntimeError("vanilla water-strip donor is missing")
	for side, sign in (("L", -1), ("R", 1)):
		tip = node("ChuteWind" + side)
		tip.translation.x = sign * 82
		tip.translation.y = -2
		tip.translation.z = 122
		obj = system(donor, b"Strips", "ChuteVapour" + side, tip, False)
		obj.data.bs_max_vertices = CAPACITY
		obj.data.unknown_short_5 = HISTORY_POINTS
		emitter, = [modifier for modifier in obj.modifiers
			if isinstance(modifier, N.NiPSysEmitter)]
		emitter.speed = 80
		emitter.speed_variation = 30
		emitter.declination = math.pi / 2
		emitter.declination_variation = .03
		emitter.planar_angle = -math.pi / 2
		emitter.planar_angle_variation = .06
		emitter.initial_radius = 5
		emitter.radius_variation = 1
		emitter.life_span = 1.3
		emitter.life_span_variation = .2
		for modifier in obj.modifiers:
			if isinstance(modifier, N.BSPSysStripUpdateModifier):
				modifier.update_delta_time = .08
			elif isinstance(modifier, N.NiPSysGrowFadeModifier):
				modifier.grow_time = .08
				modifier.fade_time = .5
				modifier.base_scale = .65
			elif isinstance(modifier, N.BSPSysSimpleColorModifier):
				modifier.fade_in_percent = .08
				modifier.fade_out_percent = .45
				for index, color in enumerate(modifier.colors):
					color.r, color.g, color.b = .86, .93, 1
					color.a = .4 if index < 2 else 0
		root.add_child(tip)


def validate(data):
	root = data.roots[0]
	children = {child.name: child for child in root.children if child}
	systems = []
	for side, sign in (("L", -1), ("R", 1)):
		tip = children[("ChuteWind" + side).encode()]
		if list(tip.translation.as_list()) != [sign * 82, -2, 122]:
			raise RuntimeError(f"bad {side} canopy-tip position")
		obj, = [child for child in tip.children
			if child.name == ("ChuteVapour" + side).encode()]
		if not isinstance(obj, N.BSStripParticleSystem) or not obj.world_space:
			raise RuntimeError(f"bad {side} strip system")
		if obj.data.bs_max_vertices != CAPACITY \
				or obj.data.unknown_short_5 != HISTORY_POINTS or obj.data.num_active:
			raise RuntimeError(f"bad {side} strip storage")
		birth = obj.controller
		if not isinstance(birth, N.NiPSysEmitterCtlr) or birth.target is not obj \
				or birth.interpolator.data is not None or birth.interpolator.float_value:
			raise RuntimeError(f"bad {side} birth controller")
		if not isinstance(birth.next_controller, N.NiPSysUpdateCtlr) \
				or birth.next_controller.target is not obj:
			raise RuntimeError(f"bad {side} update controller")
		emitter, = [modifier for modifier in obj.modifiers
			if isinstance(modifier, N.NiPSysEmitter)]
		if emitter.emitter_object is not tip or birth.modifier_name != emitter.name:
			raise RuntimeError(f"bad {side} emitter ownership")
		if math.ceil(MAX_BIRTH_RATE * (emitter.life_span + emitter.life_span_variation
				+ HISTORY_POINTS / 30.0)) > CAPACITY:
			raise RuntimeError(f"{side} strip capacity is too small")
		if any(not modifier.active or modifier.target is not obj
				for modifier in obj.modifiers):
			raise RuntimeError(f"bad {side} modifier target")
		systems.append(obj)
	if len({id(item) for obj in systems for item in
			(obj.data, obj.controller, obj.controller.interpolator,
			obj.controller.visibility_interpolator, obj.controller.next_controller)}) != 10:
		raise RuntimeError("canopy strips share mutable particle state")
	if len([block for block in root.tree()
			if isinstance(block, N.NiParticleSystem)]) != 2:
		raise RuntimeError("unexpected parachute particle system")


def main():
	data = read(MESH.read_bytes())
	install(data)
	validate(data)
	buffer = io.BytesIO()
	data.write(buffer)
	MESH.write_bytes(buffer.getvalue())
	deployed = not game_running()
	if deployed:
		DEPLOY.parent.mkdir(parents=True, exist_ok=True)
		shutil.copy2(MESH, DEPLOY)
	report = {
		"systems": 2,
		"anchors": [[-82, -2, 122], [82, -2, 122]],
		"maximum_birth_rate_each": MAX_BIRTH_RATE,
		"capacity_each": CAPACITY,
		"history_points": HISTORY_POINTS,
		"donor": r"effects\ambient\fxwaterspray01.nif",
		"deployed": deployed,
	}
	REPORT.parent.mkdir(parents=True, exist_ok=True)
	REPORT.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
	print(json.dumps(report, indent=2))


if __name__ == "__main__":
	main()
