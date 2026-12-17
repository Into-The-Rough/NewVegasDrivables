"""Fit road clearance to the finished hulls without recalculating mass properties."""

import argparse
import io

import numpy as np
from build_phys_proxy import UNITS_PER_HAVOK, convex_shape
from build_vehicle_onebody import ROOT, body_summary, load
from fit_pedestrian_bonnet_collision import clipped
from make_esp import write_atomic
from pyffi.formats.nif import NifFormat as N

FRONT_REAR = {
	"highwayman": (27, 30),
	"desoto": (27.3, 28.2),
	"corvega": (25.9, 26),
	"old_rusty_car": (26.4, 26.4),
}


def fit(model, vehicle):
	body = model.roots[0].collision_object.body
	assert isinstance(body.shape, N.bhkListShape)
	front, rear = FRONT_REAR[vehicle]
	changed = False
	lows = [np.inf, np.inf]
	for index, shape in enumerate(body.shape.sub_shapes):
		assert isinstance(shape, N.bhkConvexVerticesShape)
		points = np.array([v.as_list()[:3] for v in shape.vertices]) * UNITS_PER_HAVOK
		back = points[:, 0].max() < 0.001
		assert back or points[:, 0].min() > -0.001
		height = rear if back else front
		if points[:, 2].min() < height - 0.0001:
			if vehicle == "old_rusty_car":
				#cut the fitted facets in place so the chamfered corners stay inside the body
				points = clipped(points, np.array([0, 0, -1]), height)
			else:
				points[:, 2] = np.maximum(points[:, 2], height)
			replacement, _, _ = convex_shape(points, shape.material.material)
			assert replacement.num_vertices <= 64
			replacement.radius = shape.radius
			body.shape.sub_shapes[index] = replacement
			changed = True
		lows[int(back)] = min(lows[int(back)], points[:, 2].min())
	assert np.allclose(lows, (front, rear), atol=0.0001), (vehicle, lows)
	return changed


def update(path, vehicle):
	model = load(path)
	before = body_summary(model.roots[0].collision_object.body)
	if not fit(model, vehicle):
		return
	stream = io.BytesIO()
	model.write(stream)
	stream.seek(0)
	check = N.Data()
	check.read(stream)
	after = body_summary(check.roots[0].collision_object.body)
	before.pop("hull")
	after.pop("hull")
	assert before == after and not fit(check, vehicle), path
	write_atomic(path, stream.getvalue())
	print(path.name, FRONT_REAR[vehicle])


def main():
	parser = argparse.ArgumentParser(description=__doc__)
	parser.add_argument("vehicles", nargs="+", choices=tuple(FRONT_REAR))
	args = parser.parse_args()
	for vehicle in args.vehicles:
		for suffix in ("onebody", "physproxy"):
			update(ROOT / "mod/meshes/drivables" / vehicle / f"{vehicle}_{suffix}.nif", vehicle)


if __name__ == "__main__":
	main()
