#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "nvse/GameUI.h"
#include "internal/havok.h"
#include "dynamics/TumbleCore.h"
#include "dynamics/TyrePatch.h"
#include "dynamics/SkidMarks.h"
#include "CoreState.h"
#include "HorseTakeover.h"
#include "HorseAppearance.h"
#include "HorseOwnership.h"
#include "HorseMount.h"
#include "HorseCareAccess.h"
#include "BicycleFall.h"
#include "AiRideEnd.h"
#include "RideApi.h"
#include "RideContinuation.h"
#include "RideNavigationAccess.h"
#include "MountedTravellers.h"
#include "RiderBrain.h"
#include "Racing.h"
#include "SpawnRetirement.h"
#include "SceneApi.h"
#include "SceneQueries.h"
#include "HavokBodyApi.h"
#include "HudApi.h"
#include "Log.h"
#include <cmath>

namespace Drivables::HorseTakeover {
	enum class Phase {
		None,
		Pending,
		Releasing,
		Mounting
	};
	constexpr float kReach = 220.0f;
	constexpr float kPushForce = 4.0f;
	constexpr float kClearance = 110.0f;

	struct State {
		Approval pair;
		Phase phase = Phase::None;
		BicycleFall::Pose pose;
		NiVector3 direction = {}, fallback = {};
		const BaseProcess* process = nullptr;
		const AnimData* animation = nullptr;
		const NiNode* skeleton = nullptr;
		bool released = false;
	};

	static State s_state;
	static Approval s_approved;
	static unsigned s_serial = 0;
	static bool s_busy = false;

	static Actor* Resolve(uint32_t id, uintptr_t identity)
	{
		TESForm* form = id ? LookupForm(id) : nullptr;
		if (!form || reinterpret_cast<uintptr_t>(form) != identity || !form->IsActor()) return nullptr;
		Actor* actor = static_cast<Actor*>(form);
		return !actor->IsDeleted() && !actor->GetDisabled() && !actor->GetDead()
				&& actor->parentCell
			? actor
			: nullptr;
	}

	Approval CaptureApproval(TESObjectREFR* horse)
	{
		Approval result;
		if (!horse || !horse->IsActor() || !horse->baseForm
			|| !HorseAppearance::IsBase(horse->baseForm->refID)) return result;
		result.horse = horse->refID;
		result.base = horse->baseForm->refID;
		result.horseIdentity = reinterpret_cast<uintptr_t>(horse);
		if (TESForm* owner = horse->GetOwner()) result.owner = owner->refID;
		result.world = SpawnedActorWorld();
		result.generation = RideContinuation::Capture().generation;
		for (unsigned i = 0; i < kMaxAiSessions; ++i) {
			const auto& bank = s_aiSessions[i];
			if (!bank.driving || bank.vehRefID != result.horse) continue;
			result.slot = i;
			result.rider = bank.aiNpc.RefID();
			result.riderIdentity = reinterpret_cast<uintptr_t>(bank.aiNpc.Resolve());
			break;
		}
		return result;
	}

	static bool Same(const Approval& a, const Approval& b)
	{
		return a.horse && a.horse == b.horse && a.base == b.base && a.owner == b.owner
			&& a.horseIdentity == b.horseIdentity && a.rider == b.rider
			&& a.riderIdentity == b.riderIdentity && a.slot == b.slot
			&& a.world == b.world && a.generation == b.generation;
	}

	bool Authorize(const Approval& approval)
	{
		s_approved = {};
		if (approval.world != SpawnedActorWorld()) return false;
		Actor* horse = Resolve(approval.horse, approval.horseIdentity);
		if (!horse || !Same(approval, CaptureApproval(horse))) return false;
		s_approved = approval;
		return true;
	}

	void Reset()
	{
		++s_serial;
		s_state = {};
		s_approved = {};
	}

	bool Reserved(uint32_t horse)
	{
		return horse && s_state.phase != Phase::None && s_state.pair.horse == horse
			&& s_state.pair.world == SpawnedActorWorld();
	}

	bool Waiting(uint32_t horse)
	{
		return Reserved(horse) && s_state.phase == Phase::Pending;
	}

	bool Releasing(uint32_t horse, uint32_t rider)
	{
		return Reserved(horse) && s_state.phase == Phase::Releasing && s_state.pair.rider == rider;
	}

	bool WasReleased(uint32_t horse, uint32_t rider)
	{
		return Releasing(horse, rider) && s_state.released;
	}

	void Released(uint32_t horse, uint32_t rider)
	{
		if (Releasing(horse, rider)) s_state.released = true;
	}

	static bool Nearby(Actor* horse)
	{
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		if (!player || player->GetDead() || player->GetHasKnockedState()
			|| s_playerSession.driving || s_playerSession.transition.phase
			|| ActorInWater(player) || ActorInWater(horse)) return false;
		auto claimant = AiRideEnd::ReadClaimant(horse->refID);
		return AiRideEnd::HandoverFires(claimant) && claimant.distance <= kReach;
	}

	bool Request(TESObjectREFR* ref, unsigned slot)
	{
		if (!ref || !ref->IsActor() || !ref->baseForm
			|| !HorseAppearance::IsBase(ref->baseForm->refID)) return false;
		if (Reserved(ref->refID)) return true;
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		TESForm* owner = ref->GetOwner();
		if (!owner || !player || ref->IsOwnedByActor(player, true)) return false;
		if (s_busy || s_state.phase != Phase::None || slot >= kMaxAiSessions) return true;
		Approval pair = CaptureApproval(ref);
		bool approved = Same(pair, s_approved)
			|| HorseOwnership::StolenFrom(pair.horse) == pair.owner;
		s_approved = {};
		const auto& bank = s_aiSessions[slot];
		if (!approved || pair.slot != slot || !pair.riderIdentity
			|| !bank.cfg.livingMount || bank.rideSource == kRide_Companion
			|| bank.rideSource == kRide_Race || !Racing::MayUse(pair.horse, player->refID)) {
			Log("horse theft: request refused %08X approved %u", pair.horse, approved);
			return true;
		}
		++s_serial;
		s_state = {};
		s_state.pair = pair;
		s_state.phase = Phase::Pending;
		Log("horse theft: queued horse %08X rider %08X", pair.horse, pair.rider);
		return true;
	}

	static bool Current(unsigned serial)
	{
		if (serial != s_serial || s_state.pair.world != SpawnedActorWorld()) return false;
		unsigned generation = s_state.pair.generation + (s_state.phase == Phase::Releasing ? 1u : 0u);
		if (RideContinuation::Capture().generation != generation) return false;
		Actor* horse = Resolve(s_state.pair.horse, s_state.pair.horseIdentity);
		Actor* rider = Resolve(s_state.pair.rider, s_state.pair.riderIdentity);
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		if (!horse || !player || player->GetDead() || player->GetHasKnockedState()) return false;
		TESForm* owner = horse->GetOwner();
		if (!owner || owner->refID != s_state.pair.owner || horse->IsOwnedByActor(player, true)) return false;
		if (s_state.phase == Phase::Pending
			&& (!Same(s_state.pair, CaptureApproval(horse)) || !Nearby(horse)
				|| s_aiSessions[s_state.pair.slot].rideSource == kRide_Companion
				|| s_aiSessions[s_state.pair.slot].rideSource == kRide_Race
				|| !Racing::MayUse(horse->refID, player->refID))) return false;
		return horse && horse->baseForm && horse->baseForm->refID == s_state.pair.base
			&& rider && rider->baseProcess == s_state.process
			&& rider->GetAnimData() == s_state.animation && s_state.animation
			&& s_state.animation->nBip01 == s_state.skeleton && rider->GetRefNiNode() == s_state.pose.root;
	}

	bool ReleasePosition(Actor* rider, NiVector3& position)
	{
		if (!rider || !Releasing(s_state.pair.horse, rider->refID) || !Current(s_serial)) return false;
		position = s_state.pose.world.translate;
		return true;
	}

	static bool ClearSide(Actor* horse, Actor* rider, const NiVector3& seat,
		const NiVector3& stand, NiVector3& direction)
	{
		direction = {stand.x - horse->position.x, stand.y - horse->position.y, 0};
		float length = std::sqrt(direction.x * direction.x + direction.y * direction.y);
		if (!std::isfinite(length) || length < 1) return false;
		direction.x /= length;
		direction.y /= length;
		NiVector3 to = {seat.x + direction.x * kClearance, seat.y + direction.y * kClearance, seat.z};
		float fraction = 0;
		bool complete = false;
		bool hit = SceneQueries::ProbeRay(RideNavigationAccess::RayContext(),
			{seat, to, VehicleFilterInfo(rider, LAYER_CAMERAPICK), true, horse->refID, rider->refID},
			{&fraction, nullptr, nullptr, nullptr, nullptr, nullptr, &complete});
		return complete && !hit;
	}

	static bool Prepare(Actor* horse, Actor* rider)
	{
		const unsigned slot = s_state.pair.slot;
		const auto& bank = s_aiSessions[slot];
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		if (!player || !bank.cfg.livingMount || bank.rideSource == kRide_Companion
			|| bank.rideSource == kRide_Race || !Racing::MayUse(horse->refID, player->refID)
			|| horse->IsOwnedByActor(player, true)) return false;
		if (!Nearby(horse) || !Same(s_state.pair, CaptureApproval(horse))
			|| !HorseMount::AiActive(slot) || HorseMount::AiMountClipActive(slot)
			|| HorseMount::AiDismountClipActive(slot) || rider->GetHasKnockedState()
			|| !rider->baseProcess || rider->baseProcess->processLevel != 0) return false;
		auto* controller = reinterpret_cast<bhkCharacterController*>(GetCharCtrl(horse));
		if (!controller || controller->chrContext.hkState != hkpCharacterState::kState_OnGround) return false;
		NiVector3 seat;
		if (!HorseMount::AiSeatWorld(slot, seat)
			|| !BicycleFall::CapturePose(rider, rider->GetRefNiNode(), s_state.pose)) return false;
		s_state.process = rider->baseProcess;
		s_state.animation = rider->GetAnimData();
		s_state.skeleton = s_state.animation ? s_state.animation->nBip01 : nullptr;
		const NiVector3& position = s_state.pose.world.translate;
		if (!s_state.skeleton || !std::isfinite(position.x) || !std::isfinite(position.y)
			|| !std::isfinite(position.z)) return false;
		const unsigned serial = s_serial;
		bool right = AiRideEnd::HandoverStepOffRight(horse, bank.cfg, bank.aiMountRight);
		if (!Current(serial)) return false;
		for (unsigned side = 0; side < 2; ++side) {
			NiVector3 stand;
			float yaw = 0;
			bool point = HorseMount::MountGroundPoint(horse, bank.cfg, right != (side != 0), stand, yaw);
			if (!Current(serial)) return false;
			if (!point) continue;
			NiVector3 direction;
			bool clear = ClearSide(horse, rider, seat, stand, direction);
			if (!Current(serial)) return false;
			if (!clear) continue;
			stand.z = AiRideEnd::StandHeight(rider, horse, stand.x, stand.y, stand.z);
			if (!Current(serial)) return false;
			s_state.direction = direction;
			s_state.fallback = stand;
			return true;
		}
		return false;
	}

	void Update()
	{
		if (s_busy || s_state.phase == Phase::None) return;
		if (s_state.pair.world != SpawnedActorWorld()) {
			Reset();
			return;
		}
		if (s_state.phase == Phase::Mounting) {
			if (GetPlayerVehicle() == s_state.pair.horse
				|| !RideTransition::Requested(s_playerSession.transition, s_state.pair.horse)) Reset();
			return;
		}
		if (s_state.phase != Phase::Pending) return;
		InterfaceManager* ui = InterfaceManager::GetSingleton();
		if (!ui || ui->currentMode != 1 || ui->pipBoyMode || MessageMenu::Get()) return;

		struct Busy {
			Busy() { s_busy = true; }

			~Busy() { s_busy = false; }
		} busy;

		unsigned serial = s_serial;
		const Approval pair = s_state.pair;
		Actor* horse = Resolve(pair.horse, pair.horseIdentity);
		Actor* rider = Resolve(pair.rider, pair.riderIdentity);
		if (!horse || !rider || !Prepare(horse, rider)) {
			if (serial == s_serial) {
				Log("horse theft: cancelled before release %08X", pair.horse);
				Reset();
			}
			return;
		}
		s_state.phase = Phase::Releasing;
		bool released = HorseTakeoverAccess::Release(pair.slot, pair.horse, pair.rider);
		if (!released || !Current(serial) || !s_state.released) {
			if (serial == s_serial) Reset();
			return;
		}
		MountedTravellers::ClaimHorse(pair.horse);
		RiderBrain::ForgetVehicle(pair.horse);
		if (!Current(serial)) {
			if (serial == s_serial) Reset();
			return;
		}
		rider = Resolve(pair.rider, pair.riderIdentity);
		//actor::attackedby is thiscall(attacker, activeeffect), retn 8
		ThisCall<void>(0x8987F0, rider, PlayerCharacter::GetSingleton(), nullptr);
		if (!Current(serial)) {
			if (serial == s_serial) Reset();
			return;
		}
		rider = Resolve(pair.rider, pair.riderIdentity);
		bool posed = BicycleFall::Restore(rider, s_state.pose);
		if (!Current(serial)) {
			if (serial == s_serial) Reset();
			return;
		}
		if (posed) {
			NiVector3 origin = rider->position;
			origin.x -= s_state.direction.x * kClearance;
			origin.y -= s_state.direction.y * kClearance;
			rider->baseProcess->PushActorAway(rider, origin.x, origin.y, origin.z,
				rider->AdjustPushForce(kPushForce));
		}
		if (!Current(serial)) {
			if (serial == s_serial) Reset();
			return;
		}
		rider = Resolve(pair.rider, pair.riderIdentity);
		bool knocked = rider->GetHasKnockedState();
		if (!knocked) {
			TeleportActor(rider, s_state.fallback);
			if (!Current(serial)) {
				if (serial == s_serial) Reset();
				return;
			}
		}
		Log("horse theft: released %08X from %08X knockdown %u", pair.rider, pair.horse, knocked);
		s_state.phase = Phase::Mounting;
		BankScope player(&s_playerSession);
		BeginHorseCommandMount(pair.horse);
		if (serial == s_serial && !RideTransition::Requested(s_playerSession.transition, pair.horse)) Reset();
	}
}
