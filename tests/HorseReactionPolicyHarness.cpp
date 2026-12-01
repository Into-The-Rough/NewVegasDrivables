#include "../drivables/HorseDroppingsPolicy.h"
#include "../drivables/HorseReactionPolicy.h"
#include <cassert>
#include <cstdio>
#include <initializer_list>
int main()
{
	using namespace HorseDroppingsPolicy;
	unsigned wins=0; for(unsigned i=0;i<100;++i) wins+=Win(i); assert(wins==25);
	for(unsigned fps:{30u,60u,144u}) {
		State s; float dt=1.f/fps;
		assert(!Combat(s,false,dt)); assert(Combat(s,true,dt));
		for(unsigned i=0;i<fps*20;++i) assert(!Combat(s,true,dt));
		for(unsigned i=0;i<fps*7;++i) assert(!Combat(s,false,dt));
		assert(!Combat(s,true,dt));
		for(unsigned i=0;i<fps*9;++i) assert(!Combat(s,false,dt));
		assert(Combat(s,true,dt));
		State load; assert(!Combat(load,true,dt));
		State saved=s; assert(!Combat(saved,true,dt));
		s.remaining=200; Roll(s,24,false,false); assert(Step(s,dt,true,false,false));
		s.pending=0; Roll(s,25,false,false); assert(!Step(s,dt,true,false,false));
		Roll(s,0,true,false); assert(s.pending==0);
		Roll(s,0,false,true); assert(s.pending==0);
		Roll(s,0,false,false);
		for(unsigned i=0;i<fps*4;++i) assert(!Step(s,dt,false,false,false));
		assert(!Step(s,dt,true,false,false));
		Roll(s,0,false,false); assert(!Step(s,dt,false,false,true));assert(s.pending==0);
		s.remaining=0; Roll(s,0,false,false);assert(Step(s,dt,true,false,false));
		HorseReactionPolicy::State r;
		assert(HorseReactionPolicy::Stimulus(r,1,3,.5f));float high=r.arousal;
		assert(!HorseReactionPolicy::Stimulus(r,.1f,3,.5f));
		assert(HorseReactionPolicy::Calm(r));assert(r.arousal<high);
		float calmed=r.arousal;assert(!HorseReactionPolicy::Calm(r));assert(r.arousal==calmed);
		for(unsigned i=0;i<fps*30;++i) HorseReactionPolicy::Step(r,dt,3,.5f);
		assert(r.arousal==0&&r.recovery);
	}
	std::uint32_t random=123;float previous=-1;bool varied=false;
	for(unsigned i=0;i<10000;++i){float t=Interval(random,240,480);assert(t>=240&&t<=480);if(previous>=0&&t!=previous)varied=true;previous=t;assert(Percentile(random)<100);}
	assert(varied);std::puts("PASS: encounter edges, exact 25%, pending expiry, rate independence, arousal and reassurance");
}
