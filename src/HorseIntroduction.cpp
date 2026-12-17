#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameUI.h"
#include "drivables/Hints.h"
#include "drivables/HintsPolicy.h"
#include "drivables/RideControls.h"
#include "drivables/SceneApi.h"
#include "drivables/HorseCareAccess.h"
#include "drivables/HorseCommandMenu.h"
#include "drivables/HorseMount.h"
#include "drivables/HorsePetting.h"
#include "drivables/HordeChallenge.h"
#include "drivables/SpawnRetirement.h"
#include "drivables/WildHorses.h"
#include "HorseIntroduction.h"
#include "HorseIntroductionPolicy.h"
#include <cstdio>

namespace Drivables::HorseIntroduction {
	using namespace HorseIntroductionPolicy;
	static_assert(HintsPolicy::kHorseGuideCards[0].guide == Steering && HintsPolicy::kHorseGuideCards[1].guide == Stable
		&& HintsPolicy::kHorseGuideCards[2].guide == Commands);

	static Runtime s_runtime;
	static bool s_pending = false, s_showing = false, s_acknowledged = false;
	static char s_body[1024];

	bool Pending() { return s_pending && s_runtime.world == SpawnedActorWorld(); }

	bool Active() { return s_showing && s_runtime.world == SpawnedActorWorld(); }

	const char* Open()
	{
		if (!Pending()) return nullptr;
		s_pending = false;
		s_showing = true;
		s_runtime.blocked = true;
		bool pad = RideControls::PadUsedLast();
		char menu[48], look[48];
		Hints::MenuLabel(menu, pad);
		Hints::KeyLabel(RideControls::Action::FreeLook, look, pad);
		const char* steering = pad ? "the left stick steers" : "the movement keys steer";
		snprintf(s_body, sizeof(s_body), "Your mount turns toward where you look while your weapon is holstered. Hold %s to look around without turning. With a weapon drawn, %s and looking never turns your mount.\n\nPrefer that all the time? Open %s, go to the SETTINGS tab and the MOUNTS category, turn Mount view steering off and press APPLY.",
			look, steering, menu);
		return s_body;
	}

	void Dismiss(Reason reason)
	{
		if (Active()) {
			if (reason == Reason::Acknowledged) s_acknowledged = true;
			if (reason == Reason::Postponed) s_runtime.postponed = true;
		}
		s_pending = s_showing = false;
	}

	void CommandsUsed() { Hints::CompleteHorseGuide(Commands); }

	void StableRegistered() { Hints::CompleteHorseGuide(Stable); }

	void Update(const Hints::Inputs& in, float dt)
	{
		uint32_t world = SpawnedActorWorld();
		if (world != s_runtime.world) s_pending = s_showing = s_acknowledged = false;
		if (s_acknowledged) Hints::CompleteHorseGuide(Steering);
		s_acknowledged = false;
		if (s_showing) {
			if (!in.riding || in.fighting || in.inRace || in.inTrouble || !Hints::Enabled()) Dismiss(Reason::Interrupted);
			return;
		}

		Frame frame;
		frame.world = world;
		frame.completed = Hints::HorseGuides();
		frame.riding = in.riding;
		frame.mount = in.riding ? in.horseRefID : 0;
		frame.viewSteer = in.viewSteer;
		frame.moving = !Hints::Still();
		frame.safe = Hints::Enabled() && !Hints::ChoicePending() && !(frame.completed & Steering)
			&& in.riding && in.viewSteer && in.calm && !in.fighting && !in.inRace && !in.airborne && !in.inTrouble
			&& !MessageMenu::Get() && !HorseCommandMenu::IsOpen() && !HorseCareMounting()
			&& !HorseMount::ActionActive() && !HorsePettingRefID() && !HordeChallenge::Active();
		if (frame.safe) {
			TESForm* form = LookupForm(in.horseRefID);
			Actor* horse = form && form->IsActor() ? static_cast<Actor*>(form) : nullptr;
			if (horse && !horse->IsDeleted() && !horse->GetDead() && !horse->GetHasKnockedState()
				&& !horse->isInCombat && !WildHorses::Untamed(horse->refID)) {
				frame.horse = horse->refID;
				//hostility evaluates perks, no actor pointer survives that call
				if (LivingMountHostile(horse) || world != SpawnedActorWorld()) frame.horse = 0;
			}
		}
		if (!frame.safe || frame.moving || frame.horse != s_runtime.horse) s_pending = false;
		//keep the stop through menus so dismissing cannot immediately reopen the panel
		if (!frame.safe) frame.horse = s_runtime.horse;
		if (HorseIntroductionPolicy::Update(s_runtime, frame, dt) == Steering) s_pending = true;
	}
}
