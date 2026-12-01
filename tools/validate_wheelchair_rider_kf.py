import argparse
import math

from pyffi.formats.nif import NifFormat


SEQUENCE = b"SpecialIdle_DrvWheelchairRider"
NON_ACCUM = b"Bip01 NonAccum"
ROOT = b"Bip01"
IDLE_DURATION = 2.0
CHAIR_ROOT_HEIGHT = 36.8496
SEAT = [-10.0, 0.0, 22.0]


def load_nif(path):
	data = NifFormat.Data()
	with open(path, "rb") as stream:
		data.inspect(stream)
		stream.seek(0)
		data.read(stream)
	return data


def close(actual, expected, tolerance=0.001):
	return abs(actual - expected) <= tolerance


def require_vector(actual, expected, name, tolerance=0.001):
	if len(actual) != 3 or not all(
		close(value, wanted, tolerance) for value, wanted in zip(actual, expected)):
		raise RuntimeError(f"unexpected {name}: {actual!r}")


def matrix_multiply(left, right):
	return [[sum(left[row][index] * right[index][column] for index in range(3))
		for column in range(3)] for row in range(3)]


def matrix_vector(matrix, vector):
	return [sum(matrix[row][index] * vector[index] for index in range(3))
		for row in range(3)]


def quaternion_matrix(quaternion):
	w, x, y, z = quaternion.w, quaternion.x, quaternion.y, quaternion.z
	return [
		[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
		[2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
		[2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)],
	]


def add(left, right):
	return [a + b for a, b in zip(left, right)]


def engine_z_rotation(point, angle):
	x, y, z = point
	c = math.cos(angle)
	s = math.sin(angle)
	return [c * x + s * y, -s * x + c * y, z]


def engine_vehicle_point(point, pivot, seat):
	delta = [value - origin for value, origin in zip(point, pivot)]
	rotated = engine_z_rotation(delta, math.pi * 0.5)
	return [origin + value for origin, value in zip(seat, rotated)]


def animation_pose(skeleton, sequence, animated=True):
	nodes = {
		block.name: block for block in skeleton.get_global_iterator()
		if isinstance(block, NifFormat.NiAVObject) and block.name
	}
	parents = {}
	for parent in nodes.values():
		if not isinstance(parent, NifFormat.NiNode):
			continue
		for child in parent.children:
			if child:
				parents[child.name] = parent.name
	links = {link.get_node_name(): link for link in sequence.controlled_blocks}
	cache = {}

	def evaluate(name):
		if name in cache:
			return cache[name]
		node = nodes[name]
		rotation = [list(row) for row in node.rotation.as_list()]
		translation = [node.translation.x, node.translation.y, node.translation.z]
		if animated and name in links:
			interpolator = links[name].interpolator
			if interpolator.data and interpolator.data.num_rotation_keys:
				rotation = quaternion_matrix(
					interpolator.data.quaternion_keys[0].value)
			else:
				rotation = quaternion_matrix(interpolator.rotation)
			if interpolator.data and interpolator.data.translations.num_keys:
				value = interpolator.data.translations.keys[0].value
				candidate = [value.x, value.y, value.z]
			else:
				candidate = [
					interpolator.translation.x, interpolator.translation.y,
					interpolator.translation.z,
				]
			if all(math.isfinite(value) and abs(value) < 1e20 for value in candidate):
				translation = candidate
		if name == NON_ACCUM:
			parent_rotation = [
				[1.0, 0.0, 0.0], [0.0, 1.0, 0.0], [0.0, 0.0, 1.0]]
			parent_translation = [0.0, 0.0, 0.0]
		elif name in parents:
			parent_rotation, parent_translation = evaluate(parents[name])
		else:
			parent_rotation = [
				[1.0, 0.0, 0.0], [0.0, 1.0, 0.0], [0.0, 0.0, 1.0]]
			parent_translation = [0.0, 0.0, 0.0]
		world_rotation = matrix_multiply(parent_rotation, rotation)
		world_translation = add(
			parent_translation, matrix_vector(parent_rotation, translation))
		cache[name] = world_rotation, world_translation
		return cache[name]

	return evaluate


def connected_bounds(shape):
	triangles = shape.data.get_triangles()
	unique = {}
	vertex_map = []
	for point in shape.data.vertices:
		key = round(point.x, 4), round(point.y, 4), round(point.z, 4)
		vertex_map.append(unique.setdefault(key, len(unique)))
	coordinates = [None] * len(unique)
	for point, index in unique.items():
		coordinates[index] = point
	adjacency = [set() for _ in coordinates]
	used = set()
	for triangle in triangles:
		a, b, c = [vertex_map[index] for index in triangle]
		used.update((a, b, c))
		adjacency[a].update((b, c))
		adjacency[b].update((a, c))
		adjacency[c].update((a, b))
	result = []
	seen = set()
	for start in sorted(used):
		if start in seen:
			continue
		pending = [start]
		seen.add(start)
		indices = []
		while pending:
			index = pending.pop()
			indices.append(index)
			for neighbour in adjacency[index]:
				if neighbour not in seen:
					seen.add(neighbour)
					pending.append(neighbour)
		points = [coordinates[index] for index in indices]
		result.append([
			min(point[0] for point in points), max(point[0] for point in points),
			min(point[1] for point in points), max(point[1] for point in points),
			min(point[2] for point in points), max(point[2] for point in points),
		])
	return result


def footplates(wheelchair):
	body = next((block for block in wheelchair.get_global_iterator()
		if isinstance(block, NifFormat.NiTriShape) and block.name == b"WheelchairBody"), None)
	if not body or not body.data:
		raise RuntimeError("wheelchair body geometry is missing")
	candidates = [bounds for bounds in connected_bounds(body)
		if bounds[0] > 35.0 and bounds[1] > 50.0
		and 10.0 < bounds[4] < 20.0 and 20.0 < bounds[5] < 25.0
		and (bounds[2] > 10.0 or bounds[3] < -10.0)]
	if len(candidates) != 2:
		raise RuntimeError(f"expected two wheelchair footplates, found {candidates!r}")
	return {"L" if bounds[3] < 0 else "R": bounds for bounds in candidates}


def within(value, minimum, maximum, tolerance=0.0):
	return minimum - tolerance <= value <= maximum + tolerance


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--kf", required=True)
	parser.add_argument("--template", required=True)
	parser.add_argument("--skeleton", required=True)
	parser.add_argument("--wheelchair", required=True)
	args = parser.parse_args()

	animation = load_nif(args.kf)
	template = load_nif(args.template)
	skeleton = load_nif(args.skeleton)
	wheelchair = load_nif(args.wheelchair)
	if animation.version != 0x14020007:
		raise RuntimeError(f"unexpected KF version {animation.version:#x}")
	if len(animation.roots) != 1 or not isinstance(
		animation.roots[0], NifFormat.NiControllerSequence):
		raise RuntimeError("wheelchair KF must contain one NiControllerSequence")
	sequence = animation.roots[0]
	if sequence.name != SEQUENCE:
		raise RuntimeError(f"unexpected sequence name {sequence.name!r}")
	if sequence.cycle_type != NifFormat.CycleType.CYCLELOOP:
		raise RuntimeError("wheelchair sequence must loop")
	if not close(sequence.start_time, 0.0) or not close(sequence.stop_time, IDLE_DURATION):
		raise RuntimeError("wheelchair sequence must span 0..600")

	names = [link.get_node_name() for link in sequence.controlled_blocks]
	template_names = [link.get_node_name() for link in template.roots[0].controlled_blocks]
	if (names != [ROOT] + template_names or len(names) != 63
		or len(set(names)) != len(names)):
		raise RuntimeError("wheelchair controls do not match the body template plus root")
	for forbidden in (b"Camera1st", b"Camera3rd", b"Weapon"):
		if forbidden in names:
			raise RuntimeError(f"wheelchair KF contains forbidden control {forbidden!r}")

	for link in sequence.controlled_blocks:
		name = link.get_node_name()
		expected_priority = 0 if name == NON_ACCUM else 90
		if link.priority != expected_priority:
			raise RuntimeError(f"unexpected priority for {name!r}: {link.priority}")
		interpolator = link.interpolator
		if not isinstance(interpolator, NifFormat.NiTransformInterpolator):
			raise RuntimeError(f"unsupported interpolator for {name!r}")
		data = interpolator.data
		if not data or data.num_rotation_keys != 2:
			raise RuntimeError(f"{name!r} does not have two rotation keys")
		if not close(data.quaternion_keys[0].time, 0.0) or not close(
			data.quaternion_keys[1].time, IDLE_DURATION):
			raise RuntimeError(f"unexpected rotation key times for {name!r}")
		if data.scales.num_keys:
			raise RuntimeError(f"{name!r} contains animated scale")
		if name == NON_ACCUM:
			if data.translations.num_keys != 2:
				raise RuntimeError("NonAccum must retain its two chair-height translation keys")
			for key, time in zip(data.translations.keys, (0.0, IDLE_DURATION)):
				if (not close(key.time, time) or abs(key.value.x) > 0.01
					or abs(key.value.y) > 0.01
					or not close(key.value.z, CHAIR_ROOT_HEIGHT, 0.01)):
					raise RuntimeError("NonAccum chair-height translation is invalid")
		elif data.translations.num_keys:
			raise RuntimeError(f"{name!r} contains animated translation")
		values = (
			interpolator.rotation.w, interpolator.rotation.x,
			interpolator.rotation.y, interpolator.rotation.z,
			interpolator.translation.x, interpolator.translation.y,
			interpolator.translation.z, interpolator.scale,
		)
		if not all(math.isfinite(value) for value in values):
			raise RuntimeError(f"{name!r} contains non-finite transforms")
		if name == NON_ACCUM and max(abs(value) for value in (
			interpolator.translation.x, interpolator.translation.y,
			interpolator.translation.z)) > 0.01:
			raise RuntimeError("unexpected NonAccum height")

	require_vector(
		engine_z_rotation([1.0, 0.0, 0.0], math.pi * 0.5),
		[0.0, -1.0, 0.0], "engine +90 degree X axis")
	require_vector(
		engine_z_rotation([0.0, 1.0, 0.0], math.pi * 0.5),
		[1.0, 0.0, 0.0], "engine +90 degree Y axis")
	pose = animation_pose(skeleton, sequence)
	plates = footplates(wheelchair)
	points = {}
	for side in ("L", "R"):
		prefix = b"Bip01 " + side.encode("ascii")
		for joint, suffix in (("hip", b" Thigh"), ("knee", b" Calf"),
			("ankle", b" Foot"), ("toe", b" Toe0")):
			points[(side, joint)] = engine_vehicle_point(
				pose(prefix + suffix)[1], [0.0, 0.0, 0.0], SEAT)
		plate = plates[side]
		ankle = points[(side, "ankle")]
		toe = points[(side, "toe")]
		if not (within(toe[0], plate[0], plate[1], 1.0)
			and within(toe[1], plate[2], plate[3], 1.0)
			and abs(toe[2] - plate[5]) <= 2.0):
			raise RuntimeError(
				f"{side} toe does not meet footplate: toe={toe!r}, plate={plate!r}")
		if not (within(ankle[0], plate[0] - 9.0, plate[0] + 2.0)
			and within(ankle[1], plate[2], plate[3], 2.0)
			and 3.0 <= ankle[2] - plate[5] <= 9.0):
			raise RuntimeError(
				f"{side} ankle is not behind footplate: ankle={ankle!r}, plate={plate!r}")
		hip = points[(side, "hip")]
		knee = points[(side, "knee")]
		if not (ankle[0] - 35.0 <= knee[0] <= ankle[0] - 10.0
			and ankle[2] + 4.0 <= knee[2] <= hip[2] - 4.0):
			raise RuntimeError(
				f"{side} knee is not in a seated bend: hip={hip!r}, knee={knee!r}, ankle={ankle!r}")
		if knee[1] * (-1 if side == "L" else 1) <= 5.0:
			raise RuntimeError(f"{side} knee crosses the chair centre: {knee!r}")
	for joint in ("ankle", "toe"):
		left = points[("L", joint)]
		right = points[("R", joint)]
		if (abs(left[0] - right[0]) > 0.2 or abs(left[1] + right[1]) > 0.2
			or abs(left[2] - right[2]) > 0.2):
			raise RuntimeError(
				f"wheelchair {joint}s are not mirrored: L={left!r}, R={right!r}")
	head = engine_vehicle_point(
		pose(b"Bip01 Head")[1], [0.0, 0.0, 0.0], SEAT)
	if not 85.0 <= head[2] <= 105.0:
		raise RuntimeError(f"runtime wheelchair head height is implausible: {head!r}")
	print("wheelchair rider KF validation passed")


if __name__ == "__main__":
	main()
