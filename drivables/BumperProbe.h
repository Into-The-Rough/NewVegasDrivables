#pragma once
#include "Config.h"
#include "HoverGlideRuntime.h"
#include "../audio/FnvImpactBackend.h"
namespace Drivables::BumperProbe
{
	struct Sweep
	{
		float bx = 0;
		float by = 0;
		float bz = 0;
		float lx = 0;
		float ly = 0;
		float ox = 0;
		float oy = 0;
		float oz = 0;
		float pfz = 0;
		float reach = 0;
		float castLen = 0;
		float halfWidth = 0;
		float height = 0;
		float depthTolerance = 0;
		int wallColumns = 0;
		UInt32 destroyedCount = 0;
		float impactEnergyKJ = 0;
		float destructionWorkKJ = 0;
		float highReach = 0;
		float dBumperL = 0;
		float dBumperR = 0;
		float dLow[5] = {4096,4096,4096,4096,4096};
		float dHigh[5] = {4096,4096,4096,4096,4096};
		bool highSupport[5] = {};
		UInt32 colOwnerRef[5] = {};
		int colMaterial[5] = {-1,-1,-1,-1,-1};
		float colX[5] = {};
		float colY[5] = {};
		VehicleImpact::Contact colTap[5] = {};
		bool colTapPending[5] = {};
		DrivingDynamics::WallEnvelope wall;
	};
	struct Frame
	{
		float sinHeading, cosHeading, direction, pitch, planePitch;
		float absoluteSpeed, forwardSpeed, throttle, dt;
		bool ai;
	};
	void Scan(Sweep& sweep, TESObjectREFR* veh, const Config& c,
		const SceneQueries::Context& queries, UInt32 fi, HoverGlide::State& glide,
		const HoverGlideRuntime::Gate& hoverGlideGate, UInt32& actorRejects, Frame frame);
	void Finish(Sweep& sweep, const HoverGlideRuntime::Gate& hoverGlideGate);
}
