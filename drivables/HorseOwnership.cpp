#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameSettings.h"
#include "nvse/GameUI.h"
#include "nvse/PluginAPI.h"
#include "nvse/nvse/SafeWrite.h"
#include "HorseOwnership.h"
#include "../src/HorseIntroduction.h"
#include "HorseTakeover.h"
#include "WildHorses.h"
#include "HorseAffinityFeedback.h"
#include "HorseOwnershipPolicy.h"
#include "NativeOwnership.h"
#include "HorseAppearance.h"
#include "VehicleProfiles.h"
#include "InventoryPayment.h"
#include "MountNoun.h"
#include "RideApi.h"
#include "SceneApi.h"
#include "Log.h"

#include <cstring>

namespace Drivables
{
	void CornerMessage(const char* message);
}

namespace Drivables::HorseOwnership
{
	constexpr UInt32 kRecordVersion = HorseAffinitySave::kVersion;
	constexpr UInt32 kMaxSavedHorses = 4096;
	constexpr UInt8 kPendingButton = 0xFF;
	constexpr UInt32 kSettingCrimeGoldStealHorse = 0x11D06A0;
	constexpr UInt32 kSettingStealHorse = 0x11D2010;
	constexpr UInt32 kSettingYes = 0x11D34F8;
	constexpr UInt32 kSettingNo = 0x11D3684;
	constexpr UInt32 kMessageBoxButton = 0x118C684;
	constexpr UInt32 kMessageBoxScriptRefID = 0x11CAC64;

	enum TheftPurpose : UInt8
	{
		kTheftMount,
		kTheftStable,
		kBuyBrahmin,
	};

	struct TheftPrompt
	{
		UInt32 horseRefID = 0;
		UInt32 ownerID = 0;
		UInt8 button = kPendingButton;
		TheftPurpose purpose = kTheftMount;
		HorseTakeover::Approval takeover;
	};

	struct RecordWriter
	{
		NVSESerializationInterface* ser;
		void Write32(UInt32 value) { ser->WriteRecord32(value); }
		void Write8(UInt8 value) { ser->WriteRecord8(value); }
	};

	struct RecordReader
	{
		NVSESerializationInterface* ser;
		UInt32 Read32() { return ser->ReadRecord32(); }
		UInt8 Read8() { return ser->ReadRecord8(); }
		bool ResolveRefID(std::uint32_t refID, std::uint32_t& resolved)
		{
			UInt32 value = 0;
			bool valid = ser->ResolveRefID(refID, &value);
			resolved = value;
			return valid;
		}
	};

	static HorseOwnershipPolicy::State s_state;
	static HorseOwnershipPolicy::State s_preLoadState;
	static HorseOwnershipPolicy::LoadState s_loadState;
	static TheftPrompt s_theftPrompt;
	static UInt32 s_approvedMount = 0;
	constexpr UInt32 kDisplayNameSites[] = {
		0x7703C3, 0x770402, 0x776F66,
		0x7ECD91, 0x7ECE94, 0x7ECED7,
		0x7EFEB0, 0x7EFFF0, 0x7F007B, 0x7F009D, 0x7F1E0D
	};
	constexpr UInt32 kDisplayNameSiteCount =
		sizeof(kDisplayNameSites) / sizeof(kDisplayNameSites[0]);
	static CallDetour s_displayNameDetours[kDisplayNameSiteCount];
	static bool s_displayNameHooksInstalled = false;

	typedef const char* (__thiscall* DisplayNameFn)(TESObjectREFR*);

	template <UInt32 Index>
	static const char* __fastcall DisplayNameHook(TESObjectREFR* ref, void*)
	{
		const char* customName = CustomName(ref);
		if (customName) return customName;
		DisplayNameFn original =
			(DisplayNameFn)s_displayNameDetours[Index].GetOverwrittenAddr();
		return original ? original(ref) : "";
	}

	typedef const char* (__fastcall* DisplayNameHookFn)(TESObjectREFR*, void*);
	static DisplayNameHookFn s_displayNameHooks[kDisplayNameSiteCount] = {
		DisplayNameHook<0>, DisplayNameHook<1>, DisplayNameHook<2>,
		DisplayNameHook<3>, DisplayNameHook<4>, DisplayNameHook<5>,
		DisplayNameHook<6>, DisplayNameHook<7>, DisplayNameHook<8>,
		DisplayNameHook<9>, DisplayNameHook<10>
	};

	static bool IsHorse(TESObjectREFR* horse)
	{
		return horse && horse->GetIsReference() && !horse->IsDeleted()
			&& IsLivingMountActor(horse);
	}

	static TESObjectREFR* ResolveHorse(UInt32 refID)
	{
		TESForm* form = refID ? LookupForm(refID) : nullptr;
		if (!form || !form->GetIsReference()) return nullptr;
		TESObjectREFR* horse = (TESObjectREFR*)form;
		return IsHorse(horse) ? horse : nullptr;
	}

	static TESForm* NativeOwner(TESObjectREFR* horse)
	{
		return horse ? horse->GetOwner() : nullptr;
	}

	static bool PlayerOwns(TESObjectREFR* horse, TESForm* owner,
		PlayerCharacter* player)
	{
		return horse && owner && player && horse->IsOwnedByActor(player, true);
	}

	static bool PlayerIsNativeOwner(TESForm* owner, PlayerCharacter* player)
	{
		return NativeOwnership::IsPersonal(owner, player);
	}

	static const char* SettingText(UInt32 address, const char* fallback)
	{
		Setting* setting = (Setting*)address;
		return setting->data.str && setting->data.str[0] ? setting->data.str : fallback;
	}

	static HorseOwnershipPolicy::Interaction Classify(TESObjectREFR* horse)
	{
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		TESForm* owner = NativeOwner(horse);
		return s_state.Classify(horse ? horse->refID : 0,
			owner ? owner->refID : 0, PlayerOwns(horse, owner, player));
	}

	static int __cdecl TheftMessageCallback();
	static StableResult CompleteStableRegistration(Actor* horse,
		UInt32 approvedOwnerID = 0);

	static StableResult StableCandidate(Actor* horse)
	{
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		if (!horse || !player || horse->IsDeleted()) return kStableInvalid;
		if (horse->GetDead()) return kStableDead;
		if (WildHorses::Untamed(horse->refID)) return kStableInvalid;
		bool riding = GetPlayerVehicle() == horse->refID;
		if (!riding) {
			if (RideDriverForVehicle(horse->refID) != 0) return kStableNotRiding;
			TESObjectCELL* playerCell = player->parentCell;
			TESObjectCELL* horseCell = horse->parentCell;
			bool sameSpace = playerCell && horseCell && (playerCell == horseCell || (!playerCell->IsInterior() && !horseCell->IsInterior() && playerCell->worldSpace == horseCell->worldSpace));
			if (!sameSpace) return kStableNotRiding;
			float dx = horse->position.x - player->position.x;
			float dy = horse->position.y - player->position.y;
			float dz = horse->position.z - player->position.z;
			if (dx * dx + dy * dy + dz * dz > 320.0f * 320.0f) return kStableNotRiding;
		}
		if (horse->IsInCombat(false) || horse->GetCombatTarget() == player)
			return kStableHostile;
		return kStableAdded;
	}

	static void FillNameInfo(TESObjectREFR* horse,
		const HorseOwnershipPolicy::Entry* entry, NameInfo& info)
	{
		info = NameInfo();
		if (!horse) return;
		info.refID = horse->refID;
		info.baseFormID = horse->baseForm ? horse->baseForm->refID : 0;
		const char* baseName = horse->baseForm ? horse->baseForm->GetName() : nullptr;
		if (baseName && baseName[0]) strncpy_s(info.baseName, baseName, _TRUNCATE);
		else MountNoun::Expand("{Mount}", MountNounOf(horse), info.baseName);
		if (entry) strncpy_s(info.customName, entry->customName, _TRUNCATE);
		strncpy_s(info.displayName,
			info.customName[0] ? info.customName : info.baseName, _TRUNCATE);
	}

	static bool ClaimMount(UInt32 refID, const HorseExperiencePolicy::State& traits, const char* name, UInt32 sellerID);

	enum class FirstRide {
		Ready,
		NeedsSurvival,
		OfferPurchase
	};
	constexpr int kBrahminPrice = 1500;

	static FirstRide Access(TESObjectREFR* horse)
	{
		if (!horse) return FirstRide::Ready;
		constexpr UInt32 kGoodsprings = 0xE86, kJacobstown = 0xE87, kNovac = 0xE88, kTradingPost = 0xE89;
		UInt32 id = BuiltinVehicleLow(horse->refID);
		bool bighorner = id == kGoodsprings || id == kJacobstown;
		if (!bighorner && id != kNovac && id != kTradingPost) return FirstRide::Ready;
		if (s_state.Find(horse->refID)) return FirstRide::Ready;
		if (!bighorner) return Classify(horse) == HorseOwnershipPolicy::kSteal ? FirstRide::OfferPurchase : FirstRide::Ready;
		if (NativeOwner(horse)) return FirstRide::Ready;
		auto* player = PlayerCharacter::GetSingleton();
		float skill = player ? player->avOwner.GetActorValue(kAVCode_Survival) : 0;
		return skill >= 40 ? FirstRide::Ready : FirstRide::NeedsSurvival;
	}

	static void PurchaseBrahmin(TESObjectREFR* horse, UInt32 sellerID)
	{
		VehicleReference mount(horse), buyer(PlayerCharacter::GetSingleton());
		auto available = [&]() {
			auto* ref = mount.Get();
			auto* owner = NativeOwner(ref);
			return owner && owner->refID == sellerID && !ref->GetDisabled() && buyer.Get() && buyer.Get() == PlayerCharacter::GetSingleton()
				&& Access(ref) == FirstRide::OfferPurchase && s_state.Size() < kMaxSavedHorses
				&& StableCandidate((Actor*)ref) == kStableAdded;
		};
		if (!available()) {
			CornerMessage("Purchase cancelled. Check the Brahmin again.");
			return;
		}
		constexpr UInt32 kCaps = 0xF;
		InventoryPayment caps{kCaps, kBrahminPrice};
		bool paid = caps.Take(buyer);
		if (!paid || !available() || !ClaimMount(mount.id, HorseExperiencePolicy::Generate(mount.id), nullptr, sellerID)) {
			caps.Restore(buyer);
			if (buyer.Get()) CornerMessage(paid ? "Purchase cancelled." : "You need 1500 caps.");
			return;
		}
		if (mount.Get() && buyer.Get()) CornerMessage("Pack Brahmin purchased. Activate to ride.");
	}

	static bool OpenTheftPrompt(TESObjectREFR* horse, TheftPurpose purpose)
	{
		if (!horse || s_theftPrompt.horseRefID || s_approvedMount
			|| MessageMenu::Get()) return false;
		TESForm* owner = NativeOwner(horse);
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		bool buying = purpose == kBuyBrahmin;
		if (!player || !owner) return false;
		typedef bool(__cdecl* ShowMessageBoxFn)(const char*, UInt32, UInt32, void*,
			UInt32, UInt32, float, float, ...);
		s_theftPrompt.horseRefID = horse->refID;
		s_theftPrompt.ownerID = owner->refID;
		s_theftPrompt.button = kPendingButton;
		s_theftPrompt.purpose = purpose;
		if (purpose == kTheftMount || buying) s_theftPrompt.takeover = HorseTakeover::CaptureApproval(horse);
		*(UInt32*)kMessageBoxScriptRefID = player->refID;
		*(UInt8*)kMessageBoxButton = kPendingButton;
		//the game's own steal question names a horse, any other mount asks in its own word
		const char* noun = MountNounOf(horse);
		char question[64];
		bool opened = ((ShowMessageBoxFn)0x703E80)(
			buying                                   ? "This Pack Brahmin belongs to someone else."
				: !strcmp(noun, MountNoun::kDefault) ? SettingText(kSettingStealHorse, "Do you want to steal this horse?")
													 : MountNoun::Expand("Do you want to steal this {mount}?", noun, question),
			0, 0, (void*)TheftMessageCallback, 0, 0x17, 0.0f, 0.0f,
			buying ? "Buy (1500 caps)" : SettingText(kSettingYes, "Yes"),
			buying ? "Steal" : SettingText(kSettingNo, "No"), buying ? "Cancel" : nullptr, nullptr);
		Log("horse owner: %s prompt %08X owner %08X result %u",
			buying ? "buy" : purpose == kTheftStable ? "stable"
													 : "mount",
			s_theftPrompt.horseRefID,
			s_theftPrompt.ownerID, opened ? 1 : 0);
		if (!opened) s_theftPrompt = TheftPrompt();
		return opened;
	}

	static int __cdecl TheftMessageCallback()
	{
		int result = ((int(__cdecl*)())0x5B4A70)();
		if (s_theftPrompt.horseRefID)
			s_theftPrompt.button = *(UInt8*)kMessageBoxButton;
		return result;
	}

	static void ResetTransient()
	{
		HorseTakeover::Reset();
		HorseAffinity::Reset();
		s_theftPrompt = TheftPrompt();
		s_approvedMount = 0;
	}

	void InitDisplayNameHooks()
	{
		if (s_displayNameHooksInstalled) return;
		for (UInt32 i = 0; i < kDisplayNameSiteCount; i++) {
			if (*(UInt8*)kDisplayNameSites[i] != 0xE8) {
				Log("horse name: ui call %08X is not E8; hooks unavailable",
					kDisplayNameSites[i]);
				return;
			}
		}
		UInt32 installed = 0;
		for (; installed < kDisplayNameSiteCount; installed++) {
			if (s_displayNameDetours[installed].ReplaceCall(
				kDisplayNameSites[installed], (UInt32)s_displayNameHooks[installed]))
				continue;
			for (UInt32 i = 0; i < installed; i++)
				WriteRelCall(kDisplayNameSites[i],
					s_displayNameDetours[i].GetOverwrittenAddr());
			Log("horse name: ui hook install failed at %08X; rolled back %u sites",
				kDisplayNameSites[installed], installed);
			return;
		}
		s_displayNameHooksInstalled = true;
		Log("horse name: %u hover and VATS name hooks installed",
			kDisplayNameSiteCount);
	}

	const char* MountPrompt(TESObjectREFR* horse, const char* normalPrompt)
	{
		if (!IsHorse(horse)) return normalPrompt;
		if (WildHorses::Untamed(horse->refID)) return ((Actor*)horse)->GetDead() ? "Search" : "Inspect / Tame";
		auto access = Access(horse);
		if (access == FirstRide::NeedsSurvival) return "Tame (Survival 40)";
		if (access == FirstRide::OfferPurchase) return "Buy (1500 caps) / Steal";
		if (Classify(horse) == HorseOwnershipPolicy::kSteal) return "Steal (Hold for Commands)";
		return "Ride (Hold for Commands)";
	}

	const char* CustomName(TESObjectREFR* horse)
	{
		if (!IsHorse(horse)) return nullptr;
		const char* name = s_state.CustomName(horse->refID);
		return name ? name : WildHorses::Name(horse->refID);
	}

	const char* DisplayName(TESObjectREFR* horse)
	{
		const char* customName = CustomName(horse);
		if (customName && customName[0]) return customName;
		//native reference display name resolves the base full name
		return horse ? ThisCall<const char*>(0x55D520, horse) : "";
	}

	UInt32 CurrentRiddenHorseRefID()
	{
		UInt32 refID = GetPlayerVehicle();
		return ResolveHorse(refID) ? refID : 0;
	}

	bool GetHorseInfo(UInt32 refID, StableHorseInfo& info)
	{
		info = StableHorseInfo();
		TESObjectREFR* horse = ResolveHorse(refID);
		const HorseOwnershipPolicy::Entry* entry = s_state.Find(refID);
		if (!horse && (!entry || !entry->stabled)) return false;
		if (horse) FillNameInfo(horse, entry, info.name);
		else {
			info.name.refID = refID;
			strcpy_s(info.name.baseName, "Mount");
			strncpy_s(info.name.customName, entry->customName, _TRUNCATE);
			strncpy_s(info.name.displayName,
				entry->customName[0] ? entry->customName : "Mount", _TRUNCATE);
		}
		info.experience = Experience(refID);
		info.affinity = HorseAffinity::Describe(AffinityView(refID));
		info.companion = HorseCompanionDisplay::Describe(info.experience, HorseCoat::Inspect(refID, horse),
			horse && horse->GetRefNiNode());
		info.available = horse != nullptr;
		info.stabled = entry && entry->stabled;
		info.active = info.stabled && s_state.ActiveHorse() == refID;
		info.stolen = entry && entry->possession == HorseOwnershipPolicy::kStolen;
		info.command = entry
			? static_cast<Command>(entry->command) : kCommandFree;
		info.dead = horse && ((Actor*)horse)->GetDead();
		info.riddenByPlayer = GetPlayerVehicle() == refID;
		info.ridden = info.riddenByPlayer || RideDriverForVehicle(refID) != 0;
		if (!horse) return true;
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		info.hostile = ((Actor*)horse)->IsInCombat(false)
			|| (player && ((Actor*)horse)->GetCombatTarget() == player);
		TESForm* owner = NativeOwner(horse);
		info.requiresTheft = !entry && owner && !PlayerOwns(horse, owner, player);
		return true;
	}

	UInt32 StableHorseCount()
	{
		return (UInt32)s_state.StableSize();
	}

	UInt32 GetStableHorses(StableHorseInfo* entries, UInt32 capacity)
	{
		if (!entries || !capacity) return 0;
		UInt32 count = 0;
		for (const auto& row : s_state.Horses()) {
			if (!row.second.stabled) continue;
			StableHorseInfo info;
			if (!GetHorseInfo(row.first, info)) continue;
			entries[count++] = info;
			if (count == capacity) break;
		}
		return count;
	}

	bool GetCurrentNameInfo(NameInfo& info)
	{
		info = NameInfo();
		TESObjectREFR* horse = ResolveHorse(s_state.ActiveHorse());
		const HorseOwnershipPolicy::Entry* entry = horse
			? s_state.Find(horse->refID) : nullptr;
		if (!horse || ((Actor*)horse)->GetDead() || !entry
			|| !entry->stabled || entry->possession != HorseOwnershipPolicy::kOwned)
			return false;
		FillNameInfo(horse, entry, info);
		return true;
	}

	bool SetCustomName(UInt32 refID, const char* name)
	{
		TESObjectREFR* horse = ResolveHorse(refID);
		if (!horse || ((Actor*)horse)->GetDead() || !s_state.IsStabled(refID)
			|| !s_state.SetCustomName(refID, name)) {
			Log("horse name: rejected ref %08X", refID);
			return false;
		}
		const char* customName = s_state.CustomName(refID);
		Log("horse name: ref %08X %s%s", refID,
			customName ? "named " : "restored base name ",
			customName ? customName : DisplayName(horse));
		return true;
	}

	bool AwaitsName(UInt32 refID)
	{
		return s_state.AwaitsName(refID) && !WildHorses::Name(refID);
	}

	void ReplaceDefaultName(UInt32 refID, const char* previous, const char* replacement)
	{
		const char* current = s_state.CustomName(refID);
		if (current && previous && replacement && !strcmp(current, previous))
			s_state.SetCustomName(refID, replacement);
	}

	UInt32 ActiveHorseRefID()
	{
		return s_state.ActiveHorse();
	}

	UInt32 LastOwnedHorseRefID()
	{
		return ActiveHorseRefID();
	}

	bool RequestMount(TESObjectREFR* horse)
	{
		if (IsHorse(horse) && WildHorses::Activate((Actor*)horse)) return false;
		horse = ResolveHorse(horse ? horse->refID : 0);
		auto access = Access(horse);
		if (access == FirstRide::NeedsSurvival) {
			CornerMessage("You need Survival 40 to tame this Bighorner.");
			return false;
		}
		if (access == FirstRide::OfferPurchase) {
			OpenTheftPrompt(horse, kBuyBrahmin);
			return false;
		}
		if (!horse || Classify(horse) != HorseOwnershipPolicy::kSteal) return horse != nullptr;
		auto takeover = HorseTakeover::CaptureApproval(horse);
		if (takeover.rider && takeover.riderIdentity) {
			if (!s_theftPrompt.horseRefID && !s_approvedMount && !MessageMenu::Get()
				&& HorseTakeover::Authorize(takeover)) {
				s_approvedMount = horse->refID;
				Log("horse owner: occupied theft queued %08X rider %08X", horse->refID, takeover.rider);
			}
			return false;
		}
		if (!OpenTheftPrompt(horse, kTheftMount)) {
			Log("horse owner: theft request %08X blocked by another prompt", horse->refID);
		}
		return false;
	}

	bool RequiresTheftConfirmation(UInt32 refID)
	{
		TESObjectREFR* horse = ResolveHorse(refID);
		return horse && Classify(horse) == HorseOwnershipPolicy::kSteal;
	}

	void Update()
	{
		if (!s_theftPrompt.horseRefID || s_theftPrompt.button == kPendingButton) return;
		TheftPrompt prompt = s_theftPrompt;
		s_theftPrompt = TheftPrompt();
		bool sale = prompt.purpose == kBuyBrahmin;
		if (prompt.button != 0 && !(sale && prompt.button == 1)) {
			Log("horse owner: theft cancelled %08X button %u",
				prompt.horseRefID, prompt.button);
			return;
		}
		TESObjectREFR* horse = ResolveHorse(prompt.horseRefID);
		TESForm* owner = NativeOwner(horse);
		if (sale) {
			if (!owner || owner->refID != prompt.ownerID || horse->GetDisabled()
				|| Access(horse) != FirstRide::OfferPurchase || StableCandidate((Actor*)horse) != kStableAdded) return;
			if (prompt.button == 0) {
				PurchaseBrahmin(horse, prompt.ownerID);
				return;
			}
		}
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		HorseOwnershipPolicy::Interaction interaction = Classify(horse);
		bool stillValid = horse && player && (interaction != HorseOwnershipPolicy::kSteal
			|| (owner && owner->refID == prompt.ownerID));
		if (!stillValid) {
			Log("horse owner: theft approval %08X expired", prompt.horseRefID);
			return;
		}
		if (prompt.purpose == kTheftStable) {
			StableResult result = CompleteStableRegistration((Actor*)horse,
				interaction == HorseOwnershipPolicy::kSteal ? prompt.ownerID : 0);
			if (result == kStableAdded) {
				char message[96];
				snprintf(message, sizeof(message), "%s added to your stable.",
					DisplayName(horse));
				CornerMessage(message);
			} else {
				char message[64];
				CornerMessage(MountNoun::Expand("That {mount} could not be added to your stable.", MountNounOf(horse), message));
			}
			Log("horse stable: theft completion %08X result %u",
				prompt.horseRefID, (UInt32)result);
			return;
		}
		if (!HorseTakeover::Authorize(prompt.takeover)) {
			Log("horse owner: riding pair changed during approval %08X", prompt.horseRefID);
			return;
		}
		s_approvedMount = prompt.horseRefID;
		Log("horse owner: theft approved %08X owner %08X",
			prompt.horseRefID, prompt.ownerID);
	}

	UInt32 TakeApprovedMount()
	{
		UInt32 refID = s_approvedMount;
		s_approvedMount = 0;
		return refID;
	}

	static void SetPlayerOwnership(TESObjectREFR* horse, PlayerCharacter* player)
	{
		if (!horse || !player || !player->baseForm) return;
		NativeOwnership::Set(horse, player->baseForm);
	}

	static void EquipPersonalTack(TESObjectREFR* horse)
	{
		if (!horse || !HorseAppearance::HasTack(horse) || HorseAppearance::SetTack(horse, true)) return;
		Log("horse owner: could not equip tack on %08X", horse->refID);
	}

	static void RepairActiveHorse(UInt32 excludedRefID = 0)
	{
		UInt32 active = s_state.ActiveHorse();
		TESObjectREFR* horse = ResolveHorse(active);
		if (active && active != excludedRefID && horse && !((Actor*)horse)->GetDead()
			&& s_state.IsStabled(active)) return;
		s_state.SetActiveHorse(0);
		for (const auto& row : s_state.Horses()) {
			if (!row.second.stabled || row.first == excludedRefID) continue;
			horse = ResolveHorse(row.first);
			if (!horse || ((Actor*)horse)->GetDead()) continue;
			s_state.SetActiveHorse(row.first);
			break;
		}
	}

	static StableResult RegisterStableHorse(Actor* horse, UInt32 approvedOwnerID)
	{
		StableResult candidate = StableCandidate(horse);
		if (candidate != kStableAdded) return candidate;
		if (Access(horse) != FirstRide::Ready) return kStableInvalid;
		UInt32 refID = horse->refID;
		if (s_state.IsStabled(refID)) return kStableAlreadyRegistered;
		const HorseOwnershipPolicy::Entry* known = s_state.Find(refID);
		if (!known && s_state.Size() >= kMaxSavedHorses) return kStableFull;
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		TESForm* owner = NativeOwner(horse);
		UInt32 ownerID = owner ? owner->refID : 0;
		if (approvedOwnerID) {
			if (!owner || ownerID != approvedOwnerID) return kStableInvalid;
			s_state.RegisterStable(refID, ownerID, HorseOwnershipPolicy::kStolen);
			EquipPersonalTack(horse);
			int crimeGold = ((Setting*)kSettingCrimeGoldStealHorse)->data.i;
			NativeOwnership::ReportTheft(player, horse, owner, crimeGold);
			bool fight = NativeOwnership::OwnerFightsTheft(player, owner);
			RepairActiveHorse();
			Log("horse stable: stole and registered %08X owner %08X active %08X%s",
				refID, ownerID, s_state.ActiveHorse(), fight ? ", owner fights" : "");
			return kStableAdded;
		}
		if (known) {
			if (known->possession == HorseOwnershipPolicy::kOwned
				&& !PlayerIsNativeOwner(owner, player))
				SetPlayerOwnership(horse, player);
			s_state.RegisterStable(refID, known->originalOwnerID, known->possession);
			EquipPersonalTack(horse);
			RepairActiveHorse();
			Log("horse stable: registered known %s horse %08X active %08X",
				known->possession == HorseOwnershipPolicy::kStolen ? "stolen" : "owned",
				refID, s_state.ActiveHorse());
			return kStableAdded;
		}
		if (owner && !PlayerOwns(horse, owner, player)) return kStableTheftPrompt;
		if (!PlayerIsNativeOwner(owner, player)) SetPlayerOwnership(horse, player);
		s_state.RegisterStable(refID, 0, HorseOwnershipPolicy::kOwned);
		EquipPersonalTack(horse);
		RepairActiveHorse();
		Log("horse stable: registered personal horse %08X active %08X",
			refID, s_state.ActiveHorse());
		return kStableAdded;
	}

	static StableResult CompleteStableRegistration(Actor* horse,
		UInt32 approvedOwnerID)
	{
		StableResult result = RegisterStableHorse(horse, approvedOwnerID);
		if (result == kStableAdded) HorseIntroduction::StableRegistered();
		return result;
	}

	StableResult AddHorseToStable(UInt32 refID)
	{
		Actor* horse = (Actor*)ResolveHorse(refID);
		StableResult result = CompleteStableRegistration(horse);
		if (result != kStableTheftPrompt) return result;
		return OpenTheftPrompt(horse, kTheftStable)
			? kStableTheftPrompt : kStableInvalid;
	}

	bool SetActiveHorse(UInt32 refID)
	{
		TESObjectREFR* horse = ResolveHorse(refID);
		if (!horse || ((Actor*)horse)->GetDead() || !s_state.IsStabled(refID)) {
			Log("horse stable: active request rejected %08X", refID);
			return false;
		}
		UInt32 previous = s_state.ActiveHorse();
		if (!s_state.SetActiveHorse(refID)) return false;
		Log("horse stable: active changed %08X -> %08X", previous, refID);
		return true;
	}

	bool RemoveHorseFromStable(UInt32 refID)
	{
		if (!s_state.IsStabled(refID) || GetPlayerVehicle() == refID
			|| RideDriverForVehicle(refID)) {
			Log("horse stable: removal rejected %08X", refID);
			return false;
		}
		UInt32 previous = s_state.ActiveHorse();
		if (!s_state.RemoveStable(refID)) return false;
		HorseAffinityFeedback::Forget(refID);
		RepairActiveHorse(refID);
		Log("horse stable: removed %08X active %08X -> %08X", refID,
			previous, s_state.ActiveHorse());
		return true;
	}

	bool IsStabled(UInt32 refID)
	{
		return s_state.IsStabled(refID);
	}

	bool IsKnown(UInt32 refID)
	{
		return s_state.Known(refID);
	}

	UInt32 StolenFrom(UInt32 refID)
	{
		const HorseOwnershipPolicy::Entry* entry = s_state.Find(refID);
		return entry && entry->possession == HorseOwnershipPolicy::kStolen ? entry->originalOwnerID : 0;
	}

	bool IsOwned(TESObjectREFR* horse)
	{
		if (!IsHorse(horse)) return false;
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		if (!player) return false;
		TESForm* owner = NativeOwner(horse);
		if (owner) return PlayerIsNativeOwner(owner, player);
		const auto* entry = s_state.Find(horse->refID);
		return entry && entry->possession == HorseOwnershipPolicy::kOwned;
	}

	bool Belongs(TESObjectREFR* horse)
	{
		return IsHorse(horse) && (s_state.IsStabled(horse->refID) || IsOwned(horse));
	}

	bool ClaimTamed(UInt32 refID, const HorseExperiencePolicy::State& traits, const char* name)
	{
		return ClaimMount(refID, traits, name, 0);
	}

	static bool ClaimMount(UInt32 refID, const HorseExperiencePolicy::State& traits, const char* name, UInt32 sellerID)
	{
		auto* horse = ResolveHorse(refID);
		auto* player = PlayerCharacter::GetSingleton();
		if (!horse || !player || ((Actor*)horse)->GetDead() || horse->GetDisabled()
			|| !HorseExperiencePolicy::Valid(traits) || s_state.Find(refID)) return false;
		TESForm* owner = horse->GetOwner();
		if (sellerID) {
			if (!owner || owner->refID != sellerID) return false;
		} else if (owner && !NativeOwnership::IsPersonal(owner, player)) return false;
		s_state.RecordOwned(refID);
		s_state.SetExperience(refID, traits);
		if (name) s_state.SetCustomName(refID, name);
		SetPlayerOwnership(horse, player);
		horse = ResolveHorse(refID);
		if (horse) EquipPersonalTack(horse);
		return true;
	}

	bool SetCommand(UInt32 refID, Command command)
	{
		TESObjectREFR* horse = ResolveHorse(refID);
		if (!horse || ((Actor*)horse)->GetDead() || !s_state.IsStabled(refID)
			|| command > kCommandWait) {
			Log("horse command: rejected ref %08X command %u", refID, (UInt32)command);
			return false;
		}
		HorseOwnershipPolicy::Command policyCommand =
			static_cast<HorseOwnershipPolicy::Command>(command);
		bool changed = s_state.SetCommand(refID, policyCommand);
		bool accepted = s_state.GetCommand(refID) == policyCommand;
		Log("horse command: ref %08X command %u%s", refID, (UInt32)command,
			changed ? " changed" : accepted ? " retained" : " rejected");
		return accepted;
	}

	Command GetCommand(UInt32 refID)
	{
		return static_cast<Command>(s_state.GetCommand(refID));
	}

	UInt32 FollowingHorseRefID()
	{
		return s_state.FollowingHorse();
	}

	void Mounted(TESObjectREFR* horse)
	{
		horse = ResolveHorse(horse ? horse->refID : 0);
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		if (!horse || !player || WildHorses::Untamed(horse->refID)) return;
		EquipPersonalTack(horse);
		UInt32 horseRefID = horse->refID;
		TESForm* owner = NativeOwner(horse);
		UInt32 ownerID = owner ? owner->refID : 0;
		if (PlayerIsNativeOwner(owner, player)) {
			bool changed = s_state.RecordOwned(horseRefID);
			Log("horse owner: mounted player-owned horse %08X%s", horseRefID,
				changed ? "; personal ownership recorded" : "");
			return;
		}
		const HorseOwnershipPolicy::Entry* known = s_state.Find(horseRefID);
		if (known) {
			HorseOwnershipPolicy::Possession possession = known->possession;
			if (possession == HorseOwnershipPolicy::kOwned
				&& !PlayerOwns(horse, owner, player))
				SetPlayerOwnership(horse, player);
			s_state.SetLastRidden(horseRefID);
			Log("horse owner: mounted known %s horse %08X",
				possession == HorseOwnershipPolicy::kStolen ? "stolen" : "owned",
				horseRefID);
			return;
		}
		if (PlayerOwns(horse, owner, player)) {
			s_state.SetLastRidden(horseRefID);
			Log("horse owner: mounted permitted horse %08X owner %08X",
				horseRefID, ownerID);
			return;
		}
		bool stolen = owner != nullptr;
		if (!owner) SetPlayerOwnership(horse, player);
		s_state.RecordMount(horseRefID, ownerID, stolen
			? HorseOwnershipPolicy::kStolen : HorseOwnershipPolicy::kOwned);
		Log("horse owner: mounted new %s horse %08X owner %08X",
			stolen ? "stolen" : "owned", horseRefID, ownerID);
		if (stolen) {
			int crimeGold = ((Setting*)kSettingCrimeGoldStealHorse)->data.i;
			NativeOwnership::ReportTheft(player, horse, owner, crimeGold);
			if (NativeOwnership::OwnerFightsTheft(player, owner))
				Log("horse owner: theft of %08X witnessed, owner %08X fights", horseRefID, ownerID);
		}
	}

	void OnHorseDeath(UInt32 refID)
	{
		HorseAffinityFeedback::Forget(refID);
		if (s_state.IsStabled(refID))
			s_state.SetCommand(refID, HorseOwnershipPolicy::kCommandFree);
		s_state.ClearLastIf(refID);
		if (s_state.ActiveHorse() == refID) RepairActiveHorse(refID);
		if (s_theftPrompt.horseRefID == refID) s_theftPrompt = TheftPrompt();
		if (s_approvedMount == refID) s_approvedMount = 0;
	}

	void Forget(UInt32 refID)
	{
		bool wasActive = s_state.ActiveHorse() == refID;
		s_state.Forget(refID);
		OnHorseDeath(refID);
		if (wasActive) RepairActiveHorse(refID);
	}

	static bool IsHorseStolen(TESObjectREFR* horse)
	{
		return horse && s_state.IsStolen(horse->refID);
	}

	static bool ActorIsRidingHorse(TESObjectREFR* actor)
	{
		if (!actor || !actor->IsActor()) return false;
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		UInt32 horseID = actor == player ? GetPlayerVehicle()
			: RideVehicleForDriver(actor->refID);
		return ResolveHorse(horseID) != nullptr;
	}

	static bool IsLastRiddenHorse(TESObjectREFR* horse)
	{
		return horse && horse->refID == s_state.LastRidden()
			&& ResolveHorse(horse->refID);
	}

	static bool PlayerHasLastRiddenHorse()
	{
		return ResolveHorse(s_state.LastRidden()) != nullptr;
	}

	static bool Cmd_IsHorseStolen_Execute(COMMAND_ARGS)
	{
		*result = IsHorseStolen(thisObj) ? 1.0 : 0.0;
		return true;
	}

	static bool Cmd_IsHorseStolen_Eval(COMMAND_ARGS_EVAL)
	{
		*result = IsHorseStolen(thisObj) ? 1.0 : 0.0;
		return true;
	}

	//on a rider the vanilla meaning, on a horse whether anyone is in its saddle, so
	//the horse sandbox package can condition itself out while ridden
	static bool RidingCondition(TESObjectREFR* subject)
	{
		if (subject && IsLivingMountActor(subject)) {
			bool ridden = RideVehicleRidden(subject->refID);
			//one line per horse per state, so a run shows the package asking
			static UInt32 s_lastHorse = 0;
			static bool s_lastRidden = false;
			if (subject->refID != s_lastHorse || ridden != s_lastRidden) {
				s_lastHorse = subject->refID;
				s_lastRidden = ridden;
				Log("horse owner: sandbox condition asked for %08X, ridden %u", subject->refID, ridden ? 1u : 0u);
			}
			return ridden;
		}
		return ActorIsRidingHorse(subject);
	}

	static bool Cmd_IsRidingHorse_Execute(COMMAND_ARGS)
	{
		*result = RidingCondition(thisObj) ? 1.0 : 0.0;
		return true;
	}

	static bool Cmd_IsRidingHorse_Eval(COMMAND_ARGS_EVAL)
	{
		*result = RidingCondition(thisObj) ? 1.0 : 0.0;
		return true;
	}

	static bool Cmd_IsPlayersLastRiddenHorse_Execute(COMMAND_ARGS)
	{
		*result = IsLastRiddenHorse(thisObj) ? 1.0 : 0.0;
		return true;
	}

	static bool Cmd_IsPlayersLastRiddenHorse_Eval(COMMAND_ARGS_EVAL)
	{
		*result = IsLastRiddenHorse(thisObj) ? 1.0 : 0.0;
		return true;
	}

	static bool Cmd_GetPlayerHasLastRiddenHorse_Execute(COMMAND_ARGS)
	{
		*result = PlayerHasLastRiddenHorse() ? 1.0 : 0.0;
		return true;
	}

	static bool Cmd_GetPlayerHasLastRiddenHorse_Eval(COMMAND_ARGS_EVAL)
	{
		*result = PlayerHasLastRiddenHorse() ? 1.0 : 0.0;
		return true;
	}

	struct ConditionPatch
	{
		UInt32 opcode;
		const char* name;
		UInt32 expectedExecute;
		UInt32 expectedEval;
		Cmd_Execute execute;
		Cmd_Eval eval;
	};

	void InstallConditionCommands(NVSECommandTableInterface* commands)
	{
		if (!commands || commands->version < NVSECommandTableInterface::kVersion) {
			Log("horse owner: command table unavailable");
			return;
		}
		const ConditionPatch patches[] = {
			{ 0x111A, "IsHorseStolen", 0x5D1870, 0x5A2A50,
				Cmd_IsHorseStolen_Execute, Cmd_IsHorseStolen_Eval },
			{ 0x1147, "IsRidingHorse", 0x5D28B0, 0x5A3670,
				Cmd_IsRidingHorse_Execute, Cmd_IsRidingHorse_Eval },
			{ 0x1153, "IsPlayersLastRiddenHorse", 0x5D2910, 0x5A2A50,
				Cmd_IsPlayersLastRiddenHorse_Execute, Cmd_IsPlayersLastRiddenHorse_Eval },
			{ 0x116A, "GetPlayerHasLastRiddenHorse", 0x5D1870, 0x5A2A50,
				Cmd_GetPlayerHasLastRiddenHorse_Execute, Cmd_GetPlayerHasLastRiddenHorse_Eval },
		};
		UInt32 installed = 0;
		for (const ConditionPatch& patch : patches) {
			CommandInfo* command = commands->GetByOpcode(patch.opcode);
			if (!command || !command->longName || std::strcmp(command->longName, patch.name)
				|| (UInt32)command->execute != patch.expectedExecute
				|| (UInt32)command->eval != patch.expectedEval) {
				Log("horse owner: left command %04X %s untouched", patch.opcode, patch.name);
				continue;
			}
			command->execute = patch.execute;
			command->eval = patch.eval;
			installed++;
		}
		Log("horse owner: installed %u/4 dormant horse conditions", installed);
	}

	HorseExperiencePolicy::State Experience(UInt32 refID)
	{
		const auto* entry = s_state.Find(refID);
		if (entry) return entry->experience;
		HorseExperiencePolicy::State traits;
		return WildHorses::Traits(refID, traits) ? traits : HorseExperiencePolicy::Generate(refID);
	}

	HorseAffinity::View AffinityView(UInt32 refID)
	{
		const auto* entry = s_state.Find(refID);
		return entry ? HorseAffinity::View { true, s_state.Clock() < entry->affinity.waryUntil,
			entry->experience.bond, entry->affinity.stage,
			entry->affinity.rewardAt > s_state.Clock() ? entry->affinity.rewardAt - s_state.Clock() : 0,
			entry->affinity.socialAt > s_state.Clock() ? entry->affinity.socialAt - s_state.Clock() : 0 }
			: HorseAffinity::View {};
	}
	bool SetBondForDebug(UInt32 refID, float percent)
	{
		auto* horse = ResolveHorse(refID);
		return horse && !horse->IsDeleted() && !horse->GetDisabled() && !((Actor*)horse)->GetDead()
			&& s_state.SetBondForDebug(refID, percent);
	}
	bool ReserveSocial(UInt32 refID, HorseAffinityPolicy::Clock duration) { return s_state.ReserveSocial(refID, duration); }
	HorseAffinityPolicy::Clock AffinityClock() { return s_state.Clock(); }
	void AdvanceAffinityClock(HorseAffinityPolicy::Clock elapsed) { s_state.AdvanceClock(elapsed); }
	HorseAffinityPolicy::Change AdvanceAffinityTravel(UInt32 refID, HorseAffinityPolicy::Clock units)
	{
		return s_state.Travel(refID, units);
	}
	HorseAffinityPolicy::Change CommitAffinityCare(UInt32 refID, HorseAffinityPolicy::Care kind,
		bool completed, bool restored, UInt32 gain)
	{
		return s_state.Care(refID, kind, completed, restored, gain);
	}

	void Save(NVSESerializationInterface* ser)
	{
		if (!ser || !ser->OpenRecord('DRVN', kRecordVersion)) return;
		RecordWriter writer = { ser };
		HorseOwnershipPolicy::WriteRecordBody(writer, s_state);
	}

	bool LoadRecord(NVSESerializationInterface* ser, UInt32 version, UInt32 length)
	{
		if (!ser) return false;
		RecordReader reader = { ser };
		auto loaded = HorseOwnershipPolicy::ReadRecordBody(reader, s_loadState,
			s_state, version, length, kMaxSavedHorses);
		if (loaded.status == HorseOwnershipPolicy::kRecordDuplicate) {
			Log("horse owner: ignored duplicate state record");
			return true;
		}
		if (loaded.status == HorseOwnershipPolicy::kRecordUnsupported) return false;
		if (loaded.status == HorseOwnershipPolicy::kRecordMalformed) {
			Log("horse owner: rejected malformed state count %u length %u",
				loaded.count, length);
			return true;
		}
		Log("horse owner: loaded %u/%u horses, stable %u active %08X last %08X",
			loaded.loaded, loaded.count, (UInt32)s_state.StableSize(),
			s_state.ActiveHorse(), s_state.LastRidden());
		Log("horse affinity: DRVN v%u %s, active clock %.3fs", version,
			version < kRecordVersion ? "migrated" : "loaded", s_state.Clock() / 1000000.0);
		return true;
	}

	void PrepareLoad()
	{
		s_loadState.CallbackStarted();
		s_state.Clear();
		ResetTransient();
	}

	void ClearPersistent(bool loadingSave)
	{
		if (loadingSave && s_loadState.SyntheticNewGame()) {
			s_state.Clear();
			ResetTransient();
			return;
		}
		s_state.Clear();
		s_preLoadState.Clear();
		s_loadState.Reset();
		ResetTransient();
	}

	void OnWorldReset(bool loadingSave)
	{
		if (loadingSave) {
			s_preLoadState = s_state;
			s_loadState.BeginAttempt();
		}
		else {
			s_state.Clear();
			s_preLoadState.Clear();
			s_loadState.Reset();
		}
		ResetTransient();
	}

	void OnPostLoad(bool succeeded)
	{
		HorseOwnershipPolicy::LoadFinishAction action = s_loadState.Finish(succeeded);
		if (action == HorseOwnershipPolicy::kLoadFinishRestore)
			s_state = s_preLoadState;
		else if (action == HorseOwnershipPolicy::kLoadFinishClear)
			s_state.Clear();
		if (action != HorseOwnershipPolicy::kLoadFinishNone)
			s_preLoadState.Clear();
		if (!succeeded) return;
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		if (!player) return;
		UInt32 lastRidden = s_state.LastRidden();
		if (lastRidden && !ResolveHorse(lastRidden))
			s_state.ClearLastIf(lastRidden);
		RepairActiveHorse();
		UInt32 reapplied = 0;
		for (const auto& row : s_state.Horses()) {
			TESObjectREFR* horse = ResolveHorse(row.first);
			if (!horse) continue;
			EquipPersonalTack(horse);
			if (row.second.possession != HorseOwnershipPolicy::kOwned) continue;
			TESForm* owner = NativeOwner(horse);
			if (PlayerOwns(horse, owner, player)) continue;
			SetPlayerOwnership(horse, player);
			reapplied++;
		}
		if (reapplied) Log("horse owner: restored player ownership on %u horses", reapplied);
	}
}
