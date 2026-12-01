import json
import sys
from pathlib import Path

import bpy
from mathutils import Vector


ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import build_motor_chariot_rider_kf as rider

WORK = ROOT / "assets/work/companion-seats"
SOURCES = ROOT / "assets/work/motor_chariot-rider/rider_sources"
TARGETS = {
	"pelvis": (-245.0, 34.0, 92.5),
	"grip_l": (-241.0, 61.0, 98.0),
	"grip_r": (-234.0, 21.0, 105.0),
	"foot_l": (-235.0, 46.0, 40.82),
	"foot_r": (-249.0, 24.0, 40.82),
}


def main():
	WORK.mkdir(parents=True, exist_ok=True)
	rider.clear_scene()
	rider.SEQUENCE = "SpecialIdle_DrvChariotPassenger"
	rider.SPINE_LEAN = (("Bip01 Spine", 3.0), ("Bip01 Spine1", 2.0), ("Bip01 Spine2", 1.0))
	armature = rider.import_player(str(SOURCES / "vanilla_skeleton.nif"),
		str(ROOT / "mod/meshes/characters/_male/idleanims/drivables/SpecialIdle_DrvMotorcycleRider.kf"),
		rider.TEMPLATE_ACTION)
	#the motorcycle template points the toes down at its pegs; this rider stands on a deck
	for names in rider.LEG_BONES.values():
		foot = armature.pose.bones[names[2]]
		toe = armature.pose.bones[names[3]]
		direction = toe.head - foot.head
		level = direction.copy()
		level.z = 0.0
		delta = direction.rotation_difference(level)
		rider.set_global_rotation(foot, delta.to_matrix() @ foot.matrix.to_3x3())
		bpy.context.view_layer.update()
	targets = {name: Vector(point) * 0.1 for name, point in TARGETS.items()}
	report, frame = rider.solve_pose(armature, targets)
	rider.make_action(armature)
	rider.select_only(armature)
	bpy.ops.export_scene.kf(filepath=str(WORK / "chariot_passenger.raw.kf"), scale_correction=0.1)
	rider.make_preview(armature, str(SOURCES / "vanilla_vaultsuit.nif"),
		str(ROOT / "mod/meshes/drivables/motor_chariot/motor_chariot.nif"),
		targets, str(WORK), "human-solve")
	depsgraph = bpy.context.evaluated_depsgraph_get()
	meshes = [obj for obj in bpy.context.scene.objects if obj.type == "MESH" and obj.parent == armature]
	report["mesh_min_z"] = min((obj.matrix_world @ vertex.co).z for obj in meshes for vertex in obj.evaluated_get(depsgraph).data.vertices) * 10.0
	(WORK / "human_solve.json").write_text(json.dumps(report, indent=2) + "\n")
	bpy.ops.wm.save_as_mainfile(filepath=str(WORK / "chariot_passenger.blend"))


if __name__ == "__main__":
	try:
		main()
	except Exception:
		import traceback
		traceback.print_exc()
		sys.exit(1)
