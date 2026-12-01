#pragma once
#include "PlaneDynamics.h"

namespace PlaneArcade
{
	using namespace PlaneDynamics;
	enum Cue { kNone, kFast, kSink, kLevel, kApproach, kFlare, kBrake, kGear, kTerrain };
	struct Ground {
		float gap=100000, low=100000, high=-100000, normal=1;
		unsigned samples=0;
		bool wet=false;
		void Add(float clearance,float height,float normalZ) {
			if (!std::isfinite(clearance)||!std::isfinite(height)||!std::isfinite(normalZ)) return;
			gap=(std::min)(gap,clearance);low=(std::min)(low,height);high=(std::max)(high,height);
			normal=(std::min)(normal,normalZ);++samples;
		}
		bool Smooth() const { return samples==3&&normal>.94f&&high-low<70&&!wet; }
	};
	struct Approach { float steady=0, flare=0; Cue cue=kNone; };
	struct SlideState { float debt=0, timer=0; bool active=false; };
	struct Slide { float damage=0, scrape=0; bool active=false, started=false; };
	inline Slide Belly(SlideState& state,const Ground& ground,float gear,float up,float speed,
		float sink,float impact,bool contact,float dt)
	{
		Slide out;
		if (!std::isfinite(dt)||dt<=0||dt>.25f||!std::isfinite(speed)||!std::isfinite(sink)
			||!std::isfinite(impact)||!std::isfinite(up)||!std::isfinite(gear)) return out;
		out.active=ground.Smooth()&&ground.gap< -8&&ground.gap> -140&&gear<.25f
			&&up>.9f&&sink<6&&impact<8&&speed>1&&(contact||state.active);
		out.started=out.active&&!state.active;
		if (out.active) {
			out.scrape=Clamp(speed/25,0,1);
			state.debt+=(out.started?.06f+.004f*sink*sink:0)+(std::min)(speed,45.0f)*dt*.00045f;
		}
		state.timer+=dt;
		if(out.started||state.timer>=.2f||!out.active) {
			out.damage=state.debt;state.debt=0;state.timer=0;
		}
		state.active=out.active;
		return out;
	}
	inline Approach Landing(const Aircraft& spec,const State& s,const Input& in,const Ground& ground,float climb)
	{
		Approach result;
		if (in.grounded||!in.assisted||in.crashed||!std::isfinite(climb)) return result;
		float speed=in.velocity.x;
		bool hasGround=ground.samples&&ground.gap<2100;
		if (!hasGround) { if(in.airBrake>.1f)result.cue=kBrake;return result; }
		if (s.gear<.99f) { if(climb<-.5f)result.cue=kGear;return result; }
		if (speed>spec.approach) result.cue=kFast;
		else if (climb< -6) result.cue=kSink;
		else if (std::fabs(in.bank)>.28f) result.cue=kLevel;
		else if (!ground.Smooth()) result.cue=kTerrain;
		else if (s.throttle<.65f&&climb<1) result.cue=kApproach;
		if (!ground.Smooth()||s.throttle>=.65f||speed<spec.approachLow||speed>spec.approachHigh||climb>1
			||climb< -8||std::fabs(in.bank)>.4f||std::fabs(in.nose)>.45f
			||in.wing[0]<.8f||in.wing[1]<.8f) return result;
		result.steady=Clamp((spec.approachHigh-speed)/spec.approachBand,0,1)*Clamp((2100-ground.gap)/700,0,1);
		result.flare=result.steady*Clamp((560-ground.gap)/350,0,1);
		if (result.flare>.5f) result.cue=kFlare;
		return result;
	}
	inline Vec FlareForce(const Approach& help,const Ground& ground,float climb,float accelerationZ)
	{
		if (help.flare<=0||ground.gap<=0||climb>=0) return {};
		float target=-Clamp(.8f+ground.gap/70*.3f,.8f,3.2f);
		float extra=Clamp((target-climb)*1.8f-(accelerationZ-9.81f),0,6)*help.flare;
		return {0,0,extra};
	}
	//under the rate law any stick or mouse input flies the plane, the helper only steadies it hands off
	constexpr float kHandsOff=.05f;
	inline void Stabilize(const Aircraft& spec,const Approach& help,const Input& in,Output& out)
	{
		if (help.steady<=0) return;
		if (in.rate&&(std::fabs(in.pitch)>kHandsOff||std::fabs(in.roll)>kHandsOff)) return;
		float authority=Clamp(in.velocity.x*in.velocity.x/900,.35f,2);
		float agile=Clamp(spec.agility,.05f,4.0f),damp=std::sqrt(agile);
		float bank=Clamp(in.roll,-1,1)*.35f;
		float nose=-.015f+Clamp(in.pitch,-1,1)*.18f+help.flare*.10f;
		Vec gentle={authority*((bank-in.bank)*4.8f*agile-in.omega.x*3.5f*damp),
			authority*((in.nose-nose)*3.8f*agile-in.omega.y*3.5f*damp),out.angularAcceleration.z};
		out.angularAcceleration=Add(Scale(out.angularAcceleration,1-help.steady),Scale(gentle,help.steady));
	}
	inline const char* Label(Cue cue) {
		switch(cue) {
		case kFast:return "TOO FAST - HOLD S";
		case kSink:return "DESCENDING TOO FAST";
		case kLevel:return "LEVEL THE WINGS";
		case kApproach:return "STEADY APPROACH";
		case kFlare:return "EASE IT DOWN";
		case kBrake:return "AIR BRAKE";
		case kGear:return "LOWER LANDING GEAR";
		case kTerrain:return "UNEVEN GROUND";
		default:return "";
		}
	}
}
