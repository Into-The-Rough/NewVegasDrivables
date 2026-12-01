"""The skateboard's rail seat depths against its hull: the truck hangers' and the deck's undersides over the wheel bottoms
are what DeckGrind sits a 50-50 and a boardslide down by, and the hull's collision floor is the plane the runtime caps
that sink at."""
import re
import time
from pathlib import Path

time.clock = time.perf_counter

import numpy as np
from pyffi.formats.nif import NifFormat as N

ROOT = Path(__file__).resolve().parents[1]
HULL = ROOT / 'mod/meshes/drivables/skateboard/skateboard_onebody.nif'
#game units a havok unit, HavokUnits::kGameUnitsPerPosition
HAVOK = 6.999125481
#half the width of the park's square rail bars
BAR = 3.7


def shapes(node, found):
	if isinstance(node, N.NiTriShape):
		found[node.name.decode()] = node
	if isinstance(node, N.NiNode):
		for child in node.children:
			if child is not None:
				shapes(child, found)
	return found


def mesh(shape):
	"""A shape's triangles in the hull's frame, the wheel shapes cancel their node's offset with their own."""
	points = np.array([(v.x, v.y, v.z) for v in shape.data.vertices])
	faces = np.array([(t.v_1, t.v_2, t.v_3) for t in shape.data.triangles])
	return points[faces]


def underside(triangles, xs, ys):
	"""The lowest height the mesh shows from below over a grid of points."""
	a, b, c = triangles[:, 0], triangles[:, 1], triangles[:, 2]
	area = (b[:, 0] - a[:, 0]) * (c[:, 1] - a[:, 1]) - (c[:, 0] - a[:, 0]) * (b[:, 1] - a[:, 1])
	keep = np.abs(area) > 1e-9
	a, b, c, area = a[keep], b[keep], c[keep], area[keep]
	lowest = np.inf
	for x in xs:
		for y in ys:
			u = ((x - a[:, 0]) * (c[:, 1] - a[:, 1]) - (c[:, 0] - a[:, 0]) * (y - a[:, 1])) / area
			v = ((b[:, 0] - a[:, 0]) * (y - a[:, 1]) - (x - a[:, 0]) * (b[:, 1] - a[:, 1])) / area
			hit = (u >= 0) & (v >= 0) & (u + v <= 1)
			if hit.any():
				lowest = min(lowest, float((a[hit, 2] + u[hit] * (b[hit, 2] - a[hit, 2]) + v[hit] * (c[hit, 2] - a[hit, 2])).min()))
	return lowest


def main():
	data = N.Data()
	with open(HULL, 'rb') as stream:
		data.read(stream)
	root = data.roots[0]
	found = shapes(root, {})
	body = mesh(found['SkateboardBody'])
	wheels = np.concatenate([mesh(found['WheelFL_Geometry']), mesh(found['WheelRL_Geometry'])])
	assert abs(float(wheels[:, :, 2].min())) < 0.01, 'the wheel bottoms are the hull\'s origin plane'
	inner = float(np.abs(wheels[:, :, 1]).min())
	trucks = underside(body, np.linspace(-28.4, 28.4, 569), np.linspace(-BAR, BAR, 19))
	deck = underside(body, np.linspace(-BAR, BAR, 19), np.linspace(-6.5, 6.5, 53))
	collision = root.collision_object.body.shape
	assert isinstance(collision, N.bhkConvexVerticesShape), 'the hull is one convex shape'
	floor = min(v.z for v in collision.vertices) * HAVOK
	source = (ROOT / 'dynamics/DeckGrind.h').read_text()
	truck_depth = float(re.search(r'kTruckDepth = ([0-9.]+)f', source).group(1))
	deck_depth = float(re.search(r'kDeckDepth = ([0-9.]+)f', source).group(1))
	assert abs(trucks - truck_depth) < 0.02, f'the truck hangers stand {trucks:.3f} over the wheel bottoms between the wheels, kTruckDepth says {truck_depth}'
	assert abs(deck - deck_depth) < 0.02, f'the deck\'s underside stands {deck:.3f} over the wheel bottoms between the trucks, kDeckDepth says {deck_depth}'
	assert inner < BAR < inner + 0.5, f'the wheels\' inner faces stand {2 * inner:.2f} apart, a {2 * BAR} bar runs {BAR - inner:.2f} into each'
	assert abs(floor) < 0.01, f'the hull\'s collision floor is {floor:.3f} off its origin plane, the runtime caps the sink at the ride height'
	runtime = re.sub(r'\s+', '', (ROOT / 'drivables/DeckGrindRuntime.cpp').read_text())
	assert 'FindEntry(rails,s_state,contact,velocity,nose,up,ride,dt)' in runtime, 'the entry is measured at the seat, sunk no deeper than the ride height'
	assert runtime.count('Measure(rail,Seat(contact,up,g.kind,ride))') == 1 and 'Measure(rails.rails[g.rail],Seat(contact,up,g.kind,ride))' in runtime, \
		'the hold and the lost check measure the same seat'
	print(f'DeckGrindSeatHarness passed: trucks {trucks:.3f}, deck {deck:.3f}, wheel gap {2 * inner:.2f}, hull floor {floor:.3f}')


if __name__ == '__main__':
	main()
