#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "NativeTravellerFollow.h"
#include "SessionLimits.h"
#include "RideContinuation.h"
#include "MountAnimation.h"
#include "HorseCareAccess.h"
#include "SceneApi.h"
#include "SpawnRetirement.h"
#include "Log.h"
#include <atomic>
#include <cmath>

namespace Drivables::NativeTravellerFollow
{
	constexpr unsigned kFollowDistance = 300;
	static_assert(std::atomic<unsigned>::is_always_lock_free);
	struct State
	{
		unsigned generation = 0, world = 0, horseID = 0, horseBase = 0, leaderID = 0;
		Actor* horse = nullptr;
		PackageInfo package = {};
		float heading = 0;
		bool held = true, busy = false;
	};
	static State s_slots[kMaxAiSessions];
	static std::atomic<unsigned> s_active[kMaxAiSessions], s_moving[kMaxAiSessions];

	bool Active(unsigned refID)
	{
		if (refID) for (auto& id : s_active)
			if (id.load(std::memory_order_relaxed) == refID) return true;
		return false;
	}

	bool Moving(unsigned refID)
	{
		if (refID) for (auto& id : s_moving)
			if (id.load(std::memory_order_relaxed) == refID) return true;
		return false;
	}

	static Actor* Resolve(const State& state)
	{
		if (!state.horseID || state.world != SpawnedActorWorld()) return nullptr;
		TESForm* form = LookupForm(state.horseID);
		if (form != state.horse || !form || !form->IsActor()) return nullptr;
		Actor* horse = static_cast<Actor*>(form);
		return horse->baseForm && horse->baseForm->refID == state.horseBase ? horse : nullptr;
	}

	static void Retain(PackageInfo& lease, TESPackage* package)
	{
		//packageinfo::set owns a native reference and creates its per-actor data; thiscall, ret 8
		ThisCall(0x8C6080, &lease, package, nullptr);
	}

	static void Release(PackageInfo& lease)
	{
		//packageinfo::clear releases the reference and queues deletion when the last owner leaves
		ThisCall(0x8C5EF0, &lease);
	}

	static void Detach(const State& state, TESPackage* package)
	{
		Actor* horse = Resolve(state);
		if (!horse || !horse->baseProcess || !package
			|| horse->baseProcess->GetStablePackage() != package) return;
		horse->baseProcess->StopStablePackage();
		StopLivingMountMovement(horse);
	}

	void BeforeSave(unsigned slot)
	{
		if (slot >= kMaxAiSessions) return;
		State& state = s_slots[slot];
		++state.generation;
		state.busy = false;
		s_moving[slot].store(0, std::memory_order_relaxed);
		PackageInfo lease = state.package;
		state.package = {};
		state.leaderID = 0;
		Detach(state, lease.package);
		Release(lease);
	}

	void End(unsigned slot)
	{
		if (slot >= kMaxAiSessions) return;
		State old = s_slots[slot];
		s_moving[slot].store(0, std::memory_order_relaxed);
		s_active[slot].store(0, std::memory_order_relaxed);
		s_slots[slot] = {};
		s_slots[slot].generation = old.generation + 1;
		Detach(old, old.package.package);
		Release(old.package);
	}

	void Reset()
	{
		for (unsigned slot = 0; slot < kMaxAiSessions; ++slot) End(slot);
	}

	void Begin(unsigned slot, Actor* horse)
	{
		if (slot >= kMaxAiSessions || !horse) return;
		End(slot);
		State& state = s_slots[slot];
		state.world = SpawnedActorWorld();
		state.horseID = horse->refID;
		state.horseBase = horse->baseForm ? horse->baseForm->refID : 0;
		state.horse = horse;
		state.heading = horse->rotation.z;
		s_active[slot].store(state.horseID, std::memory_order_relaxed);
	}

	static TESPackage* CreateFollow(Actor* leader)
	{
		//native createfollownoescort (0x8f7070) uses this cdecl factory and target setters
		TESPackage* package = CdeclCall<TESPackage*>(0x670B90, TESPackage::kPackageType_Follow);
		if (!package) return nullptr;
		ThisCall(0x6800B0, package->target, TESPackage::kTargetType_Refr);
		ThisCall(0x680110, package->target, leader);
		ThisCall(0x403550, package->target, kFollowDistance);
		package->packageFlags |= kPackageFlag_MustComplete | kPackageFlag_NoIdleAnims;
		//created-package ownership: packageinfo may destroy it only after the last reference is released
		ThisCall(0x674D70, package, true);
		return package;
	}

	static bool Ready(Actor* actor)
	{
		return actor && !actor->IsDeleted() && !actor->GetDisabled() && !actor->GetDead()
			&& actor->parentCell && actor->GetRefNiNode() && actor->baseProcess
			&& actor->baseProcess->processLevel == 0;
	}

	const char* Update(unsigned slot, Actor* horse, unsigned leaderID, bool hold, float dt, Frame& frame)
	{
		if (slot >= kMaxAiSessions) return "native follow slot missing";
		State& state = s_slots[slot];
		if (Resolve(state) != horse || !Ready(horse)) return "native follow horse unavailable";
		if (state.busy) return nullptr;
		TESForm* form = leaderID ? LookupForm(leaderID) : nullptr;
		Actor* leader = form && form->IsActor() ? static_cast<Actor*>(form) : nullptr;
		if (!Ready(leader) || leader == horse || horse->parentCell->IsInterior()
			|| leader->parentCell->IsInterior()
			|| horse->parentCell->worldSpace != leader->parentCell->worldSpace)
			return "native follow leader unavailable";
		if (horse->lifeState != Actor::kLifeState_Alive
			&& (!state.held || horse->lifeState != Actor::kLifeState_Restrained))
			return "native follow horse interrupted";
		const unsigned generation = state.generation;
		auto continuation = RideContinuation::Capture(horse);
		auto leaderContinuation = RideContinuation::Capture(leader);
		auto current = [&]() {
			return state.generation == generation && RideContinuation::Current(continuation)
				&& RideContinuation::Current(leaderContinuation);
		};
		struct Busy
		{
			State& state; unsigned generation;
			~Busy() { if (state.generation == generation) state.busy = false; }
		} busy { state, generation };
		state.busy = true;
		if (hold) s_moving[slot].store(0, std::memory_order_relaxed);
		if (hold != state.held || (hold && horse->lifeState == Actor::kLifeState_Alive)) {
			state.held = hold;
			//setlifestate alone; stopping combat here would replace the follow package
			ThisCall(kAddr_SetLifeState, horse, hold ? Actor::kLifeState_Restrained : Actor::kLifeState_Alive);
			if (!current()) return nullptr;
			if (hold) StopLivingMountMovement(horse);
			ClearLivingMountMoveMode(horse);
		}
		if (!hold && !state.package.package) {
			TESPackage* package = CreateFollow(leader);
			if (!package) return "native follow allocation failed";
			PackageInfo pin = {};
			Retain(pin, package);
			const State identity = state;
			//stable package supplies the target read by the engine's follower speed calculation
			horse->PutCreatedPackage(package, false, true);
			if (!current()) {
				Detach(identity, package);
				Release(pin);
				return nullptr;
			}
			if (horse->baseProcess->GetStablePackage() != package) {
				Release(pin);
				return "native follow package refused";
			}
			state.package = pin;
			state.leaderID = leaderID;
			Log("travellers: native follow horse %08X leader %08X package %08X", horse->refID, leaderID, package->refID);
		}
		if (state.package.package && (state.leaderID != leaderID
			|| horse->baseProcess->GetStablePackage() != state.package.package))
			return "native follow package changed";
		if (!hold) s_moving[slot].store(state.horseID, std::memory_order_relaxed);
		float turn = std::remainder(horse->rotation.z - state.heading, 6.28318530718f);
		frame.yawRate = dt > 0 && std::isfinite(turn) ? turn / dt : 0;
		state.heading = horse->rotation.z;
		AnimData* animation = horse->GetAnimData();
		BSAnimGroupSequence* sequence = animation
			? animation->animSequence[AnimData::kSequence_Movement] : nullptr;
		if (sequence && sequence->state != NiControllerSequence::kState_Inactive) {
			frame.group = static_cast<UInt8>(animation->animGroupIDs[AnimData::kSequence_Movement]);
			if (std::isfinite(sequence->frequency) && sequence->frequency > 0)
				frame.frequency = sequence->frequency;
		}
		return nullptr;
	}
}
