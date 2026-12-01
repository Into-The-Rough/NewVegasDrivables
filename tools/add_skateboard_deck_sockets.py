#!/usr/bin/env python3
"""add BicyclePedalL/R stance sockets under Body in the skateboard skeleton.

deck top z 8.6, trucks at x +/-14.6. front foot L over the front truck, rear
foot R over the rear truck, centred across the deck. static sockets, the full
leg solve plants the feet and follows deck pitch and lean.
"""
import numpy as np
from pyffi.formats.nif import NifFormat

SKELETON = "mod/meshes/drivables/skateboard/skeleton.nif"
STANCE_MODEL = {"L": np.array([13.0, 0.0, 8.6]), "R": np.array([-15.0, 0.0, 8.6])}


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
	body = None
	body_world = None

	def walk(n, parent):
		nonlocal body, body_world
		if not hasattr(n, "name"):
			return
		w = parent @ mat(n)
		nm = n.name.decode() if isinstance(n.name, bytes) else n.name
		if nm == "Body" and type(n).__name__ == "NiNode":
			body, body_world = n, w
		for c in getattr(n, "children", []) or []:
			if c is not None:
				walk(c, w)

	for root in data.roots:
		walk(root, np.eye(4))
	assert body is not None, "Body node missing"
	existing = {c.name.decode() for c in body.children if c is not None}
	inv = np.linalg.inv(body_world)
	for side, stance in STANCE_MODEL.items():
		name = f"BicyclePedal{side}"
		world = np.append(model_to_actor(stance), 1.0)
		local = inv @ world
		if name in existing:
			node = next(c for c in body.children if c is not None and c.name.decode() == name)
			node.translation.x, node.translation.y, node.translation.z = local[:3]
			print(f"{name} updated body-local ({local[0]:.3f}, {local[1]:.3f}, {local[2]:.3f})")
			continue
		node = NifFormat.NiNode()
		node.name = name.encode()
		node.translation.x, node.translation.y, node.translation.z = local[:3]
		node.rotation.set_identity()
		node.scale = 1.0
		node.flags = 14
		count = body.num_children
		body.num_children = count + 1
		body.children.update_size()
		body.children[count] = node
		print(f"{name} body-local ({local[0]:.3f}, {local[1]:.3f}, {local[2]:.3f})")

	with open(SKELETON, "wb") as stream:
		data.write(stream)
	print(f"wrote {SKELETON}")


if __name__ == "__main__":
	main()
