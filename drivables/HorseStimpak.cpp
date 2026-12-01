#include "audio/ContextActionAudio.h"
#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "internal/jip_core.h"
#include "HorseStimpak.h"
#include "HorseCareAccess.h"
#include "HorseOwnership.h"
#include "RideContinuation.h"
#include "SceneApi.h"
#include "VehicleServiceTransactions.h"
#include "Hints.h"
#include "Log.h"

#include <cmath>
#include <cstdio>

namespace Drivables
{
	void CornerMessage(const char* message);
}

namespace Drivables::HorseStimpak
{
	static TESForm* Stimpak()
	{
		BGSDefaultObjectManager* objects = BGSDefaultObjectManager::GetSingleton();
		TESForm* form = objects ? objects->defaultObjects.asStruct.Stimpak : nullptr;
		return form && form->typeID == kFormType_AlchemyItem ? form : nullptr;
	}

	static bool Hurt(Actor* horse)
	{
		float current = VehicleCurrentHealth(horse), maximum = VehicleBaseHealth(horse);
		return std::isfinite(current) && std::isfinite(maximum) && current < maximum - 0.5f;
	}

	//the companion wheel treats a zero perception to right mobility condition as crippled
	static bool Crippled(Actor* horse)
	{
		for (UInt32 code = kAVCode_PerceptionCondition; code <= kAVCode_RightMobilityCondition; code++)
			if (horse->avOwner.GetActorValue(code) <= 0) return true;
		return false;
	}

	Status Read(Actor* horse)
	{
		Status status;
		TESForm* stimpak = Stimpak();
		if (!horse || !stimpak || horse->GetDead()) return status;
		status.needed = Hurt(horse) || Crippled(horse);
		status.count = RefItemCount(PlayerCharacter::GetSingleton(), stimpak)
			+ RefItemCount(horse, stimpak);
		return status;
	}

	bool Use(Actor* horse)
	{
		static bool busy = false;
		if (busy) return false;
		busy = true;
		struct Guard {
			~Guard() { busy = false; }
		} guard;
		TESForm* stimpak = Stimpak();
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		if (!horse || !stimpak || !player || horse->GetDead()) return false;
		UInt32 horseID = horse->refID, stimpakID = stimpak->refID;
		auto horseLease = RideContinuation::Capture(horse);
		auto playerLease = RideContinuation::Capture(player);
		auto current = [&]() {
			return RideContinuation::Current(horseLease) && RideContinuation::Current(playerLease)
				&& LookupForm(stimpakID) == stimpak && !horse->IsDeleted() && !horse->GetDead();
		};
		Status status = Read(horse);
		if (status.count <= 0) {
			CornerMessage("You have no stimpaks.");
			return false;
		}
		if (!status.needed) {
			CornerMessage("Health is full and no legs are crippled.");
			return false;
		}
		SInt32 saddlebags = RefItemCount(horse, stimpak);
		SInt32 carried = RefItemCount(player, stimpak);
		float before = VehicleCurrentHealth(horse);
		//Actor::UseAlchemyItem casts on a non-player and removes one from its own inventory
		if (Hurt(horse)) ThisCall<bool>(0x8C1F80, horse, stimpak, nullptr, true);
		if (!current()) return false;
		bool fromSaddlebags = RefItemCount(horse, stimpak) < saddlebags;
		if (!fromSaddlebags) {
			fromSaddlebags = carried <= 0;
			RefRemoveItem(fromSaddlebags ? (TESObjectREFR*)horse : player, stimpak, 1);
			if (!current()) return false;
			if (RefItemCount(fromSaddlebags ? (TESObjectREFR*)horse : player, stimpak)
				!= (fromSaddlebags ? saddlebags : carried) - 1) return false;
		}
		//0x88B740 restores an actor value by up to the amount, the wheel's limb heal
		for (UInt32 code = kAVCode_PerceptionCondition; code <= kAVCode_BrainCondition; code++) {
			ThisCall<void>(0x88B740, horse, code, 1000.0f);
			if (!current()) return false;
		}
		const char* name = HorseOwnership::DisplayName(horse);
		if (!name || !*name) name = "Horse";
		char message[160];
		sprintf_s(message, "%s patched up. Health %.0f / %.0f", name,
			VehicleCurrentHealth(horse), VehicleBaseHealth(horse));
		Log("horse stimpak: %08X health %.0f>%.0f, %s", horse->refID, before,
			VehicleCurrentHealth(horse), fromSaddlebags ? "saddlebags" : "player");
		CornerMessage(message);
		Hints::Used("foot.stimpak");
		if (current()) ContextActionAudio::Play(horseID, ContextActionAudio::Cue::Stimpak);
		if (current()) ContextActionAudio::Acknowledge(horseID);
		return true;
	}
}
