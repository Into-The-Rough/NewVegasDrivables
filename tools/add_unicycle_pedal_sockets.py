#!/usr/bin/env python3
"""add BicyclePedalL/R socket nodes as Crank children in the unicycle skeleton.

pedal platform centres measured from the UnicycleCrank shape at rest, model
frame, crank pivot (0, 0, 28). the runtime leg solve keys on these node names,
so the unicycle rides the same pedal-follow path as the bicycle.
"""
import numpy as np
from pyffi.formats.nif import NifFormat

SKELETON = "mod/meshes/drivables/unicycle/skeleton.nif"
CRANK_PIVOT = np.array([0.0, 0.0, 28.0])
#platform centres pulled 3 in, the wide crank mesh reads wider than the true pedal line
PEDALS_MODEL = {"L": np.array([-7.44, 11.73, 36.68]), "R": np.array([8.08, -11.16, 19.43])}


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
	for side, spindle_model in PEDALS_MODEL.items():
		name = f"BicyclePedal{side}"
		world = np.append(model_to_actor(spindle_model), 1.0)
		local = inv @ world
		if name in existing:
			node = next(c for c in crank.children if c is not None and c.name.decode() == name)
			node.translation.x, node.translation.y, node.translation.z = local[:3]
			print(f"{name} updated crank-local ({local[0]:.3f}, {local[1]:.3f}, {local[2]:.3f})")
			continue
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
		print(f"{name} crank-local ({local[0]:.3f}, {local[1]:.3f}, {local[2]:.3f})")

	with open(SKELETON, "wb") as stream:
		data.write(stream)
	print(f"wrote {SKELETON}")


if __name__ == "__main__":
	main()
