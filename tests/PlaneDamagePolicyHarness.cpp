#include "../dynamics/PlaneDamage.h"
#include "../dynamics/PlaneDynamics.h"
#include "../dynamics/BodyDent.h"
#include "../dynamics/BumperContact.h"
#include <cassert>
#include <cstdio>
#include <limits>

int main()
{
	using namespace PlaneDamagePolicy;
	assert(Side(kProfile,80,400,115)==0&&Side(kProfile,80,-400,115)==1);
	assert(Side(kProfile,120,110,115)==-1&&Side(kProfile,29,152,22)==-1&&Side(kProfile,80,400,30)==-1);
	assert(Crash(7.29f)==0&&Crash(12)==0&&Crash(17.51f)<.16f&&Crash(26)==1);
	assert(Shot(0)==0&&Shot(45)==.1f&&Shot(450)==1);
	float damage[2]={};assert(Mask(damage)==0);damage[1]=1;assert(Mask(damage)==2);
	BumperContact::Contact contact;contact.body[0]=1;contact.body[1]=2;contact.vehicle[0].epoch=1;
	contact.tick=10;BumperContact::Episodes episodes;
	float peak=Crash(23);assert(episodes.Delta(contact,0,0,peak)==peak);
	for(unsigned i=0;i<100;++i) { ++contact.tick;assert(episodes.Delta(contact,0,0,peak)==0); }
	assert(episodes.Delta(contact,0,1,peak)==peak);
	contact.tick+=751;assert(episodes.Delta(contact,0,0,peak)==peak);
	PlaneDynamics::State state;state.spool=1;state.gear=0;
	PlaneDynamics::Input input;input.velocity={40,0,-3};input.powered=true;
	auto intact=PlaneDynamics::Evaluate(PlaneSpec::kSmallPlane,state,input);
	input.wing[0]=Lift(1,true);auto left=PlaneDynamics::Evaluate(PlaneSpec::kSmallPlane,state,input);
	assert(left.acceleration.z<intact.acceleration.z*.7f&&left.acceleration.x<intact.acceleration.x);
	assert(left.angularAcceleration.x< -2);
	input.wing[0]=1;input.wing[1]=Lift(1,true);auto right=PlaneDynamics::Evaluate(PlaneSpec::kSmallPlane,state,input);
	assert(right.angularAcceleration.x>2&&std::fabs(left.angularAcceleration.x+right.angularAcceleration.x)<1e-6f);
	input.wing[0]=Lift(1,true);auto both=PlaneDynamics::Evaluate(PlaneSpec::kSmallPlane,state,input);
	assert(both.acceleration.z<intact.acceleration.z*.3f&&both.angularAcceleration.x==0);
	input.wing[0]=input.wing[1]=1;
	auto repaired=PlaneDynamics::Evaluate(PlaneSpec::kSmallPlane,state,input);assert(repaired.acceleration.z==intact.acceleration.z);
	float nan=std::numeric_limits<float>::quiet_NaN();
	assert(Crash(nan)==0&&Shot(nan)==0&&Side(kProfile,nan,400,115)==-1);
	input.wing[0]=nan;assert(PlaneDynamics::Evaluate(PlaneSpec::kSmallPlane,state,input).acceleration.z==0);
	BodyDent::Field field;
	assert(BodyDent::GetProfile(kProfile)==&BodyDent::kPlaneProfile);
	assert(BodyDent::Impact(BodyDent::kPlaneProfile,{80,400,120},{0,0,1},8,0,field));
	assert(BodyDent::Evaluate({80,400,120},field).position.z==112);
	assert(!BodyDent::Impact(BodyDent::kPlaneProfile,{80,400,20},{0,0,1},8,0,field));
	std::puts("PASS plane damage: wing-only hits, forgiving crash threshold, impact episode deduplication, asymmetric lift/roll, drag, repair, invalid inputs and wing dent field");
}
