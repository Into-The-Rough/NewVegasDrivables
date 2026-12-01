#include "nvse/GameObjects.h"
#include "CompanionMounts.h"
#include "CompanionPassenger.h"
#include "Config.h"
#include "HorseOwnership.h"
#include "HorseTethers.h"
#include "PlayerSide.h"

namespace Drivables::PlayerSide {
	static bool SeatedCompanion(UInt32 refID)
	{
		UInt32 refs[kPassengerCapacity];
		UInt32 count = SeatedCompanions(refs, kPassengerCapacity);
		for (UInt32 i = 0; i < count; i++)
			if (refs[i] == refID) return true;
		return false;
	}

	bool Holds(Actor* actor)
	{
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		if (!actor || !player) return false;
		if (actor == player) return true;
		UInt32 refID = actor->refID;
		if (actor->isTeammate || IsCompanionPassenger(refID) || SeatedCompanion(refID)
			|| CompanionMounts::OwnsHorse(refID) || HorseOwnership::Belongs(actor)
			|| HorseTethers::Contains(refID))
			return true;
		//the engine counts a reference with no owner as owned by everyone
		return actor->GetOwner() && actor->IsOwnedByActor(player, true);
	}
}
