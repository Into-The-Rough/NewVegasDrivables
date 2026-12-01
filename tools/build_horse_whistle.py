"""author a whistle from bind transforms and original pose targets, without a source KF."""
import argparse
import hashlib
import json
from pathlib import Path

import numpy as np
from scipy.spatial.transform import Rotation, Slerp
from pyffi.formats.nif import NifFormat

from extract_patrol_car import bsa_entries, extract
from validate_hap_rider_kf import load_nif

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT / "build/horse-whistle"
OUTPUT = ROOT / "assets/work/horse-whistle/SpecialIdle_DrvHorse_Whistle1st.kf"
SOURCES = {
	"skeleton.nif": "meshes\\characters\\_1stperson\\skeleton.nif",
	"righthand.nif": "meshes\\characters\\_male\\righthand.nif",
	"outfit.nif": "meshes\\armor\\vaultsuit\\m\\outfit.nif",
}
SUPPORT_BONES = ("Bip", "Bip01 Pelvis", "Bip01 Spine", "Bip01 Spine1",
	"Bip01 Spine2", "Bip01 Neck", "Bip01 R Clavicle")


def normalize(vector):
	vector = np.asarray(vector, dtype=float)
	return vector / np.linalg.norm(vector)


def aim(current, desired):
	return Rotation.align_vectors([normalize(desired)], [normalize(current)])[0].as_matrix()


def write_rotation(node, rotation):
	for row in range(3):
		for column in range(3):
			setattr(node.rotation, f"m_{row + 1}{column + 1}", float(rotation[column, row]))


class Rig:
	def __init__(self, path):
		self.data = load_nif(path)
		self.root = self.data.roots[0]
		self.nodes = {n.name.decode(): n for n in self.data.get_global_iterator()
			if isinstance(n, NifFormat.NiNode)}
		self.parent = {}
		for name, node in self.nodes.items():
			for child in node.children:
				if isinstance(child, NifFormat.NiNode):
					self.parent[child.name.decode()] = name
		self.bind = {name: np.array(n.rotation.as_list()).T for name, n in self.nodes.items()}
		self.bind_translation = {name: tuple(n.translation.as_list()) for name, n in self.nodes.items()}
		self.bind_scale = {name: n.scale for name, n in self.nodes.items()}

	def reset(self):
		for name, rotation in self.bind.items():
			write_rotation(self.nodes[name], rotation)
			self.nodes[name].translation.x, self.nodes[name].translation.y, self.nodes[name].translation.z = self.bind_translation[name]
			self.nodes[name].scale = self.bind_scale[name]

	def world(self, name):
		matrix = self.nodes[name].get_transform(self.root)
		return np.array(matrix.get_matrix_33().as_list()).T, np.array(matrix.get_translation().as_list())

	def orient(self, name, rotation):
		parent, _ = self.world(self.parent[name])
		write_rotation(self.nodes[name], parent.T @ rotation)

	def point_bone(self, name, child, target):
		rotation, origin = self.world(name)
		_, end = self.world(child)
		self.orient(name, aim(end - origin, target - origin) @ rotation)

	def arm(self, wrist, pole):
		upper, fore, hand = ("Bip01 R " + suffix for suffix in ("UpperArm", "Forearm", "Hand"))
		_, shoulder = self.world(upper)
		_, elbow = self.world(fore)
		_, end = self.world(hand)
		a, b = np.linalg.norm(elbow - shoulder), np.linalg.norm(end - elbow)
		distance = np.linalg.norm(wrist - shoulder)
		if not abs(a - b) + 0.01 < distance < a + b - 0.01:
			raise RuntimeError("authored wrist is outside the arm's reach")
		direction = normalize(wrist - shoulder)
		along = (a*a - b*b + distance*distance) / (2*distance)
		side = pole - shoulder
		side = normalize(side - direction * np.dot(side, direction))
		elbow = shoulder + along * direction + np.sqrt(a*a - along*along) * side
		self.point_bone(upper, fore, elbow)
		self.point_bone(fore, hand, wrist)


def hand_rotation(direction):
	x = normalize(direction)
	z = np.array([1.0, 0.0, 0.0])
	z = normalize(z - x * np.dot(z, x))
	y = np.cross(z, x)
	return np.column_stack((x, y, z))


def mix_pose(poses, time):
	for a, b in zip(poses, poses[1:]):
		if time <= b["time"] + 1e-8:
			u = np.clip((time - a["time"]) / (b["time"] - a["time"]), 0, 1)
			u = u*u*(3 - 2*u)
			wrist = (1-u)*np.array(a["wrist"]) + u*np.array(b["wrist"])
			rotations = Rotation.from_matrix([hand_rotation(a["direction"]), hand_rotation(b["direction"])])
			rotation = Slerp([0, 1], rotations)(u).as_matrix()
			return wrist, rotation, (1-u)*a["gesture"] + u*b["gesture"]
	raise ValueError(time)


def pose(rig, settings, time):
	rig.reset()
	wrist, rotation, gesture = mix_pose(settings["poses"], time)
	rig.arm(wrist, np.array(settings["elbow_pole"]))
	_, elbow = rig.world("Bip01 R Forearm")
	preferred = rotation @ rig.bind["Bip01 R Hand"].T
	rig.orient("Bip01 R Forearm", aim(preferred[:, 0], wrist - elbow) @ preferred)
	rig.orient("Bip01 R Hand", rotation)
	for digit, curls in settings["finger_curl_degrees"].items():
		for joint, angle in zip(("", "1", "2"), curls):
			name = "Bip01 R Finger" + digit + joint
			curl = (1-gesture)*12 + gesture*angle
			write_rotation(rig.nodes[name], rig.bind[name] @ Rotation.from_euler("z", curl, degrees=True).as_matrix())
	name = "Bip01 R Thumb1"
	neutral = rig.bind[name]
	desired = normalize(settings["thumb_direction"])
	target = aim(neutral[:, 0], desired) @ neutral
	write_rotation(rig.nodes[name], Slerp([0, 1], Rotation.from_matrix([neutral, target]))(gesture).as_matrix())
	for name, angle in zip(("Bip01 R Thumb11", "Bip01 R Thumb12"), settings["thumb_curl_degrees"]):
		write_rotation(rig.nodes[name], rig.bind[name] @ Rotation.from_euler("z", gesture*angle, degrees=True).as_matrix())
	return float(np.linalg.norm(rig.world("Bip01 R Hand")[1] - wrist))


def controls(rig):
	return [name for name in rig.nodes if name.startswith("Bip01 R ")
		and any(name.removeprefix("Bip01 R ").startswith(prefix)
			for prefix in ("UpperArm", "Forearm", "Hand", "Finger", "Thumb"))] + list(SUPPORT_BONES)


def build(rig, settings, output, *, pose_function=pose, controlled_names=None,
	sequence_name=b"SpecialIdle_DrvHorse_Whistle1st"):
	times = np.linspace(0, settings["duration"], round(settings["duration"] * settings["sample_hz"]) + 1)
	names = controls(rig) if controlled_names is None else controlled_names
	rotations = {name: [] for name in names}
	errors = []
	for time in times:
		errors.append(pose_function(rig, settings, time))
		for name in names:
			q = Rotation.from_matrix(np.array(rig.nodes[name].rotation.as_list()).T).as_quat()
			if rotations[name] and np.dot(rotations[name][-1], q) < 0:
				q = -q
			rotations[name].append(q)
	data = NifFormat.Data(version=0x14020007, user_version=11, user_version_2=34)
	data.header.endian_type = 1
	s = NifFormat.NiControllerSequence()
	data.roots = [s]
	s.name = sequence_name
	s.target_name = b"Bip01"
	s.unknown_int_1 = 1
	s.start_time, s.stop_time, s.frequency, s.weight = 0, settings["duration"], 1, 1
	s.cycle_type = NifFormat.CycleType.CYCLECLAMP
	s.text_keys = NifFormat.NiTextKeyExtraData()
	keys = ((0, b"start"), (0, b"BlendIn: 5"), (0, b"BlendOut: 5"), (settings["duration"], b"end"))
	s.text_keys.num_text_keys = len(keys)
	s.text_keys.text_keys.update_size()
	for key, (time, value) in zip(s.text_keys.text_keys, keys):
		key.time, key.value = time, value
	s.num_controlled_blocks = len(names)
	s.controlled_blocks.update_size()
	for link, name in zip(s.controlled_blocks, names):
		link.set_node_name(name.encode())
		link.set_controller_type(b"NiTransformController")
		link.priority = 90
		ip = NifFormat.NiTransformInterpolator()
		link.interpolator = ip
		ip.translation = rig.nodes[name].translation
		ip.scale = rig.nodes[name].scale
		q = rotations[name][0]
		ip.rotation.x, ip.rotation.y, ip.rotation.z, ip.rotation.w = q
		ip.data = NifFormat.NiTransformData()
		ip.data.rotation_type = NifFormat.KeyType.LINEARKEY
		ip.data.num_rotation_keys = len(times)
		ip.data.quaternion_keys.update_size()
		for key, time, q in zip(ip.data.quaternion_keys, times, rotations[name]):
			key.time = float(time)
			key.value.x, key.value.y, key.value.z, key.value.w = q
	output.parent.mkdir(parents=True, exist_ok=True)
	with output.open("wb") as f:
		data.write(f)
	return {"duration": settings["duration"], "samples": len(times), "controls": names,
		"max_wrist_error": max(errors), "output_sha256": hashlib.sha256(output.read_bytes()).hexdigest()}


def prepare_sources(bsa):
	data = bsa.read_bytes()
	entries, flags = bsa_entries(data)
	paths = WORK / "sources"
	paths.mkdir(parents=True, exist_ok=True)
	manifest = {}
	for name, source in SOURCES.items():
		blob = extract(data, entries, flags, source)
		(paths / name).write_bytes(blob)
		manifest[name] = {"bsa_entry": source, "sha256": hashlib.sha256(blob).hexdigest()}
	(paths / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n")


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--bsa", type=Path)
	parser.add_argument("--output", type=Path, default=OUTPUT)
	args = parser.parse_args()
	if args.bsa:
		prepare_sources(args.bsa)
	settings = json.loads(Path(__file__).with_name("horse_whistle_pose.json").read_text())
	rig = Rig(WORK / "sources/skeleton.nif")
	report = build(rig, settings, args.output)
	(WORK / "build.json").write_text(json.dumps(report, indent=2) + "\n")
	print(json.dumps(report, indent=2))


if __name__ == "__main__":
	main()
