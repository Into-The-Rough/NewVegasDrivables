#pragma once
#include "PlaneDynamics.h"
#include "PlaneTakeoff.h"

namespace PlaneNavigation
{
	using namespace PlaneDynamics;
	struct Cruise {
		float height=0, heading=0, trim=0;
		bool active=false;
	};
	struct Flight {
		float height=0, heading=0, climb=0, clearance=0;
		bool contact=false;
	};
	inline bool Available(const Aircraft& spec,const State& s,const Input& in,const Flight& f)
	{
		for (unsigned i=0;i<spec.engines;++i) if (in.engine[i]<=.5f) return false;
		return Finite(in.velocity)&&std::isfinite(f.height)&&std::isfinite(f.heading)
			&&std::isfinite(f.climb)&&std::isfinite(f.clearance)&&f.clearance>12
			&&!s.grounded&&!in.grounded&&!in.crashed&&!in.ceiling&&!s.stalled&&!f.contact
			&&in.powered&&in.power>.4f&&s.throttle>.35f&&in.velocity.x>spec.cruiseMin
			&&in.wing[0]>.85f&&in.wing[1]>.85f
			&&std::fabs(in.bank)<.65f&&std::fabs(in.nose)<.4f;
	}
	inline void Engage(Cruise& c,const Flight& f)
	{
		c={f.height,f.heading,0,true};
	}
	struct Takeover { float mouseX=0, mouseY=0; };
	inline bool Manual(Takeover& t,bool looking,float mouseX,float mouseY,
		float padLook,float steering,float brake,float dt)
	{
		if (!std::isfinite(dt)||dt<=0||dt>.25f) { t={};return false; }
		if (looking) t={};
		else {
			float retain=std::exp(-dt/.18f);
			t.mouseX=t.mouseX*retain+mouseX;t.mouseY=t.mouseY*retain+mouseY;
		}
		//stored input only: camera follow, recoil and pose corrections are not pilot intent
		constexpr float mouseTakeover=12;
		return brake>.05f||std::fabs(steering)>.25f
			||(!looking&&(padLook>.3f||t.mouseX*t.mouseX+t.mouseY*t.mouseY>=mouseTakeover*mouseTakeover));
	}
	inline float Dial(float value,float low,float high)
	{
		return (-120+240*Clamp((value-low)/(high-low),0,1))*kPi/180;
	}
	inline void Guide(const Aircraft& spec,Cruise& c,const State& s,Input& in,const Flight& f,float dt)
	{
		if (!c.active||!std::isfinite(dt)||dt<=0||dt>.25f) return;
		float error=c.height-f.height;
		float climb=Clamp(error*.32f,-4,4);
		c.trim=Clamp(c.trim+Clamp(error,-10,10)*.0004f*dt,-.035f,.035f);
		float speed=(std::max)(in.velocity.x,spec.cruiseMin);
		float cl=in.mass*9.81f/(.5f*1.225f*speed*speed*spec.wingArea);
		float alpha=Clamp((cl-.28f-.45f*s.flaps)/4.4f,-.05f,.2f);
		float nose=Clamp(alpha+std::atan2(climb,speed)+(climb-f.climb)*.012f+c.trim,-.10f,.25f);
		float headingError=std::remainder(c.heading-f.heading,2*kPi);
		float bank=Clamp(-headingError*1.8f+in.omega.z*.6f,-.4f,.4f);
		in.pitch=Clamp((nose-.07f)/.45f,-1,1);
		in.roll=bank/.9f;in.rudder=0;
	}
	inline float TakeoffRun(const Aircraft& spec, float speed, float spool, float mass, float power,
		std::uint32_t preset = DrivingDynamics::kHandlingSim)
	{
		if (!std::isfinite(speed)||!std::isfinite(spool)||!std::isfinite(mass)||mass<=0
			||!std::isfinite(power)||power<.5f||spec.rotate<=0) return -1;
		//full power with the existing flap/gear drag, allowing time to lift clear
		State s;s.throttle=1;s.spool=Clamp(spool,0,1);s.flaps=1;
		Input in;in.mass=mass;in.power=power;in.powered=true;in.grounded=true;
		float rotation = spec.rotate * PlaneTakeoff::Resolve(preset).rotation;
		float distance=0;speed=(std::max)(0.0f,speed);
		for (unsigned i = 0; i < 600 && speed < rotation; ++i) {
			Advance(spec,s,true,.1f);
			//the attitude ramp starts at 69% of rotation speed and completes at rotation
			float nose=.14f*Clamp((speed-spec.rotate*.6896552f)/(spec.rotate*.2413793f),0,1);
			float sn=std::sin(nose),cs=std::cos(nose);
			in.velocity={speed*cs,0,-speed*sn};
			auto out=Evaluate(spec,s,in);
			float lift=out.acceleration.z*cs+out.acceleration.x*sn;
			float rolling=(std::min)(speed*.08f,(std::max)(0.0f,9.81f-lift)*.7f);
			float acceleration=out.acceleration.x*cs-out.acceleration.z*sn-rolling;
			if (i>40&&acceleration<.15f) return -1;
			speed=(std::max)(0.0f,speed+acceleration*.1f);distance+=speed*.1f;
		}
		return speed >= rotation ? distance + 20 : -1;
	}
	enum Clearance { kChecking, kClear, kShort, kRough, kBlocked, kUnknown, kPower };
	struct Section {
		float ground[3]={}, normal[3]={};
		bool known[3]={}, wet=false, obstruction=false, complete=true;
	};
	inline Clearance Surface(const Section& s, const float previous[3], float distance,
		std::uint32_t preset = DrivingDynamics::kHandlingSim)
	{
		if (!s.complete) return kUnknown;
		if (s.obstruction) return kBlocked;
		for (unsigned i=0;i<3;++i)
			if (!s.known[i]||!std::isfinite(s.ground[i])||!std::isfinite(s.normal[i])) return kUnknown;
		if (s.wet) return kRough;
		auto tune = PlaneTakeoff::Resolve(preset);
		if (tune.strength > 0) {
			PlaneArcade::Ground ground;
			for (unsigned i = 0; i < 3; ++i) {
				ground.Add(0, s.ground[i] * 70, s.normal[i]);
				if (std::fabs(s.ground[i] - previous[i]) > distance * (tune.automatic ? .75f : .4f) + .2f) return kRough;
			}
			return PlaneTakeoff::Runway(tune, ground) ? kClear : kRough;
		}
		for (unsigned i=0;i<3;++i)
			if (s.normal[i]<.97f||std::fabs(s.ground[i]-previous[i])>distance*.14f+.2f) return kRough;
		float low=(std::min)(s.ground[0],(std::min)(s.ground[1],s.ground[2]));
		float high=(std::max)(s.ground[0],(std::max)(s.ground[1],s.ground[2]));
		return high-low>.65f?kRough:kClear;
	}
}
