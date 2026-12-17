#pragma once

#include <cstdint>
#include <cstring>

namespace Drivables
{
	namespace RideControls
	{
		enum class Ride : uint8_t
		{
			OnFoot, Car, Motorbike, Bicycle, Skateboard, Hopper, Horse,
			Hoverbike,
			Vertibird,
			Plane,
			Boat,
			Parachute,
			Tank,
			Industrial,
			Balloon,
			Glider,
			Count
		};

		enum class Action : uint8_t
		{
			MoveForward, MoveBack, MoveLeft, MoveRight, Exit, Jump, Crouch, Boost, Handbrake, Horn, Lights, RadioPower, RadioNext,
			LookBack, Ignition, Recover, WeaponToggle, Reload, Fire, Aim, Payload,
			LandingGear, Cruise, FreeLook, Map, HorseCare, RudderLeft, RudderRight,
			TrimToggle,
			TrimUp,
			TrimDown,
			TrimIn,
			TrimOut,
			TrimReset,
			Kick,
			Throw,
			Flare,
			Camera,
			Work,
			Thermal,
			Footwork,
			UseSkateboard,
			AirLeanForward,
			AirLeanBack,
			Count
		};

		constexpr unsigned kRideCount = (unsigned)Ride::Count;
		constexpr unsigned kActionCount = (unsigned)Action::Count;

		//game control ids, OSInputGlobals keyBinds/mouseBinds/controllerBinds index
		enum Control : uint8_t
		{
			kForward = 0, kBackward, kLeft, kRight, kAttack, kActivate, kAimBlock,
			kReadyItem, kCrouch, kRun, kAlwaysRun, kAutoMove, kJump, kTogglePOV,
			kMenuMode, kSleepWait, kVATS, kNoControl = 0xFF
		};

		//game controls no ride passes on: the engine holds a vats request until the player can take it, a wait or an
		//auto move begun in the saddle would act on the rider
		constexpr Control kWithheld[] = {kAutoMove, kSleepWait, kVATS};

		//engine pad codes, Controls::GetUserAction device 3 (0xA24080 / 0xA23E10)
		enum Pad : uint8_t
		{
			kPadNone = 0, kPadUp = 1, kPadDown = 2, kPadRight = 4, kPadLeft = 5,
			kPadStart = 6, kPadBack = 7, kPadL3 = 8, kPadR3 = 9, kPadA = 10,
			kPadB = 11, kPadX = 12, kPadY = 13, kPadRB = 14, kPadLB = 15,
			kPadLT = 16, kPadRT = 17, kPadLSUp = 19, kPadLSDown = 20,
			kPadLSRight = 22, kPadLSLeft = 23, kPadCodeLimit = 24
		};

		enum class Source : uint8_t { None, Control, Key };

		struct Binding
		{
			Source source = Source::None;
			uint8_t code = 0;
		};

		inline Binding FromControl(uint8_t control) { return { Source::Control, control }; }
		inline Binding FromKey(uint8_t key) { return { key ? Source::Key : Source::None, key }; }

		struct PadState
		{
			uint16_t buttons = 0;
			uint8_t leftTrigger = 0, rightTrigger = 0;
			int16_t leftX = 0, leftY = 0;
		};

		constexpr int kStickThreshold = 7849;
		constexpr int kTriggerIntent = 30;

		inline uint16_t PadMask(uint8_t code)
		{
			switch (code) {
			case kPadUp: return 0x0001;
			case kPadDown: return 0x0002;
			case kPadRight: return 0x0008;
			case kPadLeft: return 0x0004;
			case kPadStart: return 0x0010;
			case kPadBack: return 0x0020;
			case kPadL3: return 0x0040;
			case kPadR3: return 0x0080;
			case kPadA: return 0x1000;
			case kPadB: return 0x2000;
			case kPadX: return 0x4000;
			case kPadY: return 0x8000;
			case kPadRB: return 0x0200;
			case kPadLB: return 0x0100;
			default: return 0;
			}
		}

		inline bool PadHeld(const PadState& pad, uint8_t code)
		{
			switch (code) {
			case kPadLT: return pad.leftTrigger != 0;
			case kPadRT: return pad.rightTrigger != 0;
			case kPadLSUp: return pad.leftY > kStickThreshold;
			case kPadLSDown: return pad.leftY < -kStickThreshold;
			case kPadLSRight: return pad.leftX > kStickThreshold;
			case kPadLSLeft: return pad.leftX < -kStickThreshold;
			default: {
				uint16_t mask = PadMask(code);
				return mask && (pad.buttons & mask) != 0;
			}
			}
		}

		struct PadName { uint8_t code; const char* name; };
		constexpr PadName kPadNames[] = {
			{ kPadUp, "DUp" }, { kPadDown, "DDown" }, { kPadLeft, "DLeft" }, { kPadRight, "DRight" },
			{ kPadStart, "Start" }, { kPadBack, "Back" }, { kPadL3, "L3" }, { kPadR3, "R3" },
			{ kPadA, "A" }, { kPadB, "B" }, { kPadX, "X" }, { kPadY, "Y" },
			{ kPadRB, "RB" }, { kPadLB, "LB" }, { kPadLT, "LT" }, { kPadRT, "RT" },
			{ kPadLSUp, "LSUp" }, { kPadLSDown, "LSDown" }, { kPadLSLeft, "LSLeft" }, { kPadLSRight, "LSRight" }
		};

		inline const char* PadCodeName(uint8_t code)
		{
			for (const PadName& entry : kPadNames) if (entry.code == code) return entry.name;
			return "None";
		}

		//the pad buttons that open the settings menu when pressed together, chosen by iPadConfigMenu. the last is none
		struct MenuChord {
			uint8_t first, second;
			const char* name;
		};
		constexpr MenuChord kMenuChords[] = {
			{kPadL3, kPadR3, "L3 + R3"}, {kPadLB, kPadRB, "LB + RB"}, {kPadBack, kPadStart, "Back + Start"},
			{kPadBack, kPadL3, "Back + L3"}, {kPadBack, kPadR3, "Back + R3"}, {kPadNone, kPadNone, "Off"}};
		constexpr unsigned kMenuChordCount = sizeof(kMenuChords) / sizeof(kMenuChords[0]);

		inline const MenuChord& MenuChordFor(unsigned choice) { return kMenuChords[choice < kMenuChordCount ? choice : 0]; }

		inline uint16_t MenuChordMask(unsigned choice)
		{
			const MenuChord& chord = MenuChordFor(choice);
			return PadMask(chord.first) | PadMask(chord.second);
		}

		inline bool SameName(const char* a, const char* b)
		{
			for (;; a++, b++) {
				char x = *a >= 'A' && *a <= 'Z' ? char(*a + 32) : *a;
				char y = *b >= 'A' && *b <= 'Z' ? char(*b + 32) : *b;
				if (x != y) return false;
				if (!x) return true;
			}
		}

		inline bool ParsePadCode(const char* text, uint8_t& code)
		{
			if (!text) return false;
			if (!*text || SameName(text, "None")) { code = kPadNone; return true; }
			for (const PadName& entry : kPadNames)
				if (SameName(text, entry.name)) { code = entry.code; return true; }
			return false;
		}

		//a pad binding either names a game control, so the player's own pad bind
		//follows, or a fixed engine pad code
		struct PadBinding
		{
			Source source = Source::None;
			uint8_t code = 0;
		};

		inline PadBinding PadControl(uint8_t control) { return { Source::Control, control }; }
		inline PadBinding PadButton(uint8_t code) { return { code ? Source::Key : Source::None, code }; }

		inline uint8_t ResolvePad(const PadBinding& binding, const uint8_t* controllerBinds)
		{
			if (binding.source == Source::Key) return binding.code;
			if (binding.source != Source::Control || !controllerBinds || binding.code >= 28) return kPadNone;
			uint8_t code = controllerBinds[binding.code];
			return code < kPadCodeLimit ? code : kPadNone;
		}

		//weapon-drawn riding swaps a few pad buttons over to fire and aim
		enum class Mode : uint8_t { Riding, WeaponDrawn, Count };

		//a hold pad binding only fires after the button stays down this long, so
		//a walking tap on a shared button never triggers it
		constexpr unsigned kPadHoldMs = 350;

		struct Layout
		{
			PadBinding pad[kActionCount];
			bool present[kActionCount];
			bool hold[kActionCount];
		};

		inline Ride ClassifyRide(bool livingMount, bool fixedWing, bool boat, bool rotorcraft,
			bool hoverBike, bool hopper, bool deck, bool motorcycle, bool pedal, bool tracked)
		{
			if (livingMount) return Ride::Horse;
			if (tracked) return Ride::Tank;
			if (fixedWing) return Ride::Plane;
			if (boat) return Ride::Boat;
			if (rotorcraft) return Ride::Vertibird;
			if (hoverBike) return Ride::Hoverbike;
			if (hopper) return Ride::Hopper;
			if (deck) return Ride::Skateboard;
			if (motorcycle) return Ride::Motorbike;
			if (pedal) return Ride::Bicycle;
			return Ride::Car;
		}

		inline bool IsMove(Action action)
		{
			return action <= Action::MoveRight || action == Action::AirLeanForward || action == Action::AirLeanBack;
		}

		inline Binding DefaultKey(Action action)
		{
			switch (action) {
			case Action::MoveForward: return FromControl(kForward);
			case Action::MoveBack: return FromControl(kBackward);
			case Action::MoveLeft: return FromControl(kLeft);
			case Action::MoveRight: return FromControl(kRight);
			case Action::Exit: return FromControl(kActivate);
			case Action::Jump: return FromControl(kJump);
			case Action::Crouch: return FromControl(kCrouch);
			case Action::Boost: return FromKey(42);
			case Action::AirLeanForward: return FromKey(42);
			case Action::AirLeanBack: return FromKey(29);
			case Action::Handbrake: return FromKey(56);
			case Action::Horn: return FromKey(19);
			case Action::Lights: return FromKey(38);
			case Action::RadioPower: return FromKey(36);
			case Action::RadioNext: return FromKey(37);
			case Action::LookBack: return FromKey(46);
			case Action::Ignition: return FromKey(47);
			case Action::Recover: return FromKey(20);
			case Action::WeaponToggle: return FromKey(34);
			case Action::Reload: return FromControl(kReadyItem);
			case Action::Fire: return FromControl(kAttack);
			case Action::Aim: return FromControl(kAimBlock);
			case Action::Payload: return FromKey(16);
			case Action::LandingGear: return FromKey(49);
			case Action::Work: return FromKey(49);
			case Action::Thermal: return FromKey(23);
			case Action::Cruise: return FromKey(76);
			case Action::Flare: return FromKey(79);
			case Action::FreeLook: case Action::Camera: return FromControl(kTogglePOV);
			case Action::Map: return FromControl(kMenuMode);
			case Action::HorseCare: return FromKey(35);
			case Action::Footwork: return FromKey(45);
			case Action::RudderLeft: return FromControl(kLeft);
			case Action::RudderRight: return FromControl(kRight);
			case Action::TrimToggle: return FromKey(0x37);
			case Action::TrimUp: return FromKey(0x48);
			case Action::TrimDown: return FromKey(0x50);
			case Action::TrimIn: return FromKey(0x4B);
			case Action::TrimOut: return FromKey(0x4D);
			case Action::TrimReset: return FromKey(0x52);
			case Action::Kick: return FromControl(kAttack);
			case Action::Throw: return FromControl(kAimBlock);
			default: return {};
			}
		}

		inline void Put(Layout& layout, Action action, PadBinding pad)
		{
			layout.present[(unsigned)action] = true;
			layout.pad[(unsigned)action] = pad;
		}

		//the keyboard-only present flag keeps an action live on rides whose pad
		//has no button for it
		inline void KeyOnly(Layout& layout, Action action)
		{
			layout.present[(unsigned)action] = true;
			layout.pad[(unsigned)action] = {};
		}

		inline void PutRoadExtras(Layout& layout, bool radio)
		{
			Put(layout, Action::Lights, PadButton(kPadUp));
			Put(layout, Action::Ignition, PadButton(kPadDown));
			if (radio) {
				Put(layout, Action::RadioPower, PadButton(kPadLeft));
				Put(layout, Action::RadioNext, PadButton(kPadRight));
			}
		}

		inline uint8_t ActionPadCode(const Layout& layout, Action action, const uint8_t* binds)
		{
			if (action >= Action::Count) return kPadNone;
			if (layout.present[(unsigned)action]) return ResolvePad(layout.pad[(unsigned)action], binds);
			Binding game = DefaultKey(action);
			return game.source == Source::Control ? ResolvePad(PadControl(game.code), binds) : kPadNone;
		}

		inline void PutTrim(Layout& layout)
		{
			KeyOnly(layout, Action::TrimToggle);
			KeyOnly(layout, Action::TrimUp);
			KeyOnly(layout, Action::TrimDown);
			KeyOnly(layout, Action::TrimIn);
			KeyOnly(layout, Action::TrimOut);
			KeyOnly(layout, Action::TrimReset);
		}

		//a drawn weapon keeps the game's ready item semantics on the pad, tap
		//reloads and hold holsters, so the toggle only draws from the pad
		inline void PutWeapons(Layout& layout, Mode mode)
		{
			if (mode == Mode::WeaponDrawn) {
				KeyOnly(layout, Action::WeaponToggle);
				Put(layout, Action::Reload, PadControl(kReadyItem));
				Put(layout, Action::Fire, PadButton(kPadRB));
				Put(layout, Action::Aim, PadButton(kPadLB));
			}
			else {
				Put(layout, Action::WeaponToggle, PadControl(kReadyItem));
				KeyOnly(layout, Action::Reload);
				KeyOnly(layout, Action::Fire);
			}
		}

		inline Layout DefaultLayout(Ride ride, Mode mode)
		{
			Layout layout{};
			bool drawn = mode == Mode::WeaponDrawn;
			if (ride == Ride::OnFoot) {
				KeyOnly(layout, Action::UseSkateboard);
				Put(layout, Action::HorseCare, PadButton(kPadDown));
				layout.hold[(unsigned)Action::HorseCare] = true;
				return layout;
			}
			Put(layout, Action::Camera, PadButton(kPadBack));
			if (ride == Ride::Parachute) {
				for (unsigned i = 0; i <= (unsigned)Action::MoveRight; i++) KeyOnly(layout, (Action)i);
				Put(layout, Action::Exit, PadControl(kActivate));
				Put(layout, Action::Boost, PadControl(kRun));
				Put(layout, Action::Crouch, PadControl(kCrouch));
				return layout;
			}
			for (unsigned i = 0; i <= (unsigned)Action::MoveRight; i++) KeyOnly(layout, (Action)i);
			Put(layout, Action::Exit, PadControl(kActivate));
			Put(layout, Action::Map, PadControl(kMenuMode));
			PutTrim(layout);
			switch (ride) {
			case Ride::Industrial:
				Put(layout, Action::Work, PadButton(kPadY));
				Put(layout, Action::Jump, PadButton(kPadRB));
				Put(layout, Action::Crouch, PadButton(kPadLB));
				KeyOnly(layout, Action::Handbrake);
				Put(layout, Action::Horn, PadButton(kPadL3));
				Put(layout, Action::LookBack, PadButton(kPadR3));
				Put(layout, Action::Recover, PadButton(kPadBack));
				PutRoadExtras(layout, true);
				break;
			case Ride::Car:
				Put(layout, Action::Handbrake, drawn ? PadBinding{} : PadButton(kPadLB));
				Put(layout, Action::Boost, drawn ? PadBinding{} : PadButton(kPadRB));
				Put(layout, Action::Horn, PadButton(kPadL3));
				Put(layout, Action::LookBack, PadButton(kPadR3));
				Put(layout, Action::Recover, PadButton(kPadBack));
				PutRoadExtras(layout, true);
				PutWeapons(layout, mode);
				break;
			case Ride::Motorbike:
				KeyOnly(layout, Action::AirLeanForward);
				KeyOnly(layout, Action::AirLeanBack);
				Put(layout, Action::Jump, PadControl(kJump));
				Put(layout, Action::Handbrake, drawn ? PadBinding{} : PadButton(kPadLB));
				Put(layout, Action::Boost, drawn ? PadBinding{} : PadButton(kPadRB));
				Put(layout, Action::Horn, PadButton(kPadL3));
				Put(layout, Action::LookBack, PadButton(kPadR3));
				Put(layout, Action::Recover, PadButton(kPadBack));
				PutRoadExtras(layout, true);
				PutWeapons(layout, mode);
				break;
			case Ride::Bicycle:
				Put(layout, Action::Jump, PadControl(kJump));
				if (!drawn) Put(layout, Action::Kick, PadButton(kPadLB));
				Put(layout, Action::Throw, PadButton(kPadUp));
				KeyOnly(layout, Action::Lights);
				Put(layout, Action::Boost, drawn ? PadBinding{} : PadButton(kPadRB));
				KeyOnly(layout, Action::Handbrake);
				Put(layout, Action::Horn, PadButton(kPadL3));
				Put(layout, Action::LookBack, PadButton(kPadR3));
				Put(layout, Action::Recover, PadButton(kPadBack));
				PutWeapons(layout, mode);
				break;
			case Ride::Skateboard:
				Put(layout, Action::Jump, PadControl(kJump));
				Put(layout, Action::Boost, PadButton(kPadRB));
				Put(layout, Action::Handbrake, PadButton(kPadLB));
				Put(layout, Action::Crouch, PadControl(kCrouch));
				Put(layout, Action::LookBack, PadButton(kPadR3));
				Put(layout, Action::Recover, PadButton(kPadBack));
				break;
			case Ride::Hopper:
				Put(layout, Action::Jump, PadControl(kJump));
				Put(layout, Action::LookBack, PadButton(kPadR3));
				Put(layout, Action::Recover, PadButton(kPadBack));
				PutWeapons(layout, mode);
				break;
			case Ride::Horse:
				Put(layout, Action::Footwork, drawn ? PadBinding{} : PadButton(kPadLB));
				Put(layout, Action::Jump, PadControl(kJump));
				//a drawn weapon gives RB to fire, boost takes the stick click and the kick D-pad right
				Put(layout, Action::Boost, PadButton(drawn ? kPadL3 : kPadRB));
				Put(layout, Action::FreeLook, drawn ? PadBinding{} : PadButton(kPadLeft));
				Put(layout, Action::Horn, PadButton(drawn ? kPadRight : kPadL3));
				Put(layout, Action::LookBack, PadButton(kPadR3));
				Put(layout, Action::HorseCare, PadButton(kPadUp));
				Put(layout, Action::Handbrake, PadButton(kPadDown));
				PutWeapons(layout, mode);
				break;
			case Ride::Hoverbike:
				KeyOnly(layout, Action::Thermal);
				Put(layout, Action::Jump, PadControl(kJump));
				KeyOnly(layout, Action::Handbrake);
				Put(layout, Action::Boost, drawn ? PadBinding{} : PadButton(kPadRB));
				Put(layout, Action::Horn, PadButton(kPadL3));
				Put(layout, Action::LookBack, PadButton(kPadR3));
				PutRoadExtras(layout, true);
				PutWeapons(layout, mode);
				break;
			case Ride::Vertibird:
				Put(layout, Action::Jump, PadButton(kPadRB));
				Put(layout, Action::Crouch, PadButton(kPadLB));
				Put(layout, Action::Fire, PadControl(kAttack));
				Put(layout, Action::Reload, PadControl(kReadyItem));
				Put(layout, Action::Payload, PadButton(kPadY));
				Put(layout, Action::LandingGear, PadButton(kPadR3));
				Put(layout, Action::Horn, PadButton(kPadL3));
				Put(layout, Action::Lights, PadButton(kPadUp));
				Put(layout, Action::Ignition, PadButton(kPadDown));
				Put(layout, Action::RadioPower, PadButton(kPadLeft));
				Put(layout, Action::RadioNext, PadButton(kPadRight));
				Put(layout, Action::Flare, PadButton(kPadLT));
				KeyOnly(layout, Action::Boost);
				break;
			case Ride::Glider:
				Put(layout, Action::Jump, PadButton(kPadRB));
				Put(layout, Action::Crouch, PadButton(kPadLB));
				break;
			case Ride::Balloon:
				Put(layout, Action::Jump, PadButton(kPadRB));
				Put(layout, Action::Crouch, PadButton(kPadLB));
				Put(layout, Action::Ignition, PadButton(kPadDown));
				break;
			case Ride::Plane:
				Put(layout, Action::Fire, PadButton(kPadX));
				KeyOnly(layout, Action::Reload);
				Put(layout, Action::RudderLeft, PadButton(kPadLB));
				Put(layout, Action::RudderRight, PadButton(kPadRB));
				KeyOnly(layout, Action::Aim);
				Put(layout, Action::Payload, PadButton(kPadY));
				Put(layout, Action::Cruise, PadButton(kPadUp));
				Put(layout, Action::LandingGear, PadButton(kPadL3));
				Put(layout, Action::LookBack, PadButton(kPadR3));
				Put(layout, Action::Ignition, PadButton(kPadDown));
				Put(layout, Action::RadioPower, PadButton(kPadLeft));
				Put(layout, Action::RadioNext, PadButton(kPadRight));
				break;
			case Ride::Boat:
				Put(layout, Action::Horn, PadButton(kPadL3));
				Put(layout, Action::LookBack, PadButton(kPadR3));
				PutRoadExtras(layout, true);
				break;
			case Ride::Tank:
				Put(layout, Action::Thermal, PadControl(kReadyItem));
				//the left stick drives the tracks, the right stick lays the turret through
				//the camera, the triggers are the gun
				Put(layout, Action::Fire, PadControl(kAttack));
				Put(layout, Action::Aim, PadControl(kAimBlock));
				KeyOnly(layout, Action::Reload);
				Put(layout, Action::Payload, PadButton(kPadY));
				Put(layout, Action::Handbrake, PadButton(kPadLB));
				Put(layout, Action::Horn, PadButton(kPadL3));
				Put(layout, Action::LookBack, PadButton(kPadR3));
				Put(layout, Action::Recover, PadButton(kPadBack));
				PutRoadExtras(layout, true);
				break;
			default:
				break;
			}
			return layout;
		}

		//rotorcraft and tanks drive on the left stick and keep the triggers for the gun
		inline bool TriggersDrive(Ride ride)
		{
			return ride != Ride::OnFoot && ride != Ride::Parachute && ride != Ride::Vertibird
				&& ride != Ride::Balloon && ride != Ride::Glider && ride != Ride::Tank;
		}

		inline bool HoldSatisfied(bool down, unsigned downSinceMs, unsigned nowMs)
		{
			return down && nowMs - downSinceMs >= kPadHoldMs;
		}

		inline bool AxisOwned(Ride ride, uint8_t code)
		{
			if (ride == Ride::OnFoot) return false;
			if (code == kPadLT || code == kPadRT) return TriggersDrive(ride);
			return code == kPadLSUp || code == kPadLSDown || code == kPadLSLeft || code == kPadLSRight;
		}

		//movement reads the ride's drive axes on the pad, a digital intent for
		//chords and presentation, the analogue value stays with the drive sampler
		inline bool MovePadHeld(Ride ride, const PadState& pad, Action action)
		{
			bool triggers = TriggersDrive(ride);
			switch (action) {
			case Action::MoveForward: return triggers ? pad.rightTrigger > kTriggerIntent : pad.leftY > kStickThreshold;
			case Action::MoveBack: return triggers ? pad.leftTrigger > kTriggerIntent : pad.leftY < -kStickThreshold;
			case Action::MoveLeft: return pad.leftX < -kStickThreshold;
			case Action::MoveRight: return pad.leftX > kStickThreshold;
			case Action::AirLeanForward: return ride == Ride::Motorbike && PadHeld(pad, kPadLSUp);
			case Action::AirLeanBack: return ride == Ride::Motorbike && PadHeld(pad, kPadLSDown);
			default: return false;
			}
		}

		constexpr const char* kRideNames[kRideCount] = {
			"OnFoot", "Car", "Motorbike", "Bicycle", "Skateboard", "Hopper", "Horse",
			"Hoverbike", "Vertibird", "Plane", "Boat", "Parachute", "Tank", "Industrial", "Balloon", "Glider"};

		constexpr const char* kActionNames[kActionCount] = {
			"MoveForward", "MoveBack", "MoveLeft", "MoveRight", "Exit", "Jump", "Crouch", "Boost",
			"Handbrake", "Horn", "Lights", "RadioPower", "RadioNext", "LookBack", "Ignition", "Recover",
			"WeaponToggle", "Reload", "Fire", "Aim", "Payload", "LandingGear", "Cruise", "FreeLook", "Map",
			"HorseCare", "RudderLeft", "RudderRight", "TrimToggle", "TrimUp", "TrimDown", "TrimIn",
			"TrimOut", "TrimReset", "Kick", "Throw", "Flare", "Camera", "Work", "Thermal", "Footwork", "UseSkateboard",
			"AirLeanForward", "AirLeanBack"};

		struct PadOverride
		{
			Ride ride = Ride::Count;
			Action action = Action::Count;
			uint8_t code = kPadNone;
		};

		//"Car.Horn" = "L3", the pad half only, keyboard keys stay in [Keys]
		inline bool ParsePadOverride(const char* name, const char* value, PadOverride& out)
		{
			if (!name || !value) return false;
			const char* dot = strchr(name, '.');
			if (!dot) return false;
			char ride[32];
			size_t length = (size_t)(dot - name);
			if (length >= sizeof(ride)) return false;
			memcpy(ride, name, length);
			ride[length] = 0;
			PadOverride parsed;
			for (unsigned i = 0; i < kRideCount; i++) if (SameName(ride, kRideNames[i])) parsed.ride = (Ride)i;
			for (unsigned i = 0; i < kActionCount; i++) if (SameName(dot + 1, kActionNames[i])) parsed.action = (Action)i;
			if (parsed.ride == Ride::Count || parsed.action == Action::Count || parsed.action == Action::UseSkateboard || IsMove(parsed.action)) return false;
			if (!ParsePadCode(value, parsed.code)) return false;
			out = parsed;
			return true;
		}

		inline bool IsTrim(Action action) { return action >= Action::TrimToggle && action <= Action::TrimReset; }

		inline bool PadEligible(Ride ride, Action action)
		{
			if (action >= Action::Count || IsMove(action) || IsTrim(action)) return false;
			unsigned i = (unsigned)action;
			return DefaultLayout(ride, Mode::Riding).present[i] || DefaultLayout(ride, Mode::WeaponDrawn).present[i];
		}

		//an override lands in the modes whose default gives the action a pad
		//button, so a weapon-drawn pause stays paused and a drawn-only gun stays
		//drawn-only. an action with no default pad button takes it everywhere
		inline bool OverrideTargets(Ride ride, Action action, Mode mode)
		{
			unsigned i = (unsigned)action;
			Layout riding = DefaultLayout(ride, Mode::Riding), drawn = DefaultLayout(ride, Mode::WeaponDrawn);
			bool padRiding = riding.present[i] && riding.pad[i].source != Source::None;
			bool padDrawn = drawn.present[i] && drawn.pad[i].source != Source::None;
			if (padRiding || padDrawn) return mode == Mode::Riding ? padRiding : padDrawn;
			return (mode == Mode::Riding ? riding : drawn).present[i];
		}

		inline void ApplyPadOverrides(Layout& layout, Ride ride, Mode mode,
			const PadOverride* overrides, unsigned count)
		{
			for (unsigned i = 0; i < count; i++) {
				const PadOverride& entry = overrides[i];
				unsigned action = (unsigned)entry.action;
				if (entry.ride != ride || action >= kActionCount || !layout.present[action]) continue;
				if (!OverrideTargets(ride, entry.action, mode)) continue;
				layout.pad[action] = PadButton(entry.code);
			}
		}

		constexpr const char* kRideLabels[kRideCount] = {
			"ON FOOT", "CAR", "MOTORBIKE", "BICYCLE", "SKATEBOARD", "HOPPER", "MOUNT",
			"HOVERBIKE", "VERTIBIRD", "PLANE", "BOAT", "PARACHUTE", "TANK", "INDUSTRIAL", "BALLOON", "HANG GLIDER"};

		inline const char* ActionLabel(Ride ride, Action action)
		{
			switch (action) {
			case Action::Exit:
				return ride == Ride::Parachute ? "Deploy / cut away" : ride == Ride::Horse ? "Dismount / tether"
					: ride == Ride::Boat ? "Exit to deck" : "Get off";
			case Action::Jump:
				return ride == Ride::Motorbike ? "Wheelie" : ride == Ride::Bicycle ? "Wheelie / hop"
					: ride == Ride::Skateboard                                     ? "Ollie"
					: ride == Ride::Hopper                                         ? "Charged jump"
					: ride == Ride::Hoverbike                                      ? "Hop"
					: ride == Ride::Glider                                         ? "Launch"
					: ride == Ride::Vertibird                                      ? "Climb"
					: ride == Ride::Balloon                                        ? "Burner"
																				   : "Jump";
			case Action::Crouch:
				return ride == Ride::Glider ? "Air brake" : ride == Ride::Vertibird ? "Descend"
					: ride == Ride::Balloon                                         ? "Crown vent"
					: ride == Ride::Parachute                                       ? "Fast descent"
																					: "Crouch";
			case Action::AirLeanForward: return "Lean forward in air";
			case Action::AirLeanBack: return "Lean back in air";
			case Action::Boost:
				return ride == Ride::Bicycle ? "Sprint" : ride == Ride::Skateboard ? "Sprint kick"
					: ride == Ride::Horse ? "Gait up / sprint" : ride == Ride::Parachute ? "Dive" : "Boost";
			case Action::Handbrake:
				return ride == Ride::Horse ? "Stop" : ride == Ride::Skateboard ? "Manual" : "Handbrake";
			case Action::Horn:
				return ride == Ride::Car ? "Horn / siren" : ride == Ride::Bicycle ? "Bell"
					: ride == Ride::Horse                                         ? "Kick or call"
					: ride == Ride::Hoverbike                                     ? "Repulsor"
																				  : "Horn";
			case Action::Lights: return ride == Ride::Vertibird ? "Searchlight" : "Lights";
			case Action::RadioPower: return "Radio on / off";
			case Action::RadioNext: return "Next station";
			case Action::LookBack: return "Look back";
			case Action::Ignition: return ride == Ride::Balloon ? "Pilot light" : "Ignition";
			case Action::Recover: return "Recover (hold pad)";
			case Action::Camera: return "Change camera (tap)";
			case Action::WeaponToggle: return "Draw weapon";
			case Action::Reload: return ride == Ride::Vertibird ? "Thermal / stow gun"
				: ride == Ride::Plane ? "IR (if fitted) / stow gun" : "Reload / holster";
			case Action::Fire: return ride == Ride::Vertibird || ride == Ride::Plane ? "Nose gun" : "Fire (gun out)";
			case Action::Aim: return ride == Ride::Plane ? "Free look / aim" : "Aim (gun out)";
			case Action::Payload: return "Payload";
			case Action::LandingGear: return "Landing gear";
			case Action::Work: return "Work mode";
			case Action::Thermal: return "IR sensor (if fitted)";
			case Action::Cruise: return "Cruise hold";
			case Action::Flare: return "Flares";
			case Action::FreeLook: return "Free look / view";
			case Action::Map: return "Map";
			case Action::HorseCare: return ride == Ride::OnFoot ? "Whistle / pet (hold)" : "Reassure / pat";
			case Action::UseSkateboard: return "Use skateboard";
			case Action::Footwork: return "Piaffe / sidestep (hold)";
			case Action::RudderLeft: return "Rudder left";
			case Action::RudderRight: return "Rudder right";
			case Action::Kick: return "Race kick";
			case Action::Throw: return "Race dynamite";
			default: return kActionNames[(unsigned)action < kActionCount ? (unsigned)action : 0];
			}
		}

		inline const char* PadButtonLabel(uint8_t code)
		{
			switch (code) {
			case kPadUp: return "D-PAD UP";
			case kPadDown: return "D-PAD DOWN";
			case kPadLeft: return "D-PAD LEFT";
			case kPadRight: return "D-PAD RIGHT";
			case kPadStart: return "START";
			case kPadBack: return "BACK";
			case kPadNone: return "UNBOUND";
			default: return PadCodeName(code);
			}
		}

		inline const char* ControlLabel(uint8_t control)
		{
			switch (control) {
			case kForward: return "FORWARD"; case kBackward: return "BACK"; case kLeft: return "LEFT";
			case kRight: return "RIGHT"; case kAttack: return "ATTACK"; case kActivate: return "ACTIVATE";
			case kAimBlock: return "AIM"; case kReadyItem: return "READY WEAPON"; case kCrouch: return "SNEAK";
			case kRun: return "RUN"; case kJump: return "JUMP"; case kTogglePOV: return "POV";
			case kMenuMode: return "PIP-BOY"; default: return "GAME CONTROL";
			}
		}

		//buttons a ride takes from every other reader, fixed buttons only. game-control
		//bindings stay visible so the engine's own consumers keep them
		inline uint16_t ConsumedButtons(Ride ride, const Layout& layout)
		{
			if (ride == Ride::OnFoot) return 0;
			uint16_t mask = 0;
			for (unsigned i = 0; i < kActionCount; i++)
				if (layout.present[i] && layout.pad[i].source == Source::Key) mask |= PadMask(layout.pad[i].code);
			return mask;
		}

		struct Collision { Action first = Action::Count, second = Action::Count; uint8_t code = 0; };

		//an action that sits on the same button in the standing layout is passed over, the game's own binds put it there
		inline Collision FindPadCollision(Ride ride, const Layout& layout, const uint8_t* controllerBinds,
			const Layout* standing = nullptr)
		{
			uint8_t owner[kPadCodeLimit];
			memset(owner, 0xFF, sizeof(owner));
			auto stands = [&](unsigned action, uint8_t code) {
				return standing && standing->present[action] && ResolvePad(standing->pad[action], controllerBinds) == code;
			};
			for (unsigned i = 0; i < kActionCount; i++) {
				if (!layout.present[i]) continue;
				uint8_t code = ResolvePad(layout.pad[i], controllerBinds);
				if (code == kPadNone) continue;
				if (AxisOwned(ride, code)) {
					if (!stands(i, code)) return {Action::Count, (Action)i, code};
					continue;
				}
				if (owner[code] != 0xFF) {
					bool viewRecovery = (Action)owner[code] == Action::Recover && (Action)i == Action::Camera;
					if (!viewRecovery && !(stands(owner[code], code) && stands(i, code)))
						return {(Action)owner[code], (Action)i, code};
				}
				owner[code] = (uint8_t)i;
			}
			return {};
		}
	}
}
