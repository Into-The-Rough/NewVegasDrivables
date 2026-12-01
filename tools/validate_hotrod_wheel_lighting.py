import argparse
from collections import Counter
import json
import math
from pathlib import Path
import time

if not hasattr(time, "clock"):
	time.clock = time.perf_counter

from pyffi.formats.nif import NifFormat as N


MODELS = (
	"hotrod/hotrod.nif",
	"hotrod/hotrod_onebody.nif",
	"hotrod/hotrodhulk.nif",
	"death_car/death_car.nif",
	"death_car/death_car_onebody.nif",
	"death_car/death_car_hulk.nif",
)


def oriented(triangle):
	a, b, c = triangle
	return min((a, b, c), (b, c, a), (c, a, b))


def validate_shape(shape):
	data = shape.data
	points = [(v.x, v.y, v.z) for v in data.vertices]
	normals = [(v.x, v.y, v.z) for v in data.normals]
	assert len(normals) == len(points), "missing vertex normals"
	assert all(abs(math.sqrt(sum(c * c for c in n)) - 1) < 0.001 for n in normals), "non-unit normals"
	centre = [(min(v[a] for v in points) + max(v[a] for v in points)) * 0.5 for a in range(3)]
	local = [tuple(v[a] - centre[a] for a in range(3)) for v in points]
	radii = [math.hypot(v[0], v[2]) for v in local]
	radius = max(radii)
	half_width = max(abs(v[1]) for v in local)
	tread = [i for i, v in enumerate(local) if radii[i] > radius * 0.85 and abs(v[1]) < half_width * 0.7]
	assert tread, "no tread vertices"
	dots = [(local[i][0] * normals[i][0] + local[i][2] * normals[i][2]) / radii[i] for i in tread]
	assert min(dots) > 0, f"inward tread normals: radial dot {min(dots):.3f}..{max(dots):.3f}"

	triangles = list(data.get_triangles())
	for a, b, c in triangles:
		u = [points[b][i] - points[a][i] for i in range(3)]
		v = [points[c][i] - points[a][i] for i in range(3)]
		face = (u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0])
		agreement = sum(face[i] * (normals[a][i] + normals[b][i] + normals[c][i]) for i in range(3))
		assert agreement >= -0.00001, "face winding opposes vertex normals"

	partition = shape.skin_instance.skin_partition if shape.skin_instance else None
	if partition:
		mapped = [oriented(t) for block in partition.skin_partition_blocks for t in block.get_mapped_triangles()]
		assert Counter(mapped) == Counter(oriented(t) for t in triangles), "skin partition winding differs from geometry"
	return {"tread_vertices": len(tread), "radial_dot_min": min(dots), "radial_dot_max": max(dots),
		"triangles": len(triangles), "partition_checked": partition is not None}


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--root", type=Path, default=Path(__file__).resolve().parent.parent / "mod/meshes/drivables")
	parser.add_argument("--report", type=Path)
	args = parser.parse_args()
	report = {}
	failures = []
	for model in MODELS:
		data = N.Data()
		with (args.root / model).open("rb") as stream:
			data.read(stream)
		prefix = b"DeathCar" if model.startswith("death_car/") else b""
		expected = {prefix + b"Wheel" + corner for corner in (b"FL", b"FR", b"RL", b"RR")}
		wheels = [b for b in data.blocks if isinstance(b, N.NiGeometry) and b.name in expected]
		if len(wheels) != 4 or {b.name for b in wheels} != expected:
			failures.append(f"{model}: missing or duplicated wheel shapes")
		report[model] = {}
		for shape in wheels:
			try:
				report[model][shape.name.decode()] = validate_shape(shape)
			except AssertionError as error:
				failures.append(f"{model} {shape.name.decode()}: {error}")
	result = {"passed": not failures, "models": report, "failures": failures}
	if args.report:
		args.report.write_text(json.dumps(result, indent=2) + "\n")
	for failure in failures:
		print(failure)
	print(f"wheel lighting: {len(MODELS)} models, {len(failures)} failures")
	raise SystemExit(bool(failures))


if __name__ == "__main__":
	main()
