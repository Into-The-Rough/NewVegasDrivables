#include "../dynamics/PlaneFeedback.h"
#include <cassert>
#include <cstdio>
#include <initializer_list>
#include <limits>
using namespace PlaneFeedback;
int main()
{
	for(float dt:{1.0f/30,1.0f/60,1.0f/120}) {
		Stall stall;
		unsigned warnings=0;
		for(unsigned i=0;i<unsigned(10/dt);++i) {
			float alpha=i%2?.299f:.301f;
			warnings+=stall.Update(alpha>.3f,false,alpha,dt);
		}
		assert(warnings==1&&stall.active);
		for(unsigned i=0;i<unsigned(.4f/dt);++i)
			assert(!stall.Update(false,true,0,dt));
		assert(!stall.Update(true,false,.35f,dt)&&stall.active);
		for(unsigned i=0;i<unsigned(1/dt);++i)
			assert(!stall.Update(false,false,.15f,dt));
		assert(!stall.active);
		assert(stall.Update(true,false,-.35f,dt));
		for(unsigned i=0;i<unsigned(1/dt);++i)
			assert(!stall.Update(false,true,.4f,dt));
		assert(!stall.active&&!stall.Update(true,true,.4f,dt));
		assert(!stall.Update(true,false,.4f,0));
		assert(!stall.Update(true,false,std::numeric_limits<float>::quiet_NaN(),dt));
	}
	Cooldown beep, message;
	unsigned beeps=0, messages=0;
	for(std::uint32_t now=0;now<10000;now+=10) {
		beeps+=beep.Allow(now,2000);
		messages+=message.Allow(now,3000);
	}
	assert(beeps==5&&messages==4);
	Cooldown boundary;
	assert(boundary.Allow(0,2000));
	assert(!boundary.Allow(1999,2000)&&boundary.Allow(2000,2000));
	Cooldown wrap;
	auto start=std::numeric_limits<std::uint32_t>::max()-1000;
	assert(wrap.Allow(start,2000));
	assert(!wrap.Allow(start+1999,2000)&&wrap.Allow(start+2000,2000));
	std::puts("stall episodes, ground bounce, recovery and wall-clock alert cooldowns passed");
}
