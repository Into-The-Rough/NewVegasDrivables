#include "dynamics/SupportEnergyDiagnostic.h"
#include <cassert>
#include <cstdio>
#include <limits>

using namespace SupportEnergyDiagnostic;

static void Near(double a, double b) { assert(std::fabs(a - b) < 0.001); }

int main()
{
	const float inertia[3][4] = { {2, 0, 0, 0}, {0, 3, 0, 0}, {0, 0, 4, 0} };
	Sample a;
	a.mass = 10;
	a.velocity[0] = 3;
	a.velocity[1] = 4;
	a.angular[2] = 2;
	Kinetic(a, inertia);
	Near(a.linear, 125);
	Near(a.rotational, 8);
	assert(Valid(a));

	Sample b = a;
	b.velocity[0] = -4;
	b.velocity[1] = 3;
	Kinetic(b, inertia);
	Near(Difference(a, b).remainder, 0);

	//a world-space inertia tensor includes its off-diagonal terms
	const float rotated[3][4] = { {3, -1, 0, 0}, {-1, 3, 0, 0}, {0, 0, 4, 0} };
	b.angular[0] = 1;
	b.angular[1] = 1;
	b.angular[2] = 0;
	Kinetic(b, rotated);
	Near(b.rotational, 2);

	//ballistic work cancels without knowing the mod's velocity conversion
	a = Sample();
	a.mass = 1300;
	a.position[0] = 7100;
	a.position[2] = 100;
	a.velocity[0] = 200;
	a.velocity[2] = 40;
	a.gravity[2] = -80;
	Kinetic(a, inertia);
	b = a;
	const float dt = 0.25f;
	for (int i = 0; i < 3; i++) {
		b.position[i] += a.velocity[i] * dt + 0.5f * a.gravity[i] * dt * dt;
		b.velocity[i] += a.gravity[i] * dt;
	}
	Kinetic(b, inertia);
	assert(Comparable(a, b));
	Near(Difference(a, b).remainder, 0);

	//a horizontal braking impulse removes the same work at any world origin
	b = a;
	b.velocity[0] = 190;
	Kinetic(b, inertia);
	Near(Difference(a, b).remainder, -2535000);
	a.position[0] += 100000;
	b.position[0] += 100000;
	Near(Difference(a, b).remainder, -2535000);

	//energy transferred from translation to rotation is not a loss
	a = Sample();
	a.mass = 2;
	a.velocity[0] = 2;
	Kinetic(a, inertia);
	b = a;
	b.velocity[0] = 0;
	b.angular[0] = 2;
	Kinetic(b, inertia);
	Near(Difference(a, b).remainder, 0);
	b.mass = 3;
	assert(!Comparable(a, b));
	b = a;
	b.gravity[0] = 1;
	assert(!Comparable(a, b));
	b.velocity[1] = std::numeric_limits<float>::quiet_NaN();
	assert(!Valid(b));
	std::puts("support energy: analytic work and validity checks passed");
}
