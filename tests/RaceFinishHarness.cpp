#include "dynamics/RaceFinish.h"
#include <cassert>
#include <cstdio>
#include <limits>

int main()
{
	RaceCore::Track track;
	track.length=20000; track.gateCount=4;
	for (unsigned i=0;i<4;++i) track.gates[i].distance=i*5000;
	RaceCore::Progress p;
	p.started=true; p.laps=1; p.next=3; p.distance=32000;
	RaceFinish::PaceHistory pace;
	RaceFinish::Observe(pace,10000,10);
	RaceFinish::Observe(pace,20000,20);
	RaceFinish::Observe(pace,30000,30);
	float estimate=RaceFinish::Estimate(track,p,pace,2,32,24);
	assert(std::fabs(estimate-40)<.001f);
	auto snapshot=pace;
	RaceFinish::Observe(pace,31000,30.5f);
	assert(pace.time==snapshot.time && pace.speed==snapshot.speed);
	RaceFinish::Observe(pace,30000,40);
	assert(RaceFinish::Estimate(track,p,pace,2,42,24)>estimate);
	p.distance=37000;
	float clipped=RaceFinish::Estimate(track,p,pace,2,42,24);
	p.distance=35000;
	assert(RaceFinish::Estimate(track,p,pace,2,42,24)==clipped);
	p.finished=true; p.finishTime=39.125f;
	assert(RaceFinish::Estimate(track,p,pace,2,42,24)==39.125f);
	p.finished=false; p.dnf=true;
	assert(RaceFinish::Estimate(track,p,pace,2,42,24)==-1);
	p.dnf=false; p.next=0; p.distance=39999;
	assert(RaceFinish::Estimate(track,p,pace,2,42,24)>=42.1f);
	p.started=false; p.distance=-3000; pace={};
	assert(std::isfinite(RaceFinish::Estimate(track,p,pace,2,42,24)));
	assert(RaceFinish::Estimate(track,p,pace,0,42,24)==-1);
	assert(RaceFinish::Estimate(track,p,pace,2,std::numeric_limits<float>::quiet_NaN(),24)==-1);
	RaceFinish::Pass pass;
	assert(!pass.Update(600,true));
	assert(!pass.Update(-400,true));
	for (float gap:{-100.0f,0.0f,100.0f,400.0f}) assert(!pass.Update(gap,true));
	assert(pass.Update(500,true));
	assert(!pass.Update(600,true));
	assert(!pass.Update(-400,true));
	assert(!pass.Update(0,false));
	assert(!pass.Update(600,true));
	puts("PASS measured pace, stalled pace, checkpoint-clipped distance, completed/DNF results, future-only estimates, invalid inputs and overtake hysteresis");
}
