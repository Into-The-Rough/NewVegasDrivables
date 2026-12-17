#pragma once

struct NiVector3;
class Actor;
class TESObjectREFR;

#include "SceneQueries.h"

namespace Drivables {
	UInt32 CowboyLassoPlayerHorseRefID();
	bool CowboyLassoDismounting();
	bool CowboyLassoIsHorse(Actor* actor);
	bool CowboyLassoIsNonHorseVehicle(Actor* actor);
	bool CowboyLassoIsMountedRider(UInt32 actorRefID);
	bool CowboyLassoEjectRider(UInt32 actorRefID, const NiVector3& pullToward);
	bool CowboyLassoHostileOrCombat(Actor* actor);
	SceneQueries::Context CowboyLassoSceneContext();
	void CowboyLassoShowPrompt(TESObjectREFR* target, const char* verb, const char* name);
}
