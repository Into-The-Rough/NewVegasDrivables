#pragma once
#include "PlaneDynamics.h"

namespace PlaneEffects
{
	constexpr float kTrailBirths = 6;
	constexpr float kDustBirths = 100;
	constexpr float kSampleSeconds = .1f;
	constexpr float kSampleTravel = 640;
	constexpr unsigned kMaxPlanes = 4;
	enum Surface { kNone, kLoose, kHard, kWater };
	enum Emitter { kTrailL, kTrailR, kDustL, kDustR, kSprayL, kSprayR,
		kGritL, kGritR, kSparksL, kSparksR, kSmoke0,
		kEmitters = kSmoke0 + PlaneDynamics::kMaxEngines };
	constexpr float kSprayBirths=65, kGritBirths=8, kSparkBirths=100, kSmokeBirths=30;
	inline float Unit(float x) { return std::isfinite(x)?PlaneDynamics::Clamp(x,0,1):0; }
	inline float Smooth(float x) { x=Unit(x);return x*x*(3-2*x); }
	inline float Trail(const PlaneDynamics::Aircraft& spec,float speed,float climb,float bank,bool grounded)
	{
		if (grounded||!std::isfinite(speed)||!std::isfinite(climb)||!std::isfinite(bank)) return 0;
		float turn=Unit(Smooth((climb-2)/6)+Smooth((std::fabs(bank)-.12f)/.43f));
		return Smooth((speed-spec.trailStart)/spec.trailBand)*(.45f+.55f*turn);
	}
	inline float Dust(float spool,float clearance,float up,float surface)
	{
		if (!std::isfinite(clearance)||clearance<0||clearance>=380||up<.65f) return 0;
		return Unit(spool)*Unit(spool)*Smooth((380-clearance)/220)*Unit(up)*Unit(surface);
	}
	inline float LowPass(const PlaneDynamics::Aircraft& spec,float speed,float clearance,float up)
	{
		if (!std::isfinite(speed)||!std::isfinite(clearance)||clearance<0||up<.65f) return 0;
		return Smooth((speed-spec.passStart)/spec.passBand)*Smooth((900-clearance)/750)*Unit(up);
	}
	struct Feel { float wind=0, strain=0, rattle=0, roll=0; };
	inline Feel Maneuver(const PlaneDynamics::Aircraft& spec,float speed,float bank,float brake,float gap,float damage,bool grounded,bool powered)
	{
		Feel out;
		if (!std::isfinite(speed)||!std::isfinite(bank)||!std::isfinite(gap)) return out;
		float moving=Smooth((speed-spec.feelStart)/spec.feelBand);
		float turn=grounded?0:Smooth((std::fabs(bank)-.18f)/.55f)*moving;
		float low=grounded?0:Smooth((900-gap)/750)*moving;
		out.wind=grounded?0:Unit(Unit(brake)*.6f+turn*.5f+low*.4f)*moving;
		out.strain=powered?turn:0;
		out.rattle=Unit(damage)*Unit(moving+.25f)*(powered?1.0f:.65f);
		out.roll=PlaneDynamics::Clamp(bank*4,-3.5f,3.5f)*turn;
		return out;
	}
	//control surfaces trail the stick at hand speed, a key tap still reaches full travel in 0.4 s
	constexpr float kSurfaceLag=.12f, kSurfaceRate=2.5f;
	struct Surfaces { float roll=0, pitch=0, rudder=0; };
	inline float Servo(float current,float target,float dt)
	{
		if (!std::isfinite(current)) current=0;
		target=std::isfinite(target)?PlaneDynamics::Clamp(target,-1,1):0;
		if (!std::isfinite(dt)||dt<=0) return current;
		dt=(std::min)(dt,.25f);
		float limit=kSurfaceRate*dt;
		return current+PlaneDynamics::Clamp((target-current)*(1-std::exp(-dt/kSurfaceLag)),-limit,limit);
	}
	inline void Move(Surfaces& s,float roll,float pitch,float rudder,float dt)
	{
		s.roll=Servo(s.roll,roll,dt);s.pitch=Servo(s.pitch,pitch,dt);s.rudder=Servo(s.rudder,rudder,dt);
	}
	inline float Fade(float current,float target,float dt)
	{
		if (!std::isfinite(dt)||dt<=0||dt>.25f) return 0;
		float out=Unit(current)+(Unit(target)-Unit(current))*(1-std::exp(-dt/.18f));
		return out<.001f?0:out;
	}
}
