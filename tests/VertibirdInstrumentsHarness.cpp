#include "../drivables/VertibirdInstrumentPolicy.h"
#include "../drivables/VertibirdTelemetry.h"
#include <cassert>
#include <cstdlib>
#include <cstring>
#include <limits>

using namespace VertibirdInstrumentPolicy;
using AircraftHUD::kPi;

static void Sample(unsigned dial,float value,float degrees)
{
	FlightPlanner::State flight;
	flight.admitted=true;flight.snap.hasBody=true;flight.snap.proxyRefID=1;
	flight.supportEverSeen=true;flight.supportAge=0;flight.supportGap=7000;
	if(dial==kSpeed)flight.snap.velocity.x=value*(1852.0f/3600);
	if(dial==kHeight)flight.supportGap=value*70;
	if(dial==kHeading)flight.snap.yaw=value*kPi/180;
	if(dial==kClimb)flight.snap.velocity.z=value;
	const auto telemetry=VertibirdTelemetry::Read(flight,1,true,true);
	const auto needles=Read(telemetry);
	const auto hud=VertibirdHUD::Present(telemetry);
	const float angle=needles.angle[dial];
	assert(needles.visible[dial]);
	assert(std::fabs(std::remainder(angle-degrees*kPi/180,2*kPi))<.00001f);
	if(dial==kSpeed)assert(std::atoi(hud.speed)==int(value));
	if(dial==kHeight)assert(std::atoi(hud.height)==int(value));
	if(dial==kHeading)assert(AircraftHUD::Heading(telemetry.heading)==int(value)%360);
	if(dial==kClimb)assert(std::fabs(std::strtof(hud.text[VertibirdHUD::kClimb],nullptr)-value)<.001f);
	std::printf("%u %.6f %.9f %.6f\n",dial,value,angle,degrees);
}

int main()
{
	for(int value=0;value<=180;value+=30)Sample(kSpeed,float(value),-120+value*(240.0f/180));
	for(int value=0;value<=500;value+=100)Sample(kHeight,float(value),-120+value*(240.0f/500));
	for(int value=0;value<=360;value+=90)Sample(kHeading,float(value),float(value));
	for(int value=-10;value<=10;value+=5)Sample(kClimb,float(value),value*12.0f);
	FlightPlanner::State flight;
	flight.admitted=true;flight.snap.hasBody=true;flight.snap.proxyRefID=1;
	flight.snap.velocity={3,4,8};flight.snap.requestedVelocity={60,80,-20};
	flight.holdZ=70000;flight.snap.position.z=35000;
	flight.supportEverSeen=true;flight.supportAge=.9f;flight.supportGap=700;
	auto measured=VertibirdTelemetry::Read(flight,1,true,true);
	assert(measured.vx==3&&measured.vy==4&&measured.climb==8&&measured.height==10);
	const auto forward=Read(measured);
	measured.vx=-3;measured.vy=-4;
	assert(Read(measured).angle[kSpeed]==forward.angle[kSpeed]);
	measured.vx=0;measured.vy=5;
	assert(Read(measured).angle[kSpeed]==forward.angle[kSpeed]);
	for(unsigned failure=0;failure<5;++failure) {
		auto bad=flight;
		if(failure==0)bad.admitted=false;
		if(failure==1)bad.snap.hasBody=false;
		if(failure==2)bad.snap.proxyRefID=2;
		const auto t=VertibirdTelemetry::Read(bad,1,failure!=3,failure!=4);
		assert(!VertibirdHUD::Present(t).value[VertibirdHUD::kValid]);
		for(bool visible:Read(t).visible)assert(!visible);
	}
	for(unsigned failure=0;failure<3;++failure) {
		auto bad=flight;
		if(failure==0)bad.supportAge=1;
		if(failure==1)bad.supportEverSeen=false;
		if(failure==2)bad.supportGap=std::numeric_limits<float>::quiet_NaN();
		const auto t=VertibirdTelemetry::Read(bad,1,true,true);
		const auto dials=Read(t);
		assert(!std::strcmp(VertibirdHUD::Present(t).height,"----"));
		for(unsigned i=0;i<kCount;++i)assert(dials.visible[i]==(i!=kHeight));
	}
	for(float value:{std::numeric_limits<float>::quiet_NaN(),std::numeric_limits<float>::infinity()}) {
		for(unsigned field=0;field<5;++field) {
			auto bad=measured;
			float* fields[]={&bad.vx,&bad.vy,&bad.height,&bad.heading,&bad.climb};
			*fields[field]=value;
			for(bool visible:Read(bad).visible)assert(!visible);
		}
	}
	measured.vx=200;measured.vy=0;measured.height=800;measured.climb=-20;
	const auto stops=Read(measured);
	assert(std::fabs(stops.angle[kSpeed]-120*kPi/180)<.00001f);
	assert(std::fabs(stops.angle[kHeight]-120*kPi/180)<.00001f);
	assert(std::fabs(stops.angle[kClimb]+120*kPi/180)<.00001f);
}
