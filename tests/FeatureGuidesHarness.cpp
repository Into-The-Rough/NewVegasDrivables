#include "src/FeatureGuides.h"
#include "dynamics/DeckSlope.h"
#include "drivables/Hints.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <strings.h>

#define _stricmp strcasecmp
using UInt8 = uint8_t;
using UInt32 = uint32_t;

enum Control {
	eCtrlID_Forward,
	eCtrlID_Backward,
	eCtrlID_AimBlock,
	eCtrlID_Attack,
	eCtrlID_Activate,
	eCtrlID_Grab,
	eCtrlID_Jump,
	eCtrlID_Crouch
};

unsigned world, readMask, bed, inventoryChecks, glider, learnedTurns;
bool flying, suit, pack, rope, ridingTrain, passenger, garage, loading, moving, messageOpen;
bool answered = true, enabled = true;

void Log(const char*, ...) {}

struct TESForm { unsigned refID; } item{1};

struct MessageMenu {
	static bool Get() { return messageOpen; }
};

struct {
	struct { bool supportedState = true; } surfaceInfo;
} controller;

struct Process {
	struct Entry { TESForm* type = &item; } entry;

	Entry* GetWeaponInfo() { return rope ? &entry : nullptr; }

	auto* GetCharacterController() { return &controller; }

	bool GetKnockedState() { return false; }
} process;

class PlayerCharacter {
public:
	Process* baseProcess = &process;
	bool actorMover = true;

	bool GetDead() { return false; }

	bool IsPlayerSwimming() { return false; }

	int GetItemCount(TESForm*)
	{
		++inventoryChecks;
		return pack;
	}
} player;

namespace Drivables {
	unsigned SpawnedActorWorld() { return world; }

	bool SaveLoadWindowOpen() { return loading; }

	TESForm* LookupForm(unsigned) { return &item; }

	namespace Hints {
		void Used(const char* id)
		{
			assert(!strcmp(id, "deck.turnround"));
			++learnedTurns;
		}

		unsigned ReadGuides() { return readMask; }

		bool Still() { return !moving; }

		void CompleteGuide(unsigned mask) { readMask |= mask; }

		bool ChoiceAnswered() { return answered; }

		bool Enabled() { return enabled; }

		void ControlLabel(uint8_t control, char (&out)[48], bool pad)
		{
			static const char* keys[] = {"I", "K", "AIM", "FIRE", "USE", "GRAB", "JUMP", "SNEAK"};
			strcpy(out, pad ? "PAD" : keys[control]);
		}

		void RideLabel(RideControls::Ride ride, RideControls::Action action, char (&out)[48], bool pad)
		{
			if (ride == RideControls::Ride::Skateboard) {
				if (action == RideControls::Action::MoveLeft) strcpy(out, pad ? "LEFT STICK LEFT" : "J");
				else if (action == RideControls::Action::MoveRight) strcpy(out, pad ? "LEFT STICK RIGHT" : "L");
				else assert(false);
			} else strcpy(out, pad ? "RB" : "KEY");
		}
	}

	namespace TrainCab {
		bool Active() { return ridingTrain; }

		bool IsPassenger() { return passenger; }
	}

	namespace ScrapyardCrusher {
		unsigned VehicleOnBed() { return bed; }
	}

	namespace PluginFiles {
		unsigned FullIndex(const char*) { return 1; }
	}

	namespace HorseMount {
		bool ActionActive() { return false; }
	}

	namespace HorseCommandMenu {
		bool IsOpen() { return false; }
	}

	namespace KitPage {
		bool IsOpen() { return garage; }
	}

	namespace HordeChallenge {
		bool Active() { return false; }
	}

	namespace CowboyLasso {
		bool Active() { return false; }

		bool IsLassoWeapon(unsigned id) { return id == item.refID; }
	}

	namespace HangGlider {
		constexpr unsigned kPackItemBase = 2;

		unsigned Piloted() { return glider; }
	}

	namespace WingsuitRuntime {
		bool Active() { return flying; }

		bool Equipped() { return suit; }
	}
}

#include "Guides.inc"

int main()
{
	using namespace Drivables::FeatureGuides;
	Drivables::Hints::Inputs in;
	in.calm = true;
	unsigned ride = 0;
	const char* parts = "";
	auto tick = [&](unsigned frames = 15) {
		for (unsigned i = 0; i < frames; ++i) Update(in, &player, ride, parts, 0.1f);
	};
	auto show = [&](Guide guide) {
		tick();
		assert(Pending());
		auto* card = Open(false);
		assert(card && !strcmp(card->title, Title(guide)) && Active() && !Pending());
	};
	auto accept = [&](Guide guide) {
		show(guide);
		Dismiss(true, false);
		Dismiss(false, false);
		assert(!Active() && (readMask & Bit(guide)));
	};
	assert(Count == 9 + DRIVABLES_RAIL);
	assert(Bit(SkateRamp) == (1u << 9));
#if DRIVABLES_RAIL
	assert(Bit(Train) == (1u << 8));
#endif
	for (unsigned i = 0; i < Count; ++i) {
		for (bool pad : {false, true}) {
			Card card;
			Describe(i, pad, card);
			assert(*card.title && *card.text && strlen(card.text) < 400);
			if (i == Wingsuit) assert(!strstr(card.text, "reserve") && strstr(card.text, "release"));
			if (i == Wingsuit && !pad) assert(strstr(card.text, "Hold K") && strstr(card.text, "Hold I") && strstr(card.text, "JUMP again folds"));
			if (i == Glider && pad) assert(strstr(card.text, "RB"));
			if (i == Crusher) {
				assert(strstr(card.text, "accepted vehicles together") && strstr(card.text, "boots"));
				assert(strstr(card.text, "standing on the bed or riding") && strstr(card.text, "killed"));
			}
			if (i == Crusher) assert(strstr(card.text, "Skipped vehicles and their occupants are spared"));
			if (i == Customise) assert(strstr(card.text, "beside your own parked car"));
			if (i == SkateRamp) {
				assert(strstr(card.text, pad ? "LEFT STICK LEFT or LEFT STICK RIGHT" : "J or L"));
				assert(strstr(card.text, "kickturn 180") && strstr(card.text, "backwards"));
			}
			if (i == Flea) assert(strstr(card.text, "ATOMGLAS"));
		}
	}
	assert(!readMask);
	suit = pack = rope = true;
	accept(Wingsuit);
	tick(100);
	assert(!Pending() && readMask == Bit(Wingsuit));
	moving = true;
	tick();
	moving = false;
	accept(Glider);
	tick(100);
	assert(!Pending());
	moving = true;
	tick();
	moving = false;
	accept(Lasso);
	++world;
	readMask = 0;
	pack = rope = false;
	suit = true;
	enabled = false;
	tick();
	assert(!Pending());
	answered = false;
	tick();
	assert(AskFirst() && !Pending());
	tick();
	assert(!Pending());
	answered = enabled = true;
	flying = true;
	tick();
	assert(!Pending());
	flying = false;
	controller.surfaceInfo.supportedState = false;
	tick();
	assert(!Pending());
	controller.surfaceInfo.supportedState = true;
	moving = true;
	tick();
	assert(!Pending());
	moving = false;
	tick(3);
	assert(!Pending());
	show(Wingsuit);
	in.fighting = true;
	tick();
	assert(!Active() && !readMask);
	in.fighting = false;
	show(Wingsuit);
	Dismiss(false, true);
	tick();
	assert(!Pending() && !readMask);
	suit = false;
	tick();
	suit = true;
	accept(Wingsuit);
	tick();
	assert(!Pending());
	inventoryChecks = 0;
	pack = true;
	tick(23);
	assert(inventoryChecks >= 2 && inventoryChecks <= 3);
	show(Glider);
	in.calm = false;
	pack = false;
	Dismiss(false, false);
	tick();
	in.calm = true;
	tick();
	assert(!Pending());
	pack = true;
	tick(20);
	show(Glider);
	++world;
	Dismiss(true, false);
	assert(!(readMask & Bit(Glider)));
	accept(Glider);
	rope = true;
	loading = true;
	tick();
	assert(!Pending());
	loading = false;
	accept(Lasso);
	in.riding = true;
	in.horseRefID = ride = 4;
	strcpy(in.mountNoun, "brahmin");
	accept(Brahmin);
	strcpy(in.mountNoun, "bighorner");
	accept(Bighorner);
	in.horseRefID = 0;
	parts = "chryslus.flea:body";
	in.inRace = true;
	tick();
	assert(!Pending());
	in.inRace = false;
	accept(Flea);
	bed = ride;
	assert(!CrusherReminder(ride));
	accept(Crusher);
	assert(CrusherReminder(ride) && !CrusherReminder(0) && !CrusherReminder(ride + 1));
	bed = 0;
	assert(!CrusherReminder(ride));
	bed = ride;
	assert(CrusherReminder(ride));
	assert(!Open(false, true));
	garage = true;
	assert(Open(false, true));
	Dismiss(true, false);
	assert(!Open(false, true));
#if DRIVABLES_RAIL
	bed = ride = 0;
	in.riding = false;
	ridingTrain = passenger = true;
	tick();
	assert(!Pending());
	passenger = false;
	accept(Train);
#endif
	ridingTrain = false;
	bed = 0;
	parts = "";
	in.riding = true;
	in.ride = Drivables::RideControls::Ride::Skateboard;
	ride = 8;
	tick();
	assert(!Pending());
	DeckSlope::TurnInput slope;
	slope.grounded = true;
	slope.noseZ = 0.5f;
	slope.speed = 4;
	moving = true;
	ObserveRamp(slope);
	tick(1);
	assert(Pending());
	auto* ramp = Open(true);
	assert(ramp && !strcmp(ramp->title, Title(SkateRamp)));
	in.calm = false;
	tick();
	assert(Active());
	Dismiss(true, false);
	in.calm = true;
	tick();
	assert(!Pending() && readMask == AllGuides() && learnedTurns == 1);

	++world;
	readMask = 1u << 8;
	enabled = false;
	inventoryChecks = 0;
	tick();
	slope.noseZ = 0.0f;
	ObserveRamp(slope);
	slope.noseZ = -0.5f;
	ObserveRamp(slope);
	slope.noseZ = DeckSlope::kTurnSlope;
	slope.speed = -2;
	ObserveRamp(slope);
	slope.speed = 0;
	ObserveRamp(slope);
	slope.speed = 4;
	slope.grounded = false;
	ObserveRamp(slope);
	slope.grounded = true;
	slope.blocked = true;
	ObserveRamp(slope);
	tick();
	assert(!Pending());
	slope.blocked = false;
	in.calm = false;
	ObserveRamp(slope);
	tick(1);
	assert(!Pending() && !Open(false));
	slope.noseZ = 0;
	ObserveRamp(slope);
	tick();
	assert(!Pending());
	in.calm = true;
	messageOpen = true;
	tick();
	assert(!Pending());
	messageOpen = false;
	in.fighting = true;
	tick();
	assert(!Pending());
	in.fighting = false;
	tick(1);
	assert(Pending() && !Open(false, true));
	show(SkateRamp);
	slope.noseZ = DeckSlope::kTurnSlope;
	ObserveRamp(slope);
	Dismiss(false, true);
	ObserveRamp(slope);
	tick();
	assert(!Pending() && !(readMask & Bit(SkateRamp)) && learnedTurns == 1);
	slope.noseZ = 0;
	ObserveRamp(slope);
	slope.noseZ = DeckSlope::kTurnSlope;
	ObserveRamp(slope);
	tick(1);
	assert(Pending() && !Open(false, true));
	++world;
	tick();
	assert(!Pending());
	ObserveRamp(slope);
	in.riding = false;
	in.ride = Drivables::RideControls::Ride::OnFoot;
	ride = 0;
	controller.surfaceInfo.supportedState = false;
	tick();
	assert(!Pending());
	controller.surfaceInfo.supportedState = true;
	moving = false;
	accept(SkateRamp);
	assert(!enabled && !inventoryChecks && !Open(false, true));
	++world;
	tick();
	in.riding = true;
	in.ride = Drivables::RideControls::Ride::Skateboard;
	ride = 9;
	ObserveRamp(slope);
	tick();
	assert(!Pending() && readMask == ((1u << 8) | Bit(SkateRamp)));
	++world;
	readMask = 0;
	enabled = true;
	moving = true;
	tick();
	assert(Open(false, true));
	in.calm = false;
	ObserveRamp(slope);
	tick();
	assert(Active() && !Pending());
	Dismiss(true, false);
	in.calm = true;
	tick(1);
	assert(Pending());
	accept(SkateRamp);
	assert(readMask == (Bit(Customise) | Bit(SkateRamp)));

	++world;
	readMask = 0;
	answered = enabled = false;
	tick();
	slope.speed = 0.3f;
	ObserveRamp(slope);
	tick(1);
	assert(Pending() && !AskFirst() && Open(false));
	in.airborne = true;
	tick(1);
	assert(!Active() && !readMask);
	in.airborne = false;
	tick(1);
	assert(Pending());
	accept(SkateRamp);
	assert(!answered && !enabled);
	puts("PASS guide consent, bindings, triggers, interruption, persistence and replay");
}
