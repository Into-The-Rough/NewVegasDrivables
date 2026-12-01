#include "../dynamics/PlaneCrash.h"
#include <cassert>
#include <cstdio>
#include <limits>

using namespace PlaneCrash;
static bool Near(float a,float b) { return std::fabs(a-b)<.0001f; }
int main()
{
	for (float dt:{1.0f/30,1.0f/60,1.0f/120}) {
		State gentle;
		auto bump=Advance(gentle,{},7.29f,0,true,dt);
		assert(bump.damage==0&&!gentle.crashed&&!bump.cutEngine);
		for(int i=0;i<int(4/dt);++i)
			assert(Advance(gentle,{0,0,9.81f*dt},0,0,true,dt).damage==0);
		assert(!gentle.crashed);
		State hard;
		auto first=Advance(hard,{-13.46f,0,0},13.46f,0,true,dt);
		assert(Near(first.damage,HullDamage(13.46f))&&first.damage>.22f&&hard.crashed);
		assert(!first.cutEngine);
		float total=first.damage;unsigned cuts=0;
		//the first visible velocity drop must not consume the damage allowance for the entire crash
		for(int i=0;i<int(.2f/dt);++i) {
			auto continued=Advance(hard,{-15*dt/.2f,0,0},0,0,true,dt);
			total+=continued.damage;cuts+=continued.cutEngine;
		}
		assert(Near(total,1)&&cuts==1);
		for(int i=0;i<int(1/dt);++i) {
			auto duplicate=Advance(hard,{},28.46f,0,true,dt);
			assert(duplicate.damage==0&&!duplicate.cutEngine);
		}
		for(int i=0;i<int(2/dt);++i) Advance(hard,{},0,0,false,dt);
		assert(Advance(hard,{},13.46f,0,true,dt).damage>.22f);
		State native;
		State gradual;float gradualDamage=0;
		for(int i=0;i<int(.3f/dt);++i)
			gradualDamage+=Advance(gradual,{-30*dt/.3f,0,0},0,0,true,dt).damage;
		assert(Near(gradualDamage,1)&&gradual.crashed);
		auto fast=Advance(native,{},38.9f,0,true,dt);
		assert(fast.damage==1&&fast.cutEngine&&native.crashed);
		State wheels;
		assert(Advance(wheels,{},0,4,false,dt).damage==0&&!wheels.crashed);
		assert(Near(Advance(wheels,{},0,17.51f,false,dt).damage,PlaneDynamics::ImpactDamage(17.51f)));
		assert(!wheels.crashed);
		State rotating;
		float damage=Advance(rotating,{-7,0,0},0,0,true,dt).damage;
		damage+=Advance(rotating,{7,0,0},0,0,true,dt).damage;
		assert(damage==0&&!rotating.crashed);
		State supported;
		assert(Advance(supported,{0,0,7.29f+9.81f*dt},0,0,true,dt).damage==0);
		for(int i=0;i<int(5/dt);++i)
			assert(Advance(supported,{0,0,9.81f*dt},0,0,true,dt).damage==0);
		assert(!supported.crashed);
		for(int i=0;i<int(2/dt);++i) Recover(native,false,true,false,dt);
		assert(native.crashed);
		for(int i=0;i<int(.5f/dt);++i) Recover(native,true,true,false,dt);
		assert(native.crashed);
		Recover(native,false,true,false,dt);
		for(int i=0;i<int(2/dt);++i) Recover(native,true,false,true,dt);
		assert(!native.crashed);
	}
	State bad;
	float nan=std::numeric_limits<float>::quiet_NaN();
	assert(Advance(bad,{nan,0,0},30,0,true,.016f).damage==0&&!bad.active);
	assert(Advance(bad,{},30,0,true,0).damage==0&&!bad.active);
	assert(HullDamage(nan)==0&&HullDamage(8)==0&&HullDamage(24)==1);
	PlaneDynamics::State flight;PlaneDynamics::Input in;
	in.velocity={38.9f,0,0};in.bank=.5f;in.nose=.4f;
	in.pitch=1;in.roll=1;in.rudder=1;in.crashed=true;in.omega={1,1,1};
	auto crash=PlaneDynamics::Evaluate(PlaneSpec::kSmallPlane,flight,in);
	in.assisted=false;in.pitch=in.roll=in.rudder=0;in.crashed=false;
	auto passive=PlaneDynamics::Evaluate(PlaneSpec::kSmallPlane,flight,in);
	assert(Near(crash.angularAcceleration.x,passive.angularAcceleration.x));
	assert(Near(crash.angularAcceleration.y,passive.angularAcceleration.y));
	assert(Near(crash.angularAcceleration.z,passive.angularAcceleration.z));
	assert(Near(crash.acceleration.z,passive.acceleration.z));
	assert(PlaneDynamics::Dot(in.omega,crash.angularAcceleration)<0);
	puts("PASS plane crash: split arrest, native closing speed, deduplication, support rejection, gentle taxi/wheel landing, recovery and passive aerodynamics at 30/60/120 Hz");
}
