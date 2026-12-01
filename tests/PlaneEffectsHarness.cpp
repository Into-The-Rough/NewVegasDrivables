#include "../dynamics/PlaneEffects.h"
#include <cassert>
#include <cstdio>
#include <limits>

using namespace PlaneEffects;

static float Settle(float target,int hz,float initial=0)
{
	for (int i=0;i<hz;i++) initial=Fade(initial,target,1.0f/hz);
	return initial;
}

int main()
{
	assert(Trail(PlaneSpec::kSmallPlane,40,8,.8f,true)==0);
	assert(Trail(PlaneSpec::kSmallPlane,0,8,.8f,false)==0 && Trail(PlaneSpec::kSmallPlane,16,8,.8f,false)==0);
	float cruise=Trail(PlaneSpec::kSmallPlane,36,0,0,false),climb=Trail(PlaneSpec::kSmallPlane,36,12,0,false),turn=Trail(PlaneSpec::kSmallPlane,36,0,.7f,false);
	assert(cruise>.44f && cruise<.46f && climb>.99f && turn>.99f);
	assert(Trail(PlaneSpec::kSmallPlane,36,4,0,false)>cruise && Trail(PlaneSpec::kSmallPlane,36,0,.3f,false)>cruise);
	assert(Trail(PlaneSpec::kSmallPlane,36,0,-.7f,false)==turn);
	assert(Trail(PlaneSpec::kSmallPlane,35,-7,0,false)==cruise);
	assert(Trail(PlaneSpec::kSmallPlane,36,12,.7f,false)==1);
	assert(Trail(PlaneSpec::kSmallPlane,22,12,0,false)<climb && Trail(PlaneSpec::kSmallPlane,16,12,1,false)==0);
	assert(Trail(PlaneSpec::kSmallPlane,20,0,0,false)>0 && Trail(PlaneSpec::kSmallPlane,20,0,0,false)<cruise);
	assert(Dust(0,120,1,1)==0);
	assert(Dust(1,120,1,1)==1);
	assert(Dust(.5f,120,1,1)==.25f);
	assert(Dust(1,120,1,.65f)<Dust(1,120,1,1));
	assert(Dust(1,120,1,0)==0);
	assert(Dust(1,380,1,1)==0 && Dust(1,-1,1,1)==0);
	assert(Dust(1,270,1,1)>0 && Dust(1,270,1,1)<1);
	assert(Dust(1,120,.64f,1)==0 && Dust(1,120,-1,1)==0);
	assert(LowPass(PlaneSpec::kSmallPlane,36,150,1)==1&&LowPass(PlaneSpec::kSmallPlane,36,900,1)==0&&LowPass(PlaneSpec::kSmallPlane,10,100,1)==0);
	assert(LowPass(PlaneSpec::kSmallPlane,36,-10,1)==0&&LowPass(PlaneSpec::kSmallPlane,36,100,.5f)==0);
	assert(LowPass(PlaneSpec::kSmallPlane,36,250,1)>LowPass(PlaneSpec::kSmallPlane,36,700,1));
	auto normal=Maneuver(PlaneSpec::kSmallPlane,40,0,0,2000,0,false,true);
	auto bank=Maneuver(PlaneSpec::kSmallPlane,40,.8f,0,2000,0,false,true);
	auto brake=Maneuver(PlaneSpec::kSmallPlane,40,0,1,2000,0,false,true);
	assert(normal.wind==0&&normal.strain==0&&normal.roll==0);
	assert(bank.wind>0&&bank.strain>.9f&&bank.roll>2&&bank.roll<3.5f);
	assert(brake.wind>normal.wind&&brake.strain==0);
	assert(Maneuver(PlaneSpec::kSmallPlane,40,-.8f,0,2000,0,false,true).roll==-bank.roll);
	assert(Maneuver(PlaneSpec::kSmallPlane,40,.8f,0,2000,0,true,true).roll==0);
	assert(Maneuver(PlaneSpec::kSmallPlane,40,.8f,0,2000,0,false,false).strain==0);
	assert(Maneuver(PlaneSpec::kSmallPlane,40,0,0,2000,.8f,false,true).rattle>.7f);
	float nan=std::numeric_limits<float>::quiet_NaN();
	assert(Trail(PlaneSpec::kSmallPlane,nan,1,1,false)==0 && Trail(PlaneSpec::kSmallPlane,35,nan,1,false)==0 && Trail(PlaneSpec::kSmallPlane,35,1,nan,false)==0);
	assert(Dust(nan,120,1,1)==0 && Dust(1,nan,1,1)==0 && Dust(1,120,nan,1)==0 && Dust(1,120,1,nan)==0);
	assert(Fade(1,1,nan)==0 && Fade(1,1,.5f)==0 && Fade(1,1,0)==0);
	assert(std::isfinite(Fade(nan,1,.01f)));
	{
		auto travel=[](float hz,float seconds){ Surfaces s;for (int i=0;i<(int)(seconds*hz);i++) Move(s,1,-1,1,1/hz);return s; };
		Surfaces tap=travel(60,.1f);
		assert(tap.rudder>.2f && tap.rudder<.3f && tap.pitch==-tap.rudder);
		assert(travel(60,.35f).rudder<.9f && travel(60,1).rudder>.99f);
		assert(std::fabs(travel(30,.5f).rudder-travel(144,.5f).rudder)<.03f);
		assert(Servo(.5f,nan,.016f)<.5f && Servo(nan,1,.016f)>0 && Servo(.5f,1,nan)==.5f && Servo(0,5,10)<=1);
	}
	assert(std::fabs(Settle(1,30)-Settle(1,120))<.00001f);
	assert(Settle(0,60,1)<.004f && Settle(1,60)>.996f);
	assert(Settle(0,60,Settle(0,60,1))==0);
	for (int i=0;i<200;i++) {
		float x=(i-50)*.03f;
		float values[]={Trail(PlaneSpec::kSmallPlane,x*35,x*7,x,false),Dust(x,x*200,x,x),Fade(x,1-x,.016f)};
		for (float value:values) assert(std::isfinite(value) && value>=0 && value<=1);
	}
	std::puts("PASS plane effects: flight envelope, spool/height/material response, invalid inputs, frame-rate independent fading, surface travel and bounds");
}
