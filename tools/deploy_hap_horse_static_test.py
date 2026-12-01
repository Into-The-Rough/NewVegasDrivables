import argparse
import hashlib
import json
import math
import os
import shutil
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from build_hap_horse_creature_test import ANIMATIONS


ROOT = Path(__file__).resolve().parents[1]
DEFAULT_MOD_ROOT = Path("/mnt/d/Modding/VNV/mods/Test Water Towers")
DEFAULT_SOURCE_ROOT = ROOT / "assets/work/hap-horse-spike"
DEFAULT_HITCHING_ROOT = ROOT / "assets/work/hitching-post"
PLUGIN_NAME = "TestHAPHorse.esp"
STATIC_FORM_ID = 0x01000800
IDLE_FORM_ID = 0x01000801
WALK_FORM_ID = 0x01000802
SCRIPT_FORM_ID = 0x01000803
BPTD_FORM_ID = 0x01000804
CREATURE_FORM_ID = 0x01000805
RGDL_FORM_ID = 0x01000806
BLACK_CREATURE_FORM_ID = 0x01000807
GRAY_CREATURE_FORM_ID = 0x01000808
GRAY2_CREATURE_FORM_ID = 0x01000809
PALOMINO_CREATURE_FORM_ID = 0x0100080A
WHITE_CREATURE_FORM_ID = 0x0100080B
WILD_CREATURE_FORM_ID = 0x0100080C
WILD_BLACK_CREATURE_FORM_ID = 0x0100080D
WILD_GRAY_CREATURE_FORM_ID = 0x0100080E
WILD_GRAY2_CREATURE_FORM_ID = 0x0100080F
WILD_PALOMINO_CREATURE_FORM_ID = 0x01000810
WILD_WHITE_CREATURE_FORM_ID = 0x01000811
HITCHING_POST_FORM_ID = 0x01000812
FOOTSTEP_SOUND_FORM_ID = 0x01000813
IDLE_SOUND_FORM_ID = 0x01000814
PAIN_SOUND_FORM_ID = 0x01000815
DEATH_SOUND_FORM_ID = 0x01000816
REAR_SOUND_FORM_ID = 0x01000817
CREATURE_SOUND_HIT = 7
CREATURE_SOUND_DEATH = 8
CREATURE_SOUND_AUXILIARY_1 = 12
STATIC_EDID = b"TestHAPHorse\0"
IDLE_EDID = b"TestHAPHorseIdle\0"
WALK_EDID = b"TestHAPHorseWalk\0"
SCRIPT_EDID = b"TestHAPHorseAnimScript\0"
BPTD_EDID = b"TestHAPHorseBodyPartData\0"
CREATURE_EDID = b"TestHAPHorseCreature\0"
RGDL_EDID = b"TestHAPHorseRagdoll\0"
STATIC_MODEL_PATH = b"Drivables\\HAP_Horse\\horse.nif\0"
HITCHING_POST_EDID = b"TestHAPHorseHitchingPost\0"
HITCHING_POST_FULL_NAME = b"Hitching Post\0"
HITCHING_POST_MODEL_PATH = b"Drivables\\HAP_Horse\\hitching_post.nif\0"
SOUND_RECORDS = (
	(FOOTSTEP_SOUND_FORM_ID, b"TestHAPHorseFootstep\0",
		b"fx\\drivables\\hap_horse\\footstep\\\0",
		bytes.fromhex(
			"141201000110000000000000640032001400050000000000800000000000000000000000")),
	(IDLE_SOUND_FORM_ID, b"TestHAPHorseIdleBreathing\0",
		b"fx\\drivables\\hap_horse\\idle\\breathing\\\0",
		bytes.fromhex(
			"281400000010000000000000640032001400050000000000800000000000000000000000")),
	(PAIN_SOUND_FORM_ID, b"TestHAPHorsePain\0",
		b"fx\\drivables\\hap_horse\\pain\\\0",
		bytes.fromhex(
			"421303000110000000000000640032001400050000000000800000000000000000000000")),
	(DEATH_SOUND_FORM_ID, b"TestHAPHorseDeath\0",
		b"fx\\drivables\\hap_horse\\pain\\\0",
		bytes.fromhex(
			"241303000110000000000000640032001400050000000000800000000000000000000000")),
	(REAR_SOUND_FORM_ID, b"TestHAPHorseRear\0",
		b"fx\\drivables\\hap_horse\\rear\\\0",
		bytes.fromhex(
			"421303000110000000000000640032001400050000000000800000000000000000000000")),
)
CREATURE_SOUND_SLOTS = (
	(0, FOOTSTEP_SOUND_FORM_ID, 100),
	(1, FOOTSTEP_SOUND_FORM_ID, 100),
	(2, FOOTSTEP_SOUND_FORM_ID, 100),
	(3, FOOTSTEP_SOUND_FORM_ID, 100),
	(4, IDLE_SOUND_FORM_ID, 40),
	(CREATURE_SOUND_HIT, PAIN_SOUND_FORM_ID, 100),
	(CREATURE_SOUND_DEATH, DEATH_SOUND_FORM_ID, 100),
	(CREATURE_SOUND_AUXILIARY_1, REAR_SOUND_FORM_ID, 100),
)
IDLE_MODEL_PATH = b"Drivables\\HAP_Horse\\horse_idle.nif\0"
WALK_MODEL_PATH = b"Drivables\\HAP_Horse\\horse_walk.nif\0"
CREATURE_SKELETON_PATH = b"Drivables\\HAP_Horse\\skeleton.nif\0"
CREATURE_BODY_PATH = b"horse_creature.nif\0\0"
COAT_VARIANTS = (
	(BLACK_CREATURE_FORM_ID, b"TestHAPHorseCreatureBlack\0",
		b"Black Horse\0", b"horse_creature_black.nif\0\0", "black"),
	(GRAY_CREATURE_FORM_ID, b"TestHAPHorseCreatureGray\0",
		b"Grey Horse\0", b"horse_creature_gray.nif\0\0", "gray"),
	(GRAY2_CREATURE_FORM_ID, b"TestHAPHorseCreatureGray2\0",
		b"Dapple Grey Horse\0", b"horse_creature_gray2.nif\0\0", "gray2"),
	(PALOMINO_CREATURE_FORM_ID, b"TestHAPHorseCreaturePalomino\0",
		b"Palomino Horse\0", b"horse_creature_palomino.nif\0\0", "palomino"),
	(WHITE_CREATURE_FORM_ID, b"TestHAPHorseCreatureWhite\0",
		b"White Horse\0", b"horse_creature_white.nif\0\0", "white"),
)
CREATURE_VARIANTS = (
	(CREATURE_FORM_ID, CREATURE_EDID, b"Bay Horse\0",
		CREATURE_BODY_PATH, None),
	*COAT_VARIANTS,
)
WILD_CREATURE_VARIANTS = (
	(WILD_CREATURE_FORM_ID, b"TestHAPHorseWildCreature\0",
		b"Wild Bay Horse\0", CREATURE_BODY_PATH, None),
	(WILD_BLACK_CREATURE_FORM_ID, b"TestHAPHorseWildCreatureBlack\0",
		b"Wild Black Horse\0", b"horse_creature_black.nif\0\0", "black"),
	(WILD_GRAY_CREATURE_FORM_ID, b"TestHAPHorseWildCreatureGray\0",
		b"Wild Grey Horse\0", b"horse_creature_gray.nif\0\0", "gray"),
	(WILD_GRAY2_CREATURE_FORM_ID, b"TestHAPHorseWildCreatureGray2\0",
		b"Wild Dapple Grey Horse\0", b"horse_creature_gray2.nif\0\0", "gray2"),
	(WILD_PALOMINO_CREATURE_FORM_ID, b"TestHAPHorseWildCreaturePalomino\0",
		b"Wild Palomino Horse\0", b"horse_creature_palomino.nif\0\0", "palomino"),
	(WILD_WHITE_CREATURE_FORM_ID, b"TestHAPHorseWildCreatureWhite\0",
		b"Wild White Horse\0", b"horse_creature_white.nif\0\0", "white"),
)
ALL_CREATURE_VARIANTS = CREATURE_VARIANTS + WILD_CREATURE_VARIANTS
SANDBOX_PACKAGE_ID = 0x00122BD4
HORSE_HEALTH = 350
ACTOR_FLAG_ESSENTIAL = 1 << 1
ACTOR_FLAG_CREATURE_WALKS = 1 << 6
ACTOR_FLAG_NO_KNOCKDOWNS = 1 << 26
ACTOR_FLAG_NO_ROTATE_TO_HEAD_TRACK = 1 << 30
ACTOR_FLAG_CREATURE_IMMOBILE = 1 << 23
BODY_PART_TORSO = 0
BODY_PART_HEAD = 1
BODY_PART_LEFT_FRONT = 3
BODY_PART_RIGHT_FRONT = 5
BODY_PART_LEFT_HIND = 7
BODY_PART_RIGHT_HIND = 10
BODY_PART_FLAG_IK = 1 << 1
BODY_PART_FLAG_IS_HEAD = 1 << 4
BODY_PART_FLAG_ABSOLUTE = 1 << 6


def body_part_data(damage_mult, flags, part_type, health_percent,
		actor_value, to_hit_chance):
	data = bytearray(84)
	struct.pack_into("<f", data, 0, damage_mult)
	data[4:11] = bytes((flags, part_type, health_percent, actor_value,
		to_hit_chance, 0, 0))
	struct.pack_into("<f", data, 80, 1.0)
	return bytes(data)


TORSO_BPND = body_part_data(1.0, 0, BODY_PART_TORSO, 75, 26, 75)
HEAD_BPND = body_part_data(2.0,
	BODY_PART_FLAG_IK | BODY_PART_FLAG_IS_HEAD | BODY_PART_FLAG_ABSOLUTE,
	BODY_PART_HEAD, 25, 25, 25)
LEFT_FRONT_BPND = body_part_data(
	1.0, BODY_PART_FLAG_IK, BODY_PART_LEFT_FRONT, 40, 27, 50)
LEFT_HIND_BPND = body_part_data(
	1.0, BODY_PART_FLAG_IK, BODY_PART_LEFT_HIND, 40, 29, 50)
RIGHT_FRONT_BPND = body_part_data(
	1.0, BODY_PART_FLAG_IK, BODY_PART_RIGHT_FRONT, 40, 28, 50)
RIGHT_HIND_BPND = body_part_data(
	1.0, BODY_PART_FLAG_IK, BODY_PART_RIGHT_HIND, 40, 30, 50)
RGDL_DATA = bytes.fromhex("0000000000000000000000000029")
RGDL_RAFD = bytes.fromhex(
	"cdcc4c3f7b142e3ecdcc4c3d9a99193f0000803fcdcccc3d0000000000004040"
	"9a99993e9a99993e0000404000006041000090411027000030750000"
)
RGDL_RAPS = bytes.fromhex(
	"ffffffff100000000000000000000000cdcccc3d00000000"
)
DIALOGUE_EDITOR = Path("/mnt/d/plugins/dialogue-editor")
SCRIPT_SOURCE = """scn TestHAPHorseAnimScript

short Started

begin OnLoad
 set Started to 0
end

begin GameMode
 if Started == 0
  PlayGroup Forward 1
  set Started to 1
 endif
end
"""
TEXTURE_PATHS = (
	"horse_body_d.dds",
	"horse_body_n.dds",
	"horse_eye_d.dds",
	"horse_eye_n.dds",
	"horse_hair_d.dds",
	"horse_hair_n.dds",
	"horse_saddle_d.dds",
	"horse_saddle_n.dds",
)


def sha256_bytes(data):
	return hashlib.sha256(data).hexdigest()


def sha256_file(path):
	digest = hashlib.sha256()
	with Path(path).open("rb") as stream:
		for chunk in iter(lambda: stream.read(1024 * 1024), b""):
			digest.update(chunk)
	return digest.hexdigest()


def subrecord(signature, data):
	if len(signature) != 4 or len(data) > 0xFFFF:
		raise ValueError(f"invalid {signature!r} subrecord")
	return signature + struct.pack("<H", len(data)) + data


def record(signature, form_id, flags, data):
	return struct.pack("<4sIIIII", signature, len(data), flags, form_id, 0, 15) + data


def group(signature, data):
	return struct.pack("<4sI4sIHHHH", b"GRUP", 24 + len(data), signature, 0, 0, 0, 0, 0) + data


def bounds_from_report(report_path):
	report = json.loads(report_path.read_text(encoding="utf-8"))
	if not report.get("passed"):
		raise RuntimeError("horse validation report does not pass")
	bounds = report["body"]["bounds"]
	values = []
	for value in bounds["minimum"]:
		values.append(0 if abs(value) < 0.001 else math.floor(value))
	for value in bounds["maximum"]:
		values.append(0 if abs(value) < 0.001 else math.ceil(value))
	if any(value < -32768 or value > 32767 for value in values):
		raise RuntimeError(f"horse bounds exceed OBND limits: {values}")
	return values


def hitching_bounds_from_report(report_path):
	report = json.loads(report_path.read_text(encoding="utf-8"))
	if report.get("schema") != "drivables-hitching-post-v1" \
			or report.get("visual_triangles") != 5000 \
			or report.get("collision_triangles") != 300:
		raise RuntimeError("hitching-post validation report does not pass")
	minimum, maximum = report["visual_bounds"]
	values = [math.floor(value) for value in minimum]
	values.extend(math.ceil(value) for value in maximum)
	if len(values) != 6 or any(value < -32768 or value > 32767 for value in values):
		raise RuntimeError(f"hitching-post bounds exceed OBND limits: {values}")
	return values


def build_script_subrecords():
	if not DIALOGUE_EDITOR.is_dir():
		raise FileNotFoundError(DIALOGUE_EDITOR)
	sys.path.insert(0, str(DIALOGUE_EDITOR))
	try:
		from script_compiler import ScriptCompiler
		from services import script_syntax_verify
	finally:
		sys.path.pop(0)
	opcodes = script_syntax_verify._load_opcode_registry()
	compiled = ScriptCompiler(opcodes, lambda name: None).compile_full(SCRIPT_SOURCE)
	return tuple(
		(signature.encode("ascii"), value)
		for signature, value in ScriptCompiler.build_full_subrecords(compiled)
	)


def animated_record(form_id, editor_id, full_name, model_path, bounds):
	return record(b"ACTI", form_id, 0, b"".join((
		subrecord(b"EDID", editor_id),
		subrecord(b"OBND", struct.pack("<6h", *bounds)),
		subrecord(b"FULL", full_name),
		subrecord(b"MODL", model_path),
		subrecord(b"SCRI", struct.pack("<I", SCRIPT_FORM_ID)),
	)))


def body_part_subrecords(name, part_node, vats_target, start_node, data,
		target_bone):
	return (
		subrecord(b"BPTN", name),
		subrecord(b"BPNN", part_node),
		subrecord(b"BPNT", vats_target),
		subrecord(b"BPNI", start_node),
		subrecord(b"BPND", data),
		subrecord(b"NAM1", b""),
		subrecord(b"NAM4", target_bone),
		subrecord(b"NAM5", b""),
	)


def body_part_record():
	parts = (
		(b"Head\0", b"Bip01 Head\0", b"Bip01 Head\0", b"Bip01 Neck\0",
			HEAD_BPND, b"Bip01 Head\0"),
		(b"Right Hind Leg\0", b"Bip01 R Calf\0", b"Bip01 R Calf\0",
			b"Bip01 R Thigh\0", RIGHT_HIND_BPND, b"Bip01 R Calf\0"),
		(b"Right Front Leg\0", b"Bip01 R UpperArm\0", b"Bip01 R Forearm\0",
			b"Bip01 R UpperArm\0", RIGHT_FRONT_BPND, b"Bip01 R Forearm\0"),
		(b"Left Hind Leg\0", b"Bip01 L Calf\0", b"Bip01 L Calf\0",
			b"Bip01 L Thigh\0", LEFT_HIND_BPND, b"Bip01 L Calf\0"),
		(b"Left Front Leg\0", b"Bip01 L UpperArm\0", b"Bip01 L Forearm\0",
			b"Bip01 L UpperArm\0", LEFT_FRONT_BPND, b"Bip01 L Forearm\0"),
		(b"Torso\0", b"Bip01 Spine0\0", b"Bip01 Spine2\0",
			b"Bip01 Spine0\0", TORSO_BPND, b"Bip01 Spine0\0"),
	)
	return record(b"BPTD", BPTD_FORM_ID, 0, b"".join((
		subrecord(b"EDID", BPTD_EDID),
		subrecord(b"MODL", CREATURE_SKELETON_PATH),
		*(subrecord_data for part in parts
			for subrecord_data in body_part_subrecords(*part)),
		subrecord(b"RAGA", struct.pack("<I", RGDL_FORM_ID)),
	)))


def ragdoll_record():
	return record(b"RGDL", RGDL_FORM_ID, 0, b"".join((
		subrecord(b"EDID", RGDL_EDID),
		subrecord(b"NVER", struct.pack("<I", 1)),
		subrecord(b"DATA", RGDL_DATA),
		subrecord(b"XNAM", struct.pack("<I", CREATURE_FORM_ID)),
		subrecord(b"TNAM", struct.pack("<I", BPTD_FORM_ID)),
		subrecord(b"RAFD", RGDL_RAFD),
		subrecord(b"RAPS", RGDL_RAPS),
	)))


def sound_record(form_id, editor_id, path, sound_data):
	if not path.endswith(b"\\\0") or len(sound_data) != 36:
		raise ValueError("invalid HAP horse sound data")
	struct.unpack("<BBbBIHBB5HHIII", sound_data)
	return record(b"SOUN", form_id, 0, b"".join((
		subrecord(b"EDID", editor_id),
		subrecord(b"OBND", b"\0" * 12),
		subrecord(b"FNAM", path),
		subrecord(b"RNAM", b"\0"),
		subrecord(b"SNDD", sound_data),
	)))


def creature_sound_subrecords():
	return tuple(subrecord(signature, data)
		for slot, form_id, chance in CREATURE_SOUND_SLOTS
		for signature, data in (
			(b"CSDT", struct.pack("<I", slot)),
			(b"CSDI", struct.pack("<I", form_id)),
			(b"CSDC", bytes((chance,))),
		))


def creature_record(bounds, form_id, editor_id, full_name, body_path):
	actor_flags = (ACTOR_FLAG_CREATURE_WALKS
		| ACTOR_FLAG_NO_KNOCKDOWNS | ACTOR_FLAG_NO_ROTATE_TO_HEAD_TRACK)
	actor_data = struct.pack(
		"<IHHhHHHfHH", actor_flags, 100, 0, 1, 0, 0, 100, 0.0, 35, 0)
	creature_data = struct.pack(
		"<BBBBHHH7B", 0, 40, 50, 50, HORSE_HEALTH, 0, 0,
		8, 3, 7, 4, 3, 4, 5)
	return record(b"CREA", form_id, 0, b"".join((
		subrecord(b"EDID", editor_id),
		subrecord(b"OBND", struct.pack("<6h", *bounds)),
		subrecord(b"FULL", full_name),
		subrecord(b"MODL", CREATURE_SKELETON_PATH),
		subrecord(b"EAMT", b"\xff\0"),
		subrecord(b"NIFZ", body_path),
		subrecord(b"NIFT", b"\0" * 4),
		subrecord(b"ACBS", actor_data),
		subrecord(b"AIDT", bytes.fromhex("0000323200000000000000000000000000000000")),
		subrecord(b"PKID", struct.pack("<I", SANDBOX_PACKAGE_ID)),
		subrecord(b"DATA", creature_data),
		subrecord(b"RNAM", b"\x60"),
		subrecord(b"PNAM", struct.pack("<I", BPTD_FORM_ID)),
		subrecord(b"TNAM", struct.pack("<f", 40.0)),
		subrecord(b"BNAM", struct.pack("<f", 1.0)),
		subrecord(b"WNAM", struct.pack("<f", 30.0)),
		subrecord(b"NAM4", struct.pack("<I", 6)),
		subrecord(b"NAM5", struct.pack("<I", 1)),
		*creature_sound_subrecords(),
	)))


def build_plugin(bounds, creature_bounds, hitching_bounds, script_subrecords):
	header_data = b"".join((
		subrecord(b"HEDR", struct.pack("<fII", 1.34, 24, 0x818)),
		subrecord(b"CNAM", b"DrivablesNVSE\0"),
		subrecord(b"SNAM", b"Horse Animset Pro model and animation tests\0"),
		subrecord(b"MAST", b"FalloutNV.esm\0"),
		subrecord(b"DATA", b"\0" * 8),
	))
	static_data = b"".join((
		subrecord(b"EDID", STATIC_EDID),
		subrecord(b"OBND", struct.pack("<6h", *bounds)),
		subrecord(b"MODL", STATIC_MODEL_PATH),
	))
	hitching_data = b"".join((
		subrecord(b"EDID", HITCHING_POST_EDID),
		subrecord(b"OBND", struct.pack("<6h", *hitching_bounds)),
		subrecord(b"FULL", HITCHING_POST_FULL_NAME),
		subrecord(b"MODL", HITCHING_POST_MODEL_PATH),
	))
	idle = animated_record(
		IDLE_FORM_ID, IDLE_EDID, b"HAP Horse (Idle)\0", IDLE_MODEL_PATH, bounds)
	walk = animated_record(
		WALK_FORM_ID, WALK_EDID, b"HAP Horse (Walk)\0", WALK_MODEL_PATH, bounds)
	script_data = b"".join(subrecord(signature, value)
		for signature, value in script_subrecords)
	return b"".join((
		record(b"TES4", 0, 0, header_data),
		group(b"SCPT", record(b"SCPT", SCRIPT_FORM_ID, 0, script_data)),
		group(b"BPTD", body_part_record()),
		group(b"RGDL", ragdoll_record()),
		group(b"STAT", record(b"STAT", STATIC_FORM_ID, 0x200, static_data)),
		group(b"ACTI", idle + walk
			+ record(b"ACTI", HITCHING_POST_FORM_ID, 0x200, hitching_data)),
		group(b"SOUN", b"".join(sound_record(*entry) for entry in SOUND_RECORDS)),
		group(b"CREA", b"".join(creature_record(
			creature_bounds, form_id, editor_id, full_name, body_path)
			for form_id, editor_id, full_name, body_path, _ in ALL_CREATURE_VARIANTS)),
	))


def parse_subrecords(data):
	items = []
	position = 0
	while position < len(data):
		if position + 6 > len(data):
			raise RuntimeError("truncated subrecord header")
		signature = data[position:position + 4]
		size = struct.unpack_from("<H", data, position + 4)[0]
		position += 6
		if position + size > len(data):
			raise RuntimeError(f"truncated {signature.decode('ascii', errors='replace')} subrecord")
		items.append((signature, data[position:position + size]))
		position += size
	return items


def parse_groups(data, position):
	groups = {}
	while position < len(data):
		if data[position:position + 4] != b"GRUP":
			raise RuntimeError("expected top-level GRUP")
		group_size = struct.unpack_from("<I", data, position + 4)[0]
		group_end = position + group_size
		if group_size < 24 or group_end > len(data):
			raise RuntimeError("invalid top-level GRUP size")
		signature = data[position + 8:position + 12]
		if signature in groups:
			raise RuntimeError(f"duplicate {signature!r} group")
		records = []
		offset = position + 24
		while offset < group_end:
			if offset + 24 > group_end:
				raise RuntimeError("truncated record header")
			record_signature, size, flags, form_id = struct.unpack_from("<4sIII", data, offset)
			end = offset + 24 + size
			if end > group_end:
				raise RuntimeError("record exceeds its group")
			records.append((record_signature, flags, form_id,
				parse_subrecords(data[offset + 24:end])))
			offset = end
		if offset != group_end:
			raise RuntimeError("invalid record layout")
		groups[signature] = records
		position = group_end
	return groups


def validate_plugin(data, bounds, creature_bounds, hitching_bounds, script_subrecords):
	if len(data) < 72 or data[:4] != b"TES4":
		raise RuntimeError("test plugin has no TES4 header")
	header_size, header_flags, header_form = struct.unpack_from("<III", data, 4)
	if header_flags != 0 or header_form != 0:
		raise RuntimeError("invalid TES4 record header")
	header_end = 24 + header_size
	header = dict(parse_subrecords(data[24:header_end]))
	version, record_count, next_id = struct.unpack("<fII", header[b"HEDR"])
	if abs(version - 1.34) > 0.001 or record_count != 24 or next_id != 0x818:
		raise RuntimeError("invalid HEDR metadata")
	if header.get(b"MAST") != b"FalloutNV.esm\0" or header.get(b"DATA") != b"\0" * 8:
		raise RuntimeError("invalid FalloutNV.esm master entry")
	groups = parse_groups(data, header_end)
	if set(groups) != {
			b"SCPT", b"BPTD", b"RGDL", b"STAT", b"ACTI", b"SOUN", b"CREA"}:
		raise RuntimeError("test plugin has unexpected record groups")
	if len(groups[b"SCPT"]) != 1 or len(groups[b"BPTD"]) != 1 \
			or len(groups[b"RGDL"]) != 1 \
			or len(groups[b"STAT"]) != 1 or len(groups[b"ACTI"]) != 3 \
			or len(groups[b"SOUN"]) != len(SOUND_RECORDS) \
			or len(groups[b"CREA"]) != len(ALL_CREATURE_VARIANTS):
		raise RuntimeError("test plugin has unexpected record counts")

	signature, flags, form_id, items = groups[b"SCPT"][0]
	if signature != b"SCPT" or flags != 0 or form_id != SCRIPT_FORM_ID:
		raise RuntimeError("invalid TestHAPHorseAnimScript record")
	if items != list(script_subrecords):
		raise RuntimeError("invalid TestHAPHorseAnimScript subrecords")

	signature, flags, form_id, items = groups[b"BPTD"][0]
	if signature != b"BPTD" or flags != 0 or form_id != BPTD_FORM_ID:
		raise RuntimeError("invalid TestHAPHorseBodyPartData record")
	expected_bptd = parse_subrecords(body_part_record()[24:])
	if items != expected_bptd:
		raise RuntimeError("invalid TestHAPHorseBodyPartData subrecords")
	bpnd = [value for subrecord_type, value in items if subrecord_type == b"BPND"]
	expected_parts = (
		(2.0, BODY_PART_FLAG_IK | BODY_PART_FLAG_IS_HEAD
			| BODY_PART_FLAG_ABSOLUTE, BODY_PART_HEAD, 25, 25, 25),
		(1.0, BODY_PART_FLAG_IK, BODY_PART_RIGHT_HIND, 40, 30, 50),
		(1.0, BODY_PART_FLAG_IK, BODY_PART_RIGHT_FRONT, 40, 28, 50),
		(1.0, BODY_PART_FLAG_IK, BODY_PART_LEFT_HIND, 40, 29, 50),
		(1.0, BODY_PART_FLAG_IK, BODY_PART_LEFT_FRONT, 40, 27, 50),
		(1.0, 0, BODY_PART_TORSO, 75, 26, 75),
	)
	if len(bpnd) != len(expected_parts):
		raise RuntimeError("TestHAPHorseBodyPartData does not have six target parts")
	for data, expected_part in zip(bpnd, expected_parts):
		actual_part = (struct.unpack_from("<f", data, 0)[0], *data[4:9])
		if len(data) != 84 or actual_part != expected_part \
				or data[9:80] != b"\0" * 71 \
				or struct.unpack_from("<f", data, 80)[0] != 1.0:
			raise RuntimeError("invalid non-gore horse body-part data")

	signature, flags, form_id, items = groups[b"RGDL"][0]
	if signature != b"RGDL" or flags != 0 or form_id != RGDL_FORM_ID:
		raise RuntimeError("invalid TestHAPHorseRagdoll record")
	if (len(RGDL_DATA), len(RGDL_RAFD), len(RGDL_RAPS)) != (14, 60, 24):
		raise RuntimeError("invalid TestHAPHorseRagdoll field sizes")
	expected_ragdoll = parse_subrecords(ragdoll_record()[24:])
	if items != expected_ragdoll:
		raise RuntimeError("invalid TestHAPHorseRagdoll subrecords")

	signature, flags, form_id, items = groups[b"STAT"][0]
	if signature != b"STAT" or flags != 0x200 or form_id != STATIC_FORM_ID:
		raise RuntimeError("invalid TestHAPHorse STAT record")
	expected = [
		(b"EDID", STATIC_EDID),
		(b"OBND", struct.pack("<6h", *bounds)),
		(b"MODL", STATIC_MODEL_PATH),
	]
	if items != expected:
		raise RuntimeError("invalid TestHAPHorse subrecords")

	expected_activators = (
		(IDLE_FORM_ID, IDLE_EDID, b"HAP Horse (Idle)\0", IDLE_MODEL_PATH),
		(WALK_FORM_ID, WALK_EDID, b"HAP Horse (Walk)\0", WALK_MODEL_PATH),
	)
	for record_data, expected_record in zip(groups[b"ACTI"][:2], expected_activators):
		signature, flags, form_id, items = record_data
		expected_id, editor_id, full_name, model_path = expected_record
		if signature != b"ACTI" or flags != 0 or form_id != expected_id:
			raise RuntimeError("invalid HAP horse animation ACTI record")
		if items != [
			(b"EDID", editor_id),
			(b"OBND", struct.pack("<6h", *bounds)),
			(b"FULL", full_name),
			(b"MODL", model_path),
			(b"SCRI", struct.pack("<I", SCRIPT_FORM_ID)),
		]:
			raise RuntimeError("invalid HAP horse animation ACTI subrecords")

	signature, flags, form_id, items = groups[b"ACTI"][2]
	if signature != b"ACTI" or flags != 0x200 or form_id != HITCHING_POST_FORM_ID:
		raise RuntimeError("invalid TestHAPHorseHitchingPost ACTI record")
	if items != [
		(b"EDID", HITCHING_POST_EDID),
		(b"OBND", struct.pack("<6h", *hitching_bounds)),
		(b"FULL", HITCHING_POST_FULL_NAME),
		(b"MODL", HITCHING_POST_MODEL_PATH),
	]:
		raise RuntimeError("invalid TestHAPHorseHitchingPost subrecords")

	for record_data, expected_sound in zip(groups[b"SOUN"], SOUND_RECORDS):
		signature, flags, form_id, items = record_data
		expected_id, editor_id, path, sound_data = expected_sound
		if signature != b"SOUN" or flags != 0 or form_id != expected_id:
			raise RuntimeError("invalid HAP horse sound record")
		if items != [
			(b"EDID", editor_id),
			(b"OBND", b"\0" * 12),
			(b"FNAM", path),
			(b"RNAM", b"\0"),
			(b"SNDD", sound_data),
		]:
			raise RuntimeError("invalid HAP horse sound subrecords")

	creature_forms = {}
	actor_flags = None
	for record_data, variant in zip(groups[b"CREA"], ALL_CREATURE_VARIANTS):
		signature, flags, form_id, items = record_data
		expected_id, editor_id, full_name, body_path, _ = variant
		if signature != b"CREA" or flags != 0 or form_id != expected_id:
			raise RuntimeError("invalid HAP horse creature record")
		expected_creature = parse_subrecords(creature_record(
			creature_bounds, expected_id, editor_id, full_name, body_path)[24:])
		if items != expected_creature:
			raise RuntimeError("invalid HAP horse creature subrecords")
		creature_items = dict(items)
		actor_flags = struct.unpack_from("<I", creature_items[b"ACBS"])[0]
		if not actor_flags & ACTOR_FLAG_CREATURE_WALKS \
				or actor_flags & ACTOR_FLAG_CREATURE_IMMOBILE:
			raise RuntimeError("HAP horse creature cannot walk")
		if actor_flags & ACTOR_FLAG_ESSENTIAL:
			raise RuntimeError("HAP horse creature cannot die")
		creature_data = creature_items[b"DATA"]
		if len(creature_data) != 17 \
				or struct.unpack_from("<H", creature_data, 4)[0] != HORSE_HEALTH:
			raise RuntimeError("invalid HAP horse health")
		ai_data = creature_items[b"AIDT"]
		if len(ai_data) != 20 or ai_data[0] != 0 or ai_data[1] != 0:
			raise RuntimeError("HAP horse creature is not an unaggressive coward")
		creature_forms[editor_id.rstrip(b"\0").decode("ascii")] = f"{form_id:08X}"
	return {
		"forms": {
			"static": f"{STATIC_FORM_ID:08X}",
			"hitching_post": f"{HITCHING_POST_FORM_ID:08X}",
			"idle": f"{IDLE_FORM_ID:08X}",
			"walk": f"{WALK_FORM_ID:08X}",
			"script": f"{SCRIPT_FORM_ID:08X}",
			"body_part_data": f"{BPTD_FORM_ID:08X}",
			"sounds": {
				editor_id.rstrip(b"\0").decode("ascii"): f"{form_id:08X}"
				for form_id, editor_id, _, _ in SOUND_RECORDS
			},
			"creatures": creature_forms,
			"ragdoll": f"{RGDL_FORM_ID:08X}",
		},
		"bounds": bounds,
		"creature_bounds": creature_bounds,
		"creature_actor_flags": f"{actor_flags:08X}",
		"sha256": sha256_bytes(data),
	}


def atomic_write(path, data):
	path.parent.mkdir(parents=True, exist_ok=True)
	temporary = path.with_suffix(path.suffix + ".tmp")
	temporary.write_bytes(data)
	os.replace(temporary, path)


def atomic_copy(source, destination):
	destination.parent.mkdir(parents=True, exist_ok=True)
	temporary = destination.with_suffix(destination.suffix + ".tmp")
	shutil.copy2(source, temporary)
	os.replace(temporary, destination)


def asset_pairs(source_root, hitching_root, mod_root):
	for filename in ("horse.nif", "horse_idle.nif", "horse_walk.nif"):
		yield (
			source_root / filename,
			mod_root / "meshes/Drivables/HAP_Horse" / filename,
		)
	listed = (
		(source_root / "creature/horse.nif", "horse_creature.nif"),
		(source_root / "creature/skeleton.nif", "skeleton.nif"),
		(source_root / "creature/mtidle.kf", "mtidle.kf"),
		(source_root / "creature/locomotion/mtforward.kf", "locomotion/mtforward.kf"),
		(source_root / "creature/locomotion/mtbackward.kf", "locomotion/mtbackward.kf"),
		(source_root / "creature/locomotion/mtleft.kf", "locomotion/mtleft.kf"),
		(source_root / "creature/locomotion/mtright.kf", "locomotion/mtright.kf"),
		(source_root / "creature/locomotion/mtfastforward.kf",
			"locomotion/mtfastforward.kf"),
		(source_root / "creature/locomotion/mtfastleft.kf",
			"locomotion/mtfastleft.kf"),
		(source_root / "creature/locomotion/mtfastright.kf",
			"locomotion/mtfastright.kf"),
		(source_root / "creature/locomotion/mtfastbackward.kf",
			"locomotion/mtfastbackward.kf"),
		(source_root / "creature/locomotion/mtdodgeleft.kf",
			"locomotion/mtdodgeleft.kf"),
		(source_root / "creature/locomotion/mtdodgeright.kf",
			"locomotion/mtdodgeright.kf"),
		(source_root / "creature/locomotion/mtdodgeforward.kf",
			"locomotion/mtdodgeforward.kf"),
		(source_root / "creature/locomotion/mtjumploopleft.kf",
			"locomotion/mtjumploopleft.kf"),
		(source_root / "creature/locomotion/mtjumploopright.kf",
			"locomotion/mtjumploopright.kf"),
		(source_root / "creature/actions/jump_canter.kf", "actions/jump_canter.kf"),
		(source_root / "creature/actions/turn_left.kf", "actions/turn_left.kf"),
		(source_root / "creature/actions/turn_right.kf", "actions/turn_right.kf"),
		(source_root / "creature/mtjumpstart.kf", "mtjumpstart.kf"),
		(source_root / "creature/actions/neigh.kf", "actions/neigh.kf"),
		(source_root / "creature/tether/head_shake.kf", "tether/head_shake.kf"),
		(source_root / "creature/tether/look.kf", "tether/look.kf"),
		(source_root / "creature/tether/look_opp.kf", "tether/look_opp.kf"),
		(source_root / "creature/tether/step.kf", "tether/step.kf"),
		(source_root / "creature/mtturnleft.kf", "mtturnleft.kf"),
		(source_root / "creature/mtturnright.kf", "mtturnright.kf"),
		(source_root / "creature/death.kf", "death.kf"),
		(source_root / "creature/mtdeath.kf", "mtdeath.kf"),
		(source_root / "creature/h2hdeath.kf", "h2hdeath.kf"),
		(source_root / "creature/recoil.kf", "recoil.kf"),
		(source_root / "creature/h2hrecoil.kf", "h2hrecoil.kf"),
	)
	for source, destination in listed:
		yield source, mod_root / "meshes/Drivables/HAP_Horse" / destination
	named = {destination for _, destination in listed}
	for _, output_name, *_ in ANIMATIONS:
		if output_name in named:
			continue
		yield (source_root / "creature" / output_name,
			mod_root / "meshes/Drivables/HAP_Horse" / output_name)
	for _, _, _, _, slug in COAT_VARIANTS:
		yield (
			source_root / "creature" / f"horse_{slug}.nif",
			mod_root / "meshes/Drivables/HAP_Horse" / f"horse_creature_{slug}.nif",
		)
	for filename in (*TEXTURE_PATHS,
			*(f"horse_body_{variant[4]}_d.dds" for variant in COAT_VARIANTS)):
		yield (
			source_root / "textures/drivables/hap_horse" / filename,
			mod_root / "textures/drivables/hap_horse" / filename,
		)
	yield (
		hitching_root / "hitching_post.nif",
		mod_root / "meshes/Drivables/HAP_Horse/hitching_post.nif",
	)
	for filename in ("hitching_post_d.dds", "hitching_post_n.dds"):
		yield (
			hitching_root / "textures/drivables/hap_horse" / filename,
			mod_root / "textures/drivables/hap_horse" / filename,
		)


def validate_assets(source_root, hitching_root, mod_root):
	for source, destination in asset_pairs(source_root, hitching_root, mod_root):
		if not source.is_file() or not destination.is_file():
			raise FileNotFoundError(f"missing deployed asset: {destination}")
		if sha256_file(source) != sha256_file(destination):
			raise RuntimeError(f"deployed asset differs: {destination}")


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--mod-root", type=Path, default=DEFAULT_MOD_ROOT)
	parser.add_argument("--source-root", type=Path, default=DEFAULT_SOURCE_ROOT)
	parser.add_argument("--hitching-root", type=Path, default=DEFAULT_HITCHING_ROOT)
	parser.add_argument("--check", action="store_true")
	args = parser.parse_args()
	mod_root = args.mod_root.resolve()
	source_root = args.source_root.resolve()
	hitching_root = args.hitching_root.resolve()
	report_path = source_root / "validation_report.json"
	animation_report_path = source_root / "animation_test_report.json"
	creature_report_path = source_root / "creature/creature_test_report.json"
	coat_texture_report_path = source_root / "coat_texture_report.json"
	coat_nif_report_path = source_root / "creature/coat_nif_report.json"
	hitching_report_path = hitching_root / "build_report.json"
	for path in (source_root / "horse.nif", source_root / "horse_idle.nif",
			source_root / "horse_walk.nif", report_path, animation_report_path,
			creature_report_path, coat_texture_report_path, coat_nif_report_path,
			hitching_root / "hitching_post.nif", hitching_report_path):
		if not path.is_file():
			raise FileNotFoundError(path)
	animation_report = json.loads(animation_report_path.read_text(encoding="utf-8"))
	if not animation_report.get("passed"):
		raise RuntimeError("horse animation test report does not pass")
	creature_report = json.loads(creature_report_path.read_text(encoding="utf-8"))
	if not creature_report.get("passed"):
		raise RuntimeError("horse creature test report does not pass")
	sound_editor_ids = {
		editor_id.rstrip(b"\0").decode("ascii")
		for _, editor_id, _, _ in SOUND_RECORDS
	}
	for animation in creature_report.get("animations", ()):
		for key in animation.get("text_keys", ()):
			value = key.get("value", "")
			if value.startswith("Sound: ") \
					and value[len("Sound: "):] not in sound_editor_ids:
				raise RuntimeError(f"unresolved HAP horse sound key: {value}")
	coat_texture_report = json.loads(
		coat_texture_report_path.read_text(encoding="utf-8"))
	if not coat_texture_report.get("passed"):
		raise RuntimeError("horse coat texture report does not pass")
	coat_nif_report = json.loads(coat_nif_report_path.read_text(encoding="utf-8"))
	if not coat_nif_report.get("passed"):
		raise RuntimeError("horse coat NIF report does not pass")
	creature_bounds = tuple(creature_report["bounds"])
	if len(creature_bounds) != 6 or any(
			value < -32768 or value > 32767 for value in creature_bounds):
		raise RuntimeError("horse creature bounds are invalid")
	for source, _ in asset_pairs(source_root, hitching_root, mod_root):
		if not source.is_file():
			raise FileNotFoundError(source)

	bounds = bounds_from_report(report_path)
	hitching_bounds = hitching_bounds_from_report(hitching_report_path)
	script_subrecords = build_script_subrecords()
	plugin_data = build_plugin(
		bounds, creature_bounds, hitching_bounds, script_subrecords)
	expected = validate_plugin(
		plugin_data, bounds, creature_bounds, hitching_bounds, script_subrecords)
	plugin_path = mod_root / PLUGIN_NAME

	if args.check:
		if not plugin_path.is_file():
			raise FileNotFoundError(plugin_path)
		actual = validate_plugin(
			plugin_path.read_bytes(), bounds, creature_bounds, hitching_bounds,
			script_subrecords)
		if actual != expected:
			raise RuntimeError("deployed TestHAPHorse.esp differs from the reproducible build")
		validate_assets(source_root, hitching_root, mod_root)
		print(f"HAP horse animation test passes: {plugin_path}")
		print("spawn: player.placeatme TestHAPHorseIdle")
		print("spawn: player.placeatme TestHAPHorseWalk")
		for _, editor_id, _, _, _ in ALL_CREATURE_VARIANTS:
			print(f"spawn: player.placeatme {editor_id[:-1].decode('ascii')}")
		print("spawn: player.placeatme TestHAPHorseHitchingPost")
		return

	if plugin_path.exists() and plugin_path.read_bytes() != plugin_data:
		backup = plugin_path.with_suffix(".esp.pre-hap.bak")
		if not backup.exists():
			shutil.copy2(plugin_path, backup)
	for source, destination in asset_pairs(source_root, hitching_root, mod_root):
		atomic_copy(source, destination)
	atomic_write(plugin_path, plugin_data)

	actual = validate_plugin(
		plugin_path.read_bytes(), bounds, creature_bounds, hitching_bounds,
		script_subrecords)
	if actual != expected:
		raise RuntimeError("deployed TestHAPHorse.esp failed final validation")
	validate_assets(source_root, hitching_root, mod_root)
	print(f"deployed HAP horse animation test: {plugin_path}")
	print("spawn: player.placeatme TestHAPHorseIdle")
	print("spawn: player.placeatme TestHAPHorseWalk")
	for _, editor_id, _, _, _ in ALL_CREATURE_VARIANTS:
		print(f"spawn: player.placeatme {editor_id[:-1].decode('ascii')}")
	print("spawn: player.placeatme TestHAPHorseHitchingPost")
	print(f"models: {mod_root / 'meshes/Drivables/HAP_Horse'}")


if __name__ == "__main__":
	main()
