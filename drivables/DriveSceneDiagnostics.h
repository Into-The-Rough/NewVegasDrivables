#pragma once

class TESObjectREFR;
class NiAVObject;

namespace Drivables
{
	namespace SuspensionSprings { struct State; }
	namespace LandingRuntime { struct State; }
	namespace ChassisPresentation { struct State; }
	namespace MountSuspension { struct State; }
}

namespace Drivables::DriveSceneDiagnostics
{
	struct DeckFrame
	{
		TESObjectREFR* vehicle;
		NiAVObject* bodyRoot;
		float dt, verticalSpeed;
		bool airborne;
	};
	struct MountSample
	{
		float ground, visibleZ, driftX, driftY, trueVelocity;
		bool traceRider;
	};
	struct MountRecord
	{
		float bodyZ, verticalSpeed, impulseZ, torqueX, torqueY, upDot;
		float support[4];
		float groundLift, rigDrop, settle;
	};
	void TraceDeck(const SuspensionSprings::State& springs,
		const LandingRuntime::State& landing, const ChassisPresentation::State& chassis,
		const MountSuspension::State& mount, DeckFrame frame);
	MountSample SampleMount(TESObjectREFR* vehicle, const SuspensionSprings::State& springs,
		float dt, float settle);
	void TraceRider(NiAVObject* pivot);
	void TraceMount(const MountSample& sample, const MountRecord& record);
}
