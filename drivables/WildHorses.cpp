#include "nvse/GameAPI.h"
#include "nvse/GameData.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameUI.h"
#include "nvse/PluginAPI.h"
#include "WildHorses.h"
#include "WildHorsePolicy.h"
#include "WildHorseSave.h"
#include "WildHorseSites.h"
#include "HorseOwnership.h"
#include "HorseOwnershipPolicy.h"
#include "HorseCareAccess.h"
#include "HorsePetting.h"
#include "HorseAppearance.h"
#include "SceneApi.h"
#include "SpawnRetirement.h"
#include "RideApi.h"
#include "Log.h"
#include <cstdio>
#include <cstring>

namespace Drivables { void CornerMessage(const char* message); }

namespace Drivables::WildHorses
{
	using namespace WildHorsePolicy;
	static_assert(std::size(kCoats) == kCoatCount && std::size(kSites) == kCount && std::size(kAnchors) == kHerds);
	constexpr unsigned kRecordVersion = WildHorseSave::kVersion;
	constexpr unsigned kSetPersistent = 0x565480;
	constexpr unsigned kMessageButton = 0x118C684;
	static State s_state, s_before;
	static HorseOwnershipPolicy::LoadState s_load;
	static unsigned s_prefix, s_epoch, s_prompt;
	static unsigned char s_button = 0xFF;
	static bool s_bound, s_loading, s_invalid, s_beforeInvalid, s_busy, s_placements;
	static bool s_promptEligible, s_renamePrevious;
	static float s_poll;
	static char s_message[512];

	static unsigned Find(unsigned ref)
	{
		if (ref) for (unsigned i = 0; i < kCount; ++i)
			if (s_state.horses[i].ref == ref) return i;
		return kCount;
	}
	static Actor* Resolve(unsigned id, unsigned coat)
	{
		auto* form = id ? LookupForm(id) : nullptr;
		if (!form || !form->IsActor() || coat >= std::size(kCoats)) return nullptr;
		auto* horse = (Actor*)form;
		return !horse->IsDeleted() && horse->baseForm
			&& horse->baseForm->refID == (s_prefix | kCoats[coat]) ? horse : nullptr;
	}
	static float Days()
	{
		//0x867de0 reads game time +0x10; the global's float retains partial days
		auto* global = GameTimeGlobals::Get()->daysPassed;
		return global ? global->data : -1;
	}
	static void Enabled(Actor* horse, bool enabled)
	{
		if (!horse || horse->GetDisabled() != enabled) return;
		//native enable/disable queues; the sdk does not expose the paired enable operation
		CdeclCall<void>(0x5AA5D0, horse);
		if (enabled) CdeclCall<void>(0x5AA580, horse);
		else CdeclCall<void>(0x5AA500, horse, false);
	}
	void Bind(unsigned char modIndex)
	{
		s_bound = modIndex != 0xFF;
		s_prefix = unsigned(modIndex) << 24;
		s_poll = 0;
	}
	bool Untamed(unsigned ref)
	{
		unsigned index = Find(ref);
		if (index < kCount) return s_state.horses[index].phase != Tamed;
		return s_bound && ref == (s_prefix | kPreviousRef);
	}
	bool Traits(unsigned ref, HorseExperiencePolicy::State& result)
	{
		unsigned index = Find(ref);
		if (index == kCount) return false;
		result = WildHorsePolicy::Traits(s_state.horses[index].profile);
		return true;
	}
	const char* Name(unsigned ref)
	{
		unsigned index = Find(ref);
		return index < kCount ? WildHorsePolicy::Name(s_state.horses[index], s_state.horses[index].phase == Tamed) : nullptr;
	}
	bool CanTame(unsigned ref)
	{
		unsigned index = Find(ref);
		auto* player = PlayerCharacter::GetSingleton();
		return !s_loading && !s_invalid && s_placements && index < kCount && player
			&& WildHorsePolicy::CanTame(s_state.horses[index], player->avOwner.GetActorValue(kAVCode_Survival));
	}
	static int __cdecl MessageCallback()
	{
		unsigned epoch = s_epoch, ref = s_prompt;
		int result = CdeclCall<int>(0x5B4A70);
		if (epoch == s_epoch && ref && ref == s_prompt) s_button = (unsigned char)result;
		return result;
	}
	bool Activate(Actor* horse)
	{
		if (!horse || !Untamed(horse->refID)) return false;
		if (s_loading || s_invalid || !s_placements || s_busy || s_prompt || MessageMenu::Get()) return true;
		unsigned index = Find(horse->refID);
		if (index == kCount || s_state.horses[index].phase != Wild || horse->GetDead()) return true;
		if (const char* reason = HorsePettingReason(horse)) { CornerMessage(reason); return true; }
		const auto& profile = kProfiles[s_state.horses[index].profile];
		auto* player = PlayerCharacter::GetSingleton();
		float skill = player ? player->avOwner.GetActorValue(kAVCode_Survival) : 0;
		bool eligible = CanTame(horse->refID);
		char requirement[64];
		if (profile.survival) snprintf(requirement, sizeof(requirement), "Survival %u required (yours: %.0f)", profile.survival, skill);
		else strcpy_s(requirement, "No Survival requirement");
		const char* name = Name(horse->refID);
		snprintf(s_message, sizeof(s_message), "%s\n%s\n\nSpeed %u/5   Endurance %u/5   Nerve %u/5\n\n%s\n\n%s",
			name ? name : horse->baseForm->GetName(), profile.name,
			profile.speed, profile.endurance, profile.nerve, requirement,
			eligible ? "Approach calmly and tame this horse. No items are needed." : "Improve your Survival before trying to tame this horse.");
		s_prompt = horse->refID;
		s_promptEligible = eligible;
		s_button = 0xFF;
		*(unsigned char*)kMessageButton = 0xFF;
		*(unsigned*)0x11CAC64 = player ? player->refID : 0;
		using Show = bool(__cdecl*)(const char*, unsigned, unsigned, void*, unsigned, unsigned, float, float, ...);
		//same varargs contract as nvse _showmessagebox; gameapi.cpp is not linked here
		unsigned epoch = s_epoch;
		bool opened = ((Show)0x703E80)(s_message, 0, 0, (void*)MessageCallback, 0, 0x17,
			0.f, 0.f, eligible ? "Tame" : "Leave", eligible ? "Leave" : nullptr, nullptr);
		if (!opened && epoch == s_epoch) s_prompt = 0;
		return true;
	}
	void FinishTaming(unsigned ref, bool completed)
	{
		unsigned index = Find(ref);
		if (index == kCount || s_state.horses[index].phase != Wild) return;
		auto* horse = Resolve(ref, s_state.horses[index].coat);
		if (!completed || !CanTame(ref) || !horse || horse->GetDead()
			|| horse->GetDisabled() || horse->IsInCombat(false)) {
			if (!s_loading) CornerMessage("Taming interrupted. The horse is still wild.");
			return;
		}
		unsigned epoch = s_epoch;
		const Horse previous = s_state.horses[index];
		s_state.horses[index].phase = Tamed;
		bool claimed = HorseOwnership::ClaimTamed(ref, WildHorsePolicy::Traits(previous.profile),
			WildHorsePolicy::Name(previous, true));
		if (epoch != s_epoch) return;
		if (!claimed) {
			s_state.horses[index] = previous;
			CornerMessage("This horse could not be claimed.");
			Log("wild horses: ownership rejected for %08X", ref);
			return;
		}
		float now = Days();
		if (index < kHerdSlots && std::isfinite(now) && now >= 0) s_state.awaySince[Herd(index)] = now;
		CornerMessage("Horse tamed. Ride it and use F10 > Horses to add it to your stable.");
		Log("wild horses: tamed %08X profile %u", ref, previous.profile);
	}
	void Died(unsigned ref)
	{
		unsigned index = Find(ref);
		if (index == kCount || s_state.horses[index].phase != Wild) return;
		s_state.horses[index].phase = Dead;
		Log("wild horses: %08X died; %s", ref, index == kPreviousHorse ? "previous fixed individual permanently lost" : "herd replacement waits three days away");
		float now = Days();
		if (index < kHerdSlots && std::isfinite(now) && now >= 0) s_state.awaySince[Herd(index)] = now;
	}
	void Forget(unsigned ref)
	{
		unsigned index = Find(ref);
		if (index == kCount) return;
		Died(ref);
		s_state.horses[index].ref = 0;
		s_state.horses[index].phase = Dead;
		if (s_prompt == ref) s_prompt = 0;
	}
	static bool Spawn(unsigned slot, unsigned epoch)
	{
		const Horse planned = s_state.horses[slot];
		auto* base = LookupForm(s_prefix | kCoats[planned.coat]);
		auto* world = LookupForm(kWorld);
		if (!base || base->typeID != kFormType_TESCreature || !HorseAppearance::IsBase(base->refID)
			|| !world || world->typeID != kFormType_TESWorldSpace) return false;
		const Site& site = kSites[slot];
		NiVector3 position(site.x, site.y, site.z + 3), rotation(0, 0, 0);
		using Place = TESObjectREFR*(__stdcall*)(TESForm*, NiVector3*, NiVector3*, TESObjectCELL*, TESWorldSpace*, TESObjectREFR*, void*, void*);
		//datahandler::placeobject, stdcall eight arguments, also resolves an unloaded exterior cell
		auto* created = ((Place)0x4698A0)(base, &position, &rotation, nullptr, (TESWorldSpace*)world, nullptr, nullptr, nullptr);
		if (epoch != s_epoch || !created) return false;
		unsigned id = created->refID;
		auto* horse = Resolve(id, planned.coat);
		if (!horse) return false;
		//setrefpersists moves the ref into the persistent cell; a flags write alone does not
		ThisCall<void>(kSetPersistent, horse, true);
		if (epoch != s_epoch || !Resolve(id, planned.coat)) return false;
		s_state.horses[slot] = { id, planned.profile, planned.coat, Wild };
		Log("wild horses: herd %u slot %u ref %08X profile %u coat %u", Herd(slot) + 1, slot - First(Herd(slot)) + 1, id, planned.profile, planned.coat);
		return true;
	}
	static bool Near(unsigned herd, PlayerCharacter* player)
	{
		auto* cell = player ? player->parentCell : nullptr;
		if (!cell || cell->IsInterior() || !cell->worldSpace || cell->worldSpace->refID != kWorld) return false;
		const Site& site = kSites[First(herd)];
		float x = player->position.x - site.x, y = player->position.y - site.y;
		return x * x + y * y < 12288.f * 12288.f;
	}
	static bool StillAtSite(unsigned slot, Actor* horse)
	{
		if (!horse || horse->GetDead() || !horse->parentCell || horse->parentCell->IsInterior()
			|| !horse->parentCell->worldSpace || horse->parentCell->worldSpace->refID != kWorld) return false;
		float x = horse->position.x - kSites[slot].x, y = horse->position.y - kSites[slot].y;
		return x * x + y * y < 600.f * 600.f;
	}
	void Update(float dt, bool gameplay, bool placements)
	{
		s_placements = placements;
		if (!s_bound || s_loading || s_invalid || s_busy || !gameplay) return;
		if (s_prompt && s_button != 0xFF) {
			unsigned ref = s_prompt;
			bool attempt = s_promptEligible && s_button == 0;
			s_prompt = 0; s_button = 0xFF;
			unsigned index = Find(ref);
			if (attempt && CanTame(ref) && index < kCount)
				if (auto* horse = Resolve(ref, s_state.horses[index].coat)) BeginHorsePetting(horse, true);
			return;
		}
		if (std::isfinite(dt) && dt > 0) s_poll -= dt;
		if (s_poll > 0) return;
		s_poll = 1;
		float now = Days();
		auto* player = PlayerCharacter::GetSingleton();
		if (!std::isfinite(now) || now < 0 || !player || !player->parentCell) return;
		s_busy = true;
		struct Guard { ~Guard() { s_busy = false; } } guard;
		const unsigned epoch = s_epoch;
		if (!s_state.seed) {
			if (!placements) return;
			Initialize(s_state, GetTickCount(), now);
			Log("wild horses: population rolled %u/%u/%u living and %u/%u ghoul; rare horses use saved rolls", s_state.count[0], s_state.count[1], s_state.count[2], s_state.count[3], s_state.count[4]);
		}
		for (unsigned herd = 0; herd < kHerds; ++herd) Visit(s_state, herd, now, Near(herd, player) || !placements);
		for (unsigned slot = 0; slot < kCount; ++slot) {
			if (epoch != s_epoch) return;
			Horse current = s_state.horses[slot];
			if (current.phase == Unused) continue;
			auto* horse = Resolve(current.ref, current.coat);
			if (current.phase == Wild && (!horse || horse->GetDead())) {
				Died(current.ref);
				current = s_state.horses[slot];
			}
			if (placements && Due(s_state, slot, now) && !s_prompt && !HorsePettingRefID()
				&& (current.phase == Tamed ? !StillAtSite(slot, horse) : !horse || !horse->GetRefNiNode())) {
				//retire only an untamed corpse; a tamed horse belongs to the ownership system forever
				s_state.horses[slot] = Fresh(slot, s_state);
				if (current.phase == Dead && horse) {
					ThisCall<void>(kSetPersistent, horse, false);
					if (epoch != s_epoch) return;
					if (auto* dead = Resolve(current.ref, current.coat)) SafeDeleteSpawnedRef(dead);
				}
				if (epoch != s_epoch) return;
				current = s_state.horses[slot];
			}
			if (current.phase == Pending) {
				if (placements) Spawn(slot, epoch);
				continue;
			}
			if (current.phase == Wild) Enabled(Resolve(current.ref, current.coat), placements);
		}
	}
	struct Writer {
		NVSESerializationInterface* ser;
		void Write32(unsigned value) { ser->WriteRecord32(value); }
		void Write8(unsigned value) { ser->WriteRecord8((UInt8)value); }
		void WriteFloat(float value) { ser->WriteRecordData(&value, sizeof(value)); }
	};
	struct Reader {
		NVSESerializationInterface* ser;
		unsigned Read32() { return ser->ReadRecord32(); }
		unsigned Read8() { return ser->ReadRecord8(); }
		bool ReadFloat(float& value) { return ser->ReadRecordData(&value, sizeof(value)) == sizeof(value); }
		bool Resolve(std::uint32_t ref, std::uint32_t& result) {
			UInt32 resolved = 0;
			bool found = ser->ResolveRefID(ref, &resolved);
			result = resolved; return found;
		}
	};
	void Save(NVSESerializationInterface* ser)
	{
		if (!ser || (!s_state.seed && !s_invalid) || !ser->OpenRecord('WHRD', kRecordVersion)) return;
		if (s_invalid) return;
		Writer writer { ser };
		WildHorseSave::Write(writer, s_state);
	}
	void Load(NVSESerializationInterface* ser, unsigned version, unsigned length)
	{
		if (!s_load.ClaimRecord()) return;
		s_invalid = true;
		if (!ser) return;
		Reader reader { ser };
		if (!WildHorseSave::Read(reader, version, length, s_prefix | kPreviousRef, s_state)) return;
		s_invalid = false;
		s_renamePrevious = version == 1 && s_state.horses[kPreviousHorse].phase == Tamed;
		Log("wild horses: restored herd identities and absence timers");
	}
	static void ResetTransient()
	{
		++s_epoch;
		s_renamePrevious = false;
		s_prompt = 0; s_button = 0xFF; s_poll = 0;
	}
	void PrepareLoad()
	{
		s_load.CallbackStarted(); s_state = {}; s_invalid = false; s_loading = true;
		ResetTransient();
	}
	void ClearPersistent(bool loadingSave)
	{
		if (loadingSave && s_load.SyntheticNewGame()) {
			s_state = {}; s_invalid = false; ResetTransient(); return;
		}
		s_state = {}; s_before = {}; s_invalid = s_beforeInvalid = s_loading = false;
		s_load.Reset(); ResetTransient();
	}
	void OnWorldReset(bool loadingSave)
	{
		if (loadingSave) { s_before = s_state; s_beforeInvalid = s_invalid; s_load.BeginAttempt(); }
		else { s_state = {}; s_before = {}; s_invalid = s_beforeInvalid = false; s_load.Reset(); }
		s_loading = loadingSave;
		ResetTransient();
	}
	void OnPostLoad(bool succeeded)
	{
		auto action = s_load.Finish(succeeded);
		if (action == HorseOwnershipPolicy::kLoadFinishRestore) { s_state = s_before; s_invalid = s_beforeInvalid; }
		else if (action == HorseOwnershipPolicy::kLoadFinishClear) { s_state = {}; s_invalid = false; }
		if (succeeded && s_renamePrevious) {
			const auto& horse = s_state.horses[kPreviousHorse];
			HorseOwnership::ReplaceDefaultName(horse.ref, "Ghost", WildHorsePolicy::Name(horse, true));
		}
		s_before = {}; s_loading = false; ResetTransient();
		if (s_invalid) Log("wild horses: invalid save record; population and taming suspended");
	}
}
