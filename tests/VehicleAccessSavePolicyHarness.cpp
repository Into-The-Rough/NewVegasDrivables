#include "../drivables/VehicleAccessSavePolicy.h"

#include <cassert>
#include <cstdio>

using namespace Drivables::VehicleAccessSavePolicy;

int main()
{
	assert(kRecordType != 'DRVA');
	assert(Matches(1, 141, 1));
	assert(Matches(2, 149, 1));
	assert(Matches(2, 1164, 8));
	assert(!Matches(2, 684, 8));
	for (std::uint32_t count = 1; count <= 4096; count++) {
		//drva parked poses serialize a ref, twenty floats and one byte per entry
		assert(!Matches(2, 4 + count * 85, count));
	}
	assert(Matches(2, 4, 0));
	assert(!Matches(3, 149, 1));
	assert(!Matches(2, 148, 1));
	assert(!Matches(2, 150, 1));
	assert(!Matches(2, 4, 4097));
	assert(!Matches(2, 4, UINT32_MAX));
	std::puts("vehicle access save contract passed: versions, bounds, parked-pose collision");
}
