#include "../drivables/ParachuteLiveryPolicy.h"
#include <cassert>
#include <limits>

using namespace Drivables::ParachuteLivery;

int main()
{
	Reputation rep[Count - 1] = {};
	assert(Select(rep) == Plain);
	rep[0] = { 0.5, 0.1 };
	assert(Select(rep) == NCR);
	rep[1] = { 0.8, 0.2 };
	assert(Select(rep) == Legion);
	//brotherhood's 15/20 outranks ncr's 40/80 despite fewer raw points
	rep[2] = { 15.0 / 20, 0 };
	assert(Select(rep) == Brotherhood);
	rep[2] = { 0.75, 0.7 };
	assert(Select(rep) == Legion);
	rep[0] = { 0.8, 0.2 };
	assert(Select(rep) == Plain);
	rep[2] = { 1, 0 };
	assert(Select(rep) == Brotherhood);
	for (auto& r : rep) r = { 0.1, 0.8 };
	assert(Select(rep) == Plain);
	rep[0] = { 1, 1 };
	assert(Select(rep) == Plain);
	rep[0] = { std::numeric_limits<double>::infinity(), 0 };
	rep[1] = { 0.8, std::numeric_limits<double>::quiet_NaN() };
	assert(Select(rep) == Plain);
	rep[2] = { 0.1, 0 };
	assert(Select(rep) == Brotherhood);
}
