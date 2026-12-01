#ifndef HORSE_PRESENCE_TEST
#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "HorseAppearance.h"
#include "HorseOwnership.h"
#include "HorseSocial.h"
#include "HorseCamp.h"
#include "HorseStandingGround.h"
#include "HorseLantern.h"
#include "HorseJourney.h"
#include "Config.h"
#include "RideApi.h"
#include "SceneApi.h"
#include "MapIcons.h"
#include "Log.h"
#endif
#include "HorsePresence.h"
#include "HorseMovementTrace.h"

namespace Drivables
{
	extern Config s_cfgGlobal;
}

namespace Drivables::HorsePresence
{
	static float s_poll = 0;
	static unsigned s_generation = 0;
	static bool s_updating = false;

	static Actor* Resolve(UInt32 refID)
	{
		TESForm* form = refID ? LookupForm(refID) : nullptr;
		if (!form || !form->IsActor()) return nullptr;
		Actor* horse = (Actor*)form;
		return !horse->IsDeleted() && horse->baseForm
			&& HorseAppearance::IsBase(horse->baseForm->refID) ? horse : nullptr;
	}

	void Reset()
	{
		++s_generation;
		HorseMovementTrace::Reset();
		MapIcons::SetHorse(0);
		HorseSocial::Reset();
		HorseCamp::Reset();
		HorseStandingGround::Reset();
		HorseLantern::Reset();
		s_poll = 0;
	}

	static void UpdateMarker(UInt32 desired)
	{
		Actor* horse = Resolve(desired);
		bool shown = horse && !horse->GetDead() && !horse->GetDisabled() && GetPlayerVehicle() != desired;
		MapIcons::SetHorse(shown ? desired : 0);
	}

	void Update(float dt, bool gameplay)
	{
		if (s_updating) return;
		struct Guard { Guard() { s_updating = true; } ~Guard() { s_updating = false; } } guard;
		HorseMovementTrace::Update(dt, gameplay);
		if (!gameplay || !std::isfinite(dt) || dt <= 0) HorseJourney::Pause();
		if (!std::isfinite(dt) || dt <= 0 || !gameplay) return;
		unsigned epoch = s_generation;
		HorseSocial::Update(dt, gameplay);
		if (epoch != s_generation) return;
		s_poll += dt < 0.1f ? dt : 0.1f;
		if (s_poll < 0.25f) return;
		s_poll = 0;
		UInt32 active = HorseOwnership::ActiveHorseRefID();
		UpdateMarker(s_cfgGlobal.horseMapMarker ? active : 0);
	}
}
