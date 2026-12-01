#include "drivables/HordePickupPolicy.h"
#include <cassert>
#include <cstdio>
#include <limits>

int main()
{
	using namespace Drivables::HordePickupPolicy;
	auto state=Begin();
	assert(state.slots[Repair].ready==8 && state.slots[Wipeout].ready==60);
	Point car{0,0,60};
	Place(state,Repair,{500,0,60});
	assert(Step(state,1,car)==0);
	assert(Step(state,1,{1000,0,60})==(1u<<Repair));
	assert(!state.slots[Repair].live && state.slots[Repair].ready==27);
	assert(Step(state,1,{500,0,60})==0);
	Place(state,Boost,{1000,0,60});
	assert(Step(state,1,{1000,0,60})==(1u<<Boost) && state.boost==8);
	Step(state,3,{1000,0,60}); assert(state.boost==5);
	Step(state,0,car); Step(state,-1,car); Step(state,std::numeric_limits<float>::quiet_NaN(),car); assert(state.boost==5);
	Step(state,5,car); assert(state.boost==0);
	Place(state,Wipeout,{5000,0,60});
	assert(Step(state,1,{10000,0,60})==0 && state.slots[Wipeout].live);
	assert(!Crossed({0,0,0},{1000,0,0},{500,0,300}));
	assert(!Crossed({0,0,0},{1000,0,0},{500,300,0}));
	assert(Crossed({0,0,0},{1000,0,0},{500,0,0}));
	assert(Step(state,35,car)==0 && !state.slots[Wipeout].live);
	state=Begin();
	for(unsigned i=0;i<Count;++i)Place(state,i,car);
	assert(Step(state,1,car)==((1u<<Count)-1));
	assert(Step(state,1,car)==0);
	state=Begin();assert(!state.sampled && state.boost==0);
	puts("horde pickups: swept collection, once-only effects, height rejection, teleport rejection, expiry, cooldowns and boost lifetime passed");
}
