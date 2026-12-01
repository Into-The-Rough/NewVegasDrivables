#!/usr/bin/env python3
"""add the hopper rider's hand and foot sockets under RotControl."""
import os
import sys

#pyffi's block order follows set iteration, a fixed seed keeps the written bytes stable
if os.environ.get("PYTHONHASHSEED") != "0":
	os.execve(sys.executable, [sys.executable, *sys.argv], dict(os.environ, PYTHONHASHSEED="0"))

import numpy as np
from pyffi.formats.nif import NifFormat

#the rig is the source build_special_onebody.py rebuilds the one-body model from
MODELS = ("mod/meshes/drivables/hopper/skeleton.nif", "mod/meshes/drivables/hopper/hopper_onebody.nif")
#the handle's top bar spans x -3.6 to 3.6, y -4.7 to 4.9, z 70 to 72, the fists close over it in a shallow v,
#each turned 20 degrees inward to meet its forearm, with the knuckles past its front edge,
#each grip socket is the wrist and carries the hand bone's rotation
WRIST = (-2.3, 4.9, 74.2)
FINGERS = (0.94, -0.342, -0.15)
PALM = (0.0, 0.0, -1.0)
#hand bone axes in the vanilla _male skeleton, the right hand mirrors z
HAND_FINGERS = (0.988746, -0.086386, -0.122142)
HAND_PALM = (0.071440, 0.989973, -0.121857)
#the ball is centred on 0/0/28.3 with radius 27.3, the seated knees sit near 16.6/19/59 and the shin is 29 long,
#the driver footrest pose puts the ankle 3.5 above and 4.5 behind each socket, clear of the ball by 6
FOOTREST = (25.5, 27.0, 27.5)


def unit(v):
	v = np.array(v, dtype=float)
	return v / np.linalg.norm(v)


def basis(fingers, palm):
	fingers = unit(fingers)
	palm = unit(np.array(palm, dtype=float) - fingers * np.dot(palm, fingers))
	return np.column_stack([fingers, palm, np.cross(fingers, palm)])


def hand_rotation(mirror):
	flip = np.array([1.0, 1.0, mirror])
	local = basis(np.array(HAND_FINGERS) * flip, np.array(HAND_PALM) * flip)
	world = basis(np.array(FINGERS) * np.array([1.0, mirror, 1.0]), np.array(PALM) * np.array([1.0, mirror, 1.0]))
	return world @ local.T


def socket(frame, existing, name, translation, rotation=None):
	node = existing.get(name)
	if node is None:
		node = NifFormat.NiNode()
		node.name = name.encode()
		node.scale = 1.0
		node.flags = 14
		count = frame.num_children
		frame.num_children = count + 1
		frame.children.update_size()
		frame.children[count] = node
	node.translation.x, node.translation.y, node.translation.z = translation
	node.rotation.set_identity()
	if rotation is not None:
		for row in range(3):
			for col in range(3):
				setattr(node.rotation, f"m_{col + 1}{row + 1}", float(rotation[row][col]))
	print(f"{name} frame-local ({translation[0]:.1f}, {translation[1]:.1f}, {translation[2]:.1f})")


def add_sockets(model):
	data = NifFormat.Data()
	with open(model, "rb") as stream:
		data.inspect(stream)
		stream.seek(0)
		data.read(stream)
	frame = next((block for block in data.get_global_iterator()
		if isinstance(block, NifFormat.NiNode) and block.name == b"RotControl"), None)
	assert frame is not None, "RotControl node missing"
	existing = {child.name.decode(): child for child in frame.children if child is not None and child.name}
	for side, mirror in (("L", 1.0), ("R", -1.0)):
		socket(frame, existing, f"DrvGrip{side}", (WRIST[0], WRIST[1] * mirror, WRIST[2]), hand_rotation(mirror))
		socket(frame, existing, f"DrvFootrest{side}", (FOOTREST[0], FOOTREST[1] * mirror, FOOTREST[2]))
	with open(model, "wb") as stream:
		data.write(stream)
	print(f"wrote {model}")


def main():
	for model in MODELS:
		add_sockets(model)


if __name__ == "__main__":
	main()
