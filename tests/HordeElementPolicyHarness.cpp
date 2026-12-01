#include "drivables/HordeElementPolicy.h"
#include "drivables/HordePickupPolicy.h"
#include <cassert>
#include <limits>
#include <cstdio>

int main()
{
	using namespace Drivables::HordeElementPolicy;
	State state;
	assert(!Active(state) && Near(kRadius,0,0) && !Near(kRadius,0,1));
	assert(!Near(std::numeric_limits<float>::quiet_NaN(),0,0));
	Apply(state,Cryo);
	assert(Active(state) && !Step(state,7) && state.frost==1);
	Step(state,0); Step(state,-1); Step(state,std::numeric_limits<float>::infinity());
	assert(state.frost==1);
	assert(!Step(state,1) && !Active(state));
	Apply(state,Pyro); Apply(state,Cryo);
	assert(!Step(state,2) && state.frost==6 && state.damage==80);
	assert(Step(state,.5f) && state.damage==100);
	state={}; Apply(state,Pyro);
	assert(Step(state,100) && state.damage==kPyroSeconds*kBurnPerSecond && state.fire==0);
	float damage=state.damage; Step(state,1); assert(state.damage==damage);
	state={}; assert(!Active(state) && !Step(state,1));
	using namespace Drivables;
	assert(HordePickupPolicy::kInterval[HordePickupPolicy::Cryo]>kCryoSeconds);
	assert(HordePickupPolicy::kInterval[HordePickupPolicy::Pyro]>kPyroSeconds);
	puts("horde elements: radius/height, invalid delta, combined effects, expiry, bounded burn and clean reuse passed");
}
