"""Verify wingsuit aerodynamics, assets (skinned pack, clutter pack, wings NIF, 5 JumpLoop KFs, 3 DDS), ESM record and engine wiring."""
import json
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def check_contains(rel, needles):
	text = (ROOT / rel).read_text(encoding="utf-8")
	for needle in needles:
		assert needle in text, f"{rel} missing expected hook: {needle}"


def main():
	with tempfile.TemporaryDirectory() as tmp:
		exe = Path(tmp) / "wingsuit_harness"
		subprocess.run(
			["g++", "-std=c++17", "-Wall", "-Wextra", "-I", str(ROOT), str(ROOT / "tests/WingsuitDynamicsHarness.cpp"), "-o", str(exe)],
			check=True,
		)
		subprocess.run([str(exe)], check=True)

	#verify C++ runtime wiring
	check_contains("drivables/WingsuitRuntime.h", [
		"kWingsuitBaseLow = 0x000E77", "CaptureInput", "UpdateHUD", "Equipped",
		"FirstPersonView", "FirstPersonCamera", "PrepareFirstPersonBody", "ApplyFirstPersonVisibility", "EndFirstPersonView",
	])
	check_contains("drivables/WingsuitRuntime.cpp", [
		"kSlot_Backpack", "kRiderPivotName", "SuppressMappedControl(input, eCtrlID_Activate)", "ThermalField::Evaluate",
		"eCtrlID_TogglePOV", "SetFirstPersonBone(s_firstPersonHead", "RequestThirdPerson(pc)",
		"SuppressMappedControl(input, eCtrlID_Attack)", "SuppressMappedControl(input, eCtrlID_AimBlock)",
		"SuppressMappedControl(input, eCtrlID_ReadyItem)", "SuppressMappedControl(input, eCtrlID_VATS_)",
	])
	check_contains("drivables/DriveCamera.cpp", [
		"WingsuitRuntime::FirstPersonView", "WingsuitRuntime::FirstPersonCamera",
		"WingsuitRuntime::ApplyFirstPersonVisibility", "WingsuitRuntime::EndFirstPersonView",
		"restoreWingsuitRoll",
	])
	for name in ("ParachuteRuntime", "WingsuitRuntime"):
		for ext in (".h", ".cpp"):
			runtime = (ROOT / "drivables" / (name + ext)).read_text()
			assert "DeployReserveParachute" not in runtime and "HasReserveChute" not in runtime
	check_contains("drivables/ParachuteRuntime.cpp", ["WingsuitRuntime::Active()", "s_chuteState == kChuteStocked && ePressed && cc"])
	check_contains("Drivables.cpp", ["WingsuitRuntime::HideHUD()", "WingsuitRuntime::CaptureInput", "WingsuitRuntime::Update(dt)", "WingsuitRuntime::UpdateHUD(dt)", "WingsuitRuntime::Reset()"])
	check_contains("DrivablesNVSE.vcxproj", ["drivables\\WingsuitRuntime.cpp", "drivables\\WingsuitRuntime.h", "dynamics\\WingsuitDynamics.h"])

	#verify shipped assets exist and DDS headers are valid POT with full mip chains
	for dds, exp_w, exp_h, exp_mips in (
		("mod/textures/drivables/wingsuit_d.dds", 1024, 1024, 11),
		("mod/textures/drivables/wingsuit_n.dds", 1024, 1024, 11),
		("mod/textures/drivables/interface/icons/wingsuit.dds", 256, 256, 9),
	):
		hdr = (ROOT / dds).read_bytes()[:128]
		magic, _, _, h, w, _, _, mips = struct.unpack_from("<4s7I", hdr, 0)
		assert magic == b"DDS " and (w, h, mips) == (exp_w, exp_h, exp_mips), f"bad DDS {dds}: {(w, h, mips)}"

	sys.path.insert(0, str(ROOT / "tools"))
	from pyffi.formats.nif import NifFormat as N
	from validate_motorcycle_rider_kf import animation_pose, load_nif
	import numpy as np

	#verify worn backpack NIF is skinned to Bip01 Spine2
	pack = load_nif(str(ROOT / "mod/meshes/drivables/wingsuit/wingsuit_pack.nif"))
	skins = [b for b in pack.get_global_iterator() if isinstance(b, N.BSDismemberSkinInstance)]
	assert len(skins) == 1 and skins[0].num_bones == 1 and skins[0].bones[0].name == b"Bip01 Spine2"

	#verify clutter pack and deployed wings NIFs exist and load cleanly
	assert (ROOT / "mod/meshes/drivables/clutter/wingsuit_pack.nif").is_file()
	wings = load_nif(str(ROOT / "mod/meshes/drivables/wingsuit/wingsuit_wings.nif"))
	names = {getattr(b, "name", b"") for b in wings.get_global_iterator()}
	assert {b"WingsuitWingL", b"WingsuitWingR", b"WingsuitLegWing"} <= names

	panels = {}
	for obj in wings.roots[0].tree():
		if not isinstance(obj, N.NiTriShape) or obj.name not in (b"WingsuitWingLMesh", b"WingsuitWingRMesh", b"WingsuitLegWingMesh"):
			continue
		transform = obj.get_transform(wings.roots[0])
		vertices = np.array([(v * transform).as_list() for v in obj.data.vertices])
		panels[obj.name] = vertices
		tri = np.array(obj.data.get_triangles())
		a, b, c = vertices[tri].transpose(1, 0, 2)
		faces = np.cross(b - a, c - a)
		normals = np.array([v.as_list() for v in obj.data.normals])
		assert np.all((faces * normals[tri].mean(axis=1)).sum(axis=1) > 0), obj.name
		skin = obj.skin_instance
		assert skin.skeleton_root is wings.roots[0] and skin.data.get_transform().is_identity()
		assert [b.name for b in skin.bones] == [b"DrvSuitFixed", *(f"DrvSuitRipple{i}".encode() for i in range(4))]
		assert all(b.get_transform().is_identity() and b.bounding_sphere_radius > 0 for b in skin.data.bone_list)
		assert any(p.shader_flags.sf_skinned for p in obj.properties if isinstance(p, N.BSShaderPPLightingProperty))
		part, = skin.skin_partition.skin_partition_blocks
		assert part.num_bones <= 18 and part.num_weights_per_vertex == 4 and part.num_triangles == len(tri)
		def oriented(a, b, c):
			return min((a, b, c), (b, c, a), (c, a, b))

		assert sorted(oriented(*t) for t in part.get_mapped_triangles()) == sorted(oriented(*t) for t in tri)
		weights = np.zeros((len(vertices), skin.num_bones))
		for vi, indices, values in zip(part.vertex_map, part.bone_indices, part.vertex_weights):
			for index, value in zip(indices, values):
				weights[vi, part.bones[index]] += value
		assert np.all(weights >= 0) and np.allclose(weights.sum(axis=1), 1)
		for row, influences in zip(weights, obj.get_vertex_weights()):
			assert all(np.isclose(row[i], value) for i, value in influences)
		assert np.allclose(weights[:49], weights[49:98])
		fixed = weights[:49, 0].reshape(7, 7)
		assert np.all(fixed[[0, -1]] == 1) and np.all(fixed[:, 0] == 1) and np.all(weights[98:, 0] == 1)
		assert np.all(fixed[1:-1, -1] < 1)
		for phase in np.linspace(0, 2 * np.pi, 64, endpoint=False):
			offsets = 2 * np.sin(phase - np.arange(4) * np.pi / 2)
			deformed = vertices.copy()
			deformed[:, 1] += weights[:, 1:] @ offsets
			x, y, z = deformed[tri].transpose(1, 0, 2)
			assert np.all((np.cross(y - x, z - x) * faces).sum(axis=1) > 0), obj.name

		# the top and bottom skins must face away from each other
		outward = vertices[:49] - vertices[49:98]
		for side in (normals[:49], -normals[49:98]):
			assert np.all((outward * side).sum(axis=1)[np.linalg.norm(outward, axis=1) > 0.01] > 0), obj.name

	skeleton = load_nif(ROOT / "assets/work/bucket_loader/source/vanilla_skeleton.nif")
	reference = {}
	for kf_name in ("JumpLoop.kf", "JumpLoopForward.kf", "JumpLoopBackward.kf", "JumpLoopLeft.kf", "JumpLoopRight.kf"):
		kf = load_nif(str(ROOT / "mod/meshes/characters/_male/idleanims/drivables/wingsuit/glide" / kf_name)).roots[0]
		na = [b for b in kf.controlled_blocks if b.get_node_name() == b"Bip01 NonAccum"]
		assert len(na) == 1 and na[0].priority == 90
		assert kf.name == Path(kf_name).stem.encode()
		pose = animation_pose(skeleton, kf)
		rotation, origin = map(np.array, pose(b"Bip01 Spine2"))
		for side in ("L", "R"):
			for joint, clearance in (("UpperArm", 4), ("Forearm", 2), ("Hand", 1), ("Thigh", 2), ("Calf", 2), ("Foot", 2)):
				bone = f"Bip01 {side} {joint}".encode()
				local = rotation.T @ (np.array(pose(bone)[1]) - origin)
				assert np.linalg.norm(reference.setdefault(bone, local) - local) < 0.01, (kf_name, bone)
				panel = f"WingsuitWing{side}Mesh".encode() if joint in ("UpperArm", "Forearm", "Hand") else b"WingsuitLegWingMesh"
				assert np.linalg.norm(panels[panel] - local, axis=1).min() < clearance, (kf_name, bone)

	#verify DrvWingsuit ARMO record in esp_manifest.json
	manifest = json.loads((ROOT / "tools/esp_manifest.json").read_text(encoding="utf-8"))
	armo = next((g for g in manifest["groups"] if g.get("signature") == "ARMO"), None)
	assert armo is not None, "ARMO group missing from esp_manifest.json"
	rec = next((r for r in armo["records"] if r.get("editor_id") == "DrvWingsuit"), None)
	assert rec is not None and rec["form_id"] == "01000E77"

	print("WingsuitHarness: PASS")


if __name__ == "__main__":
	main()
