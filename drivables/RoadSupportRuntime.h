#pragma once
#include "Config.h"
#include "SceneQueries.h"
#include "RideDatumSettle.h"

namespace Drivables
{
	namespace SuspensionSprings { struct State; }
	namespace MountSuspension { struct State; }
	namespace ChassisPresentation { struct State; }
	namespace ContactSampling { struct State; }
}

namespace Drivables::RoadSupportRuntime
{
	struct State
	{
		float rideRawF = 0, rideRawR = 0;
		float rideRest = 35.0f;
		bool rideFallback = false;
		float zConst = 62.5f;
		RideDatumSettle::State datum;
	};
	struct Geometry
	{
		float dynamicsFront = 0, dynamicsRear = 0, dynamicsHalfTrack = 0;
		float dynamicsWheelbase = 0, dynamicsTrack = 0;
	};
	struct ProbeInput
	{
		TESObjectREFR* vehicle;
		TESObjectREFR* ignore;
		const Geometry& geometry;
		float heading, dt;
		UInt32 filterInfo;
	};
	struct Services { SceneQueries::Context (*queryContext)(); };
	struct Calibration { bool calibrated = false; float rideF = 0, rideR = 0; };
	Calibration Prepare(State& state, SuspensionSprings::State& springs,
		MountSuspension::State& mount, ChassisPresentation::State& chassis,
		const ContactSampling::State& contacts, const Config& config,
		const ProbeInput& input, const Services& services);
	//entry and righting: no earlier datum describes this attitude
	void DiscardDatum(State& state, SuspensionSprings::State& springs);
	//recoveries: a settled datum carries over until the placed hull rests again
	void RequestSettledDatum(State& state, SuspensionSprings::State& springs);
	void Commit(SuspensionSprings::State& springs,
		const MountSuspension::State& mount, const Calibration& calibration);
	bool ProbeTandem(TESObjectREFR* vehicle, TESObjectREFR* ignore, const Config& config,
		float sinHeading, float cosHeading, float z, UInt32 filterInfo,
		float lateral, float* ground, const Services& services);
}
