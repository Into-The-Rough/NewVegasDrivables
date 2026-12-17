#include "../drivables/HintsPolicy.h"
#include "../src/HorseIntroductionPolicy.h"

#include <cstdio>

using namespace Drivables::HintsPolicy;
using Drivables::RideControls::DefaultLayout;
using Drivables::RideControls::Layout;
using RideMode = Drivables::RideControls::Mode;
namespace RC = Drivables::RideControls;

static int failures = 0;

static void Check(bool ok, const char* name)
{
	printf("%s %s\n", ok ? "PASS" : "FAIL", name);
	if (!ok) failures++;
}

static uint64_t Present(Ride ride)
{
	uint64_t mask = 0;
	for (RideMode mode : { RideMode::Riding, RideMode::WeaponDrawn }) {
		Layout layout = DefaultLayout(ride, mode);
		for (unsigned i = 0; i < RC::kActionCount; i++) if (layout.present[i]) mask |= 1ull << i;
	}
	return mask;
}

static Frame Riding(Ride ride, uint64_t states)
{
	Frame frame;
	frame.ride = ride;
	if (ride == Ride::Horse) frame.mountAbilities = kNeedCare | kNeedKick | kNeedRear | kNeedJump | kNeedGaitLadder | kNeedBond;
	frame.states = states;
	frame.calm = true;
	frame.available = Present(ride);
	return frame;
}

static int Run(Runtime& runtime, Progress& progress, const Settings& settings, const Frame& frame, float seconds)
{
	Output out;
	for (float t = 0; t < seconds; t += 0.05f) out = Update(runtime, progress, settings, frame, 0.05f);
	return out.card;
}

static bool Is(int card, const char* id) { return card >= 0 && !strcmp(kHints[card].id, id); }

static void PadBinds(uint8_t (&binds)[28])
{
	for (uint8_t& bind : binds) bind = 0xFF;
	binds[RC::kAttack] = RC::kPadRT; binds[RC::kActivate] = RC::kPadA; binds[RC::kAimBlock] = RC::kPadLT;
	binds[RC::kReadyItem] = RC::kPadX; binds[RC::kCrouch] = RC::kPadL3; binds[RC::kJump] = RC::kPadY;
	binds[RC::kTogglePOV] = RC::kPadR3; binds[RC::kMenuMode] = RC::kPadB;
}

//what the pad reaches on a ride layout, as the runtime feeds Frame.available while the pad is in use
static uint64_t PadAvailable(Ride ride, RideMode mode)
{
	uint8_t binds[28];
	PadBinds(binds);
	Layout layout = DefaultLayout(ride, mode);
	uint8_t codes[RC::kActionCount];
	uint64_t present = 0;
	for (unsigned i = 0; i < RC::kActionCount; i++) {
		codes[i] = layout.present[i] ? RC::ResolvePad(layout.pad[i], binds) : (uint8_t)RC::kPadNone;
		if (layout.present[i]) present |= 1ull << i;
	}
	return present & PadReachable(ride, codes);
}

static bool Label(const char* label, const char* want) { return label && !strcmp(label, want); }

static bool AlertShown(const Output& out, const char* id)
{
	for (unsigned i = 0; i < out.alertCount; i++) if (Is(out.alerts[i], id)) return true;
	return false;
}

int main()
{
	Settings settings;

	{
		Runtime runtime;
		Progress progress;
		progress.mode = HintMode::On;
		Frame bike = Riding(Ride::Motorbike, Bit(State::OnRide) | Bit(State::FuelLow));
		int fuel = Find("any.fuel");
		Check(Run(runtime, progress, settings, bike, 3.5f) == fuel, "low fuel tip starts on a bike");
		Check(Run(runtime, progress, settings, bike, 4.2f) == fuel, "low fuel tip stays for nearly five seconds");
		Check(Run(runtime, progress, settings, bike, .5f) != fuel, "low fuel tip expires at five seconds even when still low");
		Progress loaded;
		loaded.mode = HintMode::On;
		LoadLists(loaded, SaveLearned(progress).c_str(), SaveShown(progress).c_str());
		Runtime later;
		Settings many = settings;
		many.maxShows = 20;
		Frame car = Riding(Ride::Car, bike.states);
		Check(loaded.shown[fuel] == 1 && !Eligible(later, loaded, many, car, fuel),
			"low fuel tip stays dismissed across reloads and vehicles");
	}

	{
		Runtime runtime;
		Progress progress;
		progress.mode = HintMode::On;
		Frame car = Riding(Ride::Car, Bit(State::OnRide) | Bit(State::FuelLow));
		Check(Is(Run(runtime, progress, settings, car, 3.5f), "any.fuel"), "low fuel tip starts on a car");
		Check(FuelLow(.24f, .25f) && FuelLow(.24f, .24f) && !FuelLow(.25f, .26f), "low fuel starts below a quarter tank");
		if (!FuelLow(.20f, .10f)) car.states &= ~Bit(State::FuelLow);
		Check(!Is(Update(runtime, progress, settings, car, .01f).card, "any.fuel"), "refuelling ends the low fuel tip on the next frame");
	}

	{
		Settings legacy;
		legacy.cardSeconds = 20;
		auto duration = [&](Frame frame, const char* id) {
			Runtime runtime;
			Progress progress;
			progress.mode = HintMode::On;
			int frames = 0;
			for (int n = 0; n < 300; ++n) {
				Output out = Update(runtime, progress, legacy, frame, .05f);
				if (Is(out.card, id) || AlertShown(out, id)) ++frames;
			}
			return frames;
		};
		int basic = duration(Riding(Ride::Car, Bit(State::OnRide)), "car.drive");
		int contextual = duration(Riding(Ride::Horse, Bit(State::OnRide) | Bit(State::NearDoor)), "horse.door");
		Check(basic >= 159 && basic <= 161 && contextual >= 99 && contextual <= 101,
			"legacy twenty-second profiles use eight-second lessons and five-second situations");
		int cleaner = duration(Riding(Ride::Industrial, Bit(State::Cleaner)), "cleaner.brush");
		int travel = duration(Riding(Ride::Industrial, Bit(State::LoaderTravel)), "loader.travel");
		Check(cleaner >= 99 && cleaner <= 101 && travel >= 99 && travel <= 101,
			"industrial travel prompts time out even while driving");
	}

	{
		for (State state : {State::HorseTired, State::NearDoor, State::InTrouble, State::PassengerDriver}) {
			Runtime runtime;
			Progress progress;
			bool passenger = state == State::PassengerDriver;
			progress.mode = passenger ? HintMode::Off : HintMode::On;
			Frame frame = Riding(passenger ? Ride::OnFoot : state == State::InTrouble ? Ride::Car : Ride::Horse, Bit(state));
			int i = Run(runtime, progress, settings, frame, 3.5f);
			frame.states = 0;
			Check(i >= 0 && kHints[i].state == state && Update(runtime, progress, settings, frame, .05f).card < 0,
				"contextual advice clears when its condition ends without changing rides");
		}
	}

	{
		Runtime runtime;
		Progress progress;
		progress.mode = HintMode::On;
		Frame car = Riding(Ride::Car, Bit(State::TrailerNear));
		auto next = [&]() { return Update(runtime, progress, settings, car, .05f); };
		Check(AlertShown(next(), "car.hitch"), "hitch advice appears near a trailer");
		car.states = Bit(State::TrailerHitched);
		Output latched = next();
		Check(AlertShown(latched, "car.unhitch") && !AlertShown(latched, "car.hitch"), "hitch and unhitch instructions never overlap");
		car.states |= Bit(State::CrusherBed) | Bit(State::TyreFlat);
		Output busy = next();
		Check(AlertShown(busy, "crusher.exit") && AlertShown(busy, "car.flat") && !AlertShown(busy, "car.unhitch"),
			"exit and tyre warnings outrank unhitch advice");
		for (int i = 0; i < 110; ++i) busy = next();
		Check(AlertShown(busy, "crusher.exit") && !AlertShown(busy, "car.flat") && AlertShown(busy, "car.unhitch"),
			"unhitch resumes when the tyre advice expires");
		for (int i = 0; i < 120; ++i) busy = next();
		Check(busy.alertCount == 1 && AlertShown(busy, "crusher.exit"), "unhitch times out and the crusher warning remains");
		car.states = Bit(State::TrailerHitched);
		car.calm = false;
		next();
		car.calm = true;
		Check(!AlertShown(next(), "car.unhitch"), "opening a menu does not restart expired instructions");
		car.states = 0;
		next();
		car.states = Bit(State::TrailerHitched);
		Check(AlertShown(next(), "car.unhitch"), "a new hitch can teach unhitching again");
	}

	{
		Runtime runtime;
		Progress progress;
		progress.mode = HintMode::On;
		Frame plane = Riding(Ride::Plane, Bit(State::OnRide));
		int initial = Run(runtime, progress, settings, plane, 3.5f);
		float elapsed = runtime.age;
		plane.feedback = true;
		Check(initial >= 0 && Run(runtime, progress, settings, plane, 9) < 0 && runtime.age == elapsed,
			"earned feedback pauses routine tips");
		plane.states |= Bit(State::Bailout);
		progress.learned[Find("air.bailout")] = true;
		for (int i = 0; i < 600; ++i) Update(runtime, progress, settings, plane, .05f);
		Check(AlertShown(Update(runtime, progress, settings, plane, .05f), "air.bailout"), "aircraft emergency stays ahead of earned feedback");
		plane.states = Bit(State::Stopped) | Bit(State::OnRide);
		plane.feedback = false;
		Output landed = Update(runtime, progress, settings, plane, .05f);
		Check(!landed.alertCount && landed.card == initial && progress.shown[initial] == 1,
			"landing clears the emergency and resumes the lesson without counting another showing");
	}

	{
		Runtime runtime;
		Progress progress;
		progress.mode = HintMode::Off;
		Frame seat = Riding(Ride::OnFoot, Bit(State::PassengerKillCam));
		auto skip = [&]() { return AlertShown(Update(runtime, progress, settings, seat, .05f), "seat.killcam"); };
		seat.calm = false;
		Check(!skip(), "no passenger prompt behind a menu");
		seat.calm = true;
		Check(skip(), "passenger skip remains available with ordinary tips off");
		MarkLearned(progress, runtime, (unsigned)Find("seat.killcam"));
		Check(!skip(), "using passenger skip retires the prompt");
	}

	bool unique = true;
	for (unsigned i = 0; i < kHintCount; i++)
		for (unsigned j = i + 1; j < kHintCount; j++) if (!strcmp(kHints[i].id, kHints[j].id)) unique = false;
	Check(unique, "hint ids are unique");

	bool tokens = true;
	for (const Hint& hint : kHints)
		for (bool pad : {false, true})
			for (const char* open = strchr(Text(hint, pad), '{'); open; open = strchr(open + 1, '{')) {
				const char* name = open + 1 + (open[1] == '@');
				const char* close = strchr(name, '}');
				size_t length = close ? (size_t)(close - name) : 0;
				bool special = false;
				for (const char* control : {"mount", "Menu", "Pitch", "Activate", "Forward", "Back", "Left", "Right", "Ready", "Sneak"})
					special |= length == strlen(control) && !strncmp(name, control, length);
				if (!close || (!special && ActionNamed(name, length) == Action::Count)) {
					printf("  bad token in %s\n", hint.id);
					tokens = false;
				}
			}
	Check(tokens, "card tokens resolve to actions, mount names, Menu, Pitch or game controls");

	bool reachable = true;
	for (unsigned i = 0; i < kHintCount; i++) {
		const Hint& hint = kHints[i];
		if (hint.scope >= RC::kRideCount || hint.scope == (uint8_t)Ride::OnFoot || hint.state == State::AfterRide) continue;
		uint64_t needs = TextActions(hint.text);
		if (hint.learn != kEvent) needs |= 1ull << (unsigned)hint.learn;
		if (needs & ~Present((Ride)hint.scope)) {
			printf("  %s names an action its ride layout lacks\n", hint.id);
			reachable = false;
		}
	}
	Check(reachable, "every ride hint's actions exist in that ride's layout");

	{
		Runtime runtime; Progress progress; progress.mode = HintMode::On;
		Frame car = Riding(Ride::Car, Bit(State::OnRide) | Bit(State::Stopped));
		Check(Run(runtime, progress, settings, car, 1.0f) < 0, "nothing shows before the ride settles");
		int card = Run(runtime, progress, settings, car, 2.5f);
		Check(Is(card, "car.drive"), "the car's basic comes first");
		car.pressed[(unsigned)Action::MoveForward] = true;
		Output out = Update(runtime, progress, settings, car, 0.05f);
		car.pressed[(unsigned)Action::MoveForward] = false;
		Check(out.ticked && out.learnedNow && progress.learned[Find("car.drive")], "using the feature ticks and learns it");
		Check(Run(runtime, progress, settings, car, 1.2f) < 0, "a ticked card slides out");
		card = Run(runtime, progress, settings, car, 2.0f);
		Check(Is(card, "any.camera"), "the camera tutorial follows the basic driving card");
		car.pressed[(unsigned)Action::Camera] = true;
		out = Update(runtime, progress, settings, car, 0.05f);
		Check(out.ticked && progress.learned[Find("any.camera")], "changing camera completes its tutorial card");
	}

	{
		Runtime runtime; Progress progress; progress.mode = HintMode::On;
		Frame car = Riding(Ride::Car, Bit(State::OnRide) | Bit(State::Moving) | Bit(State::Night));
		Check(Is(Run(runtime, progress, settings, car, 3.5f), "any.lights"), "a situation hint jumps the queue");
	}

	{
		Runtime runtime; Progress progress;
		Frame bike = Riding(Ride::Motorbike, Bit(State::OnRide) | Bit(State::Moving));
		bike.pressed[(unsigned)Action::MoveForward] = true;
		Update(runtime, progress, settings, bike, 0.05f);
		Check(progress.learned[Find("moto.drive")], "features used before the choice are learned");
		Check(!progress.learned[Find("moto.pitch")], "a state-bound hint needs its state when used");
		bike.states |= Bit(State::InAir);
		Update(runtime, progress, settings, bike, 0.05f);
		Check(!progress.learned[Find("moto.pitch")], "airborne throttle does not count as a lean");
		bike.pressed[(unsigned)Action::MoveForward] = false;
		bike.pressed[(unsigned)Action::AirLeanForward] = true;
		Update(runtime, progress, settings, bike, 0.05f);
		Check(progress.learned[Find("moto.pitch")], "pitch counts once in the air");
		bike.pressed[(unsigned)Action::AirLeanForward] = false;
		Check(Label(PadLabel(Ride::Motorbike, Action::AirLeanForward, RC::kPadNone), "LEFT STICK UP")
				&& Label(PadLabel(Ride::Motorbike, Action::AirLeanBack, RC::kPadNone), "LEFT STICK DOWN"),
			"motorcycle pitch hints name the stick independently of the triggers");
		Check(Run(runtime, progress, settings, bike, 10.0f) < 0, "no cards until hints are switched on");
	}

	{
		Runtime runtime; Progress progress; progress.mode = HintMode::On;
		Frame car = Riding(Ride::Car, Bit(State::OnRide) | Bit(State::Moving));
		int first = Run(runtime, progress, settings, car, 3.5f);
		Run(runtime, progress, settings, car, settings.cardSeconds + 2.0f);
		bool again = false;
		for (int i = 0; i < 200; i++) { int card = Run(runtime, progress, settings, car, 1.0f); if (card == first) again = true; }
		Check(!again, "an ignored card is not repeated on the same ride");
		Frame foot = Riding(Ride::OnFoot, 0);
		Run(runtime, progress, settings, foot, 1.0f);
		Check(Is(Run(runtime, progress, settings, car, 3.5f), kHints[first].id), "it returns on the next ride");
		Run(runtime, progress, settings, car, settings.cardSeconds + 2.0f);
		Run(runtime, progress, settings, foot, 1.0f);
		bool third = false;
		for (int i = 0; i < 60; i++) if (Run(runtime, progress, settings, car, 1.0f) == first) third = true;
		Check(!third && progress.shown[first] == 2, "after two showings it stops");
	}

	{
		Runtime runtime; Progress progress; progress.mode = HintMode::On;
		progress.learned[Find("car.drive")] = true;
		Frame car = Riding(Ride::Car, Bit(State::OnRide) | Bit(State::Moving));
		car.available &= ~(1ull << (unsigned)Action::Boost);
		bool boost = false;
		for (int i = 0; i < 400; i++) if (Is(Run(runtime, progress, settings, car, 1.0f), "car.boost")) boost = true;
		Check(!boost, "a profile without boost never shows the boost card");
	}

	{
		Runtime runtime; Progress progress; progress.mode = HintMode::On;
		progress.learned[Find("car.drive")] = true;
		Frame fight = Riding(Ride::Car, Bit(State::OnRide) | Bit(State::Moving) | Bit(State::Fighting));
		int card = Run(runtime, progress, settings, fight, 3.5f);
		Check(Is(card, "any.weapon"), "combat shows only combat cards");
		Frame race = Riding(Ride::Bicycle, Bit(State::OnRide) | Bit(State::Moving) | Bit(State::InRace));
		Runtime raceRuntime;
		card = Run(raceRuntime, progress, settings, race, 3.5f);
		Check(card < 0 || kHints[card].scope == kRacing, "a race shows only race cards");
	}

	{
		Runtime runtime; Progress progress; progress.mode = HintMode::On;
		Frame plane = Riding(Ride::Plane, Bit(State::OnRide) | Bit(State::Stopped));
		Check(Is(Run(runtime, progress, settings, plane, 3.5f), "plane.look.boarding"),
			"free look is offered first after boarding a grounded plane");
		int look = Find("plane.look.boarding");
		Run(runtime, progress, settings, plane, settings.cardSeconds + 2.0f);
		Progress loaded; loaded.mode = HintMode::On;
		LoadLists(loaded, SaveLearned(progress).c_str(), SaveShown(progress).c_str());
		Runtime nextRide;
		bool again = false;
		for (int i = 0; i < 100; i++) if (Run(nextRide, loaded, settings, plane, 1.0f) == look) again = true;
		Check(!again && loaded.shown[look] == 1, "ignored boarding reminder stays one-off after progress reload");
		Runtime learning; Progress fresh; fresh.mode = HintMode::On;
		Run(learning, fresh, settings, plane, 3.5f);
		plane.pressed[(unsigned)Action::Aim] = true;
		Output out = Update(learning, fresh, settings, plane, 0.05f);
		Check(out.ticked && fresh.learned[look], "using free look completes the boarding reminder");
	}

	for (bool pad : {false, true}) {
		Runtime runtime;
		Progress progress;
		progress.mode = HintMode::On;
		progress.learned[Find("plane.look.boarding")] = true;
		Frame plane = Riding(Ride::Plane, Bit(State::OnRide) | Bit(State::Stopped));
		plane.pad = pad;
		if (pad) plane.available = PadAvailable(Ride::Plane, RideMode::Riding);
		int cockpit = Find("plane.look.cockpit");
		Check(!Eligible(runtime, progress, settings, plane, cockpit), "cockpit reminder stays off in third person");
		plane.pressed[(unsigned)Action::Aim] = true;
		Update(runtime, progress, settings, plane, .05f);
		Check(!progress.learned[cockpit], "looking in third person does not consume the cockpit reminder");
		plane.pressed[(unsigned)Action::Aim] = false;
		plane.states |= Bit(State::Cockpit);
		Check(Run(runtime, progress, settings, plane, 3.5f) == cockpit,
			"first cockpit view teaches looking even after the boarding hint was learned");
		plane.pad = !pad;
		plane.available = plane.pad ? PadAvailable(Ride::Plane, RideMode::Riding) : Present(Ride::Plane);
		Check(Update(runtime, progress, settings, plane, .1f).card == cockpit,
			"switching input devices keeps the cockpit card available");
		plane.states &= ~Bit(State::Cockpit);
		Check(Update(runtime, progress, settings, plane, .1f).card != cockpit, "leaving first person dismisses the cockpit card");
		Progress loaded;
		loaded.mode = HintMode::On;
		LoadLists(loaded, SaveLearned(progress).c_str(), SaveShown(progress).c_str());
		Runtime later;
		plane.states |= Bit(State::Cockpit);
		Settings many = settings;
		many.maxShows = 20;
		Check(loaded.shown[cockpit] == 1 && !Eligible(later, loaded, many, plane, cockpit),
			"cockpit reminder remains one-time after reload regardless of the general repeat count");
		Frame bird = plane;
		bird.ride = Ride::Vertibird;
		Progress fresh;
		fresh.mode = HintMode::On;
		Check(!Eligible(later, fresh, settings, bird, cockpit), "plane cockpit reminder does not appear for the Vertibird");
	}

	{
		Runtime runtime; Progress progress; progress.mode = HintMode::On;
		Frame scope = Riding(Ride::Tank, Bit(State::OnRide) | Bit(State::Moving) | Bit(State::Periscope));
		Check(Is(Run(runtime, progress, settings, scope, 3.5f), "tank.periscope"), "the periscope card jumps the queue");
		bool sight = false;
		for (int i = 0; i < 400; i++) if (Is(Run(runtime, progress, settings, scope, 1.0f), "tank.sight")) sight = true;
		Check(!sight, "a periscope without a gunner sight never offers it");
		Runtime gunner;
		Frame aim = Riding(Ride::Tank, Bit(State::OnRide) | Bit(State::Moving) | Bit(State::GunnerSight));
		Check(Is(Run(gunner, progress, settings, aim, 3.5f), "tank.gunner"), "the gunner sight explains itself");
		aim.pressed[(unsigned)Action::Fire] = true;
		Update(gunner, progress, settings, aim, 0.05f);
		Check(progress.learned[Find("tank.gunner")], "firing from the sight learns it");
	}

	{
		Runtime runtime; Progress progress; progress.mode = HintMode::On;
		progress.learned[Find("tank.periscope")] = true;
		Frame ready = Riding(Ride::Tank, Bit(State::OnRide) | Bit(State::Moving) | Bit(State::Periscope) | Bit(State::SightReady));
		bool sight = false;
		for (int i = 0; i < 400 && !sight; i++) if (Is(Run(runtime, progress, settings, ready, 1.0f), "tank.sight")) sight = true;
		Check(sight, "a fitted gunner sight is offered on the periscope");
	}

	{
		Runtime runtime; Progress progress; progress.mode = HintMode::On;
		Frame foot = Riding(Ride::OnFoot, Bit(State::AfterRide));
		foot.lastRide = Ride::Horse;
		int card = Run(runtime, progress, settings, foot, 3.5f);
		Check(!Is(card, "horse.commands"), "dismounting any horse never explains commands");
		Runtime beside;
		Frame registered = Riding(Ride::OnFoot, Bit(State::HorseBeside));
		Check(Is(Run(beside, progress, settings, registered, 3.5f), "horse.commands"),
			"commands are explained on foot beside your registered active horse");
		Check(strstr(kHints[Find("horse.commands")].text, "{Activate}")
				&& !strstr(kHints[Find("horse.commands")].text, " Activate "),
			"the commands card names the live activate binding");
		Check(kHints[Find("horse.stable")].state == State::UnstabledHorse, "stable registration requires a ridden unregistered horse");
		Runtime stable;
		Frame mounted = Riding(Ride::Horse, Bit(State::OnRide) | Bit(State::Stopped) | Bit(State::UnstabledHorse));
		Check(Is(Run(stable, progress, settings, mounted, 3.5f), "horse.stable"), "stable hint appears while registration is possible");
		Check(kHints[Find("horse.ghoul")].kind == Kind::Situation && kHints[Find("horse.ghoul")].maxShows == 1
				&& kHints[Find("horse.ghoul")].state == State::GhoulHorse && Find("horse.ghoul") < Find("horse.stable"),
			"the ghoul horse card is a one-time situation card ahead of the other horse cards");
		Progress first;
		first.mode = HintMode::On;
		Runtime ghoulRide;
		Frame ghoul = Riding(Ride::Horse, Bit(State::OnRide) | Bit(State::Stopped) | Bit(State::UnstabledHorse) | Bit(State::GhoulHorse));
		Check(Is(Run(ghoulRide, first, settings, ghoul, 3.5f), "horse.ghoul"), "the first ride on a ghoul horse explains it before any other horse card");
		Check(first.shown[Find("horse.ghoul")] == 1, "the ghoul horse card counts its one showing");
		Runtime ghoulAgain;
		Check(Is(Run(ghoulAgain, first, settings, ghoul, 3.5f), "horse.stable"), "a second mount of a ghoul horse moves on to the next card");
		Progress living;
		living.mode = HintMode::On;
		Runtime livingRide;
		Run(livingRide, living, settings, mounted, 3.5f);
		Check(!living.shown[Find("horse.ghoul")], "a living horse never shows the ghoul horse card");
		Check(!strchr(kHints[Find("horse.ghoul")].text, '{'), "the ghoul horse card names no control");
		foot.lastRide = Ride::Motorbike;
		Runtime other;
		card = Run(other, progress, settings, foot, 3.5f);
		Check(Is(card, "any.menu"), "after other rides the menu card shows");
	}

	{
		Progress progress;
		progress.mode = HintMode::On;
		int name = Find("horse.name");
		Frame named = Riding(Ride::Horse, Bit(State::OnRide) | Bit(State::Stopped));
		Frame unnamed = named;
		unnamed.states |= Bit(State::HorseUnnamed);
		Runtime quiet;
		Check(name >= 0 && !Eligible(quiet, progress, settings, named, name), "a horse that is not awaiting a name offers no naming card");
		Runtime first;
		Check(Is(Run(first, progress, settings, unnamed, 3.5f), "horse.name"), "a familiar unnamed horse offers the naming card");
		Frame pad = unnamed;
		pad.pad = true;
		Runtime again;
		Check(Eligible(again, progress, settings, unnamed, name) && !Eligible(again, progress, settings, pad, name),
			"the naming card needs the keyboard the name box reads");
		Settings many = settings;
		many.maxShows = 20;
		Progress capped = progress;
		capped.shown[name] = 3;
		Check(kHints[name].maxShows == 3 && !Eligible(again, capped, many, unnamed, name), "the naming card stops after three showings");
		Progress learned = progress;
		Runtime taught;
		Check(MarkLearned(learned, taught, (unsigned)name) && !Eligible(taught, learned, settings, unnamed, name),
			"naming a horse retires the card");
	}

	{
		Progress progress;
		progress.learned[Find("hover.repulsor")] = true;
		progress.learned[Find("car.drive")] = true;
		progress.shown[Find("moto.wheelie")] = 2;
		Progress loaded;
		std::string learned = SaveLearned(progress) + ",gone.hint";
		std::string shown = SaveShown(progress) + ",old.one:3";
		LoadLists(loaded, learned.c_str(), shown.c_str());
		Check(!memcmp(loaded.learned, progress.learned, sizeof(loaded.learned))
			&& !memcmp(loaded.shown, progress.shown, sizeof(loaded.shown)), "progress round-trips and unknown ids are skipped");
		Progress empty;
		LoadLists(empty, "", "");
		bool none = true;
		for (unsigned i = 0; i < kHintCount; i++) if (empty.learned[i] || empty.shown[i]) none = false;
		Check(none, "empty lists load as nothing learned");
	}

	{
		Runtime runtime; Progress progress; progress.mode = HintMode::On;
		Frame parked = Riding(Ride::Car, Bit(State::Stopped) | Bit(State::CrusherBed));
		progress.learned[Find("any.exit")] = true;
		auto reminder = [&]() {
			return AlertShown(Update(runtime, progress, settings, parked, .1f), "crusher.exit");
		};
		Check(reminder(), "crusher exit reminder survives learning the ordinary exit control");
		parked.states = Bit(State::Moving);
		Check(!reminder(), "driving off clears the crusher reminder immediately");
		parked.states = Bit(State::Stopped) | Bit(State::CrusherBed);
		Check(reminder(), "the reminder returns on a later visit");
		parked.ride = Ride::OnFoot;
		Check(!reminder(), "stepping out clears the reminder immediately");
		parked.ride = Ride::Car;
		progress.mode = HintMode::Off;
		Check(!reminder(), "crusher respects tips off");
		progress.mode = HintMode::On;
		Settings once = settings;
		once.repeatCards = false;
		Check(!AlertShown(Update(runtime, progress, once, parked, .1f), "crusher.exit"), "crusher respects repeat cards off");
	}

	{
		Runtime runtime;
		Progress progress;
		progress.mode = HintMode::On;
		auto show = [&](State state) {
			Frame frame = Riding(Ride::Industrial, Bit(State::OnRide) | Bit(state));
			return Update(runtime, progress, settings, frame, .1f);
		};
		auto out = show(State::LoaderTravel);
		Check(out.alertCount == 1 && Is(out.alerts[0], "loader.travel"), "loader offers work mode while travelling");
		out = show(State::LoaderWork);
		Check(out.alertCount == 2 && Is(out.alerts[0], "loader.boom") && Is(out.alerts[1], "loader.bucket"),
			"work mode immediately replaces drive card with all bucket controls");
		for (int i = 0; i < 500; ++i) out = show(State::LoaderWork);
		Check(out.alertCount == 2, "bucket controls stay visible throughout work mode");
		out = show(State::LoaderBlocked);
		Check(out.alertCount == 1 && Is(out.alerts[0], "loader.blocked"), "blocked bucket offers the way back to work mode");
		out = show(State::Cleaner);
		Check(out.alertCount == 1 && Is(out.alerts[0], "cleaner.brush"), "cleaner never receives loader controls");
		Settings disabled = settings; disabled.repeatCards = false;
		Frame frame = Riding(Ride::Industrial, Bit(State::LoaderWork));
		out = Update(runtime, progress, disabled, frame, .1f);
		Check(!out.alertCount, "machinery cards respect repeat-card setting");
	}

	{
		Runtime runtime; Progress progress; progress.mode = HintMode::On;
		Frame frame = Riding(Ride::Plane, Bit(State::Stopped));
		int hint = Find("plane.reload");
		Check(hint >= 0 && !Eligible(runtime, progress, settings, frame, hint), "ordinary aircraft hide nuclear rack reload card");
		frame.nuclearRack = true;
		Check(Eligible(runtime, progress, settings, frame, hint), "fitted fighter teaches the parked payload reload control");
		frame.states = Bit(State::InAir) | Bit(State::Stopped);
		Check(!Eligible(runtime, progress, settings, frame, hint), "reload card stays off even in a stationary stall");
	}

	{
		Check(Label(PadLabel(Ride::Car, Action::MoveForward, RC::kPadNone), "RT")
				&& Label(PadLabel(Ride::Car, Action::MoveBack, RC::kPadNone), "LT")
				&& Label(PadLabel(Ride::Horse, Action::MoveBack, RC::kPadNone), "LT")
				&& Label(PadLabel(Ride::Car, Action::MoveLeft, RC::kPadNone), "LEFT STICK LEFT"),
			"moves on trigger rides label the triggers and the stick");
		Check(Label(PadLabel(Ride::Vertibird, Action::MoveForward, RC::kPadNone), "LEFT STICK UP")
				&& Label(PadLabel(Ride::Tank, Action::MoveBack, RC::kPadNone), "LEFT STICK DOWN"),
			"moves on stick rides label the stick");
		Check(Label(PadLabel(Ride::Car, Action::Handbrake, RC::kPadLB), "LB")
			&& Label(PadLabel(Ride::Car, Action::Lights, RC::kPadUp), "D-PAD UP")
			&& !PadLabel(Ride::Car, Action::Fire, RC::kPadNone),
			"other actions label their button, none without one");
	}

	{
		uint64_t riding = PadAvailable(Ride::Car, RideMode::Riding), drawn = PadAvailable(Ride::Car, RideMode::WeaponDrawn);
		auto has = [](uint64_t mask, Action action) { return (mask & (1ull << (unsigned)action)) != 0; };
		Check(has(riding, Action::MoveForward) && has(riding, Action::MoveBack) && has(riding, Action::Handbrake),
			"a car's moves and handbrake reach the pad");
		Check(!has(riding, Action::Fire) && !has(drawn, Action::Handbrake), "keyboard-only car actions stay off the pad");
		Check(has(PadAvailable(Ride::Vertibird, RideMode::Riding), Action::Flare), "the vertibird pad reaches flares");
		Runtime runtime; Progress progress; progress.mode = HintMode::On;
		progress.learned[Find("car.drive")] = true;
		Frame car = Riding(Ride::Car, Bit(State::OnRide) | Bit(State::Moving));
		int handbrake = Find("car.handbrake");
		car.available = Present(Ride::Car);
		Run(runtime, progress, settings, car, 0.1f);
		Check(Eligible(runtime, progress, settings, car, handbrake), "the handbrake card shows on the keyboard");
		car.available = drawn;
		Check(!Eligible(runtime, progress, settings, car, handbrake), "a pad with no handbrake button drops its card");
		Runtime air; Progress fresh; fresh.mode = HintMode::On;
		Frame bird = Riding(Ride::Vertibird, Bit(State::OnRide) | Bit(State::InAir) | Bit(State::MissileInbound));
		bird.available = PadAvailable(Ride::Vertibird, RideMode::Riding);
		Output out = Update(air, fresh, settings, bird, 0.1f);
		Check(AlertShown(out, "air.missile"), "the flare alert shows on the vertibird pad");
	}

	{
		Runtime runtime; Progress progress; progress.mode = HintMode::On;
		Frame cam = Riding(Ride::Vertibird, Bit(State::OnRide) | Bit(State::InAir) | Bit(State::MissileCamera));
		Frame clear = Riding(Ride::Vertibird, Bit(State::OnRide) | Bit(State::InAir));
		Output out = Update(runtime, progress, settings, cam, 0.1f);
		Check(AlertShown(out, "air.misscam"), "the missile camera alert shows with the camera");
		MarkLearned(progress, runtime, (unsigned)Find("air.misscam"));
		for (int i = 0; i < 5; i++) out = Update(runtime, progress, settings, clear, 0.1f);
		Check(!AlertShown(out, "air.misscam"), "a skipped missile camera clears its alert at once");
		for (int i = 0; i < 40; i++) out = Update(runtime, progress, settings, cam, 0.1f);
		Check(!AlertShown(out, "air.misscam"), "the learned skip alert stays away on later missile cameras");
		Runtime unlearned; Progress shown; shown.mode = HintMode::On;
		Update(unlearned, shown, settings, cam, 0.1f);
		for (int i = 0; i < 40; i++) out = Update(unlearned, shown, settings, clear, 0.1f);
		Check(!AlertShown(out, "air.misscam"), "an unlearned alert still fades after its minimum time");
		out = Update(unlearned, shown, settings, cam, 0.1f);
		Check(AlertShown(out, "air.misscam"), "an unlearned alert returns with the next camera");
	}

	{
		Runtime runtime; Progress progress; progress.mode = HintMode::On;
		Frame horse = Riding(Ride::Horse, Bit(State::OnRide) | Bit(State::Stopped));
		Check(Is(Run(runtime, progress, settings, horse, 3.5f), "horse.ride"), "a first mount teaches riding first");
		horse.pressed[(unsigned)Action::MoveForward] = true;
		Output out = Update(runtime, progress, settings, horse, 0.05f);
		Check(out.ticked && progress.learned[Find("horse.ride")], "riding off learns the riding card");
	}

	{
		Runtime runtime; Progress progress; progress.mode = HintMode::On;
		for (const char* id : { "horse.ride", "horse.gait", "any.camera" }) progress.learned[Find(id)] = true;
		Frame horse = Riding(Ride::Horse, Bit(State::OnRide) | Bit(State::Moving));
		Check(Is(Run(runtime, progress, settings, horse, 3.5f), "horse.stop"), "stop comes before the pat");
		Runtime steer;
		Frame view = Riding(Ride::Horse, Bit(State::OnRide) | Bit(State::Moving) | Bit(State::ViewSteer));
		Check(Is(Run(steer, progress, settings, view, 3.5f), "horse.viewsteer"), "view steering explains itself while moving");
		view.pressed[(unsigned)Action::FreeLook] = true;
		Update(steer, progress, settings, view, 0.05f);
		Check(progress.learned[Find("horse.viewsteer")], "free look learns the view steering card");
	}

	{
		Progress progress; progress.mode = HintMode::On;
		progress.learned[Find("horse.ride")] = true;
		auto first = [&](uint64_t state) {
			Runtime runtime;
			return Run(runtime, progress, settings, Riding(Ride::Horse, Bit(State::OnRide) | Bit(State::Moving) | state), 3.5f);
		};
		Check(Is(first(Bit(State::GaitChanged)), "horse.pace"), "a gait change explains the pace");
		Check(Is(first(Bit(State::HorseTired)), "horse.tired"), "a tired horse explains stamina");
		Check(Is(first(Bit(State::NearDoor)), "horse.door"), "a door in reach offers riding through");
		Runtime armed;
		Frame weapon = Riding(Ride::Horse, Bit(State::OnRide) | Bit(State::Moving) | Bit(State::WeaponOut));
		Check(Eligible(armed, progress, settings, weapon, Find("horse.weapon")), "a drawn weapon on the horse explains steering");
		Frame car = Riding(Ride::Car, Bit(State::OnRide) | Bit(State::Moving) | Bit(State::WeaponOut));
		Check(!Eligible(armed, progress, settings, car, Find("horse.weapon")), "the horse weapon card stays on the horse");
	}

	for (bool pad : {false, true}) {
		for (const char* id : {"horse.pace", "horse.tired"}) {
			Runtime runtime;
			Progress progress;
			progress.mode = HintMode::On;
			int hint = Find(id);
			Frame horse = Riding(Ride::Horse, Bit(State::OnRide) | Bit(State::Moving) | Bit(kHints[hint].state));
			horse.pad = pad;
			if (pad) horse.available = PadAvailable(Ride::Horse, RideMode::Riding);
			Check(Is(Run(runtime, progress, settings, horse, 3.5f), id), "horse slowdown instruction appears on either device");
			horse.pressed[(unsigned)Action::Camera] = true;
			Output out = Update(runtime, progress, settings, horse, 0.05f);
			Check(!out.ticked && !progress.learned[hint], "an unrelated action does not complete the slowdown instruction");
			horse.pressed[(unsigned)Action::Camera] = false;
			horse.states &= ~Bit(kHints[hint].state);
			horse.pressed[(unsigned)Action::MoveBack] = true;
			out = Update(runtime, progress, settings, horse, 0.05f);
			Check(out.ticked && progress.learned[hint], "slowing down completes the visible card even after its trigger ends");
			horse.pressed[(unsigned)Action::MoveBack] = false;
			Check(Run(runtime, progress, settings, horse, 1.1f) < 0, "the completed slowdown card disappears after its tick");
			horse.states |= Bit(kHints[hint].state);
			Runtime nextRide;
			Check(!Eligible(nextRide, progress, settings, horse, hint), "the completed instruction stays dismissed on the next ride");
		}
	}

	{
		Runtime runtime; Progress progress;
		int backup = Find("horse.backup");
		Frame halted = Riding(Ride::Horse, Bit(State::OnRide) | Bit(State::Stopped));
		halted.pressed[(unsigned)Action::MoveBack] = true;
		Update(runtime, progress, settings, halted, 0.05f);
		Check(!progress.learned[backup], "a back press before the halt does not learn backing up");
		halted.states |= Bit(State::Halted);
		Update(runtime, progress, settings, halted, 0.05f);
		Check(progress.learned[backup], "backing up from a halt learns it");
	}

	{
		Runtime runtime;
		Progress progress;
		progress.mode = HintMode::On;
		Frame plane = Riding(Ride::Plane, Bit(State::OnRide));
		Check(Is(Run(runtime, progress, settings, plane, 3.5f), "plane.look.boarding"), "keyboard plane boarding teaches the aim hold");
		plane.pad = true;
		plane.available = PadAvailable(Ride::Plane, RideMode::Riding);
		Output out = Update(runtime, progress, settings, plane, .1f);
		Check(Is(out.card, "plane.look.boarding") && !strstr(Text(kHints[out.card], true), "{Aim}"),
			"switching to controller keeps a usable right-stick look variant");
		plane.pad = false;
		out = Update(runtime, progress, settings, plane, .1f);
		Check(out.card < 0, "switching to an unbound keyboard action dismisses the active card");
	}

	{
		Runtime runtime;
		Progress progress;
		progress.mode = HintMode::On;
		Frame car = Riding(Ride::Car, Bit(State::OnRide) | Bit(State::Moving));
		progress.learned[Find("car.drive")] = true;
		progress.learned[Find("any.camera")] = true;
		Runtime horn;
		Check(Is(Run(horn, progress, settings, car, 3.5f), "car.horn"), "the basic horn lesson precedes handbrake");
		progress.learned[Find("car.horn")] = true;
		Check(Is(Run(runtime, progress, settings, car, 3.5f), "car.handbrake"), "moving car offers a bound handbrake");
		car.pad = true;
		car.available = PadAvailable(Ride::Car, RideMode::WeaponDrawn);
		Check(Update(runtime, progress, settings, car, .1f).card < 0,
			"drawing a weapon on controller dismisses an unavailable handbrake card");
		Frame bird = Riding(Ride::Vertibird, Bit(State::InAir) | Bit(State::MissileInbound));
		Runtime alert;
		Check(AlertShown(Update(alert, progress, settings, bird, .1f), "air.missile"), "bound flare alert appears");
		bird.available &= ~(1ull << (unsigned)Action::Flare);
		Check(!AlertShown(Update(alert, progress, settings, bird, .1f), "air.missile"),
			"unbinding an active alert removes it without advertising the stale control");
	}

	{
		Runtime runtime;
		Progress progress;
		progress.mode = HintMode::On;
		Frame car = Riding(Ride::Car, Bit(State::TrailerHitched));
		Check(AlertShown(Update(runtime, progress, settings, car, .1f), "car.unhitch"),
			"car detach advice is reachable without an unavailable jump action");
		Check(!(TextActions(kHints[Find("car.unhitch")].text) & (1ull << (unsigned)Action::Jump)),
			"car detach advice uses the existing service menu");
		Frame plane = Riding(Ride::Plane, Bit(State::InAir));
		Check(!HintMatches(kHints[Find("plane.stunts")], plane), "ordinary planes do not advertise aerobatics");
		plane.aerobatics = true;
		Check(HintMatches(kHints[Find("plane.stunts")], plane), "capable planes can teach aerobatics");
		Check(strstr(Text(kHints[Find("horse.weapon")], false), "mouse")
				&& !strstr(Text(kHints[Find("horse.weapon")], false), "stick"),
			"keyboard horse text names the mouse");
		Check(!strstr(Text(kHints[Find("plane.stunts")], false), "Hold"), "mouse aerobatics never asks for a held mouse");
		const char* flames = Text(kHints[Find("kit.flames")], true);
		Check(strstr(flames, "{WeaponToggle}") && strstr(flames, "hold {Fire}") && !strstr(flames, "RB"),
			"flame kit follows both controller bindings");
		Check(strstr(Text(kHints[Find("any.fire")], true), "Hold {Reload}"), "holstering explicitly requires a hold");
	}

	{
		uint8_t binds[28];
		PadBinds(binds);
		Layout foot = DefaultLayout(Ride::OnFoot, RideMode::Riding);
		Check(RC::ActionPadCode(foot, Action::Exit, binds) == RC::kPadA, "on-foot interaction labels resolve the native activate button");
		binds[RC::kActivate] = RC::kPadY;
		Check(RC::ActionPadCode(foot, Action::Exit, binds) == RC::kPadY, "native interaction follows a rebound activate button");
		Layout plane = DefaultLayout(Ride::Plane, RideMode::Riding);
		Check(RC::ActionPadCode(plane, Action::Aim, binds) == RC::kPadNone, "keyboard-only plane aim does not inherit a false native controller binding");
		Frame frame = Riding(Ride::OnFoot, Bit(State::HorseLame));
		Runtime runtime;
		Progress progress;
		Check(!Eligible(runtime, progress, settings, frame, Find("foot.stimpak")), "unbound on-foot actions do not produce hints");
		frame.available |= 1ull << (unsigned)Action::Exit;
		Check(Eligible(runtime, progress, settings, frame, Find("foot.stimpak")), "native activate makes the on-foot stimpak hint available");
	}

	{
		Runtime runtime;
		Progress progress;
		progress.mode = HintMode::On;
		Frame bike = Riding(Ride::Motorbike, Bit(State::InAir));
		Check(!Eligible(runtime, progress, settings, bike, Find("moto.whip")), "a bike that cannot whip offers no whip in the air");
		bike.states |= Bit(State::WhipAir);
		Check(Eligible(runtime, progress, settings, bike, Find("moto.whip")), "a bike that whips offers it in the air");
		Frame plane = Riding(Ride::Plane, Bit(State::InTrouble));
		Check(!Eligible(runtime, progress, settings, plane, Find("air.bailout")), "a stricken aircraft on the ground offers no bail out");
		plane.states |= Bit(State::Bailout) | Bit(State::Fighting);
		Check(Eligible(runtime, progress, settings, plane, Find("air.bailout")), "a stricken aircraft in the air offers the bail out in a fight as well");
		Check(Find("loader.stowing") < 0, "the loader has no card for a putting away it never does");
	}

	{
		const char* steer = kHints[Find("horse.viewsteer")].text;
		Check(strstr(steer, "APPLY") && !strstr(steer, "save") && !strstr(steer, "remount"),
			"the view steering card names the APPLY button and applies live");
		bool mapped = true;
		for (const GuideCard& card : kHorseGuideCards) mapped &= Find(card.id) >= 0;
		Check(mapped && sizeof(kHorseGuideCards) / sizeof(kHorseGuideCards[0]) == 3, "every horse guide names a card");
		Progress progress;
		Runtime runtime;
		Check(!LearnHorseGuides(progress, runtime, 0), "no guide learns nothing");
		Check(LearnHorseGuides(progress, runtime, Drivables::HorseIntroductionPolicy::Steering)
				&& progress.learned[Find("horse.viewsteer")] && !progress.learned[Find("horse.stable")],
			"acknowledging the steering panel learns the view steering card");
		Check(LearnHorseGuides(progress, runtime, Drivables::HorseIntroductionPolicy::Stable)
				&& progress.learned[Find("horse.stable")] && !progress.learned[Find("horse.commands")],
			"registering a horse learns the stable card");
		Check(LearnHorseGuides(progress, runtime, Drivables::HorseIntroductionPolicy::Commands)
				&& progress.learned[Find("horse.commands")],
			"using horse commands learns the commands card");
		Check(!LearnHorseGuides(progress, runtime, Drivables::HorseIntroductionPolicy::Steering),
			"a learned guide reports no change");
	}

	printf("%s: %u hints, %d failures\n", failures ? "FAILED" : "OK", kHintCount, failures);
	return failures ? 1 : 0;
}
