#pragma once
#include "Config.h"
#include "WheelClearanceProbe.h"

namespace Drivables
{
	struct WheelGuardTrace
	{
		bool valid = false;
		UInt32 frame = 0, substeps = 0;
		WheelClearanceProbe preProbe;
		WheelClearanceProbe postProbe;
		float pre = 0, post = 0;
		float correction = 0, presentation = 0;
		float radius = 0, halfWidth = 0, scale = 0, axisZ = 0;
		float localZWorldZ = 0, localZ = 0, restZ = 0;
		float railBody = 0, railWheel = 0, rigDrop = 0;
		float support = 0;
		float rawTravel = 0, appliedTravel = 0;
		float groundTravel = 0, presentationTravel = 0, travelCap = 0;
		float presentationCap = 12.0f;
		UInt8 residualPasses = 0;
		bool capSaturated = false, flight = false, rollover = false;
		UInt8* node = nullptr;
		UInt8* parent = nullptr;
	};

	namespace WheelGuardDiagnostics
	{
		const char* SampleName(int sample);
		void ResetFrame();
		WheelGuardTrace& Sample(int wheel);
		void Begin(UInt32 refID, UInt32 baseID, GroundQueryStats& before, LARGE_INTEGER& start);
		void EndFrame(float dt, const GroundQueryStats& before, const LARGE_INTEGER& start, int wheelCount);
		void LogProbe(const char* tag, const char* phase, UInt32 refID, UInt32 baseID,
			int wheel, UInt32 frame, UInt32 substeps, const WheelClearanceProbe& probe);
		void Summary(TESObjectREFR* vehicle, UInt32 refID, const Config& config, float lift,
			bool (*landscapeHeight)(TESObjectREFR*, float, float, float*));
	}
}
