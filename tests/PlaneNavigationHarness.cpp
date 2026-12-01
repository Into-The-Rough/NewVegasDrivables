#include "PlaneFlightSim.h"
#include <limits>
using namespace PlaneNavigation;
int main()
{
	for(float dt:{1.0f/30,1.0f/60,1.0f/120}) for(float speed:{30.0f,40.0f,55.0f}) {
		Sim sim;sim.position.z=300;sim.velocity={speed,0,3};
		sim.s.grounded=false;sim.s.gearDown=false;sim.s.gear=0;sim.s.throttle=1;sim.s.spool=1;
		Engage(sim.cruise,{300,0,3,300,false});
		Takeover input;
		float maxError=0;
		for(unsigned i=0;i<unsigned(120/dt);++i) {
			if(i==unsigned(40/dt)) { sim.omega={.12f,.06f,.06f};sim.velocity.z-=3; }
			//camera follows the moving aircraft; alternating sensor jitter is not a takeover
			assert(!Manual(input,false,i%2?1.0f:-1.0f,0,.08f,.08f,0,dt));
			sim.Step(dt,i*dt,0,0,true,0,0);
			maxError=(std::max)(maxError,std::fabs(sim.position.z-300));
		}
		float heading=std::atan2(sim.f.y,sim.f.x);
		std::printf("cruise dt %.4f start %.0f height %.2f heading %.3f maximum error %.2f\n",dt,speed,sim.position.z,heading,maxError);
		assert(maxError<12&&std::fabs(sim.position.z-300)<1&&std::fabs(heading)<.01f);
	}
	State state;state.grounded=false;state.throttle=1;
	Input in;in.velocity={40,0,0};in.powered=true;
	Flight flight{100,0,0,30,false};assert(Available(PlaneSpec::kSmallPlane,state,in,flight));
	for(unsigned failure=0;failure<9;++failure) {
		auto s=state;auto v=in;auto f=flight;
		if(failure==0)s.grounded=true;
		if(failure==1)v.powered=false;
		if(failure==2)v.wing[0]=.28f;
		if(failure==3)v.engine[1]=0;
		if(failure==4)v.velocity.x=20;
		if(failure==5)f.contact=true;
		if(failure==6)f.clearance=-1;
		if(failure==7)v.ceiling=true;
		if(failure==8)f.height=std::numeric_limits<float>::quiet_NaN();
		assert(!Available(PlaneSpec::kSmallPlane,s,v,f));
	}
	for(float dt:{1.0f/30,1.0f/60,1.0f/120}) {
		Takeover input;
		for(unsigned i=0;i<unsigned(2/dt);++i)
			assert(!Manual(input,true,100,-100,1,0,0,dt));
		assert(!Manual(input,false,0,0,0,0,0,dt));
		assert(Manual(input,false,20,0,0,0,0,dt));input={};
		assert(Manual(input,false,0,-20,0,0,0,dt));input={};
		bool takeover=false;
		for(unsigned i=0;i<unsigned(.2f/dt);++i)
			takeover|=Manual(input,false,120*dt,0,0,0,0,dt);
		assert(takeover);input={};
		for(unsigned i=0;i<unsigned(2/dt);++i)
			assert(!Manual(input,false,0,0,.1f,.1f,.02f,dt));
		assert(Manual(input,false,0,0,.5f,0,0,dt));
		assert(Manual(input,true,0,0,0,1,0,dt));
		assert(Manual(input,true,0,0,0,-.5f,0,dt));
		assert(Manual(input,true,0,0,0,0,.5f,dt));
		assert(!Manual(input,false,100,100,0,0,0,0));
		assert(!Manual(input,false,0,0,0,0,0,dt));
	}
	assert(std::fabs(Dial(0,-10,10))<.0001f);
	assert(Dial(-5,0,500)==Dial(0,0,500)&&Dial(700,0,500)==Dial(500,0,500));
	Cruise wrapped;Engage(wrapped,{100,3.14f,0,100,false});
	flight.heading=-3.14f;Guide(PlaneSpec::kSmallPlane,wrapped,state,in,flight,.016f);assert(std::fabs(in.roll)<.02f);
	float required=TakeoffRun(PlaneSpec::kSmallPlane,0,0,1800,1), rolling=TakeoffRun(PlaneSpec::kSmallPlane,20,1,1800,1);
	std::printf("takeoff full power: stopped %.0fm, rolling %.0fm\n",required,rolling);
	assert(required>80&&required<300&&rolling>20&&rolling<required);
	assert(TakeoffRun(PlaneSpec::kSmallPlane,30,1,1800,1)==20&&TakeoffRun(PlaneSpec::kSmallPlane,0,1,1800,.2f)<0);
	float previous[3]={100,100,100};
	Section ground{{100,100,100},{1,1,1},{true,true,true}};
	assert(Surface(ground,previous,10)==kClear);
	ground.known[2]=false;assert(Surface(ground,previous,10)==kUnknown);ground.known[2]=true;
	ground.complete=false;assert(Surface(ground,previous,10)==kUnknown);ground.complete=true;
	ground.obstruction=true;assert(Surface(ground,previous,10)==kBlocked);ground.obstruction=false;
	ground.wet=true;assert(Surface(ground,previous,10)==kRough);ground.wet=false;
	ground.ground[0]=101;assert(Surface(ground,previous,10)==kRough);ground.ground[0]=100;
	ground.normal[1]=.9f;assert(Surface(ground,previous,10)==kRough);
	std::puts("cruise, manual takeover, lost authority and takeoff survey policy passed");
}
