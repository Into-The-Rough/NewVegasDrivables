#pragma once
#include "BumperProbe.h"
namespace Drivables::WallResponse
{
	struct State
	{
		DrivingDynamics::WallContactState wallContact;
		float wallProbeDirection = 1.0f;
		bool fWallNear = false;
		bool snagRampNear = false;
	};
	struct Motion { float &worldX, &worldY, &yawSpeed; };
	struct Frame { float sinHeading, cosHeading, direction, dt; bool physicalResponse = true; };
	struct Diagnostics { UInt32 &hits, &rampRejects; };
	struct Services
	{
		float (*yawInertia)();
		void (*engineImpact)(TESObjectREFR*, const NiVector3&, float);
		void (*queueDetonation)(UInt32);
		bool (*impactBlur)(TESObjectREFR*, float);
	};
	struct Result { bool impact = false, continuation = true; };
	Result Resolve(State& state, TESObjectREFR* veh, const Config& c,
		const BumperProbe::Sweep& probe, Motion motion, Frame frame,
		Diagnostics diagnostics, Services services);
}
