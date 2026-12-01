#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameExtraData.h"
#include "internal/havok.h"
#include "DrivenBodyMonitor.h"
#include "DrivenBodyMonitorAccess.h"
#include "HavokBodyApi.h"
#include "VehicleRefApi.h"
#include "SceneApi.h"
#include "OneBody.h"
#include "ThermalView.h"
#include "camera/DrivingCameraMotion.h"
#include "camera/DrivingCameraClearance.h"
#include "camera/DrivingFov.h"
#include "Log.h"
#include <cmath>

namespace Drivables::DrivenBodyMonitor
{
	static UInt32 s_ref = 0;
	static NiVector3 s_previous;
	static float s_timer = 0;
	static float s_maxDt = 0, s_minKick = 0;

	void Update(TESObjectREFR* veh, PlayerCharacter* pc, float dt,
		const Body& body, const FlightStatus& flight, const CameraPose& camera)
	{
		if (s_ref != body.vehicleID) {
			s_ref = body.vehicleID;
			s_previous = veh->position;
			s_maxDt = s_minKick = 0;
		}
		if (dt > s_maxDt) s_maxDt = dt;
		if (DrivingCameraMotion::Read().landingKick < s_minKick) s_minKick = DrivingCameraMotion::Read().landingKick;
		if (HkActive() && body.cached && ((hkpRigidBody*)body.cached)->motion.type == hkpMotion::kMotionType_FixedRigid) {
			UInt8* fwo = nullptr;
			NiAVObject* froot = nullptr;
			if (TESObjectREFR* fveh = ResolveVehicleRef(body.vehicleID))
				if (HkResolveBody(fveh, &fwo, &froot) && froot
					&& froot->m_collisionObject) {
					//thiscall ret 12; motion change can notify native entity listeners
					froot->m_collisionObject->SetMotionType(
						hkpMotion::kMotionType_Dynamic, (bhkRigidBody*)fwo, true);
					Log("bbox: border froze the body, motion restored (%u)",
						(UInt32)((hkpRigidBody*)body.cached)->motion.type);
				}
		}
		float bdx = veh->position.x - s_previous.x;
		float bdy = veh->position.y - s_previous.y;
		float bdz = veh->position.z - s_previous.z;
		float bd2 = bdx * bdx + bdy * bdy + bdz * bdz;
		if (bd2 > 500.0f * 500.0f) {
			Log("bbox: JUMP %.0f units in one frame, %.0f/%.0f/%.0f -> %.0f/%.0f/%.0f mode %u gap %.0f",
				sqrtf(bd2), s_previous.x, s_previous.y, s_previous.z,
				veh->position.x, veh->position.y, veh->position.z,
				(UInt32)(flight.commandValid ? flight.mode : 255),
				flight.supportGap);
			if (HkActive() && body.cached) {
				const auto& position = ((hkpRigidBody*)body.cached)->motion.motionState.transform.translation;
				Log("bbox: JUMP body %.0f/%.0f/%.0f world %p filter %08X motion %u",
					position.x * 7.0f, position.y * 7.0f, position.z * 7.0f,
					((hkpRigidBody*)body.cached)->pWorld,
					((hkpCollidableHeader*)&((hkpRigidBody*)body.cached)->cdBody)->filterInfo,
					(UInt32)((hkpRigidBody*)body.cached)->motion.type);
			}
			else Log("bbox: JUMP body UNRESOLVED hk %u", HkActive() ? 1u : 0u);
			UInt8* iwo = nullptr;
			NiAVObject* iroot = nullptr;
			UInt8* ifresh = HkResolveBody(veh, &iwo, &iroot);
			Log("bbox: JUMP ident veh %08X cached %p fresh %p%s",
				body.vehicleID, (void*)body.cached, (void*)ifresh,
				ifresh == (UInt8*)body.cached ? "" : " MISMATCH");
			NiVector3 jph;
			void* jproxy = nullptr;
			if (HkBisectPhantom(veh, &jph, &jproxy))
				Log("bbox: JUMP phantom %.0f/%.0f/%.0f proxy %p",
					jph.x, jph.y, jph.z, jproxy);
			else Log("bbox: JUMP phantom UNRESOLVED proxy %p", jproxy);
			auto* start = (ExtraStartingPosition*)veh->extraDataList.GetByType(kXData_ExtraStartingPosition);
			if (start) {
				Log("bbox: JUMP startpos %.0f/%.0f/%.0f", start->posVector.x, start->posVector.y, start->posVector.z);
			}
			else Log("bbox: JUMP startpos none");
			UInt32 jmig = OneBody::MigratedHullFor(body.vehicleID);
			TESForm* jmf = jmig ? LookupForm(jmig) : nullptr;
			if (jmf && jmf->typeID == kFormType_TESObjectREFR)
				Log("bbox: JUMP migrated hull %08X at %.0f/%.0f/%.0f", jmig,
					((TESObjectREFR*)jmf)->position.x,
					((TESObjectREFR*)jmf)->position.y,
					((TESObjectREFR*)jmf)->position.z);
			else Log("bbox: JUMP migrated hull %08X unresolved", jmig);
			Log("bbox: JUMP guard slots %08X/%08X/%08X/%08X",
				*(UInt32*)body.missedPackageSlots[0], *(UInt32*)body.missedPackageSlots[1],
				*(UInt32*)body.missedPackageSlots[2], *(UInt32*)body.missedPackageSlots[3]);
			OneBody::LogHullPositions();
			HkBisectDump("jump");
		}
		s_previous = veh->position;
		s_timer += dt;
		if (s_timer >= 1.0f) {
			s_timer = 0;
			NiVector3 hph;
			void* hproxy = nullptr;
			bool hphOk = HkBisectPhantom(veh, &hph, &hproxy);
			Log("bbox: z %.1f xy %.0f/%.0f gap %.0f hold %.1f mode %u ph %.0f/%.0f/%.0f pr %p",
				veh->position.z, veh->position.x, veh->position.y,
				flight.supportGap, flight.holdHeight,
				(UInt32)(flight.commandValid ? flight.mode : 255),
				hphOk ? hph.x : -1.0f, hphOk ? hph.y : -1.0f,
				hphOk ? hph.z : -1.0f, hproxy);
			if (flight.rigidFlight)
				Log("flight camera: veh %08X valid %u world %.1f/%.1f/%.1f dist %.1f kick %.2f/min %.2f roll %.2f clip %.1f fov %.2f/add %.2f thermal %u zoom %u recenter %u dtMax %.4f sweepSteps %u",
					body.vehicleID, camera.valid ? 1u : 0u,
					camera.world.x, camera.world.y, camera.world.z,
					DrivingCameraMotion::Read().distance, DrivingCameraMotion::Read().landingKick, s_minKick, DrivingCameraMotion::Read().roll, DrivingCameraMotion::Read().clipLift,
					pc->worldFOV, DrivingFov::Read().applied, ThermalView::Active() ? 1u : 0u,
					DrivingFov::Read().zoomOn ? 1u : 0u, DrivingCameraMotion::Read().recentre.returning ? 1u : 0u, s_maxDt, DrivingCameraClearance::EngineSteps());
			s_maxDt = s_minKick = 0;
		}
	}
}
