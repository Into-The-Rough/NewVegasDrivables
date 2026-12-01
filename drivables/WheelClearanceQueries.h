#pragma once
#include "WheelClearanceProbe.h"

namespace Drivables
{
	void KeepWheelClearance(WheelClearanceProbe& result,
		const WheelClearanceProbe& candidate);
	WheelClearanceProbe MakeWheelClearanceProbe(NiAVObject* wheel, int sample,
		float clearance, float supportX, float supportY, float supportZ,
		float groundZ, float safety, const GroundContactTrace& ground);
	void MoveWheelClearanceProbe(WheelClearanceProbe& probe, float worldZ);
	bool WheelAxis(NiAVObject* wheel, float& axisX, float& axisY,
		float& axisZ, float& scale);
	float WheelCentreClearance(NiAVObject* wheel, float ground, float radius,
		float halfWidth, float presentationZ, float* outScale = nullptr,
		float* outAxisZ = nullptr);
	WheelClearanceProbe MakeWheelCentreProbe(NiAVObject* wheel, float ground,
		float radius, float halfWidth, float presentationZ,
		const GroundContactTrace& groundTrace);
	bool ProbeVisualWheelSupport(float x, float y, float axleZ,
		UInt32 filterInfo, float* outZ, TESObjectREFR* veh,
		TESObjectREFR* ignore, GroundContactTrace* trace);
	bool MeasureWheelCentreSupportClearance(NiAVObject* wheel,
		TESObjectREFR* veh, TESObjectREFR* ignore, UInt32 filterInfo,
		float radius, float halfWidth, WheelClearanceProbe& result);
	bool MeasureWheelSideClearance(NiAVObject* wheel, TESObjectREFR* veh,
		TESObjectREFR* ignore, UInt32 filterInfo, float radius, float halfWidth,
		int side, WheelClearanceProbe& result);
	bool MeasureWheelWidthClearance(NiAVObject* wheel, TESObjectREFR* veh,
		TESObjectREFR* ignore, UInt32 filterInfo, float radius, float halfWidth,
		WheelClearanceProbe& result);
	bool MeasureWheelFootprintClearance(NiAVObject* wheel,
		TESObjectREFR* veh, TESObjectREFR* ignore, UInt32 filterInfo,
		float directionX, float directionY, float radius, float halfWidth,
		float coveredFraction, float presentationZ, WheelClearanceProbe& result);
}
