#pragma once
#include "PlaneDynamics.h"

namespace PlaneCrash
{
	using PlaneDynamics::Vec;
	constexpr float kSafeSpeed=8, kWreckSpeed=24;
	constexpr float kImpulseWindow=.35f, kQuietSeconds=.75f;
	constexpr float kHullFriction=.55f;
	struct State {
		Vec impulse;
		float age=0, quiet=0, peak=0, charged=0, recovery=0;
		bool active=false, crashed=false, cut=false;
	};
	struct Result { float damage=0, speed=0; bool cutEngine=false; };
	inline float HullDamage(float speed)
	{
		if (!std::isfinite(speed)||speed<=kSafeSpeed) return 0;
		return PlaneDynamics::Clamp((speed*speed-kSafeSpeed*kSafeSpeed)
			/(kWreckSpeed*kWreckSpeed-kSafeSpeed*kSafeSpeed),0,1);
	}
	//wheel touchdowns already have their own forgiving curve; hull strikes use lost kinetic energy
	inline Result Advance(State& s,Vec delta,float closing,float touchdown,bool contact,float dt)
	{
		using namespace PlaneDynamics;
		Result out;
		if (!Finite(delta)||!std::isfinite(closing)||!std::isfinite(touchdown)
			||!std::isfinite(dt)||dt<=0||dt>.25f) return out;
		if (!contact) delta={};
		//resting hull support cancels gravity every frame; it is not additional crash energy
		if (delta.z>0) delta.z=(std::max)(0.0f,delta.z-9.81f*dt);
		float kick=std::sqrt(Dot(delta,delta));
		bool strike=closing>2||kick>(std::max)(.25f,20*dt)||touchdown>2;
		if (strike&&!s.active) { s.active=true;s.age=0;s.quiet=0;s.peak=0;s.charged=0;s.cut=false;s.impulse={}; }
		if (s.active) {
			s.quiet=strike?0:s.quiet+dt;
			//sum vectors only during the initial arrest, never repeated manifold points or resting support
			if (s.age<kImpulseWindow) s.impulse=Add(s.impulse,delta);
			s.age+=dt;
			s.peak=(std::max)(s.peak,(std::max)(closing,std::sqrt(Dot(s.impulse,s.impulse))));
			float requested=(std::max)(HullDamage(s.peak),ImpactDamage(touchdown));
			out.damage=(std::max)(0.0f,requested-s.charged);
			s.charged=(std::max)(s.charged,requested);
			out.speed=(std::max)(s.peak,touchdown);
			out.cutEngine=!s.cut&&s.charged>=.5f;
			s.cut=s.cut||out.cutEngine;
			if (s.peak>kSafeSpeed) s.crashed=true;
			if (s.quiet>=kQuietSeconds) s.active=false;
		}
		return out;
	}
	inline void Recover(State& s,bool clearOfHull,bool airborne,bool settledOnWheels,float dt)
	{
		if (!std::isfinite(dt)||dt<=0||dt>.25f) return;
		s.recovery=clearOfHull&&(airborne||settledOnWheels)?s.recovery+dt:0;
		if (s.recovery>=1) s.crashed=false;
	}
}
