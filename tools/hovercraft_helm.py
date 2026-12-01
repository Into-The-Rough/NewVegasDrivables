"""The hovercraft's handlebar assembly as the build and the preview split it from the cockpit sheet.

numpy only, blender's python runs it too.
"""
import numpy as np

#bounds of the loose parts that turn with the bar, the bolted mount plate, its bolts and the cable grommet stay under MOUNT_TOP
BOX = (np.array((61.0, -26.0, 131.5)), np.array((74.0, 26.0, 146.0)))
MOUNT_TOP = 135.0


def components(part):
	"""a component label per triangle, vertices welded by position"""
	vertices, triangles = np.array(part["vertices"]), np.array(part["triangles"])
	_, weld = np.unique(np.round(vertices, 3), axis=0, return_inverse=True)
	weld = weld.ravel()
	edges = weld[np.concatenate([triangles[:, [0, 1]], triangles[:, [1, 2]]])]
	label = np.arange(weld.max() + 1)
	while True:
		low = np.minimum(label[edges[:, 0]], label[edges[:, 1]])
		merged = label.copy()
		np.minimum.at(merged, edges[:, 0], low)
		np.minimum.at(merged, edges[:, 1], low)
		merged = merged[merged]
		if (merged == label).all():
			return label[weld[triangles[:, 0]]]
		label = merged


def split(part):
	"""per triangle helm mask, the steering pivot on the mount plate and the column axis, its upward normal"""
	vertices, triangles = np.array(part["vertices"]), np.array(part["triangles"])
	label = components(part)
	corners = vertices[triangles]
	helm = np.zeros(len(triangles), bool)
	mount = []
	for value in np.unique(label):
		points = corners[label == value].reshape(-1, 3)
		low, high = points.min(0), points.max(0)
		if (low >= BOX[0]).all() and (high <= BOX[1]).all():
			if high[2] > MOUNT_TOP:
				helm |= label == value
			else:
				mount.append(value)
	cross = np.cross(corners[:, 1] - corners[:, 0], corners[:, 2] - corners[:, 0])
	area = np.linalg.norm(cross, axis=1)
	up = (cross[:, 2] > 0.8 * area)
	plate = max(mount, key=lambda value: area[up & (label == value)].sum())
	faces = up & (label == plate)
	axis = cross[faces].sum(0)
	axis /= np.linalg.norm(axis)
	centre = (corners[faces].mean(1) * area[faces, None]).sum(0) / area[faces].sum()
	stem = min(np.unique(label[helm]), key=lambda value: corners[label == value][..., 2].min())
	foot = corners[label == stem].reshape(-1, 3)
	#the hull is symmetric about y 0, the column stands on the centreline
	x = (foot[:, 0].min() + foot[:, 0].max()) / 2
	pivot = np.array((x, 0.0, centre[2] - (axis[0] * (x - centre[0]) - axis[1] * centre[1]) / axis[2]))
	return helm, pivot, axis


def column_rows(axis):
	"""row-vector nif rows of the column frame, local z up the column, local x in the hull's xz plane"""
	z = axis / np.linalg.norm(axis)
	x = np.cross((0.0, 1.0, 0.0), z)
	x /= np.linalg.norm(x)
	return np.array((x, np.cross(z, x), z))


def subset(part, mask):
	triangles = np.array(part["triangles"])[mask]
	used, remap = np.unique(triangles, return_inverse=True)
	result = {key: value for key, value in part.items() if key not in ("vertices", "normals", "uvs", "triangles")}
	for key in ("vertices", "normals", "uvs"):
		result[key] = np.array(part[key])[used].tolist()
	result["triangles"] = remap.reshape(-1, 3).tolist()
	return result


def turn(points, pivot, axis, angle):
	"""BoatHelm under MakeZRotation(angle), positive turns clockwise looking down the column and pulls the right grip aft"""
	k = axis / np.linalg.norm(axis)
	p = np.asarray(points, float) - pivot
	c, s = np.cos(-angle), np.sin(-angle)
	return pivot + p * c + np.cross(k, p) * s + np.outer(p @ k, k) * (1 - c)
