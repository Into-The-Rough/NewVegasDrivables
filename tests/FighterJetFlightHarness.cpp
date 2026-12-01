#include "PlaneFlightSim.h"
#include "../drivables/PlaneHUDPolicy.h"
#include <cstring>
int main()
{
	const auto& jet = PlaneSpec::kFighterJet;
	assert(PlaneSpec::Find(0xDA0)==&jet && jet.engines==1 && jet.shaftPower==0);
	float previous=0;
	for(float dt : {1.0f/30,1.0f/60,1.0f/120}) {
		Sim sim;
		sim.spec = &jet;
		sim.arcade = true;
		sim.rate = jet.ManualRate();
		float liftoff=-1;
		for(int i=0;i<int(50/dt);++i) {
			float pitch=sim.s.airspeed>jet.rotate?.22f:0;
			sim.Step(dt,i*dt,pitch,0,true);
			if(sim.takeoff>0&&liftoff<0)liftoff=sim.position.x;
			if(sim.position.z>60)break;
		}
		std::printf("jet %.0f Hz: liftoff %.1f m, height %.1f m, speed %.1f m/s\n",1/dt,liftoff,sim.position.z,sim.s.airspeed);
		std::fflush(stdout);
		assert(liftoff>0&&liftoff<430&&sim.position.z>60);
		if(previous)assert(std::fabs(previous-liftoff)<15);previous=liftoff;
	}
	State s;s.spool=1;s.throttle=1;s.gear=0;s.grounded=false;
	Input in;in.mass=jet.mass;in.velocity={100,0,0};in.powered=true;
	auto on=Evaluate(jet,s,in);in.engine[0]=0;auto off=Evaluate(jet,s,in);
	assert(on.acceleration.x>off.acceleration.x);
	PlaneHUD::Telemetry t;t.valid=true;t.speed=100;t.height=100;t.engines=1;t.grounded=false;
	auto hud=PlaneHUD::Present(t,1,1,true);
	assert(hud.value[PlaneHUD::kEngineCount]==1&&std::strcmp(hud.speed,"194")==0);
	t.engine[0]=0;hud=PlaneHUD::Present(t,1,1,true);
	assert(std::strstr(hud.text[PlaneHUD::kCue],"ENGINE OUT"));
}
