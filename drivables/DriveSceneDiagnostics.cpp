#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "DriveSceneDiagnostics.h"
#include "SuspensionSpringState.h"
#include "LandingRuntime.h"
#include "ChassisPresentation.h"
#include "MountSuspension.h"
#include "SceneApi.h"
#include "Log.h"

namespace Drivables::DriveSceneDiagnostics
{
	static float s_deckTrace = 0;
	static float s_previousZ = 0, s_previousSettle = 0;
	static float s_mountX = 0, s_mountY = 0, s_treeTrace = 0;

	void TraceDeck(const SuspensionSprings::State& springs,
		const LandingRuntime::State& landing, const ChassisPresentation::State& chassis,
		const MountSuspension::State& mount, DeckFrame frame)
	{
#if DRIVABLES_BUILD_MODE != 0
		return;
#endif
		if (!(frame.airborne || landing.landCaptureTime > 0 || s_deckTrace > 0)) return;
		if (frame.airborne) s_deckTrace = 0.5f;
		else s_deckTrace -= frame.dt;
		float ground = springs.fGndZ[0];
		for (int w = 1; w < 4; w++)
			if (springs.fGndZ[w] < ground) ground = springs.fGndZ[w];
		Log("deckland: bodyZ %.1f visZ %.1f gnd %.1f vz %.2f cap %.2f/%.2f "
			"air %d sup %.2f/%.2f presZ %.2f rigDrop %.2f",
			frame.vehicle->position.z,
			frame.bodyRoot ? frame.bodyRoot->m_transformWorld.translate.z : 0,
			ground, frame.verticalSpeed, landing.landCaptureTime,
			landing.landCaptureHk / (70.0f * 0.0699219f), frame.airborne ? 1 : 0,
			springs.fWheelSupport[0], springs.fWheelSupport[2], chassis.hkPresZ, mount.hkRigDrop);
	}

	MountSample SampleMount(TESObjectREFR* vehicle, const SuspensionSprings::State& springs,
		float dt, float settle)
	{
#if DRIVABLES_BUILD_MODE != 0
		return {};
#endif
		if (settle >= s_previousSettle) {
			s_mountX = vehicle->position.x;
			s_mountY = vehicle->position.y;
		}
		float trueVelocity = settle < s_previousSettle && dt > 0.001f
			? (vehicle->position.z - s_previousZ) / dt / 70.0f : 0;
		s_previousZ = vehicle->position.z;
		s_previousSettle = settle;
		MountSample sample = { springs.fGndZ[0], -99999.0f,
			vehicle->position.x - s_mountX, vehicle->position.y - s_mountY, trueVelocity, false };
		for (int w = 1; w < 4; w++)
			if (springs.fGndZ[w] < sample.ground) sample.ground = springs.fGndZ[w];
		if (UInt8* root = GetVehicleNode(vehicle)) {
			UInt8* lean = SpliceNode(root, "Bip01", "##DrvLean");
			NiAVObject** children = lean ? ((NiNode*)lean)->m_children.data : nullptr;
			if (children && children[0])
				sample.visibleZ = children[0]->m_transformWorld.translate.z;
			s_treeTrace -= dt;
			if (s_treeTrace <= 0) {
				s_treeTrace = 1.0f;
				const char* names[] = { "Bip01", "##DrvLean", "Base",
					"RotControl", "UnicycleWheel", "WheelRL" };
				for (const char* name : names) {
					//the shared native lookup searches the controller palette before the supplied tree
					auto* node = CdeclCall<NiAVObject*>(kAddr_GetObjectByName, root, name);
					if (node) Log("vehtree: %s w %.1f", name,
						node->m_transformWorld.translate.z);
				}
				sample.traceRider = true;
			}
		}
		return sample;
	}

	void TraceRider(NiAVObject* pivot)
	{
#if DRIVABLES_BUILD_MODE != 0
		return;
#endif
		Log("vehtree: riderpivot w %.1f",
			pivot ? pivot->m_transformWorld.translate.z : -99999.0f);
	}

	void TraceMount(const MountSample& sample, const MountRecord& record)
	{
#if DRIVABLES_BUILD_MODE != 0
		return;
#endif
		Log("mounttrace: z %.1f gnd %.1f visZ %.1f FLOAT %.1f drift %.1f/%.1f vz %.2f dz %.2f imp %.1f/%.1f/%.1f up %.2f sup %.2f/%.2f/%.2f/%.2f lift %.1f drop %.1f settle %.2f",
			record.bodyZ, sample.ground, sample.visibleZ,
			sample.visibleZ > -9999.0f ? sample.visibleZ - sample.ground : 0,
			sample.driftX, sample.driftY, record.verticalSpeed, sample.trueVelocity,
			record.impulseZ, record.torqueX, record.torqueY, record.upDot,
			record.support[0], record.support[1], record.support[2], record.support[3],
			record.groundLift, record.rigDrop, record.settle);
	}
}
