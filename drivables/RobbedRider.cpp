#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "drivables/RobbedRider.h"
#include "drivables/RobbedRiderPolicy.h"
#include "drivables/NativeOwnership.h"
#include "drivables/SceneApi.h"
#include "drivables/Log.h"
#include <algorithm>

class Crime;

namespace Drivables::RobbedRider {
	constexpr UInt32 kHeldCrimes = 32;
	//Actor::AttackedBy(attacker, ActiveEffect*), the engine's aggression, faction and crime reaction
	constexpr UInt32 kAttackedBy = 0x8987F0;

	static Actor* LiveActor(UInt32 refID)
	{
		TESForm* form = refID ? LookupForm(refID) : nullptr;
		Actor* actor = form && form->IsActor() ? (Actor*)form : nullptr;
		return actor && actor->baseProcess && actor->parentCell && !actor->IsDeleted() && !actor->GetDead() ? actor : nullptr;
	}

	//0x41CF00 = ExtraDataList::GetPlayerCrimeList (extra 0x35), what Actor::IsActorCrimePlayerEnemy 0x8BFFC0 reads
	static tList<Crime>* HeldCrimes(Actor* actor) { return ThisCall<tList<Crime>*>(0x41CF00, &actor->extraDataList); }

	//the crimes it holds, false past the cap
	static bool Held(Actor* actor, Crime** out, UInt32& count)
	{
		count = 0;
		tList<Crime>* list = HeldCrimes(actor);
		for (auto node = list ? list->Head() : nullptr; node; node = node->next) {
			if (!node->data) continue;
			if (count == kHeldCrimes) return false;
			out[count++] = node->data;
		}
		return true;
	}

	//the engine's attacked reaction raises the assault and its witnesses, then the rider lets go of the crime it was
	//handed and of the fight, at aggression 0 nothing else makes it attack
	static UInt32 LetGo(UInt32 riderID, UInt32 thiefID, Actor* rider, Actor* thief)
	{
		Crime* before[kHeldCrimes];
		UInt32 held = 0;
		const bool counted = Held(rider, before, held);
		const Actor* identity = rider;
		ThisCall<void>(kAttackedBy, rider, thief, nullptr);
		rider = LiveActor(riderID);
		thief = LiveActor(thiefID);
		if (!rider || rider != identity) return 0;
		Crime* after[kHeldCrimes];
		UInt32 now = 0;
		UInt32 forgiven = 0;
		if (counted && Held(rider, after, now))
			for (UInt32 i = 0; i < now; i++) {
				if (std::find(before, before + held, after[i]) != before + held) continue;
				//0x905330 = tList::Remove(const T&), the call the crime's own teardown makes on its victim's list
				if (tList<Crime>* list = HeldCrimes(rider)) ThisCall<void>(0x905330, list, &after[i]);
				forgiven++;
			}
		if (thief && rider->isInCombat && rider->combatTarget == thief) rider->StopCombat(nullptr);
		//0x8A6CE0 = Actor::EvaluatePackage, (0, 0) only flags a re-evaluation
		ThisCall(0x8A6CE0, rider, false, false);
		return forgiven;
	}

	bool Answer(UInt32 riderID, UInt32 thiefID)
	{
		Actor* rider = LiveActor(riderID);
		Actor* thief = LiveActor(thiefID);
		if (!rider || !thief || rider == thief) return false;
		//0x8A1710 = Actor::GetEquippedWeapon, the weapon entry of any process level, null bare handed
		const bool armed = ThisCall<TESForm*>(0x8A1710, rider) != nullptr;
		const float aggression = rider->avOwner.GetActorValue(kAVCode_Aggression);
		if (!RobbedRiderPolicy::Chases(armed, aggression)) {
			UInt32 forgiven = LetGo(riderID, thiefID, rider, thief);
			Log("rob: rider %08X lets %08X go, unarmed, aggression %.0f, its grudge for %u crime%s dropped", riderID, thiefID,
				aggression, forgiven, forgiven == 1 ? "" : "s");
			return false;
		}
		const Actor* identity = rider;
		ThisCall<void>(kAttackedBy, rider, thief, nullptr);
		rider = LiveActor(riderID);
		thief = LiveActor(thiefID);
		if (!rider || rider != identity || !thief) return true;
		const bool fighting = rider->isInCombat && rider->combatTarget == thief;
		if (!fighting) NativeOwnership::StartCombatWith(rider, thief);
		Log("rob: rider %08X chases %08X, %s, aggression %.0f%s", riderID, thiefID, armed ? "armed" : "unarmed", aggression,
			fighting ? "" : ", combat started");
		return true;
	}
}
