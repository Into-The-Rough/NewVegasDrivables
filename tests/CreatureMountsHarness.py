"""Verify Rideable Bighorner (DrvBighorner) and Pack Brahmin Mount (DrvBrahmin) assets, KFs, ESM records, INI profiles, and HorseMount guards."""
import configparser
import json
import math
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import numpy as np
from pyffi.formats.nif import NifFormat as N
from add_creature_mount_records import CREATURES
from saddle_fit import Hide
from validate_motorcycle_rider_kf import load_nif


def world_mat44(skel, bone_name: bytes):
	nodes = {b.name: b for b in skel.get_global_iterator() if isinstance(b, N.NiAVObject) and b.name}
	parents = {}
	for p in nodes.values():
		if isinstance(p, N.NiNode):
			for c in p.children:
				if c and c.name:
					parents[c.name] = p.name

	def chain(name):
		m = nodes[name].get_transform()
		return m * chain(parents[name]) if name in parents else m

	return chain(bone_name)


def shape_points(shape):
	move = np.array([shape.translation.x, shape.translation.y, shape.translation.z])
	return np.array([[v.x, v.y, v.z] for v in shape.data.vertices]) + move


def check_creature(folder, body_nif, body_shape, saddle_nif, saddle_bone, fast_dir, expect_jump):
	base = ROOT / "mod/meshes/creatures" / folder
	assert (base / body_nif).is_file(), f"missing {body_nif}"
	fit = json.loads((ROOT / "tools/creature_mount_fit.json").read_text(encoding="utf-8"))[folder]
	#the seat is fitted at the size the record draws the animal, the bone sits in the model's own units
	exp_pos = fit["node"]
	assert all(abs(n * fit["scale"] - s) < 0.01 for n, s in zip(fit["node"], fit["seat"])) and fit["leather_buried"] == 0
	assert fit["scale"] == {c["edid"].lower(): c["scale"] for c in CREATURES}[folder]

	# Skeleton saddle bone check
	skel = load_nif(base / "skeleton.nif")
	wm = world_mat44(skel, saddle_bone)
	err = math.hypot(wm.m_41 - exp_pos[0], wm.m_42 - exp_pos[1], wm.m_43 - exp_pos[2])
	assert err < 0.05, f"{folder} {saddle_bone} world pos error {err}"
	# DrvHorseSaddle basis: row0=(0,0,1), row1=(0,1,0), row2=(-1,0,0)
	assert abs(wm.m_13 - 1.0) < 0.01 and abs(wm.m_22 - 1.0) < 0.01 and abs(wm.m_31 + 1.0) < 0.01, \
		f"{folder} {saddle_bone} basis mismatch"

	# Skinned saddle NIF check
	sad = load_nif(base / saddle_nif)
	skins = [b for b in sad.get_global_iterator() if isinstance(b, N.NiSkinInstance)]
	parts = {b.name: b for b in sad.get_global_iterator() if isinstance(b, N.NiTriShape)}
	assert len(skins) == len(parts) == 2 and skins[0].bones[0].name == b"Bip01 Spine1"
	#leather on the hide rides the body's own bones, the seat stays on the spine
	skel_names = {b.name for b in skel.get_global_iterator() if isinstance(b, N.NiNode)}
	assert skins[0].num_bones > 1 and all(b.name in skel_names for b in skins[0].bones), \
		f"{saddle_nif} rides bones missing from the skeleton"
	saddle_shape = next(b for name, b in parts.items() if name != b"Tether Lead")
	#the lead rein hangs from a neck strap, hidden until HorseTethers shows it, on the three bones it moves
	lead = parts[b"Tether Lead"]
	reins = (b"Reins_Bn_Head_L", b"Reins_Bn_Neck_L", b"Reins_Bn_Hand_L")
	assert lead.flags & 1, f"{saddle_nif} lead rein must start hidden"
	assert all(r in skel_names for r in reins), f"{folder} skeleton lacks the lead rein bones"
	assert set(reins) <= {b.name for b in lead.skin_instance.bones}, f"{saddle_nif} lead rein is not on its bones"
	assert lead.data.num_vertices == fit["lead"]["vertices"], f"{saddle_nif} lead rein is not the built one"
	carried = saddle_shape.get_vertex_weights()
	assert all(abs(sum(w for _, w in v) - 1.0) < 1e-3 and len(v) <= 4 for v in carried), \
		f"{saddle_nif} skin weights are not whole"
	rigid = sum(1 for v in carried if len(v) == 1 and v[0][0] == 0)
	assert 0 < rigid < len(carried), f"{saddle_nif} needs a rigid seat and leather that follows the hide"
	assert skins[0].skin_partition is not None
	shapes = [b for b in sad.get_global_iterator() if isinstance(b, N.NiTriShape)]
	assert shapes and all(s.name != saddle_bone for s in shapes), \
		f"{saddle_nif} NiTriShape name collides with skeleton bone {saddle_bone}"

	# no part of the saddle sits inside the hide
	body = next(b for b in load_nif(base / body_nif).get_global_iterator()
		if isinstance(b, N.NiTriShape) and b.name == body_shape)
	hide = Hide(shape_points(body), np.array([[t.v_1, t.v_2, t.v_3] for t in body.data.triangles]))
	leather = shape_points(saddle_shape)
	assert len(leather) == fit["vertices"], f"{saddle_nif} is not the fitted saddle"
	gap = hide.clearance(leather)
	assert gap.min() > 0, f"{saddle_nif} sinks {-gap.min():.2f} into {body_nif}"
	assert np.median(gap[np.isfinite(gap)]) < 6, f"{saddle_nif} floats off {body_nif}"

	# Complete LivingMount KF table check
	required_kfs = [
		("mtidle.kf", b"Idle"),
		("locomotion/mtforward.kf", b"Forward"),
		("locomotion/mtbackward.kf", b"Backward"),
		("locomotion/mtleft.kf", b"Left"),
		("locomotion/mtright.kf", b"Right"),
		(f"{fast_dir}mtfastforward.kf", b"FastForward"),
		(f"{fast_dir}mtfastleft.kf", b"FastLeft"),
		(f"{fast_dir}mtfastright.kf", b"FastRight"),
		(f"{fast_dir}mtfastbackward.kf", b"FastBackward"),
		("mtdodgeleft.kf", b"DodgeLeft"),
		("mtdodgeright.kf", b"DodgeRight"),
		("mtturnleft.kf", b"TurnLeft"),
		("mtturnright.kf", b"TurnRight"),
	]
	if expect_jump:
		required_kfs += [
			("mtjumpstart.kf", b"JumpStart"),
			("mtjumploop.kf", b"JumpLoop"),
			("mtjumpland.kf", b"JumpLand"),
		]
	for rel_kf, exp_name in required_kfs:
		p = base / rel_kf
		assert p.is_file(), f"{folder} missing {rel_kf}"
		seq = load_nif(p).roots[0]
		assert seq.name == exp_name, f"{p}: got {seq.name}, expected {exp_name}"
		tk = seq.text_keys.text_keys if seq.text_keys else []
		assert len(tk) >= 2, f"{p}: missing start/end text keys"
		assert tk[0].value.lower() == b"start" and tk[-1].value.lower() == b"end", \
			f"{p}: bad text_keys order ({tk[0].value} .. {tk[-1].value})"
		assert tk[0].time <= tk[-1].time, f"{p}: inverted text_keys times"


def main():
	check_creature("drvbighorner", "nvbighorner.nif", b"objBighorner1:0", "bighorner_saddle.nif", b"DrvBighornerSaddle", "locomotion/", True)
	check_creature("drvbrahmin", "brahmin.nif", b"Brahmin", "brahmin_saddle.nif", b"DrvBrahminSaddle", "", False)

	# Verify ESM records
	manifest = json.loads((ROOT / "tools/esp_manifest.json").read_text(encoding="utf-8"))
	recs = {}
	def walk(n):
		if isinstance(n, dict):
			if "form_id" in n and "signature" in n:
				recs[int(n["form_id"], 16)] = n
			for v in n.values():
				walk(v)
		elif isinstance(n, list):
			for x in n:
				walk(x)
	walk(manifest)
	for fid, edid, exp_cscr in (
		(0x01000E84, "DrvBighorner", 0x00137A11),
		(0x01000E85, "DrvBrahmin", 0x00028047),
	):
		r = recs[fid]
		assert r["signature"] == "CREA" and r["editor_id"] == edid
		assert r["subrecords"][0] == {"type": "EDID", "text": edid + "\0"}, f"{edid} missing EDID subrecord"
		cscr = next(s["hex"] for s in r["subrecords"] if s["type"] == "CSCR")
		assert struct.unpack("<I", bytes.fromhex(cscr))[0] == exp_cscr

	for fid, edid, base_id in (
		(0x01000E86, "DrvBighornerGoodspringsREF", 0x01000E84),
		(0x01000E87, "DrvBighornerJacobstownREF", 0x01000E84),
		(0x01000E88, "DrvBrahminNovacREF", 0x01000E85),
		(0x01000E89, "DrvBrahminTradingPost188REF", 0x01000E85),
	):
		r = recs[fid]
		assert r["signature"] == "ACRE" and r["editor_id"] == edid
		assert int(r["flags"], 16) & 0x400
		name_id = struct.unpack("<I", bytes.fromhex(next(s["hex"] for s in r["subrecords"] if s["type"] == "NAME")))[0]
		assert name_id == base_id
		owners = [struct.unpack("<I", bytes.fromhex(s["hex"]))[0] for s in r["subrecords"] if s["type"] == "XOWN"]
		assert owners == {"DrvBrahminNovacREF": [0x000B8FA0], "DrvBrahminTradingPost188REF": [0x000E5F36]}.get(edid, [])
		if edid == "DrvBighornerJacobstownREF":
			pose = next(s["hex"] for s in r["subrecords"] if s["type"] == "DATA")
			x, y, z = struct.unpack("<6f", bytes.fromhex(pose))[:3]
			herd = [(-108849, 94240), (-109078, 93685), (-108751, 93638)]
			assert 180 < math.dist((x, y), herd[0]) < 300
			assert all(180 < math.dist((x, y), other) < 550 for other in herd[1:])
			assert 11907 < z <= 11920

	# Verify INI profiles
	cfg = configparser.ConfigParser(interpolation=None, strict=False)
	cfg.read(ROOT / "config/NewVegasDrivables.ini", encoding="utf-8")
	v66, v67 = cfg["Vehicle66"], cfg["Vehicle67"]
	assert v66["sForm"] == "New Vegas Drivables.esm|000E84" and v66["sMountNode"] == "DrvBighornerSaddle"
	assert v66.getint("bLivingMount") == 1 and v66.getint("bHorseAppearance") == 0 and v66.getfloat("fJumpVelocity") > 0
	assert v67["sForm"] == "New Vegas Drivables.esm|000E85" and v67["sMountNode"] == "DrvBrahminSaddle"
	assert v67.getint("bLivingMount") == 1 and v67.getint("bHorseAppearance") == 0 and v67.getfloat("fJumpVelocity") == 0
	assert v67.getint("bTowHitch") == 1 and v67.getfloat("fMaxRiderLoad") >= 2500
	# the saddle bone is the rider's seat, so the profile adds no trim
	for v in (v66, v67):
		assert all(v.getfloat(k) == 0 for k in ("fRiderFwdOffset", "fRiderSideOffset", "fRiderZOffset"))

	# the horn clip is a special idle with no hit key and no root travel, timed by the profile
	for v in (v66, v67):
		seq = load_nif(ROOT / "mod/meshes" / v["sMountHornClip"].replace("\\", "/").lower()).roots[0]
		assert seq.name.startswith(b"SpecialIdle_"), seq.name
		keys = [k.value.strip().lower() for k in seq.text_keys.text_keys]
		assert keys[0] == b"start" and keys[-1] == b"end" and b"hit" not in keys, keys
		assert abs((seq.stop_time - seq.start_time) - v.getfloat("fMountHornSeconds")) < 0.01
		assert 0 <= v.getfloat("fMountHornStrikeAt") < v.getfloat("fMountHornSeconds")
		for cb in seq.controlled_blocks:
			data = getattr(cb.interpolator, "data", None)
			if cb.get_node_name() == b"Bip01" and data and data.translations.num_keys:
				assert all(abs(k.value.x) < 1 and abs(k.value.y) < 1 for k in data.translations.keys), "horn clip travels"
	assert v66.getfloat("fMountHornStrikeAt") > 0 and v67.getfloat("fMountHornStrikeAt") == 0

	# the run clip plays over a stride: a special idle with no hit key and no root travel, cut back to the gait inside its length
	run = load_nif(ROOT / "mod/meshes" / v66["sMountHornRunClip"].replace("\\", "/").lower()).roots[0]
	assert run.name.startswith(b"SpecialIdle_"), run.name
	keys = [k.value.strip().lower() for k in run.text_keys.text_keys]
	assert keys[0] == b"start" and keys[-1] == b"end" and b"hit" not in keys, keys
	assert 0 < v66.getfloat("fMountHornRunStrikeAt") < v66.getfloat("fMountHornRunSeconds") <= run.stop_time - run.start_time + 0.01
	for cb in run.controlled_blocks:
		data = getattr(cb.interpolator, "data", None)
		if cb.get_node_name() == b"Bip01" and data and data.translations.num_keys:
			assert all(abs(k.value.x) < 1 and abs(k.value.y) < 1 for k in data.translations.keys), "run horn clip travels"
	assert "sMountHornRunClip" not in v67
	solo = (ROOT / "drivables/MountSolo.cpp").read_text(encoding="utf-8")
	assert "MountAbility::HornRunClip(config)" in solo and "kSoloMountHornRun" in solo
	assert "kSoloMountHornRun" not in (ROOT / "drivables/MountSolo.h").read_text(encoding="utf-8").split("IsMountStandClip")[1]

	# Verify HorseMount non-horse skeleton guards
	hm = (ROOT / "drivables/HorseMount.cpp").read_text(encoding="utf-8")
	assert "non-horse mounts keep their own creature KFs" in hm
	assert hm.count("Drivables::HorseAppearance::IsBase(horse->baseForm->refID)") >= 7

	print("CreatureMountsHarness: PASS (DrvBighorner + DrvBrahmin assets, 29 KFs, ESM, INI, and HorseMount guards verified)")


if __name__ == "__main__":
	main()
