#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameData.h"
#include "nvse/GameProcess.h"
#include "CrowdActors.h"
#include "ActorPlacementApi.h"
#include "SceneApi.h"
#include "SpawnRetirement.h"
#include "Log.h"
#include <cmath>
#include <unordered_map>

namespace Drivables::CrowdActors
{
	constexpr unsigned kVariants = 4;
	//New Vegas Drivables.esm DrvCrowdSpectator0..3
	static const UInt32 kNpcLow[kVariants] = { 0xC62, 0xC63, 0xC64, 0xC65 };
	//FalloutNV.esm LooseCheeringBothArmsUp, LooseCheeringClapping, LooseCheeringOneArmUp, LooseBDayClapCheerA
	static const UInt32 kIdle[kVariants] = { 0x00033CDC, 0x00033CDD, 0x00033CDB, 0x00059441 };
	constexpr float kReplayRetry = 0.5f, kSweepSeconds = 4.0f;
	//an untracked stand-in is only retired out of sight
	constexpr float kSweepMinDistance = 3000.0f;

	static TESForm* s_npc[kVariants] = {};
	static TESIdleForm* s_idle[kVariants] = {};
	static bool s_resolved = false, s_missing = false;
	static std::unordered_map<UInt32, float> s_replay;
	static float s_sweep = 0;

	static UInt8 ModIndex()
	{
		DataHandler* data = DataHandler::GetSingleton();
		if (data) for (UInt32 i = 0; i < data->modList.loadedModCount; ++i) {
			ModInfo* mod = data->modList.loadedMods[i];
			if (mod && !_stricmp(mod->name, "New Vegas Drivables.esm")) return mod->modIndex;
		}
		return 0xFF;
	}

	bool Ready()
	{
		if (s_resolved) return !s_missing;
		s_resolved = true;
		UInt8 index = ModIndex();
		for (unsigned v = 0; v < kVariants; v++) {
			TESForm* npc = index != 0xFF && kNpcLow[v] ? LookupForm(((UInt32)index << 24) | kNpcLow[v]) : nullptr;
			TESForm* idle = LookupForm(kIdle[v]);
			s_npc[v] = npc && npc->typeID == kFormType_TESNPC ? npc : nullptr;
			s_idle[v] = idle && idle->typeID == kFormType_TESIdleForm ? (TESIdleForm*)idle : nullptr;
			if (!s_npc[v] || !s_idle[v]) s_missing = true;
		}
		Log("crowd actors: stand-in records %s", s_missing ? "missing, spectators stay impostors" : "resolved");
		return !s_missing;
	}

	static Actor* Resolve(UInt32 refID)
	{
		TESForm* form = refID ? LookupForm(refID) : nullptr;
		if (!form || !form->IsActor()) return nullptr;
		Actor* actor = (Actor*)form;
		return actor->IsDeleted() ? nullptr : actor;
	}

	static bool IsStandIn(TESObjectREFR* ref)
	{
		if (!ref || !ref->baseForm) return false;
		for (TESForm* npc : s_npc)
			if (npc && ref->baseForm == npc) return true;
		return false;
	}

	UInt32 Spawn(unsigned variant, const NiVector3& position, float heading)
	{
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (!pc || variant >= kVariants || !Ready()) return 0;
		TESObjectREFR* ref = ((TESObjectREFR*(__cdecl*)(TESObjectREFR*, TESForm*, UInt32, UInt32, UInt32, float))
			kAddr_PlaceAtMe)(pc, s_npc[variant], 1, 0, 0, 0);
		if (!ref || !ref->IsActor()) return 0;
		ref->rotation.z = heading;
		TeleportActor((Actor*)ref, position);
		s_replay[ref->refID] = 0;
		return ref->refID;
	}

	bool Standing(UInt32 refID)
	{
		Actor* actor = Resolve(refID);
		return actor && !actor->GetDead() && actor->baseProcess && !actor->IsInCombat(false);
	}

	bool Dead(UInt32 refID)
	{
		Actor* actor = Resolve(refID);
		return !actor || actor->GetDead();
	}

	void Retire(UInt32 refID)
	{
		s_replay.erase(refID);
		if (Actor* actor = Resolve(refID)) SafeDeleteSpawnedRef(actor);
	}

	static void Cheer(Actor* actor, unsigned variant, float& retry, float dt)
	{
		retry -= dt;
		if (retry > 0 || actor->GetDead() || actor->IsInCombat(false) || !actor->baseProcess) return;
		AnimData* animData = actor->baseProcess->GetAnimData();
		//PlayIdle on an actor whose skeleton has not streamed in yet is an engine crash
		if (!animData || !animData->nSceneRoot) return;
		retry = kReplayRetry;
		if (animData->idleAnim && animData->idleAnim->idleForm == s_idle[variant]) return;
		animData->PlayIdle(s_idle[variant]);
	}

	static void Sweep(const UInt32* live, unsigned count)
	{
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		TES* tes = TES::GetSingleton();
		GridCellArray* grid = tes ? tes->gridCellArray : nullptr;
		if (!pc || !grid || !grid->gridCells) return;
		UInt32 orphans[32];
		unsigned found = 0;
		UInt32 cells = grid->gridSize * grid->gridSize;
		for (UInt32 index = 0; index < cells && found < 32; index++) {
			TESObjectCELL* cell = grid->gridCells[index];
			if (!cell) continue;
			//xnvse's wrapper needs the LightCS sdk object this plugin does not link
			((void(__thiscall*)(TESObjectCELL*))0x541AC0)(cell);
			for (auto it = cell->objectList.Begin(); (bool)it && found < 32; ++it) {
				TESObjectREFR* ref = it.Get();
				if (!IsStandIn(ref) || ref->IsDeleted()) continue;
				bool tracked = false;
				for (unsigned i = 0; i < count && !tracked; i++) tracked = live[i] == ref->refID;
				float dx = ref->position.x - pc->position.x, dy = ref->position.y - pc->position.y;
				if (!tracked && dx * dx + dy * dy > kSweepMinDistance * kSweepMinDistance) orphans[found++] = ref->refID;
			}
			((void(__thiscall*)(TESObjectCELL*))0x541AE0)(cell);
		}
		for (unsigned i = 0; i < found; i++) {
			Log("crowd actors: retiring untracked stand-in %08X", orphans[i]);
			Retire(orphans[i]);
		}
	}

	void Update(float dt, const UInt32* live, const unsigned* variants, unsigned count)
	{
		if (!Ready()) return;
		for (unsigned i = 0; i < count; i++) {
			Actor* actor = Resolve(live[i]);
			if (actor && variants[i] < kVariants) Cheer(actor, variants[i], s_replay[live[i]], dt);
		}
		s_sweep -= dt;
		if (s_sweep > 0) return;
		s_sweep = kSweepSeconds;
		Sweep(live, count);
	}

	void Clear()
	{
		s_replay.clear();
		s_sweep = 0;
	}
}
