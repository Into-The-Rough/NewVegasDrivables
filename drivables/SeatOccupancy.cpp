#include "nvse/GameAPI.h"
#include "drivables/RideContinuation.h"
#include "drivables/IdleCleanup.h"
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
#include "drivables/SeatOccupancy.h"
#include "drivables/SeatClone.h"
#include "drivables/TandemStoker.h"
#include "drivables/SeatedBody.h"
#include "drivables/SeatedBodyPolicy.h"
#include "drivables/SeatBodyRelease.h"
#include "drivables/SeatedCorpse.h"
#include "drivables/SeatFire.h"
#include "drivables/SpawnRetirement.h"
#include "drivables/FloatingPassengerPolicy.h"
#include "drivables/Boarding.h"
#include "drivables/OneBody.h"
#include "drivables/PlayerSeat.h"
#include <cmath>
#include <cstring>
#include <intrin.h>

namespace Drivables::SeatOccupancy {
	constexpr UInt32 kSeatVehicleCapacity = 8;
	constexpr UInt32 kOccupantCapacity = kSeatVehicleCapacity * kPassengerCapacity;

	enum PassengerPresentationState : UInt8 {
		kPassengerPresentation_None,
		kPassengerPresentation_Acquiring,
		kPassengerPresentation_Published
	};

	enum OccupantView : UInt8 {
		kOccupantView_Clone,
		kOccupantView_Body
	};

	struct PassengerState {
		UInt32 vehicleRefID = 0;
		UInt32 slot = 0;
		UInt32 baseSlot = kOccupantCapacity;
		UInt32 refID = 0;
		UInt32 idleFormID = kPassengerIdle;
		UInt32 idleRequests = 0;
		UInt32 lastMoveFrame = 0;
		UInt32 lastMoveCellID = 0;
		IdleQueue::Request idle;
		float idleWait = 0;
		float idleRetry = 0;
		float capsuleFwd = 0;
		float capsuleZ = 380.0f;
		float savedGravityMult = 1.0f;
		float lastHealth = 0;
		float sideOffset = 0;
		float exitOffset = 130.0f;
		float seatYawOffset = 0;
		NiVector3 seatLocal = {};
		SeatClone::Visual clone;
		UInt32 idleStableFrame = 0;
		UInt32 idleSequenceState = 0xFFFFFFFF;
		UInt8 idleStableFrames = 0;
		Kind kind = kCompanion;
		OccupantView view = kOccupantView_Clone;
		bool active = false;
		bool enclosed = false;
		bool floating = false;
		bool suspended = false;
		bool lifeOwned = false;
		bool lifeApplied = false;
		bool ghostOwned = false;
		bool ghostApplied = false;
		bool weaponOwned = false;
		bool savedWantsWeapon = false;
		bool savedWeaponOut = false;
		bool idleActive = false;
		bool idleEverActive = false;
		bool idleOwned = false;
		bool frameMissingLogged = false;
		bool pivotLogged = false;
		bool gravityOwned = false;
		bool healthValid = false;
		PassengerPresentationState presentation = kPassengerPresentation_None;
		bool rootHideOwned = false;
		bool noKnockdownApplied = false;
		bool visualBuildFailed = false;
		bool boardingNotified = false;
		bool dismountNotified = false;
		bool corpse = false;
		bool pedals = false;
		OccupantSway::State sway;
	};

	//a record outlives its ride while a seat it could not finish releasing is still held
	struct SeatVehicle {
		UInt32 refID = 0;
		VehicleSessionState* session = nullptr;
		unsigned generation = 0;
		bool open = false;
		bool suspended = false;
		bool boarding = false;
		//the model nodes that shut the door seats, and the seats whose door now stands open
		char doorNode[kPassengerCapacity][32] = {};
		UInt8 doorsOpen = 0;
	};

	static PassengerState s_passengers[kOccupantCapacity];
	static SeatVehicle s_vehicles[kSeatVehicleCapacity];
	static unsigned s_generation = 0;
	static volatile LONG s_passengerRootMotionRefIDs[kOccupantCapacity] = {};
	static UInt32 s_cloneBuildFrame = 0;

	struct PassengerBaseState {
		UInt32 refID = 0;
		UInt32 users = 0;
		bool owned = false;
	};

	static PassengerBaseState s_passengerBases[kOccupantCapacity];
	static SeatedBody::Pose s_bodies[kOccupantCapacity];

	static UInt32 OccupantIndex(const PassengerState& state)
	{
		return UInt32(&state - s_passengers);
	}

	static SeatedBody::Pose& BodyOf(const PassengerState& state)
	{
		return s_bodies[OccupantIndex(state)];
	}

	static SeatVehicle& VehicleOf(const PassengerState& state)
	{
		return s_vehicles[OccupantIndex(state) / kPassengerCapacity];
	}

	static PassengerState* SeatsOf(const SeatVehicle& vehicle)
	{
		return s_passengers + (&vehicle - s_vehicles) * kPassengerCapacity;
	}

	static SeatVehicle* FindVehicle(UInt32 vehicleID)
	{
		if (!vehicleID) return nullptr;
		for (auto& vehicle : s_vehicles)
			if (vehicle.refID == vehicleID) return &vehicle;
		return nullptr;
	}

	static SeatVehicle* OpenRecord(UInt32 vehicleID)
	{
		SeatVehicle* vehicle = FindVehicle(vehicleID);
		return vehicle && vehicle->open ? vehicle : nullptr;
	}

	static const VehicleSessionState* SessionOf(const PassengerState& state)
	{
		return VehicleOf(state).session;
	}

	static Actor* ResolveActor(UInt32 refID)
	{
		TESForm* form = refID ? LookupForm(refID) : nullptr;
		return form && form->IsActor() ? (Actor*)form : nullptr;
	}

	static Actor* ResolvePassenger(PassengerState& state)
	{
		return ResolveActor(state.refID);
	}

	static TESObjectREFR* ResolvePassengerVehicle(const SeatVehicle& vehicle)
	{
		TESForm* form = vehicle.open && vehicle.refID
			? LookupForm(vehicle.refID)
			: nullptr;
		if (!form || form->typeID != kFormType_TESObjectREFR) return nullptr;
		TESObjectREFR* veh = (TESObjectREFR*)form;
		return IsRegisteredVehicleActor(veh) || OneBody::IsHull(veh->refID) ? veh : nullptr;
	}

	static void SetLifeState(Actor* actor, UInt32 state)
	{
		((void(__thiscall*)(Actor*, UInt32))kAddr_SetLifeState)(actor, state);
	}

	//actor::kill 0x89d900 puts an essential actor down at 6, getdead counts only 1 and 2
	constexpr UInt32 kLifeStateEssentialDown = 6;

	static bool Down(const Actor* actor)
	{
		return actor && (actor->lifeState == Actor::kLifeState_Unconscious || actor->lifeState == kLifeStateEssentialDown);
	}

	static bool Standing(Actor* actor) { return actor && !actor->GetDead() && !Down(actor); }

	static void ApplyPassengerController(PassengerState& state, Actor* actor)
	{
		if (!actor) return;
		ClearWalkerVelocity(actor);
		bhkCharacterController* cc = (bhkCharacterController*)GetCharCtrl(actor);
		if (!cc) return;
		if (!state.gravityOwned) {
			state.savedGravityMult = cc->gravityMult;
			state.gravityOwned = true;
		}
		cc->gravityMult = 0;
		ResetFallTime(actor, (UInt8*)cc);
	}

	static void RestorePassengerController(PassengerState& state, Actor* actor)
	{
		if (!actor) return;
		bhkCharacterController* cc = (bhkCharacterController*)GetCharCtrl(actor);
		if (cc && state.gravityOwned)
			cc->gravityMult = state.savedGravityMult;
		state.gravityOwned = false;
		ClearWalkerVelocity(actor);
		ResetFallTime(actor, (UInt8*)cc);
	}

	static NiVector3 PassengerCapsulePosition(PassengerState& state, TESObjectREFR* vehicle, float heading)
	{
		NiVector3 position = vehicle->position;
		position.x += sinf(heading) * state.capsuleFwd
			+ cosf(heading) * state.sideOffset;
		position.y += cosf(heading) * state.capsuleFwd
			- sinf(heading) * state.sideOffset;
		position.z += state.capsuleZ;
		return position;
	}

	static bool PassengerIdlePlaying(PassengerState& state, Actor* actor, AnimData*& animData)
	{
		animData = actor && actor->baseProcess ? actor->baseProcess->GetAnimData() : nullptr;
		if ((UInt32)animData < 0x10000) {
			animData = nullptr;
			return false;
		}
		return IdleQueue::Live(animData, actor) && IdleQueue::Playing(animData, state.idleFormID);
	}

	static void ResetPassengerVisual(PassengerState& state, Actor* actor)
	{
		NiNode* root = actor ? actor->GetRefNiNode() : nullptr;
		NiAVObject* pivot = root ? (NiAVObject*)((UInt8 * (__cdecl*)(UInt8*, const char*))
										   kAddr_GetObjectByName)((UInt8*)root, "##DrvPassengerBody")
								 : nullptr;
		if (pivot) {
			pivot->m_transformLocal.translate = {0, 0, 0};
			((void(__thiscall*)(NiMatrix33*, float))kAddr_MakeZRotation)(
				&pivot->m_transformLocal.rotate, 0);
			UpdateSceneObject((UInt8*)pivot);
		}
		if (root && state.rootHideOwned
			&& (root->m_flags & NiAVObject::kNiFlag_Hidden))
			root->SetHidden(false);
		state.presentation = kPassengerPresentation_None;
		state.rootHideOwned = false;
		state.pivotLogged = false;
	}

	static void HidePassengerRoot(PassengerState& state, Actor* actor)
	{
		NiNode* root = actor ? actor->GetRefNiNode() : nullptr;
		if (!root || (root->m_flags & NiAVObject::kNiFlag_Hidden)) return;
		root->SetHidden(true);
		state.rootHideOwned = true;
	}

	static void InvalidatePassengerPresentation(PassengerState& state, Actor* actor, bool resetIdle)
	{
		HidePassengerRoot(state, actor);
		state.presentation = kPassengerPresentation_Acquiring;
		state.idleActive = false;
		state.idleStableFrame = 0;
		state.idleStableFrames = 0;
		state.idleSequenceState = 0xFFFFFFFF;
		state.pivotLogged = false;
		if (resetIdle) {
			state.idleRequests = 0;
			state.idleRetry = 0;
			state.visualBuildFailed = false;
		}
	}

	static TESActorBase* PassengerActorBase(Actor* actor)
	{
		return actor && actor->baseForm ? (TESActorBase*)actor->baseForm : nullptr;
	}

	static void ApplyPassengerNoKnockdown(PassengerState& state, Actor* actor)
	{
		TESActorBase* base = PassengerActorBase(actor);
		if (!base || state.noKnockdownApplied) return;
		UInt32 index = kOccupantCapacity;
		for (UInt32 i = 0; i < kOccupantCapacity; i++) {
			if (s_passengerBases[i].users && s_passengerBases[i].refID == base->refID) {
				index = i;
				break;
			}
		}
		if (index == kOccupantCapacity) {
			for (UInt32 i = 0; i < kOccupantCapacity; i++) {
				if (s_passengerBases[i].users) continue;
				index = i;
				s_passengerBases[i].refID = base->refID;
				s_passengerBases[i].owned =
					!(base->baseData.flags & TESActorBaseData::kFlags_NoKnockdowns);
				break;
			}
		}
		if (index == kOccupantCapacity) return;
		s_passengerBases[index].users++;
		state.baseSlot = index;
		state.noKnockdownApplied = true;
		if (s_passengerBases[index].owned)
			base->baseData.flags |= TESActorBaseData::kFlags_NoKnockdowns;
	}

	static void RestorePassengerNoKnockdown(PassengerState& state)
	{
		if (!state.noKnockdownApplied || state.baseSlot >= kOccupantCapacity) return;
		PassengerBaseState& entry = s_passengerBases[state.baseSlot];
		state.noKnockdownApplied = false;
		state.baseSlot = kOccupantCapacity;
		if (!entry.users || --entry.users) return;
		TESForm* form = LookupForm(entry.refID);
		if (entry.owned && form && form->IsActorBase())
			((TESActorBase*)form)->baseData.flags &= ~TESActorBaseData::kFlags_NoKnockdowns;
		entry = PassengerBaseState();
	}

	struct PassengerContinuation {
		RideContinuation::Token ride;
		unsigned generation;
		UInt32 refID, vehicleID;
	};

	static PassengerContinuation CapturePassenger(const PassengerState& state,
		Actor* actor, AnimData* animation = nullptr)
	{
		return {RideContinuation::Capture(actor, animation), VehicleOf(state).generation,
			state.refID, state.vehicleRefID};
	}

	static bool PassengerCurrent(const PassengerState& state, const PassengerContinuation& token)
	{
		return token.generation == VehicleOf(state).generation && state.active
			&& state.refID == token.refID && state.vehicleRefID == token.vehicleID
			&& RideContinuation::Current(token.ride);
	}

	static void StopPassengerIdle(PassengerState& state, Actor* actor)
	{
		AnimData* animData = nullptr;
		PassengerIdlePlaying(state, actor, animData);
		bool stop = state.idleOwned;
		state.idleActive = false;
		state.idleOwned = false;
		state.idleRetry = 0;
		state.idleRequests = 0;
		state.idleWait = 0;
		if (stop) state.idle.Stop(animData);
		else state.idle = {};
	}

	static void ReleasePassengerPresentation(PassengerState& state)
	{
		if (state.view != kOccupantView_Clone) return;
		OccupantSway::Restore(state.sway, state.clone.seatRoot);
		state.sway = {};
		SeatClone::Release(state.clone);
	}

	static bool ExitPoint(PassengerState& state, TESObjectREFR* vehicle, const VehicleSessionState* session,
		NiVector3& out)
	{
		if (!vehicle || !session) return false;
		float heading = session->heading;
		out = vehicle->position;
		if (session->cfg.boat) {
			static NiFixedString deckNames[kPassengerCapacity] = {
				NiFixedString::Intern("BoatPassengerExit1"),
				NiFixedString::Intern("BoatPassengerExit2"),
				NiFixedString::Intern("BoatPassengerExit3")};
			NiNode* root = vehicle->GetRefNiNode();
			NiAVObject* stand = root && state.slot < kPassengerCapacity
				? root->GetObjectByName(&deckNames[state.slot])
				: nullptr;
			if (stand)
				out = stand->m_transformWorld.translate;
			else {
				//older meshes can lack the sockets, release at the authored passenger root, seat +y is the ride's left
				out.x += sinf(heading) * state.seatLocal.x - cosf(heading) * state.seatLocal.y;
				out.y += cosf(heading) * state.seatLocal.x + sinf(heading) * state.seatLocal.y;
				out.z += state.seatLocal.z + 3.0f;
				Log("boat: passenger %08X slot %u using seat exit fallback", state.refID, state.slot + 1);
			}
			Log("boat: passenger %08X released onto deck %.1f/%.1f/%.1f",
				state.refID, out.x, out.y, out.z);
		} else {
			//a heading turned a quarter clockwise points right, a seat at +y sits left
			float side = state.seatLocal.y < 0 ? -1.0f : 1.0f;
			float angle = heading - side * 1.5707963268f;
			out.x += sinf(angle) * (state.exitOffset + 40.0f);
			out.y += cosf(angle) * (state.exitOffset + 40.0f);
			out.x += sinf(heading) * state.seatLocal.x;
			out.y += cosf(heading) * state.seatLocal.x;
			out.z += 20.0f;
		}
		return true;
	}

	static void MovePassengerOut(PassengerState& state, Actor* actor, TESObjectREFR* vehicle,
		const VehicleSessionState* session)
	{
		NiVector3 out;
		if (!actor || !ExitPoint(state, vehicle, session, out)) return;
		TeleportActor(actor, out);
		//the player's heading is its look
		if (state.kind != kPlayer) SetAngleZ(actor, 0, 0, session->heading);
		ClearWalkerVelocity(actor);
		ResetFallTime(actor, GetCharCtrl(actor));
	}

	static void ReleaseBodyOccupant(PassengerState& state, bool moveToVehicle, bool finalRelease, const char* reason)
	{
		SeatVehicle& record = VehicleOf(state);
		SeatedBody::Pose& body = BodyOf(state);
		InterlockedExchange(&s_passengerRootMotionRefIDs[OccupantIndex(state)], 0);
		Actor* actor = body.guard.OwnedActor();
		TESObjectREFR* vehicle = ResolvePassengerVehicle(record);
		bool living = Standing(actor);
		//a body held dead or down in its seat is left beside the ride for the save, a load would find it inside the hull
		if (!finalRelease && actor && !living && state.corpse) {
			finalRelease = true;
			reason = "left beside its ride for the save";
		}
		SeatedCorpse::Release(state.refID, reason ? reason : "released");
		if (!finalRelease) {
			SeatedBody::Suspend(body, living ? actor : nullptr);
			body.guard.BeforeSave(true);
			if (living && moveToVehicle) MovePassengerOut(state, actor, vehicle, record.session);
			state.suspended = true;
			Log("npc passenger: %08X seat %u released for the save, seated again after it", state.refID, state.slot + 1);
			return;
		}
		if (vehicle && living && moveToVehicle && state.boardingNotified && !state.dismountNotified)
			Boarding::SeatChange(vehicle, state.seatLocal, true);
		auto continuation = CapturePassenger(state, actor);
		SeatedBody::End(body, actor, living, reason);
		if (!PassengerCurrent(state, continuation)) return;
		NiVector3 exit;
		if (actor && moveToVehicle && ExitPoint(state, vehicle, record.session, exit)) {
			if (living) MovePassengerOut(state, actor, vehicle, record.session);
			//the engine owns the player's death, its body stays where it fell
			else if (state.kind != kPlayer) ReleaseOccupantBody(actor, vehicle, exit);
			Log("passenger: %08X seat %u %s beside %08X", state.refID, state.slot + 1,
				living ? "stepped out" : actor->GetDead() ? "left dead"
														  : "left down",
				state.vehicleRefID);
		} else if (actor && living && moveToVehicle && body.groundValid) {
			//a ride deleted under its crew leaves nothing to step out of, the body is stood where it last stood, not dropped from its capsule
			NiVector3 stand = body.ground;
			stand.z += 20.0f;
			TeleportActor(actor, stand);
			ClearWalkerVelocity(actor);
			ResetFallTime(actor, GetCharCtrl(actor));
		}
		Log("npc passenger: %08X seat %u released, %s", state.refID, state.slot + 1, reason ? reason : "released");
		const bool player = state.kind == kPlayer;
		const UInt32 vehicleID = state.vehicleRefID, seat = state.slot + 1;
		state = PassengerState();
		body = SeatedBody::Pose();
		if (player) PlayerSeat::Left(vehicleID, seat, reason);
	}

	static void ReleasePassenger(PassengerState& state, bool moveToVehicle, bool finalRelease, const char* reason = nullptr)
	{
		if (state.view == kOccupantView_Body) {
			ReleaseBodyOccupant(state, moveToVehicle, finalRelease, reason);
			return;
		}
		SeatVehicle& record = VehicleOf(state);
		Actor* actor = ResolvePassenger(state);
		TESObjectREFR* vehicle = ResolvePassengerVehicle(record);
		if (finalRelease && moveToVehicle && state.boardingNotified && !state.dismountNotified
			&& actor && !actor->GetDead())
			Boarding::SeatChange(vehicle, state.seatLocal, true);
		InterlockedExchange(&s_passengerRootMotionRefIDs[OccupantIndex(state)], 0);
		ReleasePassengerPresentation(state);
		RestorePassengerNoKnockdown(state);
		if (actor) {
			ResetPassengerVisual(state, actor);
			auto continuation = CapturePassenger(state, actor);
			StopPassengerIdle(state, actor);
			if (!PassengerCurrent(state, continuation)) return;
			RestorePassengerController(state, actor);
			if (state.ghostOwned && state.ghostApplied && ActorHasGhost(actor))
				SetActorGhost(actor, false);
			state.ghostApplied = false;
			if (!actor->GetDead()) {
				if (state.lifeOwned && state.lifeApplied
					&& actor->lifeState == Actor::kLifeState_Restrained)
					SetLifeState(actor, Actor::kLifeState_Alive);
				state.lifeApplied = false;
				if (state.weaponOwned && actor->baseProcess
					&& (state.savedWantsWeapon || state.savedWeaponOut))
					actor->SetWantsWeaponOut(true);
				if (moveToVehicle) MovePassengerOut(state, actor, vehicle, record.session);
			}
		}
		if (finalRelease) {
			if (state.refID)
				Log("passenger: %08X released", state.refID);
			state = PassengerState();
		} else {
			state.suspended = true;
			Log("passenger: %08X seat %u released for the save", state.refID, state.slot + 1);
		}
	}

	//the capsule parks above the ride whatever the cab, never where the body shows
	static void ProtectPassenger(PassengerState& state, Actor* actor)
	{
		if (!state.ghostOwned || state.ghostApplied) return;
		SetActorGhost(actor, true);
		state.ghostApplied = true;
	}

	static void ApplyPassengerState(PassengerState& state, Actor* actor, TESObjectREFR* vehicle, bool initial)
	{
		if (!actor || !vehicle || actor->GetDead()) return;
		const VehicleSessionState* session = SessionOf(state);
		if (!session) return;
		InvalidatePassengerPresentation(state, actor, true);
		ApplyPassengerNoKnockdown(state, actor);
		if (state.lifeOwned && actor->lifeState == Actor::kLifeState_Alive) {
			SetLifeState(actor, Actor::kLifeState_Restrained);
			state.lifeApplied = true;
		}
		ProtectPassenger(state, actor);
		if (state.weaponOwned && actor->baseProcess)
			actor->SetWantsWeaponOut(false);
		InterlockedExchange(&s_passengerRootMotionRefIDs[OccupantIndex(state)], (LONG)actor->refID);
		MoveToRef(actor, vehicle, 0, 0, state.capsuleZ);
		HidePassengerRoot(state, actor);
		TeleportActor(actor, PassengerCapsulePosition(state, vehicle, session->heading));
		SetAngleZ(actor, 0, 0, session->heading);
		ApplyPassengerController(state, actor);
		state.lastMoveFrame = DrivablesFrame();
		if (vehicle->parentCell)
			state.lastMoveCellID = vehicle->parentCell->refID;
		if (!initial)
			Log("passenger: %08X resumed after save", actor->refID);
	}

	//a hovering creature needs no seated idle, so any person's seat holds it
	bool FloatingPassenger(Actor* actor, const Config& cfg)
	{
		if (!actor || actor->GetActorType() != 0) return false;
		TESActorBase* base = PassengerActorBase(actor);
		return base && FloatingPassengerPolicy::SkeletonListed(cfg.floatingPassengerSkeletons, base->model.GetModelPath());
	}

	bool OpenVehicle(UInt32 vehicleID, VehicleSessionState* session, bool boarding)
	{
		if (!vehicleID || !session) return false;
		SeatVehicle* vehicle = FindVehicle(vehicleID);
		for (UInt32 i = 0; !vehicle && i < kSeatVehicleCapacity; i++)
			if (!s_vehicles[i].refID) vehicle = &s_vehicles[i];
		if (!vehicle) return false;
		vehicle->refID = vehicleID;
		vehicle->session = session;
		vehicle->generation = ++s_generation;
		vehicle->open = true;
		vehicle->suspended = false;
		vehicle->boarding = boarding;
		s_cloneBuildFrame = DrivablesFrame() - 1;
		return true;
	}

	bool SeatAuthored(const Config& cfg, UInt32 index, const PassengerSeatConfig& seat)
	{
		if (index && !seat.positionSet) return false;
		if (seat.skeleton[0] && !seat.idleLow) return false;
		for (UInt32 i = 0; i < index; i++) {
			const PassengerSeatConfig& prior = cfg.passengerSeats[i];
			float x = seat.fwdOffset - prior.fwdOffset;
			float y = seat.sideOffset - prior.sideOffset;
			float z = seat.zOffset - prior.zOffset;
			if (x * x + y * y + z * z < 1.0f) return false;
		}
		return true;
	}

	bool Seat(UInt32 vehicleID, UInt32 slot, UInt32 actorID, Kind kind, const Config& cfg,
		const PassengerSeatConfig& seat, const NiVector3& driverSeat, UInt32 idleID, bool body)
	{
		SeatVehicle* record = OpenRecord(vehicleID);
		Actor* actor = ResolveActor(actorID);
		TESObjectREFR* vehicle = record ? ResolvePassengerVehicle(*record) : nullptr;
		if (!vehicle || !actor || slot >= kPassengerCapacity) return false;
		PassengerState& state = SeatsOf(*record)[slot];
		state = PassengerState();
		state.slot = slot;
		state.kind = kind;
		state.view = body ? kOccupantView_Body : kOccupantView_Clone;
		state.enclosed = seat.enclosed;
		state.floating = !seat.skeleton[0] && FloatingPassenger(actor, cfg);
		state.active = true;
		state.vehicleRefID = vehicle->refID;
		state.refID = actorID;
		state.idleFormID = idleID;
		//keep hidden controllers apart even when visual seats share a bench
		state.capsuleFwd = cfg.seatFwdOffset - slot * 120.0f;
		state.capsuleZ = cfg.seatZOffset < 380.0f ? 380.0f : cfg.seatZOffset;
		state.sideOffset = seat.capsuleSideSet ? seat.capsuleSideOffset : seat.sideOffset;
		state.exitOffset = cfg.exitSideOffset;
		state.seatLocal = driverSeat;
		state.seatLocal.x += seat.fwdOffset;
		state.seatLocal.y += seat.sideOffset;
		state.seatLocal.z += seat.zOffset + (state.floating ? cfg.floatingPassengerZOffset : 0);
		state.seatYawOffset = seat.yawOffset;
		state.pedals = seat.pedals;
		strncpy_s(record->doorNode[slot], seat.doorNode, _TRUNCATE);
		state.lifeOwned = true;
		state.ghostOwned = !ActorHasGhost(actor) && !actor->GetIsGhost();
		if (actor->baseProcess) {
			state.savedWantsWeapon = actor->baseProcess->GetWantsWeaponOut();
			state.savedWeaponOut = actor->baseProcess->IsWeaponOut();
			state.weaponOwned = state.savedWantsWeapon || state.savedWeaponOut;
		}
		Log("passenger: slot %u %08X '%s' assigned to %08X idle %08X seat %.1f/%.1f/%.1f yaw %.1f capsule %.1f/%.1f/%.1f%s",
			slot + 1, actorID, actor->GetName(), state.vehicleRefID, idleID,
			state.seatLocal.x, state.seatLocal.y, state.seatLocal.z, state.seatYawOffset,
			state.capsuleFwd, state.sideOffset, state.capsuleZ, state.floating ? ", floating on its own idle" : "");
		if (body) {
			SeatedBody::Begin(BodyOf(state), actor, state.seatLocal, state.seatYawOffset, idleID);
			BodyOf(state).seat = slot + 1;
			BodyOf(state).player = kind == kPlayer;
			BodyOf(state).armsManaged = kind != kPlayer && SeatFire::Enabled();
			if (kind == kPlayer) BodyOf(state).weaponSaved = false;
			InterlockedExchange(&s_passengerRootMotionRefIDs[OccupantIndex(state)], (LONG)actorID);
			state.lastHealth = actor->avOwner.GetActorValue(kAVCode_Health);
			state.healthValid = true;
			//a ride the player boards rocks as its occupants get in and out, whichever way they show
			state.boardingNotified = record->boarding && !state.enclosed;
			if (state.boardingNotified) Boarding::SeatChange(vehicle, state.seatLocal, false);
			return true;
		}
		ApplyPassengerState(state, actor, vehicle, true);
		actor = ResolvePassenger(state);
		if (actor) {
			state.lastHealth = actor->avOwner.GetActorValue(kAVCode_Health);
			state.healthValid = true;
			state.boardingNotified = !state.enclosed;
			if (record->boarding && !state.enclosed) Boarding::SeatChange(ResolvePassengerVehicle(*record), state.seatLocal, false);
		}
		return true;
	}

	//a companion whose seat clip cannot hold its body rides as the copy shown wherever no body can sit
	static void BodyToCopy(PassengerState& state, Actor* actor, TESObjectREFR* vehicle)
	{
		SeatedBody::Pose& body = BodyOf(state);
		bool wants = body.weaponSaved && body.savedWantsWeapon, out = body.weaponSaved && body.savedWeaponOut;
		const char* why = SeatedBodyPolicy::Name(SeatedBodyPolicy::Copy::IdleRefused);
		InterlockedExchange(&s_passengerRootMotionRefIDs[OccupantIndex(state)], 0);
		auto continuation = CapturePassenger(state, actor);
		SeatedBody::End(body, actor, true, why);
		if (!PassengerCurrent(state, continuation)) return;
		body = SeatedBody::Pose();
		state.view = kOccupantView_Clone;
		state.lifeOwned = true;
		state.lifeApplied = false;
		state.ghostOwned = !ActorHasGhost(actor) && !actor->GetIsGhost();
		state.ghostApplied = false;
		state.savedWantsWeapon = wants;
		state.savedWeaponOut = out;
		state.weaponOwned = wants || out;
		Log("passenger: %08X seat %u of %08X shows as a copy, %s", state.refID, state.slot + 1, state.vehicleRefID, why);
		ApplyPassengerState(state, actor, vehicle, true);
	}

	static void UpdateBodyOccupant(PassengerState& state, Actor* actor, TESObjectREFR* vehicle,
		const VehicleSessionState& session, float dt)
	{
		SeatedBody::Pose& body = BodyOf(state);
		if (state.suspended) {
			state.suspended = false;
			InterlockedExchange(&s_passengerRootMotionRefIDs[OccupantIndex(state)], (LONG)state.refID);
		}
		if (body.refused) {
			if (state.kind == kCompanion) BodyToCopy(state, actor, vehicle);
			else ReleasePassenger(state, true, true, "its seat idle cannot hold the seat");
			return;
		}
		//a loss smaller than this between two frames is the reading wobbling, not a hit
		constexpr float kHitLogDrop = 0.5f;
		float health = actor->avOwner.GetActorValue(kAVCode_Health);
		if (state.healthValid && health < state.lastHealth - kHitLogDrop)
			Log("passenger: %08X seat %u of %08X hit, health %.1f -> %.1f, %s", state.refID, state.slot + 1, state.vehicleRefID,
				state.lastHealth, health, body.sealed ? "sealed, through an opening" : "shown in its seat");
		state.lastHealth = health;
		state.healthValid = true;
		if (!body.announced && SeatedBody::Shown(body)) {
			body.announced = true;
			const char* vehicleName = vehicle->baseForm ? vehicle->baseForm->GetEditorID() : nullptr;
			const char* actorName = actor->baseForm ? actor->baseForm->GetEditorID() : nullptr;
			Log("npc passenger: %s %08X seat %u holds %s %08X, pelvis %.1f over its vehicle frame, root held %.1f/%.1f/%.1f",
				vehicleName && *vehicleName ? vehicleName : "vehicle", state.vehicleRefID, state.slot + 1,
				actorName && *actorName ? actorName : "npc", state.refID, body.heldZ, body.rootTranslate.x,
				body.rootTranslate.y, body.rootTranslate.z);
		}
		SeatedBody::Update(body, actor, vehicle, session, PassengerCapsulePosition(state, vehicle, session.heading),
			state.capsuleZ, dt);
	}

	//a body killed or put down in its seat stays there while its ride drives on, it is left beside the ride when the seat is released
	static bool HoldCorpse(PassengerState& state, Actor* actor, TESObjectREFR* vehicle, const VehicleSessionState& session,
		float dt)
	{
		if (!SeatFire::Enabled() || !vehicle || !session.driving || session.vehRefID != state.vehicleRefID) return false;
		if (!state.corpse) {
			state.corpse = true;
			SeatedBody::Disarm(BodyOf(state), actor);
			Log("passenger: %08X %s in seat %u of %08X, kept in its seat", state.refID,
				actor->GetDead() ? "died" : "went down unconscious", state.slot + 1, state.vehicleRefID);
		}
		if (SeatedCorpse::Step(actor, vehicle, state.seatYawOffset, dt) != SeatFirePolicy::Corpse::Leave) return true;
		Log("passenger: %08X seat %u of %08X cannot hold its %s body, left beside the ride", state.refID, state.slot + 1,
			state.vehicleRefID, actor->GetDead() ? "dead" : "unconscious");
		return false;
	}

	static void UpdatePassenger(PassengerState& state, float dt)
	{
		SeatVehicle& record = VehicleOf(state);
		if (!record.open || !record.session) return;
		if (!state.active) return;
		const VehicleSessionState& session = *record.session;
		bool sway = OccupantSway::Eligible(session.cfg) && !session.transition.phase
			&& !session.airborne && !session.rolloverPose.rollover;
		OccupantMotion::Update(state.sway.motion, dt,
			sway ? session.dynamics.contactAccelerationLong : 0,
			sway ? session.dynamics.contactAccelerationLat : 0, false);
		bool body = state.view == kOccupantView_Body;
		Actor* actor = body ? BodyOf(state).guard.OwnedActor() : ResolvePassenger(state);
		TESObjectREFR* vehicle = ResolvePassengerVehicle(record);
		bool down = body && Down(actor);
		//one put down in its seat that comes round steps out beside its ride
		if (body && state.corpse && Standing(actor) && !SaveLoadWindowOpen()) {
			Log("passenger: %08X came round in seat %u of %08X", state.refID, state.slot + 1, state.vehicleRefID);
			ReleasePassenger(state, true, true, "came round in its seat");
			return;
		}
		if (!actor || actor->GetDead() || down || (state.kind == kCompanion && !actor->isTeammate)) {
			//a body is never moved inside the save window, the next frame releases it
			if (body && actor && SaveLoadWindowOpen()) return;
			if (body && actor && state.kind != kPlayer && (actor->GetDead() || down)
				&& HoldCorpse(state, actor, vehicle, session, dt)) return;
			const char* why = !actor ? "gone" : actor->GetDead() ? "died"
				: down                                           ? "went down"
																 : "no longer a teammate";
			Log("passenger: %08X lost, %s", state.refID, why);
			ReleasePassenger(state, body, true, why);
			return;
		}
		if (!vehicle || !session.driving
			|| session.vehRefID != state.vehicleRefID) {
			ReleaseVehicle(record.refID, body, "ride gone");
			return;
		}
		if (body) {
			UpdateBodyOccupant(state, actor, vehicle, session, dt);
			return;
		}
		if (state.suspended) {
			ApplyPassengerState(state, actor, vehicle, false);
			state.suspended = false;
		}
		if (state.lifeOwned && actor->lifeState == Actor::kLifeState_Alive) {
			SetLifeState(actor, Actor::kLifeState_Restrained);
			state.lifeApplied = true;
		}
		ProtectPassenger(state, actor);
		if (actor->baseProcess && (actor->baseProcess->GetWantsWeaponOut() || actor->baseProcess->IsWeaponOut()))
			actor->SetWantsWeaponOut(false);
		float health = actor->avOwner.GetActorValue(kAVCode_Health);
		if (state.healthValid && health < state.lastHealth - 0.01f) {
			bhkCharacterController* cc = (bhkCharacterController*)GetCharCtrl(actor);
			hkpCharacterProxy* proxy = cc ? (hkpCharacterProxy*)cc->refObject : nullptr;
			Log("passenger damage: %08X hp %.1f->%.1f z %.1f start %.1f fall %.3f vz %.3f pvz %.3f grav %.2f",
				actor->refID, state.lastHealth, health, actor->position.z,
				cc ? cc->startingHeight : 0, cc ? cc->fallTimeElapsed : 0,
				cc ? cc->velocity.z : 0, proxy ? proxy->velocity.z : 0,
				cc ? cc->gravityMult : 0);
		}
		state.lastHealth = health;
		state.healthValid = true;
		HidePassengerRoot(state, actor);
		if (state.enclosed) return;
		if (state.view == kOccupantView_Clone && state.clone.seatRoot) {
			state.clone.time += dt;
			return;
		}
		if (state.floating) {
			state.idleActive = true;
			state.idleStableFrames = 2;
			return;
		}
		AnimData* animData = nullptr;
		bool playing = PassengerIdlePlaying(state, actor, animData);
		if (!IdleQueue::Live(animData, actor)) return;
		if (state.idle.Bind(animData)) {
			state.visualBuildFailed = false;
			state.idleWait = 0;
			state.idleRequests = 0;
			state.idleRetry = 0;
			state.idleActive = state.idleEverActive = state.idleOwned = false;
			state.idleStableFrames = 0;
		}
		if (state.visualBuildFailed) return;
		if (state.idleStableFrames >= 2) state.idleWait = 0;
		else state.idleWait += dt;
		if (state.idleWait >= IdleQueue::kPatience) {
			//a missing copy leaves the companion protected in its seat
			state.visualBuildFailed = true;
			Log("passenger: %08X seat copy timed out after %u requests", state.refID, state.idleRequests);
			state.idle.Withdraw(animData);
			return;
		}
		if (!state.idle.Observe(animData, dt)) return;
		if (playing) {
			if (!state.idleEverActive) {
				state.idleEverActive = true;
				Log("passenger: %08X seat idle active after %u request(s)",
					actor->refID, state.idleRequests);
			}
			state.idleActive = true;
			state.idleRetry = 0;
			BSAnimGroupSequence* sequence = animData->idleAnim->agSequence;
			UInt32 sequenceState = sequence ? sequence->state : 0xFFFFFFFF;
			if (sequenceState != state.idleSequenceState) {
				state.idleSequenceState = sequenceState;
				Log("passenger: %08X seat sequence state %u weight %.3f time %.3f",
					actor->refID, sequenceState, sequence ? sequence->weight : 0,
					sequence ? sequence->lastScaledTime : 0);
			}
			if (!sequence || sequenceState != NiControllerSequence::kState_Animating) {
				state.idleStableFrames = 0;
				return;
			}
			UInt32 frame = DrivablesFrame();
			if (frame != state.idleStableFrame) {
				state.idleStableFrame = frame;
				if (state.idleStableFrames < 2) {
					state.idleStableFrames++;
					if (state.idleStableFrames == 2)
						Log("passenger: %08X seat pose settled at %.3f",
							actor->refID, sequence->lastScaledTime);
				}
			}
			return;
		}
		state.idleStableFrames = 0;
		if (state.idleActive
			|| state.presentation != kPassengerPresentation_Acquiring) {
			InvalidatePassengerPresentation(state, actor, true);
			Log("passenger: %08X seat presentation invalidated", actor->refID);
		}
		state.idleRetry -= dt;
		if (state.idleRetry > 0 || state.idleRequests >= 4 || !state.idle.Ready(animData, actor)) return;
		TESForm* idle = LookupForm(state.idleFormID);
		if (!idle || idle->typeID != kFormType_TESIdleForm) return;
		auto continuation = CapturePassenger(state, actor, animData);
		if (!state.idle.Submit(animData, (TESIdleForm*)idle)) return;
		if (!PassengerCurrent(state, continuation)) return;
		state.idleOwned = true;
		state.idleRequests++;
		state.idleRetry = 0.25f;
		if (state.idleRequests == 1)
			Log("passenger: %08X seat idle requested", actor->refID);
	}

	static void LateUpdatePassenger(PassengerState& state)
	{
		if (!state.active || state.suspended || state.view != kOccupantView_Clone) return;
		const VehicleSessionState* session = SessionOf(state);
		if (!session || !session->driving || session->vehRefID != state.vehicleRefID) return;
		Actor* actor = ResolvePassenger(state);
		TESObjectREFR* vehicle = ResolvePassengerVehicle(VehicleOf(state));
		if (!actor || !vehicle || actor->GetDead() || !vehicle->parentCell) return;
		if (actor->parentCell != vehicle->parentCell) {
			UInt32 frame = DrivablesFrame();
			UInt32 cellID = vehicle->parentCell->refID;
			if (cellID != state.lastMoveCellID
				|| frame - state.lastMoveFrame >= 120) {
				UInt32 oldCellID = actor->parentCell ? actor->parentCell->refID : 0;
				if (!state.clone.seatRoot && !state.enclosed) {
					InvalidatePassengerPresentation(state, actor, true);
					auto continuation = CapturePassenger(state, actor);
					StopPassengerIdle(state, actor);
					if (!PassengerCurrent(state, continuation)) return;
				}
				MoveToRef(actor, vehicle, 0, 0, state.capsuleZ);
				HidePassengerRoot(state, actor);
				TeleportActor(actor, PassengerCapsulePosition(state, vehicle, session->heading));
				SetAngleZ(actor, 0, 0, session->heading);
				ApplyPassengerController(state, actor);
				state.lastMoveFrame = frame;
				state.lastMoveCellID = cellID;
				Log("passenger: %08X cell transfer %08X -> %08X, source hidden",
					actor->refID, oldCellID, cellID);
			}
			return;
		}
		float heading = session->heading;
		NiVector3 capsule = PassengerCapsulePosition(state, vehicle, heading);
		TeleportActor(actor, capsule);
		SetAngleZ(actor, 0, 0, heading);
		ApplyPassengerController(state, actor);
	}

	static void ApplyPassengerVisual(PassengerState& state)
	{
		OccupantSway::Restore(state.sway, state.clone.seatRoot);
		if (!state.active || state.suspended || state.enclosed) return;
		const VehicleSessionState* session = SessionOf(state);
		if (!session || !session->driving) return;
		Actor* actor = ResolvePassenger(state);
		TESObjectREFR* vehicle = ResolvePassengerVehicle(VehicleOf(state));
		UInt8* vehicleRoot = vehicle ? GetVehicleNode(vehicle) : nullptr;
		if (!actor || !vehicleRoot) return;
		NiAVObject* frame = (NiAVObject*)((UInt8 * (__cdecl*)(UInt8*, const char*))
				kAddr_GetObjectByName)(vehicleRoot, "RotControl");
		NiNode* frameNode = frame ? frame->GetNiNode() : nullptr;
		if (!frameNode) {
			if (!state.frameMissingLogged)
				Log("passenger: vehicle frame missing");
			state.frameMissingLogged = true;
			return;
		}
		state.frameMissingLogged = false;
		bool fitShort = s_cfgGlobal.fitShortDriver && !session->cfg.livingMount;
		if (SeatClone::Attach(state.clone, frameNode, state.refID, fitShort)) {
			SeatClone::Advance(state.clone);
			if (actor->GetActorType() == 1 && OccupantSway::Eligible(session->cfg)
				&& !session->transition.phase)
				OccupantSway::Apply(state.sway, state.clone.seatRoot, frameNode, false);
			if (state.pedals) TandemStoker::Present(state.clone.seatRoot, vehicle, session->cfg);
			return;
		}
		if (!state.idleActive || state.idleStableFrames < 2
			|| state.visualBuildFailed) return;
		if (s_cloneBuildFrame == DrivablesFrame()) return;
		if (!actor->GetRefNiNode()) return;
		AnimData* animData = nullptr;
		const char* sequenceName = nullptr;
		if (state.floating) {
			animData = actor->baseProcess ? actor->baseProcess->GetAnimData() : nullptr;
			if (BSAnimGroupSequence* hover = SeatClone::HoverSequence(animData)) sequenceName = hover->sequenceName;
		} else if (PassengerIdlePlaying(state, actor, animData) && animData->idleAnim->agSequence)
			sequenceName = animData->idleAnim->agSequence->sequenceName;
		if (!sequenceName) return;
		//never pull temp blend slots out from under a crossfade that is still running
		if (SeatClone::ManagerBlending(animData)) return;
		s_cloneBuildFrame = DrivablesFrame();
		if (!SeatClone::Build(state.clone, actor, frameNode, sequenceName, state.seatLocal, state.seatYawOffset, fitShort)) {
			state.visualBuildFailed = true;
			Log("passenger: %08X isolated seat visual failed", actor->refID);
			return;
		}
		state.presentation = kPassengerPresentation_Published;
		auto continuation = CapturePassenger(state, actor, animData);
		StopPassengerIdle(state, actor);
		if (!PassengerCurrent(state, continuation)) return;
		HidePassengerRoot(state, actor);
	}

	//a door seat's door stands open while the seat is taken and shuts behind whoever leaves it
	static void PresentDoors(SeatVehicle& vehicle)
	{
		if (!vehicle.refID) return;
		PassengerState* seats = SeatsOf(vehicle);
		for (UInt32 seat = 0; seat < kPassengerCapacity; seat++) {
			UInt8 bit = (UInt8)(1u << seat);
			bool open = seats[seat].active && vehicle.doorNode[seat][0];
			bool was = (vehicle.doorsOpen & bit) != 0;
			if (!open && !was) continue;
			TESForm* form = LookupForm(vehicle.refID);
			TESObjectREFR* ride = form && form->typeID == kFormType_TESObjectREFR ? (TESObjectREFR*)form : nullptr;
			UInt8* root = ride ? GetVehicleNode(ride) : nullptr;
			NiAVObject* door = root ? (NiAVObject*)((UInt8 * (__cdecl*)(UInt8*, const char*))
											  kAddr_GetObjectByName)(root, vehicle.doorNode[seat])
									: nullptr;
			if (door && open) door->m_flags |= NiAVObject::kNiFlag_Hidden;
			else if (door) door->m_flags &= ~NiAVObject::kNiFlag_Hidden;
			if (open != was)
				Log("passenger: %08X seat %u door %s%s", vehicle.refID, seat + 1, open ? "open" : "shut",
					door ? "" : ", its node is not in the model");
			vehicle.doorsOpen = open ? vehicle.doorsOpen | bit : vehicle.doorsOpen & ~bit;
		}
	}

	bool UpdateVehicle(UInt32 vehicleID, float dt)
	{
		SeatVehicle* vehicle = OpenRecord(vehicleID);
		if (!vehicle) return false;
		unsigned generation = vehicle->generation;
		auto continuation = RideContinuation::Capture();
		vehicle->suspended = false;
		PassengerState* seats = SeatsOf(*vehicle);
		for (UInt32 seat = 0; seat < kPassengerCapacity; seat++) {
			if (seats[seat].active) UpdatePassenger(seats[seat], dt);
			if (generation != vehicle->generation || !RideContinuation::Current(continuation)) return false;
		}
		return true;
	}

	void LateUpdate()
	{
		auto continuation = RideContinuation::Capture();
		for (auto& vehicle : s_vehicles) {
			unsigned generation = vehicle.generation;
			PassengerState* seats = SeatsOf(vehicle);
			PresentDoors(vehicle);
			for (UInt32 seat = 0; seat < kPassengerCapacity; seat++) {
				if (seats[seat].active) LateUpdatePassenger(seats[seat]);
				if (!RideContinuation::Current(continuation)) return;
				if (generation != vehicle.generation) break;
			}
		}
	}

	static void PresentBodyOccupant(PassengerState& state)
	{
		const VehicleSessionState* session = SessionOf(state);
		if (state.suspended || !session || !session->driving || session->vehRefID != state.vehicleRefID) return;
		SeatedBody::Pose& body = BodyOf(state);
		//a body dying or going down in its seat stays on the pivot until its ragdoll is held, then the ragdoll places it
		Actor* actor = !state.corpse             ? body.guard.Resolve()
			: SeatedCorpse::Holding(state.refID) ? nullptr
												 : body.guard.OwnedActor();
		TESObjectREFR* vehicle = ResolvePassengerVehicle(VehicleOf(state));
		if (actor && vehicle) SeatedBody::Present(body, actor, vehicle, s_cfgGlobal.fitShortDriver && !session->cfg.livingMount);
	}

	void Publish()
	{
		auto continuation = RideContinuation::Capture();
		for (auto& vehicle : s_vehicles) {
			unsigned generation = vehicle.generation;
			PassengerState* seats = SeatsOf(vehicle);
			for (UInt32 seat = 0; seat < kPassengerCapacity; seat++) {
				if (seats[seat].active && seats[seat].view == kOccupantView_Clone)
					ApplyPassengerVisual(seats[seat]);
				else if (seats[seat].active && seats[seat].view == kOccupantView_Body)
					PresentBodyOccupant(seats[seat]);
				if (!RideContinuation::Current(continuation)) return;
				if (generation != vehicle.generation) break;
			}
		}
	}

	bool PresentBody(UInt32 vehicleID, UInt32 seat)
	{
		SeatVehicle* vehicle = seat && seat <= kPassengerCapacity ? OpenRecord(vehicleID) : nullptr;
		if (!vehicle) return false;
		PassengerState& state = SeatsOf(*vehicle)[seat - 1];
		if (!state.active || state.vehicleRefID != vehicleID || state.view != kOccupantView_Body) return false;
		PresentBodyOccupant(state);
		return !state.suspended && SeatedBody::Shown(BodyOf(state));
	}

	void RestoreSway()
	{
		for (auto& state : s_passengers) OccupantSway::Restore(state.sway, state.clone.seatRoot);
	}

	void BeginDismount(UInt32 vehicleID)
	{
		SeatVehicle* vehicle = FindVehicle(vehicleID);
		if (!vehicle) return;
		PassengerState* seats = SeatsOf(*vehicle);
		for (UInt32 seat = 0; seat < kPassengerCapacity; seat++) {
			PassengerState& state = seats[seat];
			if (!state.active || state.suspended || !state.boardingNotified || state.dismountNotified) continue;
			Actor* actor = ResolvePassenger(state);
			if (!actor || actor->GetDead()) continue;
			state.dismountNotified = true;
			Boarding::SeatChange(ResolvePassengerVehicle(*vehicle), state.seatLocal, true);
		}
	}

	bool ReleaseSeat(UInt32 vehicleID, UInt32 seat, const char* reason)
	{
		SeatVehicle* vehicle = seat && seat <= kPassengerCapacity ? OpenRecord(vehicleID) : nullptr;
		if (!vehicle) return false;
		PassengerState& state = SeatsOf(*vehicle)[seat - 1];
		if (!state.active || state.vehicleRefID != vehicleID) return false;
		ReleasePassenger(state, true, true, reason);
		return true;
	}

	bool ReleaseVehicle(UInt32 vehicleID, bool moveOut, const char* reason)
	{
		SeatVehicle* vehicle = FindVehicle(vehicleID);
		if (!vehicle) return true;
		unsigned generation = vehicle->generation = ++s_generation;
		auto continuation = RideContinuation::Capture();
		PassengerState* seats = SeatsOf(*vehicle);
		for (UInt32 seat = 0; seat < kPassengerCapacity; seat++) {
			if (seats[seat].active) ReleasePassenger(seats[seat], moveOut, true, reason);
			if (generation != vehicle->generation || !RideContinuation::Current(continuation)) return false;
		}
		vehicle->open = false;
		vehicle->suspended = false;
		for (UInt32 seat = 0; seat < kPassengerCapacity; seat++)
			if (seats[seat].active) return true;
		PresentDoors(*vehicle);
		*vehicle = SeatVehicle();
		return true;
	}

	void BeforeSave()
	{
		auto continuation = RideContinuation::Capture();
		for (auto& vehicle : s_vehicles) {
			if (!vehicle.open || vehicle.suspended) continue;
			unsigned generation = vehicle.generation = ++s_generation;
			PassengerState* seats = SeatsOf(vehicle);
			UInt32 seat = 0;
			for (; seat < kPassengerCapacity; seat++) {
				if (seats[seat].active) ReleasePassenger(seats[seat], true, false);
				if (!RideContinuation::Current(continuation)) return;
				if (generation != vehicle.generation) break;
			}
			if (seat < kPassengerCapacity) continue;
			vehicle.suspended = true;
			Log("passenger: transient state released for save");
		}
	}

	void OnWorldReset()
	{
		for (auto& vehicle : s_vehicles)
			if (vehicle.refID) ReleaseVehicle(vehicle.refID, false, "world reset");
	}

	bool HasRoom(UInt32 vehicleID)
	{
		if (FindVehicle(vehicleID)) return true;
		for (const auto& vehicle : s_vehicles)
			if (!vehicle.refID) return true;
		return false;
	}

	bool IsOpen(UInt32 vehicleID)
	{
		return OpenRecord(vehicleID) != nullptr;
	}

	bool Suspended(UInt32 vehicleID)
	{
		SeatVehicle* vehicle = OpenRecord(vehicleID);
		return vehicle && vehicle->suspended;
	}

	unsigned Generation(UInt32 vehicleID)
	{
		SeatVehicle* vehicle = FindVehicle(vehicleID);
		return vehicle ? vehicle->generation : 0;
	}

	TESObjectREFR* ResolveVehicle(UInt32 vehicleID)
	{
		SeatVehicle* vehicle = OpenRecord(vehicleID);
		return vehicle ? ResolvePassengerVehicle(*vehicle) : nullptr;
	}

	bool Inspect(UInt32 vehicleID, UInt32 seat, OccupantInfo& info)
	{
		SeatVehicle* vehicle = OpenRecord(vehicleID);
		if (!vehicle || seat >= kPassengerCapacity) return false;
		const PassengerState& state = SeatsOf(*vehicle)[seat];
		if (!state.active || state.vehicleRefID != vehicleID) return false;
		info.actorID = state.refID;
		info.kind = state.kind;
		info.suspended = state.suspended;
		info.enclosed = state.enclosed;
		info.visible = state.view == kOccupantView_Clone ? SeatClone::Visible(state.clone) : SeatedBody::Shown(BodyOf(state));
		info.body = state.view == kOccupantView_Body;
		info.dead = state.corpse;
		info.seatX = state.seatLocal.x;
		info.seatY = state.seatLocal.y;
		info.seatZ = state.seatLocal.z;
		info.seatYaw = state.seatYawOffset;
		return true;
	}

	bool Arms(UInt32 vehicleID, UInt32 seat, bool wanted, UInt8& arms, bool& refused)
	{
		SeatVehicle* vehicle = OpenRecord(vehicleID);
		if (!vehicle || seat >= kPassengerCapacity) return false;
		PassengerState& state = SeatsOf(*vehicle)[seat];
		if (!state.active || state.vehicleRefID != vehicleID || state.view != kOccupantView_Body || state.corpse
			|| state.suspended) return false;
		SeatedBody::Pose& body = BodyOf(state);
		if (!body.armsManaged) return false;
		if (body.armsRetry <= 0) body.armsWanted = wanted;
		arms = body.arms;
		refused = body.armsRetry > 0;
		return true;
	}

	bool Aim(UInt32 vehicleID, UInt32 seat, const SeatAimPolicy::Angles* line, SeatAimPolicy::Reading& reading)
	{
		SeatVehicle* vehicle = OpenRecord(vehicleID);
		if (!vehicle || seat >= kPassengerCapacity) return false;
		PassengerState& state = SeatsOf(*vehicle)[seat];
		if (!state.active || state.vehicleRefID != vehicleID || state.view != kOccupantView_Body || state.corpse
			|| state.suspended) return false;
		reading = SeatedBody::Aim(BodyOf(state), line);
		return true;
	}

	void AfterAnimation()
	{
		if (SaveLoadWindowOpen()) return;
		for (auto& vehicle : s_vehicles) {
			if (!vehicle.open || vehicle.suspended) continue;
			for (PassengerState* seat = SeatsOf(vehicle); seat < SeatsOf(vehicle) + kPassengerCapacity; seat++) {
				if (!seat->active || seat->view != kOccupantView_Body || seat->corpse || seat->suspended) continue;
				SeatedBody::Pose& body = BodyOf(*seat);
				SeatedBody::ApplyAim(body, body.guard.Resolve());
			}
		}
	}

	UInt32 Crew(UInt32 vehicleID, UInt32 seat)
	{
		SeatVehicle* vehicle = seat && seat <= kPassengerCapacity ? OpenRecord(vehicleID) : nullptr;
		if (!vehicle) return 0;
		const PassengerState& state = SeatsOf(*vehicle)[seat - 1];
		if (!state.active || state.corpse || state.kind == kPlayer || state.vehicleRefID != vehicleID) return 0;
		Actor* actor = ResolveActor(state.refID);
		return actor && !actor->GetDead() ? state.refID : 0;
	}

	UInt32 CrewCount(UInt32 vehicleID)
	{
		UInt32 count = 0;
		for (UInt32 seat = 1; seat <= kPassengerCapacity; seat++) count += Crew(vehicleID, seat) != 0;
		return count;
	}

	static UInt32 SeatedIndex(UInt32 actorID)
	{
		if (!actorID) return kOccupantCapacity;
		for (UInt32 i = 0; i < kOccupantCapacity; i++)
			if ((UInt32)InterlockedCompareExchange(&s_passengerRootMotionRefIDs[i], 0, 0) == actorID) return i;
		return kOccupantCapacity;
	}

	bool IsSeatedOccupant(UInt32 actorID)
	{
		return SeatedIndex(actorID) < kOccupantCapacity;
	}

	//the kind and view are written before the id is published and changed only while it is withdrawn
	bool IsSeatedCompanion(UInt32 actorID)
	{
		UInt32 index = SeatedIndex(actorID);
		return index < kOccupantCapacity && s_passengers[index].kind == kCompanion;
	}

	bool IsSeatedBody(UInt32 actorID)
	{
		UInt32 index = SeatedIndex(actorID);
		return index < kOccupantCapacity && s_passengers[index].view == kOccupantView_Body;
	}

	UInt32 SeatedVehicle(UInt32 actorID)
	{
		UInt32 index = SeatedIndex(actorID);
		return index < kOccupantCapacity ? s_passengers[index].vehicleRefID : 0;
	}

	UInt32 OccupantVehicle(UInt32 actorID)
	{
		if (!actorID) return 0;
		for (const auto& vehicle : s_vehicles) {
			if (!vehicle.open) continue;
			const PassengerState* seats = SeatsOf(vehicle);
			for (UInt32 seat = 0; seat < kPassengerCapacity; seat++)
				if (seats[seat].active && seats[seat].refID == actorID) return seats[seat].vehicleRefID;
		}
		return 0;
	}

	UInt32 Count(UInt32 vehicleID)
	{
		SeatVehicle* vehicle = OpenRecord(vehicleID);
		if (!vehicle) return 0;
		const PassengerState* seats = SeatsOf(*vehicle);
		UInt32 count = 0;
		for (UInt32 seat = 0; seat < kPassengerCapacity; seat++)
			if (seats[seat].active && seats[seat].vehicleRefID == vehicleID) count++;
		return count;
	}

	UInt32 At(UInt32 vehicleID, UInt32 seat)
	{
		SeatVehicle* vehicle = seat && seat <= kPassengerCapacity ? OpenRecord(vehicleID) : nullptr;
		if (!vehicle) return 0;
		const PassengerState& state = SeatsOf(*vehicle)[seat - 1];
		return state.active && state.vehicleRefID == vehicleID ? state.refID : 0;
	}
}
