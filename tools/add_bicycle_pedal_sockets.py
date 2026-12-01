#!/usr/bin/env python3
"""add BicyclePedalL/R socket nodes as Crank children in the bicycle skeleton.

pedal spindles measured from Crank_Geometry slab clusters in rusty_bicycle.nif:
rest-pose spindle = crank pivot + 13.36 along the arm direction, pedal
centre-line at model y +/-7. sockets ride the crank rotation the runtime
applies, so their world transforms are live pedal targets, like the grips.
"""
import numpy as np
from pyffi.formats.nif import NifFormat

SKELETON = "assets/game/rusty-bicycle/meshes/drivables/bicycle/skeleton.nif"
CRANK_PIVOT = np.array([-8.4804, 0.0, 20.0797])
CRANK_ARM = 13.36
#unit arm directions in the model xz plane at the authored rest pose
ARM_DIR = {"L": np.array([0.761, 0.0, -0.649]), "R": np.array([-0.620, 0.0, 0.785])}
PEDAL_Y = {"L": 7.0, "R": -7.0}


def model_to_actor(p):
	return np.array([-p[1], p[0], p[2]])


def mat(n):
	m = np.eye(4)
	r, t, s = n.rotation, n.translation, getattr(n, "scale", 1.0)
	m[:3, :3] = np.array([[r.m_11, r.m_12, r.m_13], [r.m_21, r.m_22, r.m_23],
		[r.m_31, r.m_32, r.m_33]]).T * s
	m[:3, 3] = [t.x, t.y, t.z]
	return m


def main():
	data = NifFormat.Data()
	with open(SKELETON, "rb") as stream:
		data.inspect(stream)
		stream.seek(0)
		data.read(stream)

	crank = None
	crank_world = None

	def walk(n, parent):
		nonlocal crank, crank_world
		if not hasattr(n, "name"):
			return
		w = parent @ mat(n)
		nm = n.name.decode() if isinstance(n.name, bytes) else n.name
		if nm == "Crank" and type(n).__name__ == "NiNode":
			crank, crank_world = n, w
		for c in getattr(n, "children", []) or []:
			if c is not None:
				walk(c, w)

	for root in data.roots:
		walk(root, np.eye(4))
	assert crank is not None, "Crank node missing"
	existing = {c.name.decode() for c in crank.children if c is not None}
	inv = np.linalg.inv(crank_world)
	for side in ("L", "R"):
		name = f"BicyclePedal{side}"
		if name in existing:
			print(f"{name} already present, skipping")
			continue
		spindle_model = CRANK_PIVOT + ARM_DIR[side] * CRANK_ARM
		spindle_model[1] = PEDAL_Y[side]
		world = np.append(model_to_actor(spindle_model), 1.0)
		local = inv @ world
		node = NifFormat.NiNode()
		node.name = name.encode()
		node.translation.x, node.translation.y, node.translation.z = local[:3]
		node.rotation.set_identity()
		node.scale = 1.0
		node.flags = 14
		count = crank.num_children
		crank.num_children = count + 1
		crank.children.update_size()
		crank.children[count] = node
		print(f"{name} crank-local ({local[0]:.3f}, {local[1]:.3f}, {local[2]:.3f}) "
			f"model rest ({spindle_model[0]:.2f}, {spindle_model[1]:.2f}, {spindle_model[2]:.2f})")

	with open(SKELETON, "wb") as stream:
		data.write(stream)
	print(f"wrote {SKELETON}")


if __name__ == "__main__":
	main()
