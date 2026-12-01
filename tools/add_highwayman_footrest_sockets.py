#!/usr/bin/env python3
"""add the Highwayman's driver foot targets under Body."""
import numpy as np
from pyffi.formats.nif import NifFormat

SKELETON = "mod/meshes/drivables/highwayman/skeleton.nif"
FOOTRESTS_MODEL = {
	"L": np.array([45.0, 48.0, 23.0]),
	"R": np.array([45.0, 28.0, 23.0]),
}


def model_to_actor(point):
	return np.array([-point[1], point[0], point[2]])


def matrix(node):
	result = np.eye(4)
	rotation = node.rotation
	result[:3, :3] = np.array([
		[rotation.m_11, rotation.m_12, rotation.m_13],
		[rotation.m_21, rotation.m_22, rotation.m_23],
		[rotation.m_31, rotation.m_32, rotation.m_33],
	]).T * getattr(node, "scale", 1.0)
	result[:3, 3] = [node.translation.x, node.translation.y, node.translation.z]
	return result


def main():
	data = NifFormat.Data()
	with open(SKELETON, "rb") as stream:
		data.inspect(stream)
		stream.seek(0)
		data.read(stream)
	body = None
	body_world = None

	def walk(node, parent):
		nonlocal body, body_world
		if not hasattr(node, "name"):
			return
		world = parent @ matrix(node)
		name = node.name.decode() if isinstance(node.name, bytes) else node.name
		if name == "Body" and isinstance(node, NifFormat.NiNode):
			body, body_world = node, world
		for child in getattr(node, "children", []) or []:
			if child is not None:
				walk(child, world)

	for root in data.roots:
		walk(root, np.eye(4))
	assert body is not None, "Body node missing"
	existing = {
		child.name.decode(): child
		for child in body.children if child is not None and child.name
	}
	body_inverse = np.linalg.inv(body_world)
	for side, footrest in FOOTRESTS_MODEL.items():
		name = f"DrvFootrest{side}"
		world = np.append(model_to_actor(footrest), 1.0)
		local = body_inverse @ world
		node = existing.get(name)
		if node is None:
			node = NifFormat.NiNode()
			node.name = name.encode()
			node.rotation.set_identity()
			node.scale = 1.0
			node.flags = 14
			count = body.num_children
			body.num_children = count + 1
			body.children.update_size()
			body.children[count] = node
		node.translation.x, node.translation.y, node.translation.z = local[:3]
		print(f"{name} body-local ({local[0]:.3f}, {local[1]:.3f}, {local[2]:.3f})")

	with open(SKELETON, "wb") as stream:
		data.write(stream)
	print(f"wrote {SKELETON}")


if __name__ == "__main__":
	main()
