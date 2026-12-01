#pragma once
#include "RaceCore.h"
#include "../drivables/LivingMount.h"

namespace RaceFence
{
	constexpr float kRecoverySeconds=1.5f;
	constexpr float kClearanceSlop=8;
	constexpr float kRearmDistance=600;
	constexpr float kLandingMargin=24;
	struct State {
		RaceCore::Point previous;
		bool sampled=false, airborne=false;
		bool spent[RaceCore::kMaxJumps]{};
		float remaining=0;
	};
	struct Result { unsigned fence=~0u; bool missed=false; float height=0, lateral=0; };

	//course adjudication uses the authored rail plane; native collision still owns contact.
	inline Result Observe(State& state, const RaceCore::Track& track, RaceCore::Point position,
		bool grounded, bool airborne, float halfLength, float halfWidth, float topSpeed, float dt)
	{
		using namespace RaceCore;
		Result result;
		if (!std::isfinite(dt) || dt<=0 || !Finite(position) || (!grounded && !airborne)) {
			state.sampled=false;
			return result;
		}
		if (grounded) state.remaining=(std::max)(0.0f,state.remaining-dt);
		Point before=state.previous;
		bool continuous=state.sampled && dt<=.25f && Distance(before,position)<=128+topSpeed*kUnits*dt*2
			&& std::fabs(position.z-before.z)<=128+topSpeed*kUnits*dt*2;
		for (unsigned i=0;i<track.jumpCount;++i) {
			const Jump& fence=track.jumps[i];
			Sample at=At(track,fence.distance);
			Point side={at.forward.y,-at.forward.x,0};
			float along=Dot(position-at.p,at.forward);
			if (std::fabs(along)>kRearmDistance) state.spent[i]=false;
			if (!continuous || state.spent[i]) continue;
			float oldAlong=Dot(before-at.p,at.forward);
			bool crossing=oldAlong<0 && along>=0;
			bool landed=state.airborne && grounded && along<0
				&& along>=-halfLength-kLandingMargin && oldAlong<=0 && along>oldAlong;
			if (!crossing && !landed) continue;
			float t=crossing ? -oldAlong/(along-oldAlong) : 1;
			Point sample=before+(position-before)*t;
			float lateral=Dot(sample-at.p,side)-fence.lateral;
			if (std::fabs(lateral)>(std::max)(track.halfWidth,fence.halfWidth)+kRearmDistance) continue;
			float height=sample.z-at.p.z;
			bool inside=std::fabs(lateral)+halfWidth<=fence.halfWidth+kClearanceSlop;
			if (landed && (!inside || height>fence.height+kClearanceSlop)) continue;
			bool cleared=crossing && inside && (airborne || state.airborne)
				&& height+kClearanceSlop>=fence.height;
			state.spent[i]=true;
			if (!cleared) {
				state.remaining=kRecoverySeconds;
				result={i,true,height,lateral};
			}
		}
		state.previous=position;
		state.airborne=airborne;
		state.sampled=true;
		return result;
	}

	inline void Limit(const State& penalty, bool grounded, float trotSpeed,
		LivingMount::State& motion, LivingMount::Input& command)
	{
		if (!grounded || penalty.remaining<=0 || !std::isfinite(trotSpeed) || trotSpeed<=0) return;
		float cap=command.cap>0 ? (std::min)(command.cap,trotSpeed) : trotSpeed;
		motion.speed=LivingMount::Clamp(motion.speed,-cap,cap);
		command.cap=cap;
		command.sprint=false;
		command.coast=false;
	}
}
