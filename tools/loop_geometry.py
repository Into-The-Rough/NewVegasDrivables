import math

#a car with its wheel straight follows the deck when the deck frame only ever turns about
#one fixed axis, tilted off the across axis toward the run-in so each turn steps sideways.
#pitch and a little roll, never yaw on the deck, so the centreline is a geodesic


def rotate(v, axis, angle):
	c, s = math.cos(angle), math.sin(angle)
	ax, ay, az = axis
	dot = ax * v[0] + ay * v[1] + az * v[2]
	cross = (ay * v[2] - az * v[1], az * v[0] - ax * v[2], ax * v[1] - ay * v[0])
	return tuple(v[i] * c + cross[i] * s + axis[i] * dot * (1 - c) for i in range(3))


def curvature(s, radius, transition, total):
	if s < transition:
		return s / transition / radius
	if s > total - transition:
		return (total - s) / transition / radius
	return 1 / radius


def march(radius, transition, tilt, step):
	axis = (math.cos(tilt), math.sin(tilt), 0.0)
	total = 2 * math.pi * radius * math.cos(tilt) + transition
	rate = 1 / math.cos(tilt)
	forward0, across0 = (0.0, 1.0, 0.0), (1.0, 0.0, 0.0)
	stations = [((0.0, 0.0, 0.0), across0, (0.0, 0.0, 1.0))]
	point, s, turned = (0.0, 0.0, 0.0), 0.0, 0.0
	while s < total - 1e-9:
		h = min(step, total - s)
		mid = turned + curvature(s + h * 0.25, radius, transition, total) * rate * h * 0.5
		forward = rotate(forward0, axis, mid)
		point = tuple(point[i] + forward[i] * h for i in range(3))
		turned += curvature(s + h * 0.5, radius, transition, total) * rate * h
		s += h
		across = rotate(across0, axis, turned)
		forward = rotate(forward0, axis, turned)
		normal = (across[1] * forward[2] - across[2] * forward[1],
			across[2] * forward[0] - across[0] * forward[2],
			across[0] * forward[1] - across[1] * forward[0])
		stations.append((point, across, normal))
	return stations


def loop_stations(radius, transition, shift, step):
	"""stations in metres from the loop's first point: (point, across, normal), across is
	the car's right and normal faces the car. the axis tilt is solved for the exit lane shift"""
	lo, hi = 0.0, 0.6
	for _ in range(40):
		tilt = (lo + hi) * 0.5
		if march(radius, transition, tilt, step)[-1][0][0] < shift:
			lo = tilt
		else:
			hi = tilt
	tilt = (lo + hi) * 0.5
	return march(radius, transition, tilt, step), tilt
