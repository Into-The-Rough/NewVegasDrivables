#include "drivables/VehicleAddonRigPolicy.h"
#include <cassert>
#include <cstdio>
#include <limits>

using namespace Drivables::VehicleAddonRigPolicy;

int main()
{
	assert(RestorableMass(Box, 1.0f / 1300, false, 0, 0));
	assert(RestorableMass(Keyframed, 0, true, Box, 1.0f / 1300));
	assert(RestorableMass(Fixed, 0, true, Sphere, 1.0f / 950));
	assert(!RestorableMass(Fixed, 0, false, 0, 0));
	assert(!RestorableMass(Keyframed, 0, true, Fixed, 1));
	assert(!RestorableMass(Box, 0, true, Box, 1));
	assert(!RestorableMass(Box, -1, false, 0, 0));
	assert(!RestorableMass(Box, std::numeric_limits<float>::infinity(), false, 0, 0));
	assert(!RestorableMass(0, 1, false, 0, 0));
	float rotation[9] = {1,0,0,0,1,0,0,0,1}, position[3] = {1,2,3};
	assert(Transform(rotation, position, 1));
	assert(!Transform(rotation, position, 0));
	assert(!Transform(rotation, position, -1));
	rotation[0] = -1;
	assert(!Transform(rotation, position, 1));
	rotation[0] = 1; rotation[1] = .2f;
	assert(!Transform(rotation, position, 1));
	rotation[1] = 0; position[0] = std::numeric_limits<float>::quiet_NaN();
	assert(!Transform(rotation, position, 1));
	Cache cache;
	Scene live{42, 0x01001234, 8, 2, 0x1000, 0x2000};
	assert(!cache.Accepted(live));
	cache.Accept(live);
	assert(cache.Accepted(live));
	Scene changed = live; ++changed.epoch;
	assert(!cache.Accepted(changed));
	changed = live; ++changed.base;
	assert(!cache.Accepted(changed));
	changed = live; ++changed.registry;
	assert(!cache.Accepted(changed));
	changed = live; ++changed.root;
	assert(!cache.Accepted(changed));
	changed = live; ++changed.body;
	assert(!cache.Accepted(changed));
	changed = live; changed.ref += 128;
	cache.Accept(changed);
	assert(!cache.Accepted(live));
	assert(cache.Accepted(changed));
	cache.Accept({});
	assert(!cache.Accepted({}));
	std::puts("vehicle addon rig: passed");
}
