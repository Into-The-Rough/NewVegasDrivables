#pragma once
#include "DynamicsCore.h"
#include "RaceCore.h"

namespace RaceCycle
{
	constexpr unsigned kSteeringSolveSteps=12;
	inline float SteeringIntent(const DrivingDynamics::State& state, const DrivingDynamics::Parameters& params,
		float rack, float lateralG, bool supported, const DrivingDynamics::MotorcycleControlPreset& preset)
	{
		//race steering describes wheel angle; the rider's nonlinear input curve describes effort.
		//invert feedforward only; cancelling yaw/slip feedback destabilizes the bike.
		auto feedForward=preset;
		feedForward.yawFeedback=feedForward.sideslipFeedback=0;
		float low=-1, high=1;
		for (unsigned i=0;i<kSteeringSolveSteps;++i) {
			float intent=(low+high)*.5f;
			auto output=DrivingDynamics::MotorcycleRiderControl(state,params,
				DrivingDynamics::MotorcycleLowSpeedSteering(intent,preset),
				DrivingDynamics::ShapeMotorcycleRiderIntent(intent,preset),lateralG,supported,feedForward);
			if (output.steering<rack) low=intent; else high=intent;
		}
		return (low+high)*.5f;
	}
	constexpr float kSprintDrain=18, kRecovery=6, kKickCost=10, kSprintCadence=1.2f;
	constexpr float kRemountSeconds=25;
	struct Energy {
		float reserve=100, burst=0, rest=0;
		bool active=false;
	};
	inline bool CanSprint(const Energy& energy, const RaceCore::Personality& p, bool finish)
	{
		return energy.burst>0 || (energy.rest<=0 && energy.reserve>=(finish ? 20.0f : 40+25*p.composure));
	}
	inline bool StepEnergy(Energy& energy, const RaceCore::Personality& p, float dt, bool permitted, bool requested, bool finish)
	{
		if (!std::isfinite(dt) || dt<=0) return false;
		dt=DrivingDynamics::Clamp(dt,0,.1f);
		energy.rest=(std::max)(0.0f,energy.rest-dt);
		if (permitted && requested && CanSprint(energy,p,finish)) {
			if (energy.burst<=0) energy.burst=finish ? 4.0f : 2+1.5f*p.aggression;
			float cost=kSprintDrain*dt;
			energy.active=energy.reserve>=cost;
			if (energy.active) {
				energy.reserve-=cost;
				energy.burst=(std::max)(0.0f,energy.burst-dt);
				if (energy.burst<=0) energy.rest=5+3*p.composure;
				return true;
			}
		}
		energy.active=false;
		if (energy.burst>0) { energy.burst=0; energy.rest=5+3*p.composure; }
		energy.reserve=(std::min)(100.0f,energy.reserve+kRecovery*dt);
		return false;
	}
	inline void ApplyEffort(DrivingDynamics::Parameters& params, float scale, bool sprint=false, float catchup=0)
	{
		if (!params.bicycle || params.motorcycle || !std::isfinite(scale)) return;
		scale=DrivingDynamics::Clamp(scale,.96f,1.04f);
		float pursuit=1+(std::isfinite(catchup) ? DrivingDynamics::Clamp(catchup,0,RaceCore::kCatchupMax) : 0);
		params.engineTorque*=scale*pursuit;
		params.clutchCapacity*=scale*pursuit;
		float cadence=(1+(scale-1)*.5f)*(sprint ? kSprintCadence : 1)*pursuit;
		params.engineMaxRPM*=cadence;
		params.shiftUpLightRPM*=cadence;
		params.shiftUpFullRPM*=cadence;
		params.shiftDownRPM*=cadence;
	}
}
