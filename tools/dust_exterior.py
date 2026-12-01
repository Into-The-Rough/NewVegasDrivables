"""Mark which candidate faces of a car can see out, for build_fleet_dust.py.

Runs inside Blender for its BVH ray caster. Each input npz holds a car's visible
triangles in model space and the centroid and outward normal of every face that
could take dust. A face is exterior when a ray from it, along its normal or
tilted up or down, leaves the car without striking anything, so seat faces
behind glass and panels tucked under others stay clean.

	blender --background --python dust_exterior.py -- <car.npz> ...
"""

import sys

import numpy as np
from mathutils import Vector
from mathutils.bvhtree import BVHTree


START = 0.5
REACH = 600.0
TILT = 0.6


def exterior(path):
	data = np.load(path)
	tree = BVHTree.FromPolygons([tuple(v) for v in data["vertices"]], [tuple(int(i) for i in t) for t in data["triangles"]],
		all_triangles=True)
	up = np.array([0.0, 0.0, 1.0])
	result = np.zeros(len(data["centres"]), dtype=bool)
	for index, (centre, normal) in enumerate(zip(data["centres"], data["normals"])):
		origin = Vector(centre + normal * START)
		for direction in (normal, normal + up * TILT, normal - up * TILT):
			length = np.linalg.norm(direction)
			if length < 1e-6:
				continue
			hit, *_ = tree.ray_cast(origin, Vector(direction / length), REACH)
			if hit is None:
				result[index] = True
				break
	np.save(path.replace(".npz", "_exterior.npy"), result)
	print(path, int(result.sum()), "of", len(result), "exterior")


for path in sys.argv[sys.argv.index("--") + 1:]:
	exterior(path)
