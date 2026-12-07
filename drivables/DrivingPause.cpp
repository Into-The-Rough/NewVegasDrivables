#include "nvse/GameObjects.h"
#include "nvse/GameUI.h"
#include "DrivingPause.h"
#include "DrivingPauseAccess.h"
#include "HavokBodyApi.h"
#include "OneBody.h"
#include "SpawnRetirement.h"
#include "internal/havok.h"
#include "ArenaLoans.h"
#include "VehicleRefApi.h"
#include "Config.h"
#include "VehicleRecovery.h"
#include "HorseFalls.h"
#include "VehicleRadio.h"
#include "WorldClock.h"
#include "Log.h"
#include "audio/PostLoadFade.h"
#include "audio/FnvAudioBackend.h"
#include "src/NpcEngineAudio.h"
#include <cmath>
#include <cstdint>

namespace Drivables::DrivingPause
{
	static bool s_paused = false;
	static bool s_holdAnchored = false;
	static NiVector3 s_playerPosition = {};
	static UInt32 s_playerCellID = 0;
	static float s_travelDelay = 0;
	static bool s_travelQueued = false;
	static float s_heldStep = 0;
	static struct Momentum {
		UInt32 vehicle = 0, world = 0;
		uintptr_t body = 0;
		hkVector4 linear{0, 0, 0, 0}, angular{0, 0, 0, 0};
	} s_momentum;

	static hkpRigidBody* Body(UInt32 vehicle)
	{
		if (!HkActive() || !OneBody::IsHull(vehicle)) return nullptr;
		UInt8* wrapper = nullptr;
		NiAVObject* root = nullptr;
		return reinterpret_cast<hkpRigidBody*>(HkResolveBody(ResolveVehicleRef(vehicle), &wrapper, &root));
	}

	static void CaptureMomentum(UInt32 vehicle)
	{
		s_momentum = {};
		hkpRigidBody* body = Body(vehicle);
		if (!body) return;
		const auto& linear = body->motion.linVelocity;
		const auto& angular = body->motion.angVelocity;
		if (!std::isfinite(linear.x) || !std::isfinite(linear.y) || !std::isfinite(linear.z)
			|| !std::isfinite(angular.x) || !std::isfinite(angular.y) || !std::isfinite(angular.z)) return;
		s_momentum = {vehicle, SpawnedActorWorld(), reinterpret_cast<uintptr_t>(body), linear, angular};
	}

	static void RestoreMomentum(UInt32 vehicle)
	{
		Momentum saved = s_momentum;
		s_momentum = {};
		if (!saved.body || saved.vehicle != vehicle || saved.world != SpawnedActorWorld()) return;
		hkpRigidBody* body = Body(vehicle);
		if (reinterpret_cast<uintptr_t>(body) != saved.body) return;
		//native motion setters copy the aligned vectors without dispatching events
		body->motion.SetLinearVelocity(&saved.linear);
		body->motion.SetAngularVelocity(&saved.angular);
		Log("sim: pip-boy momentum restored for %08X", vehicle);
	}

	//the follow warps the hull and respawns its proxy, doing that on the first frame of a
	//coc lands in a still-streaming cell
	constexpr float kTravelSettleSeconds = 0.75f;

	bool Paused() { return s_paused; }
	void ClearPause()
	{
		s_paused = false;
		s_holdAnchored = false;
		s_momentum = {};
	}

	void CancelTravel()
	{
		s_travelDelay = 0;
		s_travelQueued = false;
		s_momentum = {};
	}

	void HoldForTravel(bool queued)
	{
		s_travelQueued = queued;
		if (queued) s_momentum = {};
	}

	void FollowRider(PlayerCharacter* pc, const NiVector3& seat)
	{
		if (s_travelDelay > 0) return;
		s_momentum = {};
		DrivingPauseAccess::BeginTravel();
		s_travelDelay = kTravelSettleSeconds;
		Log("sim: rider at %.0f/%.0f/%.0f is far from the seat at %.0f/%.0f/%.0f, vehicle follow deferred",
			pc->position.x, pc->position.y, pc->position.z, seat.x, seat.y, seat.z);
	}

	bool Prepare(float dt, PlayerCharacter* pc, InterfaceManager* ui,
		const Ride& ride, VehicleAudio::PostLoadFade& fade)
	{
		//console/escape pause the world but this loop keeps firing, the crash detector then
		//reads a frozen position as a wall hit
		bool worldHeld = WorldClock::Held();
		//pip-boy opening/closing starts before currentMode changes; leave its pose and input alone
		//a queued player move holds the ride like a menu until the engine has run it
		bool travelHold = !ride.ai && s_travelQueued;
		bool inputHeld = !ride.ai && (!ui || ui->pipBoyMode || travelHold);
		if (worldHeld || inputHeld) {
			//menu bookkeeping and the shared mixer belong to the player pass, the ai
			//pass just holds its sim until gameplay resumes
			if (ride.ai) {
				NpcEngineAudio::Pause(ride.vehicleID, dt);
				return false;
			}
			bool holdBegins = !s_paused;
			if (holdBegins) {
				s_holdAnchored = false;
				s_momentum = {};
				s_heldStep = 0;
				if (ui && ui->pipBoyMode && !travelHold && !ride.livingMount)
					CaptureMomentum(ride.vehicleID);
			} else s_heldStep += WorldClock::Stepped();
			//the pip-boy request and lower and a queued move leave the world running
			if (!worldHeld) {
				DrivingPauseAccess::HoldStill(holdBegins || !s_holdAnchored, dt);
				s_holdAnchored = true;
			}
			fade.Pause();
			VehicleRadio::DisarmInput();
			if (!s_paused) {
				s_paused = true;
				s_playerPosition = pc->position;
				s_playerCellID = pc->parentCell ? pc->parentCell->refID : 0;
				Menu* topMenu = ui ? ui->activeMenu : nullptr;
				Log("sim: menu pause (menu %u pip-boy %u travel %u frozen %u)", topMenu ? topMenu->id : 0,
					ui ? ui->pipBoyMode : 0, travelHold ? 1u : 0u, worldHeld ? 1u : 0u);
			}
			VehicleAudio::UpdatePaused(dt);
			return false;
		}
		if (s_paused) {
			//becalm this session's crash detector, the ai pass runs first and must not
			//clear the flag before the player pass has seen it
			DrivingPauseAccess::Becalm(ResolveVehicleRef(ride.vehicleID));
			if (!ride.ai) {
				s_paused = false;
				s_holdAnchored = false;
				if (ride.livingMount) HorseFalls::SetRidden(ride.vehicleID);
				VehicleRadio::DisarmInput();
				float mdx = pc->position.x - s_playerPosition.x;
				float mdy = pc->position.y - s_playerPosition.y;
				float mdz = pc->position.z - s_playerPosition.z;
				UInt32 cellID = pc->parentCell ? pc->parentCell->refID : 0;
				bool playerTravelled = cellID != s_playerCellID
					|| mdx * mdx + mdy * mdy + mdz * mdz > 1000000.0f;
				if (playerTravelled) {
					s_momentum = {};
					DrivingPauseAccess::BeginTravel();
					s_travelDelay = kTravelSettleSeconds;
					Log("sim: player travelled, vehicle follow deferred");
				} else if (s_travelDelay <= 0) RestoreMomentum(ride.vehicleID);
				//havok moved the hull under the held sim, rate histories span that gap
				if (s_heldStep > 0) HkForgetRates();
				Log("sim: menu resume (stepped %.3f)", s_heldStep);
			}
		}
		//the resume flag lasts one frame; the travel hold must cover every streaming frame
		if (!ride.ai && s_travelDelay > 0) {
			s_travelDelay -= dt;
			TESObjectREFR* mv = ResolveVehicleRef(ride.vehicleID);
			if (!mv) {
				s_travelDelay = 0;
				DrivingPauseAccess::VehicleMissing();
				return false;
			}
			DrivingPauseAccess::TrackTravel(mv);
			if (s_travelDelay > 0) return false;
			constexpr UInt32 kHighProcessLevel = 0;
			if (!pc->parentCell || pc->parentCell->loadingStage != TESObjectCELL::kState_Attached
				|| !pc->baseProcess || pc->baseProcess->processLevel != kHighProcessLevel
				|| !pc->GetRefNiNode()) {
				s_travelDelay = 0.05f;
				return false;
			}
			s_travelDelay = 0;
			if (!ArenaLoans::MayFollow(ride.vehicleID, pc)) {
				DrivingPauseAccess::VehicleMissing();
				return false;
			}
			ResetAfterPlayerTravel(mv, pc);
			return false;
		}
		return true;
	}
}
