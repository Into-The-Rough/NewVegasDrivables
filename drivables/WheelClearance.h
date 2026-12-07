#pragma once
#include "Config.h"
#include "../dynamics/HavokBody.h"

class TESObjectREFR;

namespace Drivables
{
	struct SuspensionWheelVisualFrame;
	struct SuspensionContactFrame;
	namespace ChassisPresentation { struct State; }
}
namespace Drivables::WheelClearance
{
	struct State
	{
		float visualGroundLift = 0;
		float wheelClearanceLift = 0;
		float wheelClipLogCooldown = 0;
		float bicycleFitPitch = 0, bicycleFitLift = 0;
		bool bicycleFitShown = false;
		HavokBody::WheelClipTelemetry wheelClipTelemetry[6];
		HavokBody::WheelGapTelemetry wheelGapTelemetry[6];
	};
	struct Statistics
	{
		float clipMin = 999.0f;
		UInt32 clipWheel = 0;
		float groundMax = 0;
		UInt32 groundCount = 0, groundCapped = 0;
		float footprintMax = 0;
		UInt32 footprintCount = 0;
		float presentationMax = 0;
		UInt32 presentationCount = 0;
		float groundLift = 0;
	};
	extern Statistics stats;
	struct Scene
	{
		TESObjectREFR* vehicle;
		TESObjectREFR* ignore;
		UInt8* root;
		UInt32 filterInfo, refID, substeps;
		float dt;
	};
	struct Motion
	{
		float sinHeading, cosHeading, forward, frontAngle, rearAngle;
		float horizontalSpeed, verticalSpeed;
		bool airborne, flight, rollover, rolloverActive, havokRollover;
		bool tumbleGrounded, restingWheelPose;
	};
	struct Suspension
	{
		const float* deflate;
		const float* travel;
		const float* tandemTravel;
		const float* springLength;
		float rawRideF, rawRideR, anchorF, anchorR, pitch, roll;
		float rigDrop, railBody, hullClip;
	};
	void Correct(State& history, const Config& c, const Scene& scene,
		const Motion& motion, const Suspension& suspension,
		const ChassisPresentation::State& chassis, const SuspensionContactFrame& suspensionFrame,
		SuspensionWheelVisualFrame& wheelVisual, bool authorityPose, const char* authorityFailure);
}
