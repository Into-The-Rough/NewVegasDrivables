#include "dynamics/RaceFence.h"
#include <cassert>
#include <cstdio>
#include <limits>
using namespace RaceCore;
static Track track;
static Point AtFence(float along,float side=0,float height=0) { return {50000+along,-side,height}; }
static RaceFence::Result Observe(RaceFence::State& state,float along,float side=0,float height=0,bool air=false,float dt=.02f)
{
	return RaceFence::Observe(state,track,AtFence(along,side,height),!air,air,80,30,10.2f,dt);
}
int main()
{
	track.count=4; track.length=400000; track.halfWidth=420;
	track.points[0]={0,0,0}; track.points[1]={100000,0,0};
	track.points[2]={100000,100000,0}; track.points[3]={0,100000,0};
	track.jumpCount=1; track.jumps[0]={50000,0,482,42};
	RaceFence::State clean;
	Observe(clean,-10,0,65,true);
	assert(!Observe(clean,10,0,65,true).missed && clean.spent[0]);
	assert(!Observe(clean,70,0,0).missed && clean.remaining==0);
	RaceFence::State low;
	Observe(low,-10,0,10,true);
	assert(Observe(low,10,0,15,true).missed && low.remaining==1.5f);
	Observe(low,20,0,20,true);
	assert(low.remaining==1.5f);
	LivingMount::State motion={600};
	LivingMount::Input input={1,0,0,1,true,true}; input.cap=608;
	RaceFence::Limit(low,false,216,motion,input);
	assert(motion.speed==600 && input.sprint && input.coast);
	RaceFence::Limit(low,true,216,motion,input);
	assert(motion.speed==216 && input.cap==216 && !input.sprint && !input.coast && input.steer==1);
	motion.speed=90; input.cap=100;
	RaceFence::Limit(low,true,216,motion,input);
	assert(motion.speed==90 && input.cap==100);
	for(unsigned i=0;i<80;++i) assert(!Observe(low,20).missed);
	assert(low.remaining==0);
	motion.speed=600; input.cap=608; input.sprint=true;
	RaceFence::Limit(low,true,216,motion,input);
	assert(motion.speed==600 && input.cap==608 && input.sprint);
	RaceFence::State landed;
	Observe(landed,-65,0,50,true);
	assert(Observe(landed,-60,0,38).missed);
	assert(!Observe(landed,-55,0,38).missed);
	assert(!Observe(landed,5,0,20,true).missed);
	RaceFence::State early;
	Observe(early,-180,0,10,true);
	assert(!Observe(early,-170).missed);
	RaceFence::State backing;
	Observe(backing,-50,0,40,true);
	assert(!Observe(backing,-60,0,20).missed);
	RaceFence::State bypass;
	Observe(bypass,-10,600,70,true);
	assert(Observe(bypass,10,600,70,true).missed);
	RaceFence::State unrelated;
	Observe(unrelated,-10,4000,0);
	assert(!Observe(unrelated,10,4000,0).missed);
	RaceFence::State grounded;
	Observe(grounded,-10,0,50);
	assert(Observe(grounded,10,0,50).missed);
	RaceFence::State reverse;
	Observe(reverse,10);
	assert(!Observe(reverse,-10).missed);
	assert(Observe(reverse,10).missed);
	Observe(reverse,-700);
	Observe(reverse,-10);
	assert(Observe(reverse,10).missed);
	RaceFence::State teleport;
	Observe(teleport,-800);
	assert(!Observe(teleport,800).missed);
	RaceFence::State unavailable;
	Observe(unavailable,-10);
	RaceFence::Observe(unavailable,track,AtFence(0),false,false,80,30,10.2f,.02f);
	assert(!Observe(unavailable,10).missed);
	RaceFence::State nan;
	Observe(nan,-10);
	RaceFence::Observe(nan,track,{std::numeric_limits<float>::quiet_NaN(),0,0},true,false,80,30,10.2f,.02f);
	assert(!Observe(nan,10).missed);
	for(float dt : {.016f,.033f,.1f}) {
		RaceFence::State pass;
		unsigned missed=0;
		for(float d=-200;d<200;d+=8.7f*kUnits*dt) missed+=Observe(pass,d,0,0,false,dt).missed;
		assert(missed==1);
	}
	std::puts("race fence: clearance, early landing, bypass, once-per-pass, recovery, air momentum and discontinuities passed");
}
