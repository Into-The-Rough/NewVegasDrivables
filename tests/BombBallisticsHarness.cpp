#include "../dynamics/BombBallistics.h"
#include <cassert>
#include <cmath>
#include <cstdio>
using namespace BombBallistics;

static bool Near(float a,float b,float e=.01f){return std::fabs(a-b)<=e;}

int main()
{
	Launch drop;drop.origin={0,0,1000};drop.velocity=ReleaseVelocity({0,0,0},300);drop.gravity=68.6f;
	float t=FallTime(drop,0);
	assert(t>0&&Near(At(drop,t).z,0,.1f)&&Near(At(drop,t).x,0));
	Launch run=drop;run.velocity=ReleaseVelocity({7000,0,0},300);
	float tr=FallTime(run,0);
	assert(Near(tr,t)&&Near(At(run,tr).x,7000*tr,1));
	Launch climb=drop;climb.velocity=ReleaseVelocity({0,0,500},300);
	assert(FallTime(climb,0)>t&&climb.velocity.z==200);
	Launch below=drop;assert(FallTime(below,2000)<0);
	Launch weightless=drop;weightless.gravity=0;assert(Near(FallTime(weightless,0),1000.0f/300));
	weightless.velocity.z=0;assert(FallTime(weightless,0)<0);
	assert(Near(SegmentSeconds(10,24,60),17.0f/24));
	assert(Near(SegmentSeconds(-1,24,60),2.5f));
	assert(Near(SegmentSeconds(100,24,60),2.5f));
	std::puts("PASS bomb ballistics: fall time, inherited velocity, climb, unreachable ground, segment horizon");
}
