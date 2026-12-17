#include "nvse/GameAPI.h"
#include "drivables/RideContinuation.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "nvse/GameOSDepend.h"
#include "nvse/nvse/SafeWrite.h"
#include "drivables/Log.h"
#include "dynamics/ContactFilter.h"
#include "dynamics/DynamicsCore.h"
#include "dynamics/TumbleCore.h"
#include "dynamics/HavokBody.h"
#include "dynamics/GroundHitSelection.h"
#include "dynamics/TyrePatch.h"
#include "dynamics/SkidMarks.h"
#include "audio/BicycleAudioState.h"
#include "audio/VehicleImpactProfile.h"
#include "drivables/Config.h"
#include "drivables/CoreState.h"
#include "drivables/ParkedVehicles.h"
#include "drivables/RiderAnim.h"
#include "drivables/CompanionPassenger.h"
#include "drivables/HorseFalls.h"
#include "drivables/SeatedBodyPolicy.h"
#include "drivables/SeatFire.h"
#include "drivables/SeatOccupancy.h"
#include "drivables/CowboyLasso.h"
#include "drivables/RiderFitness.h"
#include "drivables/DoorAnimation.h"
#include "drivables/DoorDamageRuntime.h"
#include "drivables/VehicleAddonParts.h"
#include <cmath>
#include <cstring>

namespace Drivables {
	constexpr UInt32 kActorTypeCharacter = 1;
	constexpr UInt32 kTeammateSnapshotCapacity = 32;

	static UInt32 s_companionVehicleRefID = 0;

	static Actor* ResolveActor(UInt32 refID)
	{
		TESForm* form = refID ? LookupForm(refID) : nullptr;
		return form && form->IsActor() ? (Actor*)form : nullptr;
	}

	constexpr float kBoardRange = 2000.0f; //game units from the player a companion must be to board

	//the engine's teammate list keeps a dismissed, waiting or disabled follower, who is
	//neither loaded nor beside the player: only a present companion boards
	bool TeammatePresent(Actor* actor)
	{
		if (!actor || actor->GetDisabled() || !actor->parentCell || !actor->GetRefNiNode()) return false;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (!pc) return false;
		float dx = actor->position.x - pc->position.x, dy = actor->position.y - pc->position.y,
			  dz = actor->position.z - pc->position.z;
		return dx * dx + dy * dy + dz * dz <= kBoardRange * kBoardRange;
	}

	static bool PassengerSeatAccepts(Actor* actor, const PassengerSeatConfig& seat, const Config& cfg)
	{
		if (!actor || actor->GetDead() || actor->lifeState != Actor::kLifeState_Alive
			|| !actor->isTeammate || !TeammatePresent(actor)) return false;
		if (seat.pedals) return actor->GetActorType() == kActorTypeCharacter && !RiderFitness::PowerArmourRefused(actor, cfg);
		if (!seat.skeleton[0]) return actor->GetActorType() == 1 || SeatOccupancy::FloatingPassenger(actor, cfg);
		if (actor->GetActorType() != 0 || !seat.idleLow) return false;
		TESActorBase* base = actor->baseForm ? (TESActorBase*)actor->baseForm : nullptr;
		const char* model = base ? base->model.GetModelPath() : nullptr;
		return model && !_stricmp(model, seat.skeleton);
	}

	static bool PassengerSeatAuthored(const Config& cfg, UInt32 index,
		const PassengerSeatConfig& seat)
	{
		return SeatOccupancy::SeatAuthored(cfg, index, seat);
	}

	//a companion sits as its own body wherever a body can sit, the copy only where none can
	static void AssignPassenger(UInt32 slot, UInt32 actorID, const Config& cfg,
		const PassengerSeatConfig& seat, const NiVector3& driverSeat, UInt32 idleID)
	{
		Actor* actor = ResolveActor(actorID);
		if (!PassengerSeatAccepts(actor, seat, cfg)) return;
		SeatedBodyPolicy::Occupant occupant;
		occupant.exposedRider = HasExposedRider(cfg);
		occupant.enclosedCabin = HasEnclosedCabin(cfg);
		occupant.enclosedSeat = seat.enclosed;
		occupant.creatureSeat = seat.skeleton[0] != 0;
		occupant.character = actor->GetActorType() == kActorTypeCharacter;
		occupant.floating = !seat.skeleton[0] && SeatOccupancy::FloatingPassenger(actor, cfg);
		occupant.knockRefusal = HorseFalls::KnockRefusalReady();
		occupant.seatFire = SeatFire::Enabled();
		SeatedBodyPolicy::Copy copy = SeatedBodyPolicy::CopyReason(occupant);
		Log("passenger: companion %08X slot %u seated as %s, %s", actorID, slot + 1,
			copy == SeatedBodyPolicy::Copy::None ? "its own body" : "a copy", SeatedBodyPolicy::Name(copy));
		SeatOccupancy::Seat(s_companionVehicleRefID, slot, actorID, SeatOccupancy::kCompanion,
			cfg, seat, driverSeat, idleID, copy == SeatedBodyPolicy::Copy::None);
	}

	static bool CompanionSeat(UInt32 vehicleID, UInt32 slot, SeatOccupancy::OccupantInfo& info)
	{
		return SeatOccupancy::Inspect(vehicleID, slot, info) && info.kind == SeatOccupancy::kCompanion;
	}

	static UInt32 SnapshotTeammates(PlayerCharacter* pc, TESObjectREFR* vehicle,
		UInt32 (&refs)[kTeammateSnapshotCapacity], bool logOverflow)
	{
		UInt32 count = 0;
		for (auto it = pc->teammates.Begin(); (bool)it; ++it) {
			TESObjectREFR* ref = it.Get();
			if (!ref || !ref->IsActor() || ref == pc || ref->refID == vehicle->refID) continue;
			bool found = false;
			for (UInt32 i = 0; i < count; i++)
				if (refs[i] == ref->refID) {
					found = true;
					break;
				}
			if (found) continue;
			if (count == kTeammateSnapshotCapacity) {
				if (logOverflow) Log("passenger: teammate snapshot capacity reached; further followers left alone");
				break;
			}
			refs[count++] = ref->refID;
		}
		return count;
	}

	//the ordinary occupant gets first choice, the authored creature pose only fills an empty seat
	static UInt32 SelectSeatOccupant(const Config& cfg, TESObjectREFR* vehicle, UInt32 slot,
		const UInt32* candidates, UInt32 candidateCount, const UInt32* taken, UInt32 takenCount,
		PassengerSeatConfig& seatOut, UInt32& idleOut, bool logMissingIdle)
	{
		for (UInt32 variant = 0; variant < 2; variant++) {
			const PassengerSeatConfig& seat = variant ? cfg.passengerCreatureSeats[slot]
													  : cfg.passengerSeats[slot];
			if (variant && (cfg.passengerSeats[slot].skeleton[0] || !seat.skeleton[0] || !seat.idleLow || !seat.positionSet || !PassengerSeatAuthored(cfg, slot, seat))) continue;
			UInt32 idleID = seat.idleLow ? SiblingFormID(vehicle, seat.idleLow)
										 : (cfg.aiDriverIdle ? cfg.aiDriverIdle : kPassengerIdle);
			TESForm* idle = LookupForm(idleID);
			bool idleReady = idle && idle->typeID == kFormType_TESIdleForm;
			if (!idleReady) {
				if (logMissingIdle) Log("passenger: slot %u idle %08X missing", slot + 1, idleID);
				if (variant) continue;
			}
			for (UInt32 i = 0; i < candidateCount; i++) {
				bool assigned = false;
				for (UInt32 prior = 0; prior < takenCount; prior++)
					if (taken[prior] == candidates[i]) {
						assigned = true;
						break;
					}
				if (assigned || IsAiSessionDriver(candidates[i])) continue;
				Actor* actor = ResolveActor(candidates[i]);
				if (!actor || IsRegisteredVehicleActor(actor) || !PassengerSeatAccepts(actor, seat, cfg)
					|| (!idleReady && !SeatOccupancy::FloatingPassenger(actor, cfg))) continue;
				seatOut = seat;
				idleOut = idleID;
				return actor->refID;
			}
		}
		return 0;
	}

	static void LogUnboarded(Actor* actor)
	{
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (!actor || !pc) return;
		float dx = actor->position.x - pc->position.x, dy = actor->position.y - pc->position.y,
			  dz = actor->position.z - pc->position.z;
		Log("passenger: %08X left to follow: teammate %u life %u loaded %u disabled %u distance %.0f type %u",
			actor->refID, actor->isTeammate, actor->lifeState, actor->GetRefNiNode() != nullptr,
			actor->GetDisabled(), sqrtf(dx * dx + dy * dy + dz * dz), actor->GetActorType());
	}

	void BeginCompanionRide(TESObjectREFR* vehicle, const Config& cfg, bool boarding)
	{
		auto continuation = RideContinuation::Capture();
		if (!SeatOccupancy::ReleaseVehicle(s_companionVehicleRefID, false)
			|| !RideContinuation::Current(continuation)) return;
		if (!vehicle) return;
		if (CowboyLasso::HorseHasStowedCaptive(vehicle->refID)) return;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (!pc) return;
		s_companionVehicleRefID = vehicle->refID;
		if (!SeatOccupancy::OpenVehicle(vehicle->refID, &s_playerSession, boarding)) return;
		UInt32 teammateRefIDs[kTeammateSnapshotCapacity] = {};
		UInt32 teammateCount = SnapshotTeammates(pc, vehicle, teammateRefIDs, true);
		NiVector3 driverSeat = {};
		UInt32 count = cfg.numCompanions < kPassengerCapacity ? cfg.numCompanions : kPassengerCapacity;
		bool needsSeat = false;
		for (UInt32 slot = 0; slot < count; ++slot)
			if (!cfg.passengerSeats[slot].enclosed) needsSeat = true;
		if (needsSeat && !ResolveDriverBodySeat(vehicle, driverSeat)) {
			Log("passenger: vehicle %08X has no driver seat transform", vehicle->refID);
			count = 0;
		}
		UInt32 selected[kPassengerCapacity] = {};
		UInt32 idleIDs[kPassengerCapacity] = {};
		PassengerSeatConfig selectedSeats[kPassengerCapacity];
		for (UInt32 slot = 0; slot < count; slot++) {
			if (!PassengerSeatAuthored(cfg, slot, cfg.passengerSeats[slot])) {
				Log("passenger: slot %u has no distinct authored seat", slot + 1);
				continue;
			}
			selected[slot] = SelectSeatOccupant(cfg, vehicle, slot, teammateRefIDs, teammateCount,
				selected, slot, selectedSeats[slot], idleIDs[slot], true);
			if (!selected[slot]) Log("passenger: slot %u has no eligible teammate", slot + 1);
		}
		//selection keeps only ids; no engine list or actor pointer spans state changes
		for (UInt32 slot = 0; slot < count; slot++)
			if (selected[slot]) AssignPassenger(slot, selected[slot], cfg,
				selectedSeats[slot], driverSeat, idleIDs[slot]);
		for (UInt32 i = 0; i < teammateCount; i++)
			if (!IsCompanionPassenger(teammateRefIDs[i]) && !IsAiSessionDriver(teammateRefIDs[i]))
				LogUnboarded(ResolveActor(teammateRefIDs[i]));
		if (!teammateCount) Log("passenger: engine teammate list is empty");
	}

	constexpr float kLateBoardInterval = 1.0f;
	constexpr float kLateBoardSpeed = 1.0f; //m/s, a ride moving faster than this takes nobody aboard
	constexpr float kLateBoardReach = 400.0f; //game units from the ride's origin a companion must reach to board
	static float s_lateBoardTimer = 0;

	//a companion who missed the boarding, or a seat freed mid-ride, fills when the ride stands
	static void BoardLateCompanions(float dt)
	{
		s_lateBoardTimer -= dt;
		if (s_lateBoardTimer > 0) return;
		s_lateBoardTimer = kLateBoardInterval;
		const Config& cfg = s_playerSession.cfg;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		UInt32 vehicleID = s_companionVehicleRefID;
		TESObjectREFR* vehicle = SeatOccupancy::ResolveVehicle(vehicleID);
		if (!pc || !vehicle || SeatOccupancy::Suspended(vehicleID) || !s_playerSession.driving
			|| s_playerSession.vehRefID != vehicle->refID || s_playerSession.transition.phase) return;
		if (CowboyLasso::HorseHasStowedCaptive(vehicleID)) return;
		float vx = s_playerSession.planarMotion.fvWX, vy = s_playerSession.planarMotion.fvWY;
		if (!(vx * vx + vy * vy < kLateBoardSpeed * kLateBoardSpeed)) return;
		UInt32 count = cfg.numCompanions < kPassengerCapacity ? cfg.numCompanions : kPassengerCapacity;
		SeatOccupancy::OccupantInfo info;
		bool freeSlot = false, needsSeat = false;
		for (UInt32 slot = 0; slot < count; slot++) {
			if (SeatOccupancy::Inspect(vehicleID, slot, info) || !PassengerSeatAuthored(cfg, slot, cfg.passengerSeats[slot])) continue;
			freeSlot = true;
			if (!cfg.passengerSeats[slot].enclosed) needsSeat = true;
		}
		if (!freeSlot) return;
		UInt32 teammates[kTeammateSnapshotCapacity] = {};
		UInt32 teammateCount = SnapshotTeammates(pc, vehicle, teammates, false);
		UInt32 candidates[kTeammateSnapshotCapacity] = {};
		UInt32 candidateCount = 0;
		for (UInt32 i = 0; i < teammateCount; i++) {
			if (IsCompanionPassenger(teammates[i])) continue;
			Actor* actor = ResolveActor(teammates[i]);
			if (!actor) continue;
			float dx = actor->position.x - vehicle->position.x, dy = actor->position.y - vehicle->position.y;
			if (dx * dx + dy * dy <= kLateBoardReach * kLateBoardReach) candidates[candidateCount++] = teammates[i];
		}
		if (!candidateCount) return;
		NiVector3 driverSeat = {};
		if (needsSeat && !ResolveDriverBodySeat(vehicle, driverSeat)) return;
		UInt32 taken[kPassengerCapacity] = {};
		UInt32 takenCount = 0;
		for (UInt32 slot = 0; slot < kPassengerCapacity; slot++)
			if (SeatOccupancy::Inspect(vehicleID, slot, info)) taken[takenCount++] = info.actorID;
		unsigned generation = SeatOccupancy::Generation(vehicleID);
		auto continuation = RideContinuation::Capture();
		for (UInt32 slot = 0; slot < count; slot++) {
			if (SeatOccupancy::Inspect(vehicleID, slot, info) || !PassengerSeatAuthored(cfg, slot, cfg.passengerSeats[slot])) continue;
			PassengerSeatConfig seat;
			UInt32 idleID = 0;
			UInt32 chosen = SelectSeatOccupant(cfg, vehicle, slot, candidates, candidateCount,
				taken, takenCount, seat, idleID, false);
			if (!chosen) continue;
			Log("passenger: %08X boards late into slot %u", chosen, slot + 1);
			AssignPassenger(slot, chosen, cfg, seat, driverSeat, idleID);
			if (generation != SeatOccupancy::Generation(vehicleID) || !RideContinuation::Current(continuation)) return;
			if (takenCount < kPassengerCapacity) taken[takenCount++] = chosen;
			vehicle = SeatOccupancy::ResolveVehicle(vehicleID);
			if (!vehicle) return;
		}
	}

	void UpdateCompanionRide(float dt)
	{
		if (!SeatOccupancy::UpdateVehicle(s_companionVehicleRefID, dt)) return;
		BoardLateCompanions(dt);
	}

	void LateUpdateCompanionRide()
	{
		SeatOccupancy::LateUpdate();
	}

	void RestoreCompanionSway()
	{
		SeatOccupancy::RestoreSway();
	}

	void ApplyCompanionPassengerVisual()
	{
		SeatOccupancy::Publish();
	}

	UInt32 SnapshotCompanionRide(UInt32* refs, UInt32 capacity)
	{
		if (!refs) return 0;
		UInt32 count = 0;
		SeatOccupancy::OccupantInfo info;
		for (UInt32 slot = 0; slot < kPassengerCapacity; slot++)
			if (CompanionSeat(s_companionVehicleRefID, slot, info) && count < capacity) refs[count++] = info.actorID;
		return count;
	}

	void BeginCompanionDismount()
	{
		SeatOccupancy::BeginDismount(s_companionVehicleRefID);
	}

	void EndCompanionRide(bool moveToVehicle)
	{
		SeatOccupancy::ReleaseVehicle(s_companionVehicleRefID, moveToVehicle);
	}

	void ReleaseCompanionRideForSave()
	{
		SeatOccupancy::BeforeSave();
	}

	bool HasCompanionPassenger()
	{
		SeatOccupancy::OccupantInfo info;
		for (UInt32 slot = 0; slot < kPassengerCapacity; slot++)
			if (CompanionSeat(s_companionVehicleRefID, slot, info)) return true;
		return false;
	}

	bool HasCompanionGunner(UInt32 vehicleRefID)
	{
		if (!vehicleRefID || !SeatOccupancy::IsOpen(vehicleRefID) || SeatOccupancy::Suspended(vehicleRefID)
			|| !s_playerSession.driving || s_playerSession.vehRefID != vehicleRefID) return false;
		SeatOccupancy::OccupantInfo info;
		if (!CompanionSeat(vehicleRefID, 0, info) || info.suspended) return false;
		Actor* actor = ResolveActor(info.actorID);
		return actor && actor->GetActorType() == kActorTypeCharacter
			&& actor->isTeammate && !actor->GetDisabled()
			&& (actor->lifeState == Actor::kLifeState_Alive || actor->lifeState == Actor::kLifeState_Restrained);
	}

	bool HasVisibleCompanionPassenger(UInt32 vehicleRefID)
	{
		SeatOccupancy::OccupantInfo info;
		for (UInt32 slot = 0; slot < kPassengerCapacity; slot++)
			if (CompanionSeat(vehicleRefID, slot, info) && !info.suspended && info.visible) return true;
		return false;
	}

	UInt8 CompanionPassengerDoorMask(UInt32 vehicleRefID)
	{
		auto vehicle = SeatOccupancy::ResolveVehicle(vehicleRefID);
		if (!vehicle) return 0;
		auto profile = VehicleAddonParts::FindDoorProfile(DoorProfileID(vehicle));
		if (!profile || !(profile->presentMask & DoorAnimation::kBothRear))
			return HasVisibleCompanionPassenger(vehicleRefID) ? DoorAnimation::kBothFront : 0;
		UInt8 mask = 0;
		SeatOccupancy::OccupantInfo info;
		for (UInt32 slot = 0; slot < kPassengerCapacity; slot++)
			if (CompanionSeat(vehicleRefID, slot, info) && !info.suspended && !info.enclosed)
				mask |= (UInt8)DoorAnimation::SeatDoor(*profile, info.seatX, info.seatY);
		return mask;
	}

	UInt32 SeatedCompanions(UInt32* refs, UInt32 capacity)
	{
		if (!refs) return 0;
		UInt32 count = 0;
		SeatOccupancy::OccupantInfo info;
		for (UInt32 slot = 0; slot < kPassengerCapacity; slot++)
			if (CompanionSeat(s_companionVehicleRefID, slot, info) && !info.suspended && count < capacity)
				refs[count++] = info.actorID;
		return count;
	}

	bool SuppressCompanionRootMotion(UInt32 refID)
	{
		return SeatOccupancy::IsSeatedOccupant(refID);
	}

	bool IsCompanionPassenger(UInt32 refID)
	{
		return SeatOccupancy::IsSeatedCompanion(refID);
	}
}
