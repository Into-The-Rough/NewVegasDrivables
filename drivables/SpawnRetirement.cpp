#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameForms.h"
#include "nvse/PluginAPI.h"
#include "SpawnRetirement.h"
#include "ReferenceLifetimeApi.h"
#include "ActorAnimationApi.h"
#include "SceneApi.h"
#include "MountProxyPair.h"
#include "VehicleCombat.h"
#include "CombatSurrogatePolicy.h"
#include "Log.h"
#include "ConversationGuard.h"
#include <map>
#include <tuple>

namespace Drivables
{
	constexpr UInt32 kTemporaryFormFlag = 0x4000;
	constexpr UInt32 kCreatedModIndex = 0xFF;
	constexpr UInt32 kSetRefPersists = 0x565480;
	//a resolvable temp form (flag 0x4000 set, still in the form table) must leave
	//through the real MarkAsTemporary before deletion, 0x483C70 skips the unlink
	//once the flag is set, so clear it first. the flag stays CLEARED afterwards:
	//~Actor (0x87DCB0) gates its whole process-unlist block on !IsTemporary, a
	//temp-flagged actor dies still listed at 0x11E0E80 and the next ref death
	//broadcast (0x55A430) walks the freed entry
	static void UnlinkResolvableTemp(TESForm* form)
	{
		if (!(form->flags & kTemporaryFormFlag)) return;
		form->flags &= ~kTemporaryFormFlag;
		form->MarkAsTemporary();
		form->flags &= ~kTemporaryFormFlag;
	}
	//a deleted refID must leave every cache that polls LookupForm on it, the
	//table can hand back a freed object before the removal queue unmaps it
	//TESObjectREFR::~ runs the ProcessManager purge at
	//0x976680 over the mobile list, an actor freed while still listed leaves a null
	//vtable entry there. the engine contract is disable first, delete once the
	//process has let go, the OneBody doom path already follows it
	struct DoomedActor
	{
		CombatSurrogatePolicy::Identity identity;
		float fuse = 0;
	};
	using DoomedActorKey = std::tuple<UInt32, uintptr_t, UInt32, UInt32>;
	static std::map<DoomedActorKey, DoomedActor> s_doomedActors;
	static UInt32 s_spawnedActorWorld = 1;
	static bool s_updatingDoomedActors = false;
	static unsigned s_preparingActors = 0;

	struct PreparingActor {
		PreparingActor() { ++s_preparingActors; }
		~PreparingActor() { --s_preparingActors; }
	};

	UInt32 SpawnedActorWorld() { return s_spawnedActorWorld; }

	static Actor* ResolveDoomedActor(const CombatSurrogatePolicy::Identity& identity)
	{
		if (identity.world != s_spawnedActorWorld) return nullptr;
		TESForm* form = LookupForm(identity.id);
		if ((uintptr_t)form != identity.pointer || !form || !form->IsActor()) return nullptr;
		Actor* actor = (Actor*)form;
		return actor->baseForm && actor->baseForm->refID == identity.base ? actor : nullptr;
	}

	//0x992920 skips the process unlink while the save/load flag is up, an actor
	//disabled or freed inside that window stays listed and the load's own path
	//search walks the freed entry, so retirement waits for the window to close
	bool SaveLoadWindowOpen()
	{
		BGSSaveLoadGame* game = BGSSaveLoadGame::GetSingleton();
		return game && game->IsLoading();
	}

	//0x565480 false clears 0x400 and drops the ref from the worldspace persistent cell list (0x54CA90)
	void ReleasePersistence(TESObjectREFR* ref)
	{
		if (ref && (ref->refID >> 24) == kCreatedModIndex && ref->IsPersistent()) ThisCall<void>(kSetRefPersists, ref, false);
	}

	void RetainForRetirement(TESObjectREFR* ref)
	{
		if (!ref || SaveLoadWindowOpen() || ref->IsDeleted() || (ref->refID >> 24) != kCreatedModIndex || ref->IsPersistent()) return;
		UInt32 id = ref->refID;
		//cell unload drops nonpersistent created refs from LookupForm into the save buffer, and updateprocesslevel destroys nonpersistent actors
		ThisCall<void>(kSetRefPersists, ref, true);
		Log("spawn retirement: retained %08X until controlled deletion", id);
	}

	static void DisableRetiringActor(const CombatSurrogatePolicy::Identity& identity)
	{
		PreparingActor preparing;
		if (SaveLoadWindowOpen()) return;
		Actor* actor = ResolveDoomedActor(identity);
		if (!actor) return;
		RetainForRetirement(actor);
		//stopdialogue closes the shared package before disable destroys the actor's process
		if (actor->baseProcess) {
			Log("spawn retirement: dialogue cleanup %08X before disable", identity.id);
			actor->StopDialogue();
		}
		actor = ResolveDoomedActor(identity);
		if (SaveLoadWindowOpen()) return;
		if (actor && (actor->isInCombat || actor->combatTarget)) actor->StopCombat(nullptr);
		actor = ResolveDoomedActor(identity);
		if (actor && !SaveLoadWindowOpen()) ((void(__thiscall*)(TESObjectREFR*))kAddr_RefrDisable)(actor);
	}

	static bool RemoveRetiringActorScripts(Actor* actor)
	{
		TESObjectCELL* cell = actor->parentCell;
		if (!cell) return true;
		constexpr UInt32 kRemovalBudget = 16;
		UInt32 before = 0, after = 0;
		cell->RefLockEnter();
		if (cell->renderData) {
			auto& list = cell->renderData->scriptedNonActors;
			before = list.CountIf(actor);
			//disable lists scripted actors here, destruction tests inventory after clearing it
			for (UInt32 i = 0; i < before && i < kRemovalBudget; ++i)
				ThisCall<void>(0x545590, cell, actor);
			after = list.CountIf(actor);
		}
		cell->RefLockLeave();
		if (before) Log("spawn retirement: scripts %08X cell %08X entries %u -> %u",
			actor->refID, cell->refID, before, after);
		return after == 0;
	}

	bool SafeDeleteSpawnedRef(TESObjectREFR* ref, float fuse)
	{
		if (!ref || (ref->refID >> 24) != kCreatedModIndex) return false;
		if (!ref->IsActor()) {
			UInt32 id = ref->refID, world = s_spawnedActorWorld;
			TESForm* base = ref->baseForm;
			bool disabled = ref->GetDisabled();
			auto current = [&]() {
				return world == s_spawnedActorWorld && LookupForm(id) == ref && ref->baseForm == base
					&& !ref->IsDeleted() && (!disabled || ref->GetDisabled());
			};
			if (!current()) return false;
			ForgetVehicleRef(id);
			if (!current()) return false;
			ReleasePersistence(ref);
			if (!current()) return false;
			DeleteTemporaryReference(ref);
			return true;
		}
		CombatSurrogatePolicy::Identity identity = {
			ref->refID, (uintptr_t)ref, ref->baseForm ? ref->baseForm->refID : 0, s_spawnedActorWorld };
		if (!identity.base || !ResolveDoomedActor(identity)) return false;
		PreparingActor preparing;
		MountProxyPair::Unbind(identity.id);
		DoomedActorKey key(identity.id, identity.pointer, identity.base, identity.world);
		auto found = s_doomedActors.find(key);
		if (found != s_doomedActors.end()
			&& CombatSurrogatePolicy::Compare(found->second.identity, identity, true)
				== CombatSurrogatePolicy::Resolution::Exact) return true;
		//reserve before stopcombat/disable can reenter cleanup; repeated requests do not extend the fuse
		s_doomedActors[key] = { identity, fuse };
		Log("spawn retirement: queued %08X ptr %p base %08X world %u fuse %.1f",
			identity.id, (void*)identity.pointer, identity.base, identity.world, fuse);
		if (Actor* doomed = ResolveDoomedActor(identity)) {
			bhkCharacterController* cc = (bhkCharacterController*)GetCharCtrl(doomed);
			Log("spawn retirement: %08X process %p anim %p node %p controller %p phantom %p",
				identity.id, doomed->baseProcess,
				doomed->baseProcess ? doomed->baseProcess->GetAnimData() : nullptr,
				doomed->GetRefNiNode(), cc, cc && cc->chrPhantom ? cc->chrPhantom->refObject : nullptr);
		}
		ForgetVehicleRef(identity.id);
		RetainForRetirement(ResolveDoomedActor(identity));
		if (SaveLoadWindowOpen()) {
			Log("spawn retirement: %08X held, save/load window open", identity.id);
			return true;
		}
		DisableRetiringActor(identity);
		return true;
	}

	void SpawnRetirement::Update(float dt)
	{
		if (s_preparingActors || s_updatingDoomedActors || SaveLoadWindowOpen()) return;
		s_updatingDoomedActors = true;
		DoomedActor due[CombatSurrogatePolicy::kCapacity];
		UInt32 count = 0;
		for (auto& row : s_doomedActors) {
			row.second.fuse -= dt;
			if (row.second.fuse <= 0 && count < CombatSurrogatePolicy::kCapacity) {
				due[count++] = row.second;
				row.second.fuse = CombatSurrogatePolicy::kRetryDelay;
			}
		}
		for (UInt32 i = 0; i < count; i++) {
			if (SaveLoadWindowOpen()) break;
			const auto identity = due[i].identity;
			Actor* actor = ResolveDoomedActor(identity);
			if (!actor) continue;
			if (actor && (!actor->GetDisabled() || actor->baseProcess)) {
				DisableRetiringActor(identity);
				actor = ResolveDoomedActor(identity);
				if (!actor || !actor->GetDisabled() || actor->baseProcess) continue;
			}
			if (SaveLoadWindowOpen()) break;
			ReleasePersistence(actor);
			actor = ResolveDoomedActor(identity);
			if (SaveLoadWindowOpen()) break;
			if (!actor || !actor->GetDisabled() || actor->baseProcess) continue;
			if (!RemoveRetiringActorScripts(actor)) continue;
			DoomedActorKey key(identity.id, identity.pointer, identity.base, identity.world);
			auto found = s_doomedActors.find(key);
			if (found == s_doomedActors.end()
				|| CombatSurrogatePolicy::Compare(found->second.identity, identity, true)
					!= CombatSurrogatePolicy::Resolution::Exact) continue;
			if (InConversationWith(actor)) {
				found->second.fuse = CombatSurrogatePolicy::kRetryDelay;
				Log("spawn retirement: %08X held, another actor is talking to it", identity.id);
				continue;
			}
			s_doomedActors.erase(found);
			if (actor) {
				CombatSurrogateDeletionSubmitted(identity);
				UnlinkResolvableTemp(actor);
				DeleteTemporaryReference(actor);
				Log("spawn retirement: submitted %08X ptr %p base %08X world %u",
					identity.id, (void*)identity.pointer, identity.base, identity.world);
			}
		}
		s_updatingDoomedActors = false;
	}

	void SaveDoomedSurrogates(NVSESerializationInterface* ser, UInt32 base)
	{
		if (!base) return;
		UInt32 count = 0;
		for (const auto& row : s_doomedActors)
			if (row.second.identity.base == base) count++;
		if (!count || !ser->OpenRecord('DRCT', 1)) return;
		ser->WriteRecord32(count);
		for (const auto& row : s_doomedActors) {
			if (row.second.identity.base != base) continue;
			ser->WriteRecord32(row.second.identity.id);
			ser->WriteRecord32(base);
		}
	}

	void SpawnRetirement::Reset(bool loadingSave)
	{
		if (loadingSave) for (auto& doomed : s_doomedActors)
			if (Actor* actor = ResolveDoomedActor(doomed.second.identity)) UnlinkResolvableTemp(actor);
		s_doomedActors.clear();
		if (!++s_spawnedActorWorld) ++s_spawnedActorWorld;
	}
}
