#pragma once
#include "PlaneDynamics.h"
#include "PlaneDamage.h"

namespace PlaneEngine
{
	struct Engine {
		float damage=0, power=1, speed=0, angle=0, smoke=0;
		bool cough=false;
	};
	struct State { Engine side[PlaneDynamics::kMaxEngines];float time=0; };
	inline unsigned Stage(float damage) { return damage>=1?3:damage>=.7f?2:damage>=.35f?1:0; }
	inline void Advance(const PlaneDynamics::Aircraft& spec,State& state,const float (&damage)[PlaneDynamics::kMaxEngines],
		float health,float spool,float airspeed,bool powered,unsigned seed,float dt)
	{
		using namespace PlaneDynamics;
		if (!std::isfinite(dt)||dt<=0||dt>.25f||!std::isfinite(spool)||!std::isfinite(airspeed)) return;
		state.time=std::fmod(state.time+dt,5.0f);
		float wear=.65f*(1-PlaneDamagePolicy::Unit(health));
		for (unsigned i=0;i<spec.engines&&i<kMaxEngines;++i) {
			auto& e=state.side[i];
			e.damage=(std::max)(PlaneDamagePolicy::Unit(damage[i]),wear);
			float phase=std::fmod(state.time+i*(5.0f/spec.engines)+(seed%100)*.05f,5.0f);
			e.cough=powered&&spool>.2f&&e.damage>=.35f&&e.damage<1&&phase<.18f+.3f*e.damage;
			e.power=e.damage>=1?0:(1-.65f*e.damage)*(e.cough?.25f:1.0f);
			float spin=Clamp(spool,0,1)*std::sqrt(e.power);
			e.speed=Approach(e.speed,spin,2,dt);
			e.angle=std::fmod(e.angle+(e.speed*spec.propRate+Clamp(airspeed,0,80)*.08f)*dt,2*kPi);
			float smoke=powered||spool>.05f?Clamp((e.damage-.2f)/.8f,0,1):0;
			e.smoke=Approach(e.smoke,smoke,2,dt);
		}
	}
}
