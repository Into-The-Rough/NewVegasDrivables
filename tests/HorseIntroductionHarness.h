#pragma once
#include "drivables/Hints.h"
#include "drivables/HintsPolicy.h"
#include "src/HorseIntroduction.h"
#include "src/HorseIntroductionPolicy.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>

static bool enabled = true, still = true, pad = false, wheel = false, mounting = false;
static bool action = false, petting = false, horde = false, untamed = false;
static bool hostile = false, changeWorld = false, nativeMenu = false, choice = false;
static unsigned completed = 0, world = 1;
static std::string learned;

struct TESForm {
	uint32_t refID = 12;
	bool actor = true;
	bool IsActor() { return actor; }
};

struct Actor : TESForm {
	bool isInCombat = false, dead = false, knocked = false, deleted = false;
	bool GetDead() { return dead; }
	bool GetHasKnockedState() { return knocked; }
	bool IsDeleted() { return deleted; }
};

static Actor horse;

struct MessageMenu {
	static MessageMenu* Get() { return nativeMenu ? reinterpret_cast<MessageMenu*>(1) : nullptr; }
};

static TESForm* LookupForm(unsigned id) { return id == horse.refID ? &horse : nullptr; }

namespace Drivables::Hints {
	bool Enabled() { return enabled; }
	bool ChoicePending() { return choice; }
	bool Still() { return still; }
	unsigned HorseGuides() { return completed; }
	void CompleteHorseGuide(unsigned guides) { completed |= guides; }
	void Used(const char* id) { learned = id; }
	void MenuLabel(char (&out)[48], bool controller) { std::snprintf(out, sizeof(out), "%s", controller ? "L3 + R3" : "F8"); }
	void KeyLabel(RideControls::Action, char (&out)[48], bool controller) { std::snprintf(out, sizeof(out), "%s", controller ? "LB" : "MOUSE 4"); }
}

namespace Drivables::RideControls {
	bool PadUsedLast() { return pad; }
}

namespace Drivables::HorseCommandMenu {
	bool IsOpen() { return wheel; }
}

namespace Drivables::WildHorses {
	bool Untamed(unsigned) { return untamed; }
}

namespace Drivables::HordeChallenge {
	bool Active() { return horde; }
}

namespace HorseMount {
	bool ActionActive() { return action; }
}

namespace Drivables {
	unsigned SpawnedActorWorld() { return world; }
	bool HorseCareMounting() { return mounting; }
	unsigned HorsePettingRefID() { return petting ? horse.refID : 0; }
	bool LivingMountHostile(Actor*)
	{
		if (changeWorld) ++world;
		return hostile;
	}
}
