#include "dynamics/RaceCore.h"
#include <cassert>
#include <cstdio>
using namespace RaceCore;
static Track track;
static Car MakeCar(unsigned id, float distance, float lateral=0, float speed=28)
{
	Car car; car.id=id; car.present=true; car.distance=distance; car.lateral=lateral;
	car.speed=speed; car.topSpeed=30;
	auto at=At(track,distance); car.p=at.p+Point{at.forward.y,-at.forward.x,0}*lateral;
	car.heading=std::atan2(at.forward.x,at.forward.y);
	return car;
}
int main()
{
	track.count=4; track.length=400000;
	track.points[0]={0,0,0}; track.points[1]={100000,0,0};
	track.points[2]={100000,100000,0}; track.points[3]={0,100000,0};
	for (float dt:{.02f,.1f}) {
		Car car=MakeCar(1,10000), lead=MakeCar(2,11500);
		Driver driver; driver.personality={.1f,.6f,.8f,.9f};
		Drive(track,driver,car,&lead,dt);
		assert(driver.tactic==Tactic::Draft && driver.rival==lead.id && driver.laneTarget==lead.lateral);
		for (float t=0;t<3;t+=dt) Drive(track,driver,car,&lead,dt);
		assert(driver.tactic==Tactic::Pass && driver.passSide!=0);
		float lane=driver.laneTarget;
		//crossing the front bumper is not enough to merge across the other car.
		car=MakeCar(1,lead.distance+100,lane,29);
		for (float t=0;t<1;t+=dt) Drive(track,driver,car,&lead,dt);
		assert(driver.tactic==Tactic::Pass && std::fabs(driver.laneTarget-lead.lateral)>230);
		//target identity survives a change in the order of nearby cars.
		Car field[2]={MakeCar(3,car.distance+3000,-lane),lead};
		Drive(track,driver,car,field,dt,2); assert(driver.rival==2);
		std::swap(field[0],field[1]); Drive(track,driver,car,field,dt,2); assert(driver.rival==2);
		car=MakeCar(1,lead.distance+1000,lane,29);
		Drive(track,driver,car,&lead,dt); assert(driver.tactic==Tactic::Line && driver.laneTarget==0);
		driver={};car=MakeCar(1,10000);car.allowDraft=false;
		Drive(track,driver,car,&lead,dt); assert(driver.tactic==Tactic::Line);
		//without a draft, pull out when close enough to pass instead of sitting off-line.
		lead=MakeCar(2,10800);
		Drive(track,driver,car,&lead,dt); assert(driver.tactic==Tactic::Pass);
		lead=MakeCar(2,11500);
		driver={};car.allowDraft=true;lead.speed=10;
		Drive(track,driver,car,&lead,dt); assert(driver.tactic==Tactic::Pass);
		//a fast car behind on the left denies that passing lane.
		field[0]=lead;field[1]=MakeCar(3,car.distance-650,-320,40);
		driver={};driver.personality.aggression=.1f;
		Drive(track,driver,car,field,dt,2);assert(driver.laneTarget>250);
		float committed=driver.laneTarget;
		field[0]=MakeCar(2,car.distance+100,0,28);car=MakeCar(1,car.distance,committed,28);
		field[1]=MakeCar(3,car.distance+50,committed+220,28);
		Drive(track,driver,car,field,dt,2);assert(driver.laneTarget<=committed+.1f);
		//yield before moving out of an obstructed lane when another car is alongside.
		track.hazardCount=1;track.hazards[0]={car.distance+3000,540,179,251};
		auto yield=Drive(track,driver,car,field,dt,2);
		assert(driver.laneTarget==car.lateral && yield.brake>0);
		Drive(track,driver,car,nullptr,dt,0);assert(driver.laneTarget<=540-179-car.halfWidth-120);
		//a stopped pack must have a leading car that can make room for everyone else.
		Car front=MakeCar(10,car.distance+250,580,0);
		Car queue[3]={MakeCar(11,car.distance+170,383,0),MakeCar(12,car.distance+40,526,0),MakeCar(13,car.distance+23,170,0)};
		Driver leader;leader.lane=leader.laneTarget=front.lateral;
		auto release=Drive(track,leader,front,queue,dt,3);
		assert(release.throttle>0 && release.brake==0);
		front=MakeCar(10,track.hazards[0].distance-550,157,0);
		queue[0]=MakeCar(11,front.distance-8,308,0);queue[1]=MakeCar(12,front.distance-212,30,0);
		leader={};leader.lane=leader.laneTarget=front.lateral;
		release=Drive(track,leader,front,queue,dt,2);
		assert(release.throttle>0 && release.brake==0);
		track.hazardCount=0;
		Drive(track,driver,car,nullptr,dt,0);assert(driver.tactic==Tactic::Line && !driver.rival);
		//nearby non-racing cars are still obstacles but never deliberate drafting targets.
		car=MakeCar(1,10000);lead=MakeCar(2,11500);lead.racing=false;driver={};
		Drive(track,driver,car,&lead,dt);assert(driver.tactic!=Tactic::Draft);
		car.racing=false;driver.laneTarget=520;
		Drive(track,driver,car,nullptr,dt);assert(driver.laneTarget==520);
	}
	Car car=MakeCar(1,10000),lead=MakeCar(2,11300,0,20);
	Driver calm,aggressive;calm.personality={0,.5f,.5f,1};aggressive.personality={1,.5f,.5f,0};
	Drive(track,calm,car,&lead,.02f);Drive(track,aggressive,car,&lead,.02f);
	assert(std::fabs(calm.laneTarget)>std::fabs(aggressive.laneTarget)+70);
	car=MakeCar(1,10000);lead=MakeCar(2,11500);
	calm={};aggressive={};calm.personality={0,.5f,.5f,1};aggressive.personality={1,.5f,.5f,0};
	for(unsigned i=0;i<60;++i) { Drive(track,calm,car,&lead,.02f);Drive(track,aggressive,car,&lead,.02f); }
	assert(calm.tactic==Tactic::Draft && aggressive.tactic==Tactic::Pass);
	//three abreast on a bend: even an aggressive middle car leaves both lanes intact.
	track.count=256;track.length=2*kPi*9216;
	for (unsigned i=0;i<track.count;++i) { float a=2*kPi*i/track.count;track.points[i]={9216*std::sin(a),9216*std::cos(a),0}; }
	car=MakeCar(1,10000);Car field[2]={MakeCar(2,10000,-330),MakeCar(3,10000,330)};
	aggressive={};aggressive.personality={1,1,1,0};
	for (unsigned i=0;i<100;++i) {
		Drive(track,aggressive,car,field,.02f,2);
		assert(aggressive.laneTarget>=-95 && aggressive.laneTarget<=95 && !aggressive.hitTime);
	}
	puts("PASS draft/pull-out, bumper-clear merge, stable rival identity, vanished rivals, closing rear traffic, third-car intrusion, hazard precedence, personalities, three-wide corner room and finish parking at 20/100 ms");
}
