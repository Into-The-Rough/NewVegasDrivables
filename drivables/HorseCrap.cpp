#ifndef HORSE_CRAP_TEST
#include "nvse/GameAPI.h"
#include "nvse/PluginAPI.h"
#include "nvse/GameData.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "drivables/Config.h"
#include "dynamics/TumbleCore.h"
#include "dynamics/TyrePatch.h"
#include "dynamics/SkidMarks.h"
#include "audio/FnvImpactBackend.h"
#include "drivables/CoreState.h"
#include "drivables/BonnetDebris.h"
#include "drivables/HorseCrap.h"
#include "drivables/HorseAppearance.h"
#include "drivables/HorseMount.h"
#include "drivables/HorseDroppings.h"
#include "drivables/HorseVoice.h"
#include "drivables/ConfigMenu.h"
#include "drivables/EngineUI.h"
#include "drivables/Log.h"
#endif
#include <cmath>

namespace Drivables::HorseCrap
{
	constexpr unsigned kActions = 8, kPiles = 24;
	constexpr UInt32 kManureBase = 0x000C17;
	constexpr float kDropTime = 1.8f, kLifetime = 300.0f;
	struct Action {
		UInt32 horse = 0;
		float elapsed = 0;
		bool started = false, seen = false, attempted = false, dropped = false;
	};
	struct Pile { UInt32 refID = 0; float age = 0; bool shown = false; };
	static Action s_craps[kActions];
	static Pile s_piles[kPiles];
	static UInt32 s_base = 0, s_generation = 0, s_cell = 0;
	static bool s_busy = false, s_saveReady = false;

	static Actor* Horse(UInt32 id)
	{
		TESForm* form = id ? LookupForm(id) : nullptr;
		if (!form || !form->IsActor()) return nullptr;
		auto horse = (Actor*)form;
		return !horse->IsDeleted() && !horse->GetDisabled() && horse->baseForm
			&& HorseAppearance::IsBase(horse->baseForm->refID) ? horse : nullptr;
	}

	static TESObjectREFR* Manure(UInt32 id)
	{
		TESForm* form = id ? LookupForm(id) : nullptr;
		if (!form || form->typeID != kFormType_TESObjectREFR) return nullptr;
		auto ref = (TESObjectREFR*)form;
		return !ref->IsDeleted() && ref->baseForm && ref->baseForm->refID == s_base ? ref : nullptr;
	}

	bool Busy(unsigned id)
	{
		if (id) for (const auto& action : s_craps) if (action.horse == id) return true;
		return false;
	}

	void Init()
	{
		auto data = DataHandler::GetSingleton();
		//the sdk mod-name lookup requires JIP's string hash implementation, which is not linked here
		if (data) for (UInt32 i = 0; i < data->modList.loadedModCount; ++i) {
			ModInfo* mod = data->modList.loadedMods[i];
			if (mod && !_stricmp(mod->name, "New Vegas Drivables.esm")) {
				s_base = (UInt32(mod->modIndex) << 24) | kManureBase;
				break;
			}
		}
		TESForm* base = s_base ? LookupForm(s_base) : nullptr;
		if (!base || base->typeID != kFormType_BGSMovableStatic) s_base = 0;
		Log("horse crap: manure base %08X; save cleanup %s", s_base, s_saveReady ? "ready" : "unavailable");
	}

	void SetSaveCleanupReady(bool ready)
	{
		s_saveReady = ready;
		if (!ready) Reset();
	}

	bool Request(TESObjectREFR* ref)
	{
		if (s_busy || !s_saveReady || !s_base || !ref || !ref->IsActor() || Busy(ref->refID)) return false;
		Actor* horse = Horse(ref->refID);
		if (!horse || !HorseMount::CanCrap(horse)) return false;
		for (auto& action : s_craps) if (!action.horse) {
			action = {};
			action.horse = horse->refID;
			HorseDroppings::Observe(horse->refID);
			Log("horse crap: %08X queued", horse->refID);
			return true;
		}
		return false;
	}

	static void ClearPiles()
	{
		unsigned count = 0;
		//clear the slot before engine teardown can reenter
		for (auto& pile : s_piles) {
			UInt32 id = pile.refID;
			pile = {};
			if (auto ref = Manure(id)) {
				DeleteTemporaryReference(ref);
				++count;
			}
		}
		if (count) Log("horse crap: discarded %u piles", count);
	}

	static bool Drop(UInt32 horseID, UInt32 generation)
	{
		unsigned slot = kPiles;
		for (unsigned i = 0; i < kPiles; ++i) if (!s_piles[i].refID) { slot = i; break; }
		if (slot == kPiles) {
			slot = 0;
			for (unsigned i = 1; i < kPiles; ++i) if (s_piles[i].age > s_piles[slot].age) slot = i;
			UInt32 id = s_piles[slot].refID;
			s_piles[slot] = {};
			if (auto old = Manure(id)) DeleteTemporaryReference(old);
		}
		if (generation != s_generation) return false;
		Actor* horse = Horse(horseID);
		TESForm* base = LookupForm(s_base);
		if (!horse || !horse->parentCell || !base || base->typeID != kFormType_BGSMovableStatic) return false;
		NiNode* root = horse->GetRefNiNode();
		//GetBlock's SDK implementation also depends on JIP string hashing; this native lookup accepts a C string
		auto tail = root ? CdeclCall<NiAVObject*>(kAddr_GetObjectByName, root, "Bip01 Tail01") : nullptr;
		if (!tail) return false;
		NiVector3 pos = tail->WorldTranslate();
		float yaw = horse->rotation.z;
		float scale = root->m_transformWorld.scale;
		if (!std::isfinite(scale) || scale <= 0 || scale > 10) return false;
		//clear the rump and rear legs, then let ordinary clutter physics settle the pile
		pos.x -= std::sin(yaw) * 24.0f * scale;
		pos.y -= std::cos(yaw) * 24.0f * scale;
		pos.z -= 18.0f * scale;
		if (!std::isfinite(pos.x) || !std::isfinite(pos.y) || !std::isfinite(pos.z)) return false;
		NiVector3 rot{0, 0, yaw};
		TESObjectCELL* cell = horse->parentCell;
		//the sdk omits PlaceObject; this native primitive assigns position/cell before loading 3d
		auto ref = ThisCall<TESObjectREFR*>(0x4698A0, DataHandler::GetSingleton(), base,
			&pos, &rot, cell, cell->worldSpace, (TESObjectREFR*)nullptr, 0, (ExtraDataList*)nullptr);
		if (generation != s_generation) return false;
		if (!ref || ref->IsDeleted() || !ref->baseForm || ref->baseForm->refID != s_base) return false;
		s_piles[slot] = {ref->refID, 0};
		HorseVoice::Foley(horseID, "Data\\Sound\\fx\\drivables\\hap_horse\\reactions\\release.wav", .6f);
		if (generation != s_generation) return false;
		Log("horse crap: %08X dropped %08X at %.1f %.1f %.1f", horseID, s_piles[slot].refID, pos.x, pos.y, pos.z);
		return true;
	}

	void Update()
	{
		if (s_busy || !s_base) return;
		auto player = PlayerCharacter::GetSingleton();
		UInt32 cell = player && player->parentCell ? player->parentCell->refID : 0;
		if (s_cell && cell != s_cell) Reset();
		s_cell = cell;
		if (!cell) return;
		auto ui = InterfaceManager::GetSingleton();
		if (!ui || ui->currentMode != 1 || ui->pipBoyMode || ConfigMenu::IsOpen() || ConsoleIsOpen()) return;
		float dt = TimeGlobal::Get()->secondsPassed;
		if (!std::isfinite(dt) || dt <= 0) return;
		if (dt > 0.1f) dt = 0.1f;
		s_busy = true;
		struct Guard { ~Guard() { s_busy = false; } } guard;
		UInt32 generation = s_generation;
		for (auto& action : s_craps) {
			if (!action.horse) continue;
			Actor* horse = Horse(action.horse);
			bool cancel = !horse || !HorseMount::CanCrap(horse);
			action.elapsed += dt;
			if (!cancel && !action.started) {
				action.started = true;
				cancel = !HorseMount::BeginCrapIdle(horse);
				if (generation != s_generation) return;
				horse = Horse(action.horse);
				if (!horse) cancel = true;
			}
			float progress = cancel ? -1 : HorseMount::CrapProgress(horse);
			if (progress >= 0) {
				action.seen = true;
				if (!action.attempted && progress >= kDropTime) {
					action.attempted = true;
					bool dropped = Drop(action.horse, generation);
					if (generation != s_generation) return;
					action.dropped = dropped;
					horse = Horse(action.horse);
				}
			}
			if (cancel || (action.seen && progress < 0) || progress >= 3.98f
				|| action.elapsed > (action.seen ? 6.0f : 1.5f)) {
				UInt32 id = action.horse;
				bool completed = action.dropped;
				action = {};
				if (horse) HorseMount::StopCrapIdle(horse);
				if (generation != s_generation) return;
				if (completed) HorseDroppings::Completed(id);
				Log("horse crap: %08X %s", id, cancel ? "interrupted" : "finished");
			}
		}
		for (auto& pile : s_piles) {
			if (!pile.refID) continue;
			pile.age += dt;
			auto ref = Manure(pile.refID);
			if (!ref || pile.age >= kLifetime || (!ref->GetRefNiNode() && pile.age > 3.0f)) {
				pile = {};
				if (ref) DeleteTemporaryReference(ref);
				if (generation != s_generation) return;
			}
			else if (!pile.shown) {
				auto root = ref->GetRefNiNode();
				if (root && root->m_parent) {
					//spawn fading can hide the whole fall; reveal once cell attachment is done.
					pile.shown = true;
					BonnetDebris::ShowImmediately(root);
					if (generation != s_generation) return;
				}
			}
		}
	}

	void LoadRecord(NVSESerializationInterface* ser, unsigned version, unsigned length)
	{
		//old builds saved piles; consume their ids only to discard them on the first update
		constexpr unsigned rowSize = sizeof(UInt32) + sizeof(float);
		if (!ser || version != 1 || length % rowSize || length > kPiles * rowSize) return;
		for (unsigned i = 0; i < length / rowSize; ++i) {
			UInt32 saved = ser->ReadRecord32(), id = 0;
			ser->ReadRecord32();
			if (!ser->ResolveRefID(saved, &id) || !id) continue;
			bool duplicate = false;
			for (const auto& pile : s_piles) if (pile.refID == id) duplicate = true;
			if (duplicate) continue;
			for (auto& pile : s_piles) if (!pile.refID) {
				pile = {id, kLifetime};
				break;
			}
		}
	}

	void Reset()
	{
		++s_generation;
		s_cell = 0;
		bool busy = s_busy;
		s_busy = true;
		for (auto& action : s_craps) {
			UInt32 id = action.horse;
			action = {};
			if (auto horse = Horse(id)) HorseMount::StopCrapIdle(horse);
		}
		ClearPiles();
		s_busy = busy;
	}
}
