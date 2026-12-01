#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameData.h"
#include "ArenaLights.h"
#include "HeadlightRuntime.h"
#include "SceneApi.h"
#include "Racing.h"
#include "Log.h"

namespace Drivables::ArenaLights {
	//the thunderdome and the marker its light masts hang off, at these ids in New Vegas Drivables.esm
	static constexpr unsigned kWorld = 0x030801, kSwitch = 0x030F03;
	static constexpr float kCheckSeconds = 1.0f;
	static float s_wait = 0;

	static void Set(TESObjectREFR* marker, bool lit)
	{
		//native queues propagate enable parents, the sdk has no matching primitive
		if (marker->GetDisabled() != lit) return;
		CdeclCall<void>(0x5AA5D0, marker);
		if (lit) CdeclCall<void>(0x5AA580, marker);
		else CdeclCall<void>(0x5AA500, marker, false);
		Log("arena lights: %s", lit ? "on" : "off");
	}

	void Update(float dt)
	{
		s_wait -= dt;
		if (s_wait > 0) return;
		s_wait = kCheckSeconds;
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		if (!player || !player->parentCell || !player->parentCell->worldSpace) return;
		if (player->parentCell->worldSpace->refID != Racing::ResolveForm("New Vegas Drivables.esm", kWorld)) return;
		TESForm* form = LookupForm(Racing::ResolveForm("New Vegas Drivables.esm", kSwitch));
		if (!form || !form->GetIsReference()) return;
		auto marker = (TESObjectREFR*)form;
		if (!marker->IsDeleted()) Set(marker, AutomaticHeadlightsWanted(player));
	}
}
