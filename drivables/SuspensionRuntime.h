#pragma once
#include "Config.h"
#include "dynamics/SuspensionContactShadow.h"

namespace HavokBody { struct SuspensionBumpFrame; }
namespace Drivables::SceneQueries { struct Context; }

namespace Drivables
{
	struct SuspensionWheelVisualFrame
	{
		UInt8* node[6] = {};
		bool hit[6] = {};
		float ground[6] = {};
		float support[6] = {};
		float rail[6] = {};
		float rawTravel[6] = {};
		float appliedTravel[6] = {};
		float groundCorrection[6] = {};
		float presentationCorrection[6] = {};
		float travelCap[6] = {};
		int count = 4;
	};
}

namespace Drivables::SuspensionRuntime
{
	struct WheelFrame
	{
		bool valid = false;
		SuspensionContactShadow::Candidate contact;
		SuspensionContactShadow::TravelSolution travel;
		SuspensionContactShadow::Vec3 solvedCentre;
	};

	struct SampleInput
	{
		bool eligible;
		NiAVObject* root;
		const float* springLength;
		const float* support;
		float frontSteer[2];
		bool still;
	};
	struct WheelInput
	{
		const float* flat;
		float frontAngle, rearAngle;
		const bool* hit;
		const float* ground;
		const float* support;
	};
	struct RenderOffsets { float rigDrop, leanTrim, heave; };

	inline float SuspensionCompressionLimit(const Config& config, int wheel)
	{
		float authored = wheel < 2 ? config.springCompressionF : config.springCompressionR;
		return authored >= 0 ? authored : (wheel < 2 ? config.travelF : config.travelR);
	}

	inline float SuspensionDroopLimit(const Config& config, int wheel)
	{
		float authored = wheel < 2 ? config.springDroopF : config.springDroopR;
		return authored >= 0 ? authored : (wheel < 2 ? config.travelF : config.travelR);
	}

	inline float SuspensionRenderDroopLimit(const Config& config, int wheel)
	{
		return wheel < 2 ? config.wheelTravelDownF : config.wheelTravelDownR;
	}

	void Reset(TESObjectREFR* veh);
	void Update(TESObjectREFR* veh, PlayerCharacter* pc, const Config& c,
		const SceneQueries::Context& query, UInt32 filterInfo, float dt, const SampleInput& input);
	bool Ready(TESObjectREFR* veh, const Config& c);
	const WheelFrame& Wheel(unsigned wheel);
	void TraceBump(TESObjectREFR* veh, const Config& c,
		const HavokBody::SuspensionBumpFrame& frame, const float* support, float verticalSpeed, float dt);
	bool Pose(TESObjectREFR* veh, UInt8* root, const Config& c,
		float dt, const WheelInput& input, SuspensionWheelVisualFrame& frame, const char*& failure);
	void Fallback(TESObjectREFR* veh, const char* authorityFailure, float dt);
	void TraceEnvelope(TESObjectREFR* veh, UInt8* root, const Config& c,
		const SuspensionWheelVisualFrame& visual, bool authorityPose,
		const char* authorityFailure, float dt, const float* flatness,
		const float* reachSupport, const float* reachExcess);
	void TraceRender(TESObjectREFR* veh, const Config& c,
		const SuspensionWheelVisualFrame& visual, const float postClearance[4],
		const bool postValid[4], float dt, const float* flatness, const RenderOffsets& offsets);
}
