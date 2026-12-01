#include "../drivables/PlaneInstruments.h"
#include "../drivables/PlaneHUDPolicy.h"
#include <cassert>
#include <cstdlib>

using namespace PlaneInstruments;
using PlaneDynamics::kPi;

static void Sample(unsigned dial,float value,float degrees)
{
	PlaneHUD::Telemetry t;
	t.valid=true;t.height=100;
	PlaneNavigation::Flight f;
	if(dial==kSpeed)t.speed=value*(1852.0f/3600);
	if(dial==kHeight)t.height=value;
	if(dial==kHeading)t.heading=kPi*.5f-value*kPi/180;
	if(dial==kClimb)t.climb=value;
	f.clearance=t.height;f.heading=t.heading;f.climb=t.climb;
	const auto needles=Read(PlaneSpec::kSmallPlane,t.speed,f);
	const float angle=needles.angle[dial];
	assert(std::fabs(std::remainder(angle-degrees*kPi/180,2*kPi))<.00001f);
	const auto hud=PlaneHUD::Present(t,1,1,true);
	if(dial==kSpeed)assert(std::atoi(hud.speed)==int(value));
	if(dial==kHeight)assert(std::atoi(hud.height)==int(value));
	if(dial==kHeading)assert(PlaneHUD::Heading(t.heading)==int(value)%360);
	if(dial==kClimb)assert(std::fabs(std::strtof(hud.text[PlaneHUD::kClimb],nullptr)-value)<.001f);
	std::printf("%u %.6f %.9f %.6f\n",dial,value,angle,degrees);
}

int main()
{
	for(int value=0;value<=180;value+=30)Sample(kSpeed,float(value),-120+value*(240.0f/180));
	for(int value=0;value<=500;value+=100)Sample(kHeight,float(value),-120+value*(240.0f/500));
	for(int value=0;value<=360;value+=90)Sample(kHeading,float(value),float(value));
	for(int value=-10;value<=10;value+=5)Sample(kClimb,float(value),value*12.0f);
	PlaneNavigation::Flight f;
	f.clearance=800;f.climb=-20;
	const auto limit=Read(PlaneSpec::kSmallPlane,200,f);
	assert(std::fabs(limit.angle[kSpeed]-120*kPi/180)<.00001f);
	assert(std::fabs(limit.angle[kHeight]-120*kPi/180)<.00001f);
	assert(std::fabs(limit.angle[kClimb]+120*kPi/180)<.00001f);
	f.clearance=-1;f.climb=20;
	const auto unknown=Read(PlaneSpec::kSmallPlane,0,f);
	assert(std::fabs(unknown.angle[kHeight]+120*kPi/180)<.00001f);
	assert(std::fabs(unknown.angle[kClimb]-120*kPi/180)<.00001f);
	for(float speed:{0.0f,20.0f,80.0f,180.0f}) {
		f.clearance=400;f.climb=5;f.heading=-1;
		const auto b29=Read(PlaneSpec::kB29,speed,f);
		assert(b29.angle[kSpeed]==PlaneNavigation::Dial(speed*2.2369363f,0,300));
		assert(b29.angle[kHeight]==PlaneNavigation::Dial(f.clearance,0,3000));
		assert(b29.angle[kHeading]==kPi*.5f-f.heading);
		assert(b29.angle[kClimb]==PlaneNavigation::Dial(f.climb,-15,15));
	}
}
