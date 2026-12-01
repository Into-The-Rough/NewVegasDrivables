#define main ExistingFlightChecks
#include "PlaneFlightHarness.cpp"
#undef main

int main()
{
	using namespace PlaneArcade;
	State plane;Input in;Ground ground;
	for(int i=0;i<3;++i)ground.Add(210,0,1);
	in.velocity={28,0,-4};in.powered=true;plane.grounded=in.grounded=false;
	auto help=Landing(PlaneSpec::kSmallPlane,plane,in,ground,-4);
	assert(help.steady==1&&help.flare==1&&help.cue==kFlare);
	assert(FlareForce(help,ground,-4,5).z>0);
	for(int reason=0;reason<8;++reason) {
		auto s=plane;auto input=in;auto bad=ground;
		if(reason==0)bad.samples=2;
		if(reason==1)bad.normal=.8f;
		if(reason==2)bad.high=100;
		if(reason==3)bad.wet=true;
		if(reason==4)input.crashed=true;
		if(reason==5)input.wing[0]=.28f;
		if(reason==6)s.gear=0;
		if(reason==7)s.throttle=1;
		assert(Landing(PlaneSpec::kSmallPlane,s,input,bad,-4).steady==0);
	}
	assert(Landing(PlaneSpec::kSmallPlane,plane,in,ground,-12).flare==0);
	assert(FlareForce(help,ground,1,5).z==0);
	for(float dt:{1.0f/30,1.0f/60,1.0f/120}) {
		SlideState slide;Ground road=ground;road.gap=-45;
		float damage=0;
		for(int i=0;i<int(3/dt);++i) {
			auto out=Belly(slide,road,0,1,25,2,2,true,dt);
			assert(out.active&&out.scrape==1&&out.started==(i==0));damage+=out.damage;
		}
		damage+=Belly(slide,road,0,1,0,0,0,false,dt).damage;
		assert(std::fabs(damage-(.076f+25*3*.00045f))<.001f&&!slide.active);
		assert(!Belly(slide,road,0,1,35,2,13.46f,true,dt).active);
		assert(!Belly(slide,road,0,1,35,12,2,true,dt).active);
		road.high=100;assert(!Belly(slide,road,0,1,35,2,2,true,dt).active);
		road.high=0;road.wet=true;assert(!Belly(slide,road,0,1,35,2,2,true,dt).active);
	}
	in.velocity.x=45;assert(Landing(PlaneSpec::kSmallPlane,plane,in,ground,-2).cue==kFast);
	in.airBrake=1;auto brake=Evaluate(PlaneSpec::kSmallPlane,plane,in);in.airBrake=0;auto coast=Evaluate(PlaneSpec::kSmallPlane,plane,in);
	assert(Dot(Add(brake.acceleration,Scale(coast.acceleration,-1)),in.velocity)<0);
	for(float dt:{1.0f/30,1.0f/60,1.0f/120}) {
		Sim land;land.arcade=true;land.position.z=12;land.velocity={32,0,-3};
		land.s.grounded=false;land.takeoff=.01f;land.s.flaps=1;
		for(int i=0;i<int(30/dt);++i)land.Step(dt,i*dt,0,0,false,land.s.grounded?(.0f):1,0);
		printf("arcade landing %.0f Hz: sink %.2f settled %u z %.2f speed %.2f\n",1/dt,land.touchdownSink,land.s.grounded,land.position.z,land.velocity.x);
		assert(land.s.grounded&&land.touchdownSink<5&&land.touchdownSink>0);
		assert(std::fabs(land.velocity.z)<.05f);
	}
	puts("PASS arcade approach/flare evidence gates, no wall/rock/water rescue, air-brake energy loss and settled landings at 30/60/120 Hz");
}
