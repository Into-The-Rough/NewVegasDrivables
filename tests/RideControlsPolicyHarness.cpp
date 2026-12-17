#include "../drivables/RideControlsPolicy.h"

#include <cstdio>
#include <cstring>
#include <initializer_list>

using namespace Drivables::RideControls;

static int failures = 0;

static void Check(bool ok, const char* name)
{
	printf("%s %s\n", ok ? "PASS" : "FAIL", name);
	if (!ok) failures++;
}

//controllerBinds as the engine seeds them for a fresh profile
static void DefaultPadBinds(uint8_t* binds)
{
	for (int i = 0; i < 28; i++) binds[i] = 0xFF;
	binds[kForward] = kPadLSUp; binds[kBackward] = kPadLSDown;
	binds[kLeft] = kPadLSLeft; binds[kRight] = kPadLSRight;
	binds[kAttack] = kPadRT; binds[kActivate] = kPadA; binds[kAimBlock] = kPadLT;
	binds[kReadyItem] = kPadX; binds[kCrouch] = kPadL3; binds[kJump] = kPadY;
	binds[kTogglePOV] = kPadLB; binds[kMenuMode] = kPadB; binds[kSleepWait] = kPadBack;
	binds[kVATS] = kPadRB; binds[18] = kPadUp; binds[27] = kPadR3;
}

int main()
{
	uint8_t binds[28];
	DefaultPadBinds(binds);
	{
		bool flare = true;
		for (Mode mode : {Mode::Riding, Mode::WeaponDrawn}) {
			Layout bird = DefaultLayout(Ride::Vertibird, mode);
			flare &= bird.present[(unsigned)Action::Flare]
				&& ResolvePad(bird.pad[(unsigned)Action::Flare], binds) == kPadLT
				&& FindPadCollision(Ride::Vertibird, bird, binds).second == Action::Count;
		}
		Check(flare, "vertibird flares sit on the free LT");
		PadOverride moved;
		Check(ParsePadOverride("Vertibird.Flare", "DUp", moved) && moved.code == kPadUp, "vertibird flares rebind in [Pad]");
	}
	Layout industrial = DefaultLayout(Ride::Industrial, Mode::Riding);
	for (Mode mode : {Mode::Riding, Mode::WeaponDrawn}) {
		auto bike = DefaultLayout(Ride::Motorbike, mode);
		Check(bike.present[(unsigned)Action::AirLeanForward] && bike.present[(unsigned)Action::AirLeanBack],
			"both motorcycle layouts have separate pitch actions");
		for (unsigned i = 0; i < kRideCount; ++i) {
			if ((Ride)i == Ride::Motorbike) continue;
			auto other = DefaultLayout((Ride)i, mode);
			Check(!other.present[(unsigned)Action::AirLeanForward] && !other.present[(unsigned)Action::AirLeanBack],
				"other rides keep their controls");
		}
	}
	Check(DefaultKey(Action::Work).code == 49 && ResolvePad(industrial.pad[(unsigned)Action::Work], binds) == kPadY, "industrial work defaults to N and Y");

	{
		auto horse = DefaultLayout(Ride::Horse, Mode::Riding);
		auto armed = DefaultLayout(Ride::Horse, Mode::WeaponDrawn);
		Check(ResolvePad(horse.pad[(unsigned)Action::Footwork], binds) == kPadLB,
			"horse footwork holds LB");
		Check(ResolvePad(armed.pad[(unsigned)Action::Footwork], binds) == kPadNone,
			"drawn weapon keeps LB for aiming");
		Check(DefaultKey(Action::Footwork).code == 45, "keyboard footwork holds X");
		Check(ResolvePad(horse.pad[(unsigned)Action::Boost], binds) == kPadRB
				&& ResolvePad(horse.pad[(unsigned)Action::Horn], binds) == kPadL3,
			"a holstered horse boosts on RB and kicks on L3");
		Check(ResolvePad(armed.pad[(unsigned)Action::Boost], binds) == kPadL3
				&& ResolvePad(armed.pad[(unsigned)Action::Horn], binds) == kPadRight
				&& ResolvePad(armed.pad[(unsigned)Action::Fire], binds) == kPadRB,
			"a drawn weapon moves horse boost to L3 and the kick to D-pad right, RB fires");
		unsigned boostButtons = 0;
		for (unsigned i = 0; i < kActionCount; i++)
			if (armed.present[i] && ResolvePad(armed.pad[i], binds) == kPadL3) boostButtons++;
		Check(boostButtons == 1 && FindPadCollision(Ride::Horse, armed, binds).second == Action::Count,
			"the drawn horse layout binds L3 once and shares no button");
	}
	for (unsigned r = 0; r < kRideCount; r++)
		for (unsigned m = 0; m < (unsigned)Mode::Count; m++) {
			Layout layout = DefaultLayout((Ride)r, (Mode)m);
			Collision hit = FindPadCollision((Ride)r, layout, binds);
			char name[96];
			snprintf(name, sizeof(name), "ride %u mode %u pad layout has no shared button (code %u)", r, m, hit.code);
			Check(hit.second == Action::Count, name);
		}

	for (unsigned r = 1; r < kRideCount; ++r) for (unsigned m = 0; m < (unsigned)Mode::Count; ++m) {
		Layout layout = DefaultLayout((Ride)r, (Mode)m);
		Check(ResolvePad(layout.pad[(unsigned)Action::Camera], binds) == kPadBack,
			"Back changes camera on every ride, holstered and armed");
		Check((ConsumedButtons((Ride)r, layout) & PadMask(kPadBack)) != 0,
			"Back cannot also open the native Wait menu while riding");
	}
	Check(!DefaultLayout(Ride::OnFoot, Mode::Riding).present[(unsigned)Action::Camera],
		"on foot Back remains a native game input");

	Layout car = DefaultLayout(Ride::Car, Mode::Riding);
	Check(ResolvePad(car.pad[(unsigned)Action::Exit], binds) == kPadA, "car exit follows the game's Activate pad bind");
	Check(ResolvePad(car.pad[(unsigned)Action::Handbrake], binds) == kPadLB, "car handbrake leaves A for Activate");
	Layout drawn = DefaultLayout(Ride::Car, Mode::WeaponDrawn);
	Check(ResolvePad(drawn.pad[(unsigned)Action::Fire], binds) == kPadRB
		&& ResolvePad(drawn.pad[(unsigned)Action::Aim], binds) == kPadLB, "a drawn weapon fires on RB and aims on LB");
	Check(drawn.present[(unsigned)Action::Handbrake] && ResolvePad(drawn.pad[(unsigned)Action::Handbrake], binds) == kPadNone,
		"handbrake keeps its key but pauses on the pad while drawn");
	Check(ResolvePad(drawn.pad[(unsigned)Action::Reload], binds) == kPadX, "a drawn weapon reloads on the ready item pad bind");

	uint8_t moved[28];
	DefaultPadBinds(moved);
	moved[kActivate] = kPadY;
	moved[kJump] = kPadA;
	Check(ResolvePad(car.pad[(unsigned)Action::Exit], moved) == kPadY, "a rebound Activate carries into exit");
	Layout bike = DefaultLayout(Ride::Bicycle, Mode::Riding);
	Check(FindPadCollision(Ride::Bicycle, bike, moved).second == Action::Count, "swapping Activate and Jump stays collision free");
	moved[kJump] = kPadRB;
	Collision clash = FindPadCollision(Ride::Bicycle, bike, moved);
	Check(clash.second != Action::Count && clash.code == kPadRB, "a game bind that lands on a Drivables button is reported");

	Layout bird = DefaultLayout(Ride::Vertibird, Mode::Riding);
	Check(ResolvePad(bird.pad[(unsigned)Action::Fire], binds) == kPadRT, "the Vertibird gun keeps the game's Attack pad bind");
	Layout glider = DefaultLayout(Ride::Glider, Mode::Riding);
	Check(!TriggersDrive(Ride::Glider) && ResolvePad(glider.pad[(unsigned)Action::Jump], binds) == kPadRB
			&& ResolvePad(glider.pad[(unsigned)Action::Crouch], binds) == kPadLB,
		"glider pitch and bank use the stick with launch and brake on the shoulders");
	for (Action action : {Action::Fire, Action::Flare, Action::Ignition, Action::Lights, Action::LandingGear})
		Check(!glider.present[(unsigned)action], "glider has no aircraft equipment");
	Check(!TriggersDrive(Ride::Vertibird) && TriggersDrive(Ride::Plane), "rotorcraft fly on the stick, planes throttle on the triggers");
	Check(bird.present[(unsigned)Action::Boost], "a vtol keeps the boost key, its profile decides whether it warps");

	PadState pad;
	pad.buttons = 0x0200;
	Check(PadHeld(pad, kPadRB) && !PadHeld(pad, kPadLB), "RB mask 0x200, LB mask 0x100");
	pad = {};
	pad.leftTrigger = 1;
	Check(PadHeld(pad, kPadLT) && !PadHeld(pad, kPadRT), "any left trigger travel holds LT");
	pad = {};
	pad.leftY = kStickThreshold + 1;
	Check(PadHeld(pad, kPadLSUp) && !PadHeld(pad, kPadLSDown), "stick directions trip past the engine threshold");
	pad.leftY = kStickThreshold;
	Check(!PadHeld(pad, kPadLSUp), "the threshold itself does not trip");
	Check(PadMask(kPadRight) == 0x0008 && PadMask(kPadLeft) == 0x0004, "engine code 4 is dpad right, 5 is dpad left");

	pad = {};
	pad.rightTrigger = 200;
	Check(MovePadHeld(Ride::Car, pad, Action::MoveForward) && !MovePadHeld(Ride::Vertibird, pad, Action::MoveForward),
		"RT drives a car forward but not a Vertibird");
	pad = {};
	pad.leftY = 20000;
	Check(MovePadHeld(Ride::Vertibird, pad, Action::MoveForward) && !MovePadHeld(Ride::Car, pad, Action::MoveForward),
		"the Vertibird flies forward on the left stick");
	pad = {};
	pad.leftTrigger = kTriggerIntent;
	Check(!MovePadHeld(Ride::Horse, pad, Action::MoveBack), "a resting trigger does not read as intent");
	Check(DefaultLayout(Ride::Car, Mode::Riding).present[(unsigned)Action::MoveForward]
		&& !DefaultLayout(Ride::OnFoot, Mode::Riding).present[(unsigned)Action::MoveForward],
		"movement belongs to rides, not to walking");

	Layout foot = DefaultLayout(Ride::OnFoot, Mode::Riding);
	Check(foot.hold[(unsigned)Action::HorseCare] && ResolvePad(foot.pad[(unsigned)Action::HorseCare], binds) == kPadDown,
		"whistling on foot is a D-pad down hold");
	Check(!HoldSatisfied(true, 1000, 1349) && HoldSatisfied(true, 1000, 1350) && !HoldSatisfied(false, 1000, 5000),
		"a hold binding fires at 350 ms and never after release");
	Check(HoldSatisfied(true, 0xFFFFFF00u, 0x00000100u), "the hold survives the tick counter wrapping");
	Check(!DefaultLayout(Ride::Horse, Mode::Riding).hold[(unsigned)Action::HorseCare], "mounted pat stays a tap");

	Layout racer = DefaultLayout(Ride::Bicycle, Mode::Riding);
	Check(ResolvePad(racer.pad[(unsigned)Action::Kick], binds) == kPadLB
		&& ResolvePad(racer.pad[(unsigned)Action::Throw], binds) == kPadUp,
		"race kicks and dynamite leave the pedal trigger alone");
	Check(!DefaultLayout(Ride::Bicycle, Mode::WeaponDrawn).present[(unsigned)Action::Kick], "a drawn gun takes LB for aim");

	PadOverride over;
	Check(ParsePadOverride("car.horn", "Y", over) && over.ride == Ride::Car && over.action == Action::Horn && over.code == kPadY,
		"Car.Horn=Y parses case-insensitively");
	Check(!ParsePadOverride("Car.MoveForward", "A", over), "movement cannot be overridden, the axes own it");
	Check(!ParsePadOverride("Spaceship.Horn", "A", over) && !ParsePadOverride("Car.Horn", "Z", over), "unknown rides and buttons are refused");
	Layout custom = DefaultLayout(Ride::Car, Mode::Riding);
	PadOverride horn{ Ride::Car, Action::Horn, kPadY };
	ApplyPadOverrides(custom, Ride::Car, Mode::Riding, &horn, 1);
	Check(ResolvePad(custom.pad[(unsigned)Action::Horn], binds) == kPadY
		&& FindPadCollision(Ride::Car, custom, binds).second == Action::Count, "a free button takes the override");
	PadOverride clashing{ Ride::Car, Action::Horn, kPadA };
	custom = DefaultLayout(Ride::Car, Mode::Riding);
	ApplyPadOverrides(custom, Ride::Car, Mode::Riding, &clashing, 1);
	Check(FindPadCollision(Ride::Car, custom, binds).second != Action::Count, "a horn on Activate's button is caught");
	PadOverride brake{ Ride::Car, Action::Handbrake, kPadY };
	Layout drawnMoved = DefaultLayout(Ride::Car, Mode::WeaponDrawn);
	ApplyPadOverrides(drawnMoved, Ride::Car, Mode::WeaponDrawn, &brake, 1);
	Check(ResolvePad(drawnMoved.pad[(unsigned)Action::Handbrake], binds) == kPadNone, "a custom handbrake still pauses while a gun is out");

	Check(OverrideTargets(Ride::Car, Action::Fire, Mode::WeaponDrawn) && !OverrideTargets(Ride::Car, Action::Fire, Mode::Riding),
		"a moved drive-by trigger only applies with the gun out");
	Check(OverrideTargets(Ride::Car, Action::Handbrake, Mode::Riding) && !OverrideTargets(Ride::Car, Action::Handbrake, Mode::WeaponDrawn),
		"a moved handbrake stays paused with the gun out");
	Check(OverrideTargets(Ride::Bicycle, Action::Handbrake, Mode::Riding) && OverrideTargets(Ride::Bicycle, Action::Handbrake, Mode::WeaponDrawn),
		"a keyboard-only action takes a pad button in both modes");
	Check(OverrideTargets(Ride::Vertibird, Action::Fire, Mode::Riding), "the Vertibird gun is a riding binding");
	Check(!PadEligible(Ride::Car, Action::MoveForward) && !PadEligible(Ride::Car, Action::TrimReset)
		&& PadEligible(Ride::Car, Action::Fire) && !PadEligible(Ride::Car, Action::Payload), "the pad page lists what a ride can rebind");
	for (unsigned r = 0; r < kRideCount; r++)
		for (unsigned a = 0; a < kActionCount; a++)
			if (PadEligible((Ride)r, (Action)a) && !ActionLabel((Ride)r, (Action)a)[0]) Check(false, "every rebindable action has a label");
	Check(!strcmp(ActionLabel(Ride::Hoverbike, Action::Horn), "Repulsor") && !strcmp(PadButtonLabel(kPadLeft), "D-PAD LEFT"),
		"labels follow the ride and the pad");

	{
		PadOverride fire{ Ride::Car, Action::Fire, kPadLB };
		Layout riding = DefaultLayout(Ride::Car, Mode::Riding), drawn = DefaultLayout(Ride::Car, Mode::WeaponDrawn);
		ApplyPadOverrides(riding, Ride::Car, Mode::Riding, &fire, 1);
		ApplyPadOverrides(drawn, Ride::Car, Mode::WeaponDrawn, &fire, 1);
		Check(FindPadCollision(Ride::Car, riding, binds).second == Action::Count
			&& FindPadCollision(Ride::Car, drawn, binds).second != Action::Count,
			"fire on LB clashes with aim only while the gun is out, and the page checks both modes");
		PadOverride swap[2] = { { Ride::Car, Action::Handbrake, kPadRB }, { Ride::Car, Action::Boost, kPadLB } };
		riding = DefaultLayout(Ride::Car, Mode::Riding);
		ApplyPadOverrides(riding, Ride::Car, Mode::Riding, swap, 2);
		Check(FindPadCollision(Ride::Car, riding, binds).second == Action::Count
			&& ResolvePad(riding.pad[(unsigned)Action::Handbrake], binds) == kPadRB,
			"two overrides can trade buttons");
	}

	{
		uint16_t car = ConsumedButtons(Ride::Car, DefaultLayout(Ride::Car, Mode::Riding));
		Check((car & 0x000F) == 0x000F, "a car consumes the whole d-pad");
		Check(!(car & (PadMask(kPadA) | PadMask(kPadB) | PadMask(kPadX) | PadMask(kPadY))),
			"face buttons bound to game controls stay with the engine");
		Check((car & PadMask(kPadLB)) && (car & PadMask(kPadRB)) && (car & PadMask(kPadL3)) && (car & PadMask(kPadBack)),
			"fixed shoulder, stick and back bindings are consumed");
		Check(ConsumedButtons(Ride::OnFoot, DefaultLayout(Ride::OnFoot, Mode::Riding)) == 0, "walking consumes nothing");
		Check(!(ConsumedButtons(Ride::Skateboard, DefaultLayout(Ride::Skateboard, Mode::Riding)) & 0x000F),
			"a ride without d-pad actions leaves the d-pad alone");
	}

	{
		PadOverride paired[] = { { Ride::Car, Action::Camera, kPadY }, { Ride::Car, Action::Recover, kPadY } };
		Layout layout = DefaultLayout(Ride::Car, Mode::Riding);
		ApplyPadOverrides(layout, Ride::Car, Mode::Riding, paired, 2);
		Check(FindPadCollision(Ride::Car, layout, binds).second == Action::Count,
			"camera tap and recovery hold can share a rebound button");
		PadOverride third{ Ride::Car, Action::Horn, kPadY };
		ApplyPadOverrides(layout, Ride::Car, Mode::Riding, &third, 1);
		Check(FindPadCollision(Ride::Car, layout, binds).second != Action::Count,
			"a third action cannot share the camera/recovery button");
	}

	uint8_t code = 0xFF;
	Check(ParsePadCode("rb", code) && code == kPadRB, "pad names parse case-insensitively");
	Check(ParsePadCode("None", code) && code == kPadNone, "None unbinds a pad action");
	Check(!ParsePadCode("Triangle", code), "unknown pad names are rejected");
	Check(ClassifyRide(false, false, false, true, true, false, false, false, false, false) == Ride::Vertibird,
		"rotorcraft classify ahead of the hover bike flag they share");
	Check(ClassifyRide(false, false, false, false, true, false, false, true, false, false) == Ride::Hoverbike,
		"the hover bike classifies ahead of its motorcycle flag");
	Check(DefaultKey(Action::Exit).source == Source::Control && DefaultKey(Action::Exit).code == kActivate,
		"exit binds the Activate control, not a key");
	Check(DefaultKey(Action::TrimReset).code == 0x52, "camera trim reset sits on numpad 0, off cruise");

	Check(DefaultKey(Action::Thermal).code == 23, "IR sensor uses I independently of the tractor beam");
	Check(ResolvePad(DefaultLayout(Ride::Tank, Mode::Riding).pad[(unsigned)Action::Thermal], binds) == kPadX,
		"tank sensor uses X");
	Check(ResolvePad(DefaultLayout(Ride::Hoverbike, Mode::Riding).pad[(unsigned)Action::Thermal], binds) == kPadNone,
		"alien sensor does not steal a tractor-beam controller binding");

	{
		bool vats = false, wait = false, autoMove = false;
		for (Control control : kWithheld) {
			vats |= control == kVATS;
			wait |= control == kSleepWait;
			autoMove |= control == kAutoMove;
		}
		Check(vats && wait && autoMove && sizeof kWithheld / sizeof *kWithheld == 3, "no ride passes VATS, wait or auto move on to the game");
		//the horse has no action on V, T or Q, a key clash alone withholds nothing there
		const Layout horse = DefaultLayout(Ride::Horse, Mode::Riding);
		Check(!horse.present[(unsigned)Action::Ignition] && !horse.present[(unsigned)Action::Recover] && !horse.present[(unsigned)Action::Payload],
			"the horse owns none of the keys those controls sit on");
	}

	{
		//the pad's menu chord: both sticks unless another pair is chosen, every pair is two different digital buttons
		Check(MenuChordMask(0) == (PadMask(kPadL3) | PadMask(kPadR3)) && !strcmp(MenuChordFor(0).name, "L3 + R3"),
			"the settings menu opens on both stick clicks by default");
		bool pairs = true;
		for (unsigned i = 0; i + 1 < kMenuChordCount; i++) {
			const MenuChord& chord = MenuChordFor(i);
			uint16_t first = PadMask(chord.first), second = PadMask(chord.second);
			pairs &= first && second && first != second && MenuChordMask(i) == (first | second);
			for (unsigned j = 0; j < i; j++) pairs &= MenuChordMask(j) != MenuChordMask(i);
		}
		Check(pairs, "every menu chord is a different pair of digital pad buttons");
		Check(MenuChordMask(kMenuChordCount - 1) == 0 && !strcmp(MenuChordFor(kMenuChordCount - 1).name, "Off"),
			"the last choice opens the menu from the keyboard only");
		Check(MenuChordMask(kMenuChordCount) == MenuChordMask(0) && MenuChordMask(~0u) == MenuChordMask(0),
			"a choice past the list falls back to both sticks");
	}

	printf("%d failure(s)\n", failures);
	return failures ? 1 : 0;
}
