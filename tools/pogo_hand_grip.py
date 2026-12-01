import argparse
import io
import os
from pathlib import Path

import numpy as np
from scipy.spatial.transform import Rotation
from pyffi.formats.nif import NifFormat

from author_motorcycle_grips import AXIS, palm_offset
from bsa_archive import BSAReader
from build_bicycle_hand_grip import ARCHIVE, native_grip
from validate_motorcycle_rider_kf import animation_pose, load_nif

ROOT = Path(__file__).resolve().parents[1]
RIDER = ROOT / "mod/meshes/characters/_male/idleanims/drivables/SpecialIdle_DrvPogoRider.kf"


def bone_frames(skeleton, sequence):
	pose = animation_pose(skeleton, sequence)

	def frame(name):
		rotation, position = pose(name.encode())
		matrix = np.eye(4)
		matrix[:3, :3] = AXIS @ rotation
		matrix[:3, 3] = AXIS @ position
		return matrix

	return frame


def author_sockets(root):
	archive = BSAReader(os.environ.get("MESH_BSA", ARCHIVE))
	skeleton = NifFormat.Data()
	skeleton.read(io.BytesIO(archive.extract("meshes/characters/_male/skeleton.nif")))
	frame = bone_frames(skeleton, load_nif(RIDER).roots[0])
	parent = next(n for n in root.tree() if getattr(n, "name", None) == b"RotControl")
	nodes = {child.name: child for child in parent.children if child}
	for side, bar in (("L", b"PogoGripR"), ("R", b"PogoGripL")):
		centre = np.array(nodes[bar].translation.as_list())
		rotation = frame(f"Bip01 {side} Hand")[:3, :3]
		wrist = centre - rotation @ palm_offset(frame, side)
		node = NifFormat.NiNode()
		node.name = f"DrvGrip{side}".encode()
		node.flags = 14
		node.scale = 1
		for row in range(3):
			for col in range(3):
				setattr(node.rotation, f"m_{col+1}{row+1}", float(rotation[row, col]))
		node.translation.x, node.translation.y, node.translation.z = wrist
		parent.add_child(node)


def prepare(template, skeleton, archive, output):
	data = load_nif(template)
	sequence = data.roots[0]
	player = load_nif(skeleton)
	pose = animation_pose(player, sequence)
	rotations, _ = native_grip(archive)
	for side in ("L", "R"):
		#native finger axis points forward, palm faces down, wrists pitch toward the bar
		sign = 1 if side == "L" else -1
		fingers = np.array([0.988746, -0.086386, -0.122142 * sign])
		palm = np.array([0.071440, 0.989973, -0.121857 * sign])
		local = Rotation.from_matrix(np.column_stack((fingers, palm, np.cross(fingers, palm))))
		world = Rotation.from_euler("y", 16, degrees=True).as_matrix() @ np.array([
			[1, 0, 0], [0, 0, 1], [0, -1, 0]])
		parent, _ = pose(f"Bip01 {side} Forearm".encode())
		rotations[f"Bip01 {side} Hand"] = np.array(parent).T @ AXIS.T @ world @ local.as_matrix().T
	for link in sequence.controlled_blocks:
		name = link.get_node_name().decode()
		if name in rotations:
			values = Rotation.from_matrix(rotations[name]).as_quat()
			interpolator = link.interpolator
			for q in [interpolator.rotation, *(key.value for key in interpolator.data.quaternion_keys)]:
				q.x, q.y, q.z, q.w = values
	with open(output, "wb") as stream:
		data.write(stream)
	bsa = BSAReader(archive)
	Path(output).with_name("headhuman.nif").write_bytes(bsa.extract("meshes/characters/head/headhuman.nif"))
	for hand in ("lefthand", "righthand"):
		Path(output).with_name(hand + ".nif").write_bytes(bsa.extract(f"meshes/characters/_male/{hand}.nif"))


if __name__ == "__main__":
	parser = argparse.ArgumentParser()
	for name in ("template", "skeleton", "archive", "output"):
		parser.add_argument("--" + name, required=True)
	prepare(**vars(parser.parse_args()))
