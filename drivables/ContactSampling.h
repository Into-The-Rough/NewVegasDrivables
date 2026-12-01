#pragma once
#include "SceneQueries.h"
#include "../dynamics/TyrePatch.h"
#include "../dynamics/NativeTyreContact.h"

namespace Drivables
{
	struct Config;
	struct SuspensionContactFrame
	{
		float side[4] = {};
		float forward[4] = {};
		float ground[4] = {};
		float nativeTyreGap[4] = {};
		bool hit[4] = {};
		bool rail[4] = {};
		int material[4] = { -1, -1, -1, -1 };
		UInt8* body[4] = {};
		GroundContactTrace groundTrace[4] = {};
		float tandemSide[4] = {};
		float tandemForward[4] = {};
		int tandemMaterial[4] = { -1, -1, -1, -1 };
		UInt8* tandemBody[4] = {};
		float planePitch = 0;
		float planeRoll = 0;
		float contactPitch = 0;
		float contactRoll = 0;
		float footprintDirection[4] = {};
		bool railActive = false;
	};

	namespace ContactSampling
	{
		constexpr int kMaxSamples = NativeTyreContact::kSamples;
		static_assert(kMaxSamples >= TyrePatch::kMaxSamples);
		struct State
		{
			UInt32 recoveryGroundFrame = 0;
			float tandemGndZ[4] = {};
			bool tandemPhHit[4] = {};
			float tpPrev = 0;
			float trPrev = 0;
			float planePitchPrev = 0;
			float planeRollPrev = 0;
			bool fPhHit[4] = {};
			bool railWasActive = false;
			UInt32 wheelProbeCount[4] = {};
			UInt32 wheelProbeOwner[4][kMaxSamples] = {};
			UInt8* wheelProbeBody[4][kMaxSamples] = {};
			float wheelProbeZ[4][kMaxSamples] = {};
			bool wheelProbeHit[4][kMaxSamples] = {};
		};
		struct Placement
		{
			float heading, frontAnchor, rearAnchor;
			const float (&previousGround)[4];
			bool traceWheelGround;
		};
		struct Statistics
		{
			float& maxGroundStep;
			UInt32& misses;
		};
		struct Services
		{
			SceneQueries::Context (*queryContext)();
			float (*materialFriction)(int material);
		};
		void Sample(State& state, TESObjectREFR* vehicle, TESObjectREFR* ignore,
			const Config& config, UInt32 filterInfo, SuspensionContactFrame& frame,
			const Placement& placement, Statistics statistics, const Services& services);
		void UpdatePlane(State& state, SuspensionContactFrame& frame,
			const Config& config, float front, float rear, float halfTrack);
	}
}
