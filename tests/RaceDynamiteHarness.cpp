#include "dynamics/RaceDynamite.h"
#include <cassert>
#include <cstdio>
#include <limits>
#include <cstring>

using namespace RaceDynamite;

static void hands(float dt)
{
	Hand h; assert(!Begin(h,1)); h.phase=Armed;
	assert(!Begin(h,0) && Begin(h,-1) && !Begin(h,1));
	for (unsigned i=0;i<10;++i) assert(!Step(h,0,true,false,true,2.5f).fire);
	assert(h.age==0);
	unsigned shots=0; float releasedFuse=0;
	for (float t=0;t<1.8f;t+=dt) {
		Release r=Step(h,dt,true,false,true,2.5f);
		if (r.fire) { ++shots; assert(!r.drop && r.direction==-1); releasedFuse=r.fuse; }
	}
	assert(shots==1 && h.phase==Empty && releasedFuse>2.05f && releasedFuse<=2.21f && h.cooldown>6);
	h.phase=Armed; assert(!Begin(h,1));
	for (unsigned i=0;i<500;++i) Step(h,dt,true,false,true,2.5f);
	assert(Begin(h,1));
	Step(h,dt,false,true,true,2.5f); assert(h.phase==Armed);
	assert(Begin(h,1));
	for (float t=0;t<.5f;t+=dt) Step(h,dt,true,true,true,2.5f);
	assert(h.phase==Lit);
	float fuse=h.fuse; auto drop=Step(h,dt,false,true,false,2.5f);
	assert(drop.fire && drop.drop && drop.fuse<fuse && drop.fuse>1.8f);
	assert(!Step(h,dt,false,true,false,2.5f).fire);
	h={}; h.phase=Armed; assert(Begin(h,1)); shots=0;
	for (float t=0;t<4;t+=dt) {
		auto r=Step(h,dt,true,true,true,2.5f);
		if (r.fire) { ++shots; assert(r.drop && r.fuse==0); }
	}
	assert(shots==1 && h.phase==Empty);
	h={}; h.phase=Armed; assert(Begin(h,1));
	for (float t=0;t<2;t+=dt) assert(!Step(h,dt,true,true,false,2.5f).fire);
	assert(h.phase==Armed);
	h={};h.phase=Armed;Begin(h,1);
	for (float t=0;t<.5f;t+=dt) Step(h,dt,true,true,true,2.5f);
	assert(h.phase==Lit); fuse=h.fuse;
	for (unsigned i=0;i<100;++i) Step(h,0,true,false,true,2.5f);
	assert(h.fuse==fuse);
	assert(Step(h,dt,true,true,false,2.5f).drop);
}

static void claims(float dt)
{
	Pickup p; p.p={0,100,0};p.forward={0,1,0};
	Rider r[3]; Hand h[3];
	for (unsigned i=0;i<3;++i) {
		r[i].eligible=r[i].continuous=true;r[i].car.speed=10;r[i].car.id=3-i;
		r[i].previous={0,80-float(i)*5,0};r[i].car.p={0,110-float(i)*5,0};
	}
	assert(Collect(p,r,h,3,1,dt)==0 && h[0].phase==Armed);
	h[0]={}; assert(Collect(p,r,h,3,8,dt)==-1);
	for (auto& rider:r) ++rider.lap;
	h[0].phase=Armed; assert(Collect(p,r,h,3,9,dt)==1 && h[1].phase==Armed);
	for (unsigned i=0;i<3;++i) { h[i]={};++r[i].lap;r[i].car.p={0,115,0};r[i].previous={0,85,0}; }
	assert(Collect(p,r,h,3,15,dt)==2);
	p=Pickup();p.p={0,100,0};p.forward={0,1,0};h[0]={};
	r[0].previous={0,-1000,0};r[0].car.p={0,150,0};
	assert(Collect(p,r,h,1,20,dt)==-1);
	r[0].previous={0,80,0};r[0].continuous=false;
	assert(Collect(p,r,h,1,20,dt)==-1);
	r[0].continuous=true;r[0].eligible=false;
	assert(Collect(p,r,h,1,20,dt)==-1);
	r[0].eligible=true;r[0].car.heading=kPi;
	assert(Collect(p,r,h,1,20,dt)==-1);
	r[0].car.heading=0;r[0].previous={0,110,0};r[0].car.p={0,90,0};
	assert(Collect(p,r,h,1,20,dt)==-1);
	r[0].previous={0,80,0};r[0].car.p={0,120,250};
	assert(Collect(p,r,h,1,20,dt)==-1);
	r[0].car.p={0,120,0}; p.readyAt=20-dt*.25f;
	assert(Collect(p,r,h,1,20,dt)==-1);
	p=Pickup();p.p={0,100,0};p.forward={0,1,0};
	h[0]={};h[0].phase=Returning;h[0].cooldown=8;
	assert(Collect(p,r,h,1,25,dt)==0 && h[0].phase==Returning && Occupied(h[0]));
	for(float t=0;t<.4f;t+=dt)Step(h[0],dt,true,false,true,2.5f);
	assert(h[0].phase==Armed && h[0].cooldown>7 && !Begin(h[0],1));
}

static Track route;
static void planning()
{
	route.count=800;route.length=80000;route.halfWidth=420;
	for (unsigned i=0;i<400;++i) route.points[i]={0,float(i)*100,0};
	for (unsigned i=400;i<800;++i) route.points[i]={2000,float(800-i)*100,0};
	Pickup pickups[kPickups]; unsigned n=Place(route,pickups); assert(n>=4);
	for (unsigned i=0;i<n;++i) { assert(pickups[i].distance>=2200 && std::fabs(pickups[i].lateral)<=170); }
	Rider a,b;a.eligible=b.eligible=true;a.car.cycle=b.car.cycle=true;
	a.car.id=1;a.slot=0;a.car.speed=b.car.speed=8;a.car.distance=10000;b.car.distance=11100;
	a.car.p=At(route,a.car.distance).p;b.car.p=At(route,b.car.distance).p;
	a.velocity=b.velocity={0,560,0};
	Point launch;
	assert(Aim(route,a,b,a.car.p+Point{0,0,90},1.15f,1200,686,750,1,launch));
	Point landing=a.car.p+Point{0,0,90}+launch*1.15f;landing.z-=.5f*686*1.15f*1.15f;
	Point destination=Forecast(route,b.car,1.15f,b.car.lateral);
	assert(Distance(landing,destination)<.01f && std::fabs(landing.z-destination.z)<.01f);
	b.car.distance=8900;b.car.p=At(route,b.car.distance).p;
	assert(Aim(route,a,b,a.car.p+Point{0,0,90},1.15f,1200,686,750,-1,launch));
	b.car.distance=10050;b.car.p=At(route,b.car.distance).p;
	assert(!Aim(route,a,b,a.car.p,1.15f,1200,686,750,1,launch));
	b.car.distance=11100;b.eligible=false;
	assert(!Aim(route,a,b,a.car.p,1.15f,1200,686,750,1,launch));
	Hand hand; Pickup one=pickups[0];a.car.distance=one.distance-1000;a.car.p=At(route,a.car.distance).p;
	a.car.wheelbase=108;a.car.steerLock=.42f;a.car.halfWidth=35;a.car.halfLength=75;
	float lane=0;
	assert(Lane(route,a,hand,&one,1,nullptr,0,nullptr,0,0,lane) && lane==one.lateral);
	hand.phase=Armed;assert(!Lane(route,a,hand,&one,1,nullptr,0,nullptr,0,0,lane));
	hand={};one.readyAt=10;assert(!Lane(route,a,hand,&one,1,nullptr,0,nullptr,0,0,lane));
	one.readyAt=0;Car obstacle=a.car;obstacle.id=2;obstacle.p=one.p;obstacle.distance=one.distance;obstacle.lateral=one.lateral;obstacle.speed=0;
	assert(!Lane(route,a,hand,&one,1,nullptr,0,&obstacle,1,0,lane));
	assert(Escape(route,a.car,nullptr,0,2.75f));
	obstacle.lateral=a.car.lateral;obstacle.p=At(route,obstacle.distance).p;
	assert(!Escape(route,a.car,&obstacle,1,2.75f));
}

static void course(const char* path)
{
	FILE* file=std::fopen(path,"r");assert(file);route={};char line[512];
	while(std::fgets(line,sizeof line,file)) {
		unsigned count;
		if(std::sscanf(line,"track %u %f %f",&count,&route.length,&route.halfWidth)==3) continue;
		if(!std::strncmp(line,"point ",6)) {assert(route.count<kMaxPoints);auto& p=route.points[route.count++];assert(std::sscanf(line+6,"%f %f %f",&p.x,&p.y,&p.z)==3);}
		if(!std::strncmp(line,"hazard ",7)) {auto& h=route.hazards[route.hazardCount++];assert(std::sscanf(line+7,"%f %f %f %f",&h.distance,&h.lateral,&h.halfWidth,&h.halfLength)==4);}
	}
	std::fclose(file);Pickup pickups[kPickups];unsigned count=Place(route,pickups);
	std::printf("course %s: %u pickup stations\n",path,count);assert(count>=3);
	for(unsigned i=0;i<count;++i) {
		auto& p=pickups[i];assert(p.distance>=2200 && std::fabs(p.lateral)+kPickupRadius<route.halfWidth-100);
		for(unsigned j=0;j<route.hazardCount;++j)assert(std::fabs(p.distance-route.hazards[j].distance)>route.hazards[j].halfLength+1000);
	}
}

int main(int argc,char** argv)
{
	for (float dt:{.02f,.1f}) { hands(dt);claims(dt); }
	planning();
	for(int i=1;i<argc;++i)course(argv[i]);
	std::puts("dynamite: pickup arbitration, invalid passages, fuse/drop/overcook, single release, pause, aim and blocked routes passed");
}
