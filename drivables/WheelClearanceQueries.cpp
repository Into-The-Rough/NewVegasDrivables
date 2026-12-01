#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "WheelClearanceQueries.h"
#include "PuncturedTyre.h"
#include "../dynamics/HavokBody.h"
#include <cmath>

namespace Drivables
{
	bool WheelClearancePlayerTelemetry();
	bool ProbeGroundSelected(float x, float y, float z, UInt32 filterInfo,
		float* outZ, int* outMaterial, TESForm** outBaseForm,
		TESObjectREFR* ignoreA, TESObjectREFR* ignoreB, UInt32* outOwnerRefID,
		UInt8** outHkBody, NiVector3* outNormal, GroundContactTrace* outTrace,
		const GroundProbePolicy* policy);
	bool ProbeGround(float x, float y, float z, UInt32 filterInfo, float* outZ,
		int* outMaterial, TESForm** outBaseForm, TESObjectREFR* ignoreA,
		TESObjectREFR* ignoreB, UInt32* outOwnerRefID, UInt8** outHkBody,
		NiVector3* outNormal, GroundContactTrace* outTrace);
	using SceneQueries::ResolveGroundTraceMaterial;
	void KeepWheelClearance(WheelClearanceProbe& result,
		const WheelClearanceProbe& candidate)
	{
		if (!candidate.valid || !HavokBody::Finite(candidate.clearance)
			|| (result.valid && candidate.clearance >= result.clearance))
			return;
		result = candidate;
	}

	WheelClearanceProbe MakeWheelClearanceProbe(NiAVObject* wheel, int sample,
		float clearance, float supportX, float supportY, float supportZ,
		float groundZ, float safety, const GroundContactTrace& ground)
	{
		WheelClearanceProbe result;
		if (!wheel || !HavokBody::Finite(clearance)) return result;
		result.valid = true;
		result.sample = sample;
		result.clearance = clearance;
		result.centerX = wheel->m_transformWorld.translate.x;
		result.centerY = wheel->m_transformWorld.translate.y;
		result.centerZ = wheel->m_transformWorld.translate.z;
		result.supportX = supportX;
		result.supportY = supportY;
		result.supportZ = supportZ;
		result.groundZ = groundZ;
		result.safety = safety;
		result.ground = ground;
		return result;
	}

	void MoveWheelClearanceProbe(WheelClearanceProbe& probe, float worldZ)
	{
		if (!probe.valid || !HavokBody::Finite(worldZ)) return;
		probe.centerZ += worldZ;
		probe.supportZ += worldZ;
		probe.clearance += worldZ;
		probe.derived = true;
	}

	bool WheelAxis(NiAVObject* wheel, float& axisX, float& axisY,
		float& axisZ, float& scale)
	{
		if (!wheel) return false;
		const NiMatrix33& matrix = wheel->m_transformWorld.rotate;
		axisX = matrix.cr[0][1];
		axisY = matrix.cr[1][1];
		axisZ = matrix.cr[2][1];
		float length = sqrtf(axisX * axisX + axisY * axisY + axisZ * axisZ);
		if (!HavokBody::Finite(length) || length < 0.001f) return false;
		axisX /= length;
		axisY /= length;
		axisZ /= length;
		scale = wheel->m_transformWorld.scale;
		if (scale < 0) scale = -scale;
		return HavokBody::Finite(scale) && scale > 0.001f;
	}

	float WheelCentreClearance(NiAVObject* wheel, float ground, float radius,
		float halfWidth, float presentationZ, float* outScale,
		float* outAxisZ)
	{
		if (!wheel) return 3.4e38f;
		float axisX = 0, axisY = 0, axisZ = 0, scale = 1.0f;
		if (halfWidth > 0 && WheelAxis(wheel, axisX, axisY, axisZ, scale)) {
			if (outScale) *outScale = scale;
			if (outAxisZ) *outAxisZ = axisZ;
			float depth = HavokBody::WheelCylinderVerticalDepth(
				axisZ, radius, halfWidth, scale);
			return wheel->m_transformWorld.translate.z - ground - depth;
		}
		if (outScale) *outScale = 1.0f;
		if (outAxisZ) *outAxisZ = 0;
		return wheel->m_transformWorld.translate.z - presentationZ - radius - ground;
	}

	WheelClearanceProbe MakeWheelCentreProbe(NiAVObject* wheel, float ground,
		float radius, float halfWidth, float presentationZ,
		const GroundContactTrace& groundTrace)
	{
		float clearance = WheelCentreClearance(wheel, ground, radius, halfWidth,
			presentationZ);
		float x = wheel ? wheel->m_transformWorld.translate.x : 0;
		float y = wheel ? wheel->m_transformWorld.translate.y : 0;
		return MakeWheelClearanceProbe(wheel, kWheelSampleCentre, clearance,
			x, y, clearance + ground, ground, 0, groundTrace);
	}

	bool ProbeVisualWheelSupport(float x, float y, float axleZ,
		UInt32 filterInfo, float* outZ, TESObjectREFR* veh,
		TESObjectREFR* ignore, GroundContactTrace* trace)
	{
		GroundProbePolicy policy;
		policy.visualWheelSupport = true;
		policy.axleZ = axleZ;
		return ProbeGroundSelected(x, y, axleZ, filterInfo, outZ, nullptr,
			nullptr, veh, ignore, nullptr, nullptr, nullptr, trace, &policy);
	}

	bool MeasureWheelCentreSupportClearance(NiAVObject* wheel,
		TESObjectREFR* veh, TESObjectREFR* ignore, UInt32 filterInfo,
		float radius, float halfWidth, WheelClearanceProbe& result)
	{
		result = WheelClearanceProbe();
		float axisX = 0, axisY = 0, axisZ = 0, scale = 1.0f;
		if (!wheel || halfWidth <= 0
			|| !WheelAxis(wheel, axisX, axisY, axisZ, scale))
			return false;
		HavokBody::WheelSupportOffset offset = HavokBody::WheelCylinderSupportOffset(
			axisX, axisY, axisZ, radius, halfWidth, scale, 0);
		if (!offset.valid) return false;
		float x = wheel->m_transformWorld.translate.x + offset.x;
		float y = wheel->m_transformWorld.translate.y + offset.y;
		float ground = 0;
		GroundContactTrace groundTrace;
		bool telemetry = WheelClearancePlayerTelemetry();
		bool capture = telemetry || PuncturedTyre::Find(wheel) != nullptr;
		if (!ProbeVisualWheelSupport(x, y, wheel->m_transformWorld.translate.z,
			filterInfo, &ground, veh, ignore,
			capture ? &groundTrace : nullptr)) {
			result.ground = groundTrace;
			return false;
		}
		if (telemetry) ResolveGroundTraceMaterial(groundTrace);
		float supportZ = wheel->m_transformWorld.translate.z + offset.z;
		result = MakeWheelClearanceProbe(wheel, kWheelSampleCentre,
			supportZ - ground, x, y, supportZ, ground, 0, groundTrace);
		return result.valid;
	}

	bool MeasureWheelSideClearance(NiAVObject* wheel, TESObjectREFR* veh,
		TESObjectREFR* ignore, UInt32 filterInfo, float radius, float halfWidth,
		int side, WheelClearanceProbe& result)
	{
		result = WheelClearanceProbe();
		float axisX = 0, axisY = 0, axisZ = 0, scale = 1.0f;
		if (!wheel || halfWidth <= 0
			|| !WheelAxis(wheel, axisX, axisY, axisZ, scale))
			return false;
		HavokBody::WheelSupportOffset offset = HavokBody::WheelCylinderSupportOffset(
			axisX, axisY, axisZ, radius, halfWidth, scale, (float)side);
		if (!offset.valid) return false;
		float x = wheel->m_transformWorld.translate.x + offset.x;
		float y = wheel->m_transformWorld.translate.y + offset.y;
		float ground = 0;
		GroundContactTrace groundTrace;
		bool telemetry = WheelClearancePlayerTelemetry();
		bool capture = telemetry || PuncturedTyre::Find(wheel) != nullptr;
		if (!ProbeVisualWheelSupport(x, y, wheel->m_transformWorld.translate.z,
			filterInfo, &ground, veh, ignore,
			capture ? &groundTrace : nullptr)) {
			result.ground = groundTrace;
			return false;
		}
		if (telemetry) ResolveGroundTraceMaterial(groundTrace);
		float supportZ = wheel->m_transformWorld.translate.z + offset.z;
		WheelClearanceProbe candidate = MakeWheelClearanceProbe(wheel,
			side < 0 ? kWheelSampleLeft : kWheelSampleRight,
			supportZ - ground - 1.0f, x, y, supportZ, ground, 1.0f, groundTrace);
		KeepWheelClearance(result, candidate);
		return result.valid;
	}

	bool MeasureWheelWidthClearance(NiAVObject* wheel, TESObjectREFR* veh,
		TESObjectREFR* ignore, UInt32 filterInfo, float radius, float halfWidth,
		WheelClearanceProbe& result)
	{
		result = WheelClearanceProbe();
		WheelClearanceProbe candidate;
		if (MeasureWheelCentreSupportClearance(wheel, veh, ignore, filterInfo,
			radius, halfWidth, candidate))
			KeepWheelClearance(result, candidate);
		for (int side = -1; side <= 1; side += 2)
			if (MeasureWheelSideClearance(wheel, veh, ignore, filterInfo,
				radius, halfWidth, side, candidate))
				KeepWheelClearance(result, candidate);
		return result.valid;
	}

	bool MeasureWheelFootprintClearance(NiAVObject* wheel,
		TESObjectREFR* veh, TESObjectREFR* ignore, UInt32 filterInfo,
		float directionX, float directionY, float radius, float halfWidth,
		float coveredFraction, float presentationZ, WheelClearanceProbe& result)
	{
		result = WheelClearanceProbe();
		if (!wheel || radius <= 0) return false;
		constexpr float outerFraction = 0.99f;
		constexpr float edgeInset = 0.35f;
		float safety = halfWidth > 0 ? 1.0f : 0.5f;
		bool telemetry = WheelClearancePlayerTelemetry();
		float axisX = 0, axisY = 0, axisZ = 0, scale = 1.0f;
		bool transformed = halfWidth > 0
			&& WheelAxis(wheel, axisX, axisY, axisZ, scale);
		float x = 0, y = 0, ground = 0;
		if (!transformed) {
			float radiusWorld = radius;
			float centerZ = wheel->m_transformWorld.translate.z - presentationZ;
			float outer = radiusWorld * outerFraction;
			x = wheel->m_transformWorld.translate.x + directionX * outer;
			y = wheel->m_transformWorld.translate.y + directionY * outer;
			GroundContactTrace groundTrace;
			if (ProbeGround(x, y, wheel->m_transformWorld.translate.z, filterInfo,
			&ground, nullptr, nullptr, veh, ignore,
				nullptr, nullptr, nullptr, telemetry ? &groundTrace : nullptr)) {
				if (telemetry) ResolveGroundTraceMaterial(groundTrace);
				float clearance = HavokBody::WheelFootprintClearance(
					centerZ, ground, radiusWorld, outer, safety);
				WheelClearanceProbe candidate = MakeWheelClearanceProbe(wheel,
					kWheelSampleLongitudinal, clearance, x, y,
					centerZ - HavokBody::WheelCircleDepth(radiusWorld, outer),
					ground, safety, groundTrace);
				KeepWheelClearance(result, candidate);
				if (ground > centerZ - radiusWorld + 0.01f) {
					float tangent = HavokBody::WheelContactHalfWidth(
						radiusWorld, centerZ - ground - safety);
					float covered = radiusWorld * coveredFraction;
					if (tangent > covered + edgeInset) {
						float sample = tangent - edgeInset;
						x = wheel->m_transformWorld.translate.x + directionX * sample;
						y = wheel->m_transformWorld.translate.y + directionY * sample;
						GroundContactTrace tangentTrace;
						if (ProbeGround(x, y, wheel->m_transformWorld.translate.z,
							filterInfo, &ground, nullptr, nullptr, veh, ignore,
							nullptr, nullptr, nullptr, telemetry ? &tangentTrace : nullptr)) {
							if (telemetry) ResolveGroundTraceMaterial(tangentTrace);
							clearance = HavokBody::WheelFootprintClearance(
								centerZ, ground, radiusWorld, sample, safety);
							candidate = MakeWheelClearanceProbe(wheel,
								kWheelSampleLongitudinal, clearance, x, y,
								centerZ - HavokBody::WheelCircleDepth(radiusWorld, sample),
								ground, safety, tangentTrace);
							KeepWheelClearance(result, candidate);
						}
					}
				}
			}
		}
		if (!transformed) return result.valid;
		for (int side = -1; side <= 1; side += 2) {
			WheelClearanceProbe sideProbe;
			if (!MeasureWheelSideClearance(wheel, veh, ignore, filterInfo,
				radius, halfWidth, side, sideProbe))
				continue;
			KeepWheelClearance(result, sideProbe);
		}
		return result.valid;
	}
}
