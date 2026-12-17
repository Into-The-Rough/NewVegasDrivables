#include "nvse/GameAPI.h"
#include "nvse/GameOSDepend.h"
#include "nvse/GameUI.h"
#include "internal/xinput.h"
#include "RideControls.h"
#include "PlayerDriveInput.h"
#include "dynamics/MotorcycleAirControl.h"
#include "BoardShortcut.h"
#include "Config.h"
#include "ConfigMenu.h"
#include "EngineUI.h"
#include "Log.h"
#include "PadOwnership.h"
#include "RideViewPolicy.h"
#include "RideCameraInput.h"
#include "InputDevicePolicy.h"
#if DRIVABLES_RAIL
#include "TrainCab.h"
#endif
#include "MountAbility.h"
#include "HorseRiderTrace.h"
#include <cstring>
#include <vector>

namespace Drivables {
	void SuppressMappedControlDevices(OSInputGlobals*, ControlCode, bool, bool, bool);
}
namespace Drivables {
	extern Config s_cfgGlobal;
}

namespace Drivables::RideControls {
	constexpr UInt32 kCurrentPad = 0x11F35A8;
	constexpr UInt32 kPreviousPad = 0x11F35B8;
	//set each poll when XInputGetState(0) succeeds and the controller is enabled
	constexpr UInt32 kPadReady = 0x11F35C8;
	constexpr UInt32 kGameMode = 1;
	//PlayerCharacter::Update sets it at 0x942b38 while a vats request waits for the player, Revert clears it at 0x95ca93
	constexpr UInt32 kVatsWaiting = 0x11E0780;

	struct Snapshot {
		UInt8 keys[256]{};
		UInt8 mouse[8]{};
		UInt8 keyBinds[MAX_CONTROL_BIND]{}, mouseBinds[MAX_CONTROL_BIND]{}, padBinds[MAX_CONTROL_BIND]{};
		bool swapMouse = false;
		int wheel = 0;
		PadState pad{};
		XINPUT_GAMEPAD_EX rawPad{};
		bool live = false, padConnected = false;
		bool dialogue = false;
	};

	static Snapshot s_now, s_before;
	//xnvse DIHookControl: a vtable, then seven flag bytes a key, the first is the device's own state before DisableKey or
	//another plugin clears it. keys 256 to 263 are the mouse buttons
	static UInt8* s_deviceKeys = nullptr;
	static UInt8 s_clearedLogged[32];

	void BindDeviceState(void* hook) { s_deviceKeys = hook ? (UInt8*)hook + 4 : nullptr; }

	static bool DeviceDown(unsigned code) { return s_deviceKeys && s_deviceKeys[code * 7]; }
	static Ride s_ride = Ride::OnFoot;
	static Mode s_mode = Mode::Riding;
	static bool s_rideWeaponsOut = false;
	static Layout s_layout = DefaultLayout(Ride::OnFoot, Mode::Riding);
	static Layout s_kitLayout;
	//actions the ridden mount cannot do, off the layout so nothing names them and their keys stay the game's
	static uint64_t s_absent = 0;
	static Binding s_keys[kActionCount];
	static bool s_held[kActionCount], s_wasHeld[kActionCount], s_padHeld[kActionCount], s_keyHeld[kActionCount];
	static bool s_killCamSwallow = false;
	static bool s_swallowActivate = false;
	static float s_killCamPrev = 0;
	static bool s_padLast = false;
	static UInt32 s_padDownSince[kActionCount];
	static std::vector<PadOverride> s_baseOverrides, s_userOverrides;
	static bool s_padRaw[kActionCount];
	static RideViewPolicy::State s_viewPress, s_keyViewPress;
	static bool s_cameraTap = false;
	static int s_wheelSteps = 0;
	static int s_weaponWheelSteps = 0;
	//a button held across a layout change belongs to the old layout until it is let go
	static bool s_padLatched[kActionCount];

	static void Evaluate(bool edges);

	static bool KeyDown(const Snapshot& snap, unsigned key)
	{
		return key && key < sizeof(snap.keys) && snap.keys[key] != 0;
	}

	static bool MouseDown(const Snapshot& snap, unsigned button)
	{
		if (button == 8) return snap.wheel > 0;
		if (button == 9) return snap.wheel < 0;
		if (button < 2 && snap.swapMouse) button = 1 - button;
		return button < sizeof(snap.mouse) && snap.mouse[button] != 0;
	}

	static bool KeySideHeld(const Snapshot& snap, const Binding& binding)
	{
		if (binding.source == Source::Key) return KeyDown(snap, binding.code);
		if (binding.source != Source::Control || binding.code >= MAX_CONTROL_BIND) return false;
		UInt8 key = snap.keyBinds[binding.code], mouse = snap.mouseBinds[binding.code];
		return (key != 0xFF && KeyDown(snap, key)) || (mouse != 0xFF && MouseDown(snap, mouse));
	}

	static UInt8 KeySideKey(const Snapshot& snap, const Binding& binding)
	{
		if (binding.source == Source::Key) return binding.code;
		if (binding.source != Source::Control || binding.code >= MAX_CONTROL_BIND) return 0xFF;
		return snap.keyBinds[binding.code];
	}

	static bool PadSideHeld(const Snapshot& snap, const PadBinding& binding)
	{
		UInt8 code = ResolvePad(binding, snap.padBinds);
		return code != kPadNone && PadHeld(snap.pad, code);
	}

	static bool InputOpen()
	{
		InterfaceManager* ui = InterfaceManager::GetSingleton();
		return ui && ui->currentMode == kGameMode && !ConsoleIsOpen() && !ConfigMenu::IsOpen()
			&& (s_ride != Ride::Horse || !DialogMenu::Get());
	}

	static bool SkateboardInputOpen()
	{
		const auto& binding = BoardShortcut::Get();
		if ((!binding.key && !binding.first) || s_ride != Ride::OnFoot || !InputOpen()) return false;
		return !InterfaceManager::GetSingleton()->pipBoyMode && !MessageMenu::Get();
	}

	static void ChordOnFoot(bool both);
	static bool ViewControlOwned();
	//every ride but the parachute steps its chase views on the wheel
	static bool WheelOwned() { return s_ride != Ride::OnFoot && s_ride != Ride::Parachute; }
	static uint16_t s_chordSwallow = 0; //bits swallowed by a chord until its buttons release

	static void CapturePad()
	{
		const auto* stored = (const XINPUT_GAMEPAD_EX*)kCurrentPad;
		s_now.padConnected = *(const UInt8*)kPadReady != 0;
		bool horse = s_ride == Ride::Horse;
		s_now.dialogue = horse && (DialogMenu::Get() || (s_before.dialogue && !InputOpen()));
		XINPUT_GAMEPAD_EX raw;
		if (!s_now.padConnected) s_now.rawPad = {};
		else s_now.rawPad = PadOwnership::RawPad(raw) ? raw : *stored;
		const auto& pad = s_now.rawPad;
		s_now.pad.buttons = pad.wButtons;
		s_now.pad.leftTrigger = pad.bLeftTrigger;
		s_now.pad.rightTrigger = pad.bRightTrigger;
		s_now.pad.leftX = pad.sThumbLX;
		s_now.pad.leftY = pad.sThumbLY;
		if (horse && s_before.dialogue && !s_now.dialogue) {
			for (unsigned i = 0; i < kActionCount; i++)
				if (!IsMove((Action)i) && PadSideHeld(s_before, s_layout.pad[i])) s_padLatched[i] = true;
		}
#if defined(DRIVABLES_BUILD_MODE) && DRIVABLES_BUILD_MODE == 0
		if (horse && (s_now.dialogue || s_before.dialogue))
			HorseRiderTrace::Dialogue(s_now.dialogue, s_now.dialogue != s_before.dialogue, s_now.padConnected, s_before.padConnected);
#else
		if (horse && s_now.dialogue != s_before.dialogue)
			Log("mount dialogue: open %u pad ready %u previous %u", s_now.dialogue, s_now.padConnected, s_before.padConnected);
#endif
	}

	void Capture(OSInputGlobals* input)
	{
		s_before = s_now;
		if (!input) {
			s_now = {};
			BoardShortcut::Reset();
			CancelCameraInput();
			return;
		}
		memcpy(s_now.keys, input->currKeyStates, sizeof(s_now.keys));
		memcpy(s_now.mouse, input->currButtonStates, sizeof(s_now.mouse));
		for (unsigned key = 0; key < sizeof(s_now.keys); key++) {
			if (s_now.keys[key] || !DeviceDown(key)) continue;
			s_now.keys[key] = 0x80;
			if (s_ride == Ride::OnFoot || (s_clearedLogged[key >> 3] & (1 << (key & 7)))) continue;
			s_clearedLogged[key >> 3] |= 1 << (key & 7);
			Log("ride controls: key %02X is down on the device and cleared from the game's input, read from the device", key);
		}
		for (unsigned button = 0; button < sizeof(s_now.mouse); button++)
			if (!s_now.mouse[button] && DeviceDown(256 + button)) s_now.mouse[button] = 0x80;
		memcpy(s_now.keyBinds, input->keyBinds, sizeof(s_now.keyBinds));
		memcpy(s_now.mouseBinds, input->mouseBinds, sizeof(s_now.mouseBinds));
		memcpy(s_now.padBinds, input->controllerBinds, sizeof(s_now.padBinds));
		s_now.swapMouse = input->ltrtButtonState != 0;
		s_now.wheel = input->currMouseWheelScroll;
		CapturePad();
		const auto* pad = &s_now.rawPad;
		s_now.live = true;
		static InputDevicePolicy::State activity;
		InputDevicePolicy::Update(activity, s_now.keys, s_now.mouse,
			input->currMouseMovementX, input->currMouseMovementY, s_now.wheel,
			{pad->wButtons, pad->bLeftTrigger, pad->bRightTrigger,
				pad->sThumbLX, pad->sThumbLY, pad->sThumbRX, pad->sThumbRY},
			s_now.padConnected);
		s_padLast = activity.usingPad;

		Evaluate(true);
		if (s_now.wheel && WheelOwned() && InputOpen()) {
			int step = s_now.wheel > 0 ? 1 : -1;
			if (s_mode == Mode::WeaponDrawn && !s_held[(unsigned)Action::LookBack]) s_weaponWheelSteps += step;
			else s_wheelSteps += step;
		}
		//pressing the menu chord's buttons together opens the settings menu. on a ride the actions those buttons
		//carry on their own, horn and look back on the sticks, latch off the moment the chord lands
		const uint16_t chord = MenuChordMask(s_cfgGlobal.padConfigMenu);
		bool both = chord && (s_now.pad.buttons & chord) == chord;
		bool bothBefore = chord && (s_before.rawPad.wButtons & chord) == chord;
		if (s_ride != Ride::OnFoot && InputOpen()) {
			if (both && !bothBefore) {
				for (unsigned i = 0; i < kActionCount; i++) {
					UInt8 code = ResolvePad(s_layout.pad[i], s_now.padBinds);
					if (PadMask(code) & chord) {
						s_padLatched[i] = true;
						s_padHeld[i] = false;
						s_held[i] = s_keyHeld[i];
					}
				}
				Log("ride controls: pad chord opens the settings menu");
				ConfigMenu::RequestOpen();
			}
		} else if (s_ride == Ride::OnFoot && InputOpen()) ChordOnFoot(both);
		else s_chordSwallow = 0;
#if DRIVABLES_RAIL
		const auto used = BoardShortcut::Poll(SkateboardInputOpen() && !TrainCab::OwnsInput() && !both
#else
		const auto used = BoardShortcut::Poll(SkateboardInputOpen() && !both
#endif
				&& !KeyDown(s_now, s_cfgGlobal.keyConfigMenu),
			input->currKeyStates, s_now.pad,
			s_cfgGlobal.keyConfigMenu, s_cfgGlobal.padConfigMenu);
		if (used.key) input->currKeyStates[used.key] = input->lastKeyStates[used.key] = 0;
		if (used.buttons || used.leftTrigger || used.rightTrigger) {
			for (UInt32 address : {kCurrentPad, kPreviousPad}) {
				auto* stored = reinterpret_cast<XINPUT_GAMEPAD_EX*>(address);
				stored->wButtons &= ~used.buttons;
				if (used.leftTrigger) stored->bLeftTrigger = 0;
				if (used.rightTrigger) stored->bRightTrigger = 0;
			}
		}
		PadOwnership::SetConsumed(s_ride != Ride::OnFoot && InputOpen() ? ConsumedButtons(s_ride, s_layout) : 0);
	}

	//on foot the chord's buttons are the game's, crouch and grab on the sticks, and they stay the game's: a lone
	//press passes straight through. only once both are down together does the chord
	//fire, and the presses are swallowed from then until both are released, so the menu
	//opens over a crouch or a grab that has already happened rather than delaying either

	static void ChordOnFoot(bool both)
	{
		const uint16_t chord = MenuChordMask(s_cfgGlobal.padConfigMenu);
		volatile XINPUT_GAMEPAD_EX* current = (volatile XINPUT_GAMEPAD_EX*)kCurrentPad;
		volatile XINPUT_GAMEPAD_EX* previous = (volatile XINPUT_GAMEPAD_EX*)kPreviousPad;
		uint16_t down = s_now.pad.buttons & chord;
		s_chordSwallow &= down;
		if (both && !s_chordSwallow) {
			s_chordSwallow = chord;
			Log("ride controls: pad chord opens the settings menu on foot");
			ConfigMenu::RequestOpen();
		}
		if (s_chordSwallow) {
			current->wButtons &= ~s_chordSwallow;
			previous->wButtons &= ~s_chordSwallow;
		}
	}

	//horses read the view control as a free look hold and switch view in HorseLook
	static bool ViewControlOwned()
	{
		return s_ride != Ride::OnFoot && s_ride != Ride::Horse && s_layout.present[(unsigned)Action::Camera];
	}

	//edges off re-reads what is down against a new layout without making a press
	static void Evaluate(bool edges)
	{
#if DRIVABLES_RAIL
		bool open = InputOpen() && !(s_ride == Ride::OnFoot && TrainCab::OwnsInput());
#else
		bool open = InputOpen();
#endif
		UInt32 now = GetTickCount();
		UInt32 rideOwner = open ? RideCameraInputOwner() : 0;
		UInt32 owner = s_now.padConnected ? rideOwner : 0;
		bool cameraDown = PadSideHeld(s_now, s_layout.pad[(unsigned)Action::Camera]);
		uint8_t cameraCode = ResolvePad(s_layout.pad[(unsigned)Action::Camera], s_now.padBinds);
		bool padShared = cameraCode != kPadNone && cameraCode == ResolvePad(s_layout.pad[(unsigned)Action::Recover], s_now.padBinds);
		auto gesture = s_viewPress.Update(owner, cameraDown, now, padShared);
		UInt32 keyOwner = ViewControlOwned() ? rideOwner : 0;
		bool keyCameraDown = KeySideHeld(s_now, s_keys[(unsigned)Action::Camera]);
		UInt8 cameraKey = KeySideKey(s_now, s_keys[(unsigned)Action::Camera]);
		bool keyShared = cameraKey != 0xFF && cameraKey == KeySideKey(s_now, s_keys[(unsigned)Action::Recover]);
		bool keyTap = s_keyViewPress.Update(keyOwner, keyCameraDown, now, keyShared) == RideViewPolicy::Gesture::Camera;
		if (!owner && !keyOwner) s_cameraTap = false;
		else if (gesture == RideViewPolicy::Gesture::Camera || keyTap) s_cameraTap = true;
		//activate ends the kill cam inside PlayerCharacter::Update (timer +0xE18), that press never leaves the ride
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		float killCam = pc ? pc->killCamTimer : 0;
		bool killCamActive = killCam > 0 || s_killCamPrev > 0;
		s_killCamPrev = killCam;
		for (unsigned i = 0; i < kActionCount; i++) {
			s_wasHeld[i] = s_held[i];
			bool present = s_layout.present[i];
			bool key = present && open && KeySideHeld(s_now, s_keys[i]);
			bool pad = present && open && (IsMove((Action)i) ? MovePadHeld(s_ride, s_now.pad, (Action)i) : PadSideHeld(s_now, s_layout.pad[i]));
			if (pad && !s_padRaw[i]) s_padDownSince[i] = now;
			s_padRaw[i] = pad;
			if ((Action)i == Action::Camera) pad = gesture == RideViewPolicy::Gesture::Camera;
			else if ((Action)i == Action::Recover) {
				pad = padShared ? gesture == RideViewPolicy::Gesture::Recover
								: pad && now - s_padDownSince[i] >= RideViewPolicy::kRecoveryHoldMs;
			} else if (s_layout.hold[i]) pad = HoldSatisfied(pad, s_padDownSince[i], now);
			if (!s_padRaw[i]) s_padLatched[i] = false;
			else if (s_padLatched[i]) pad = false;
			s_padHeld[i] = pad;
			s_keyHeld[i] = key;
			s_held[i] = key || pad;
			if ((Action)i == Action::Exit) {
				if (s_held[i] && killCamActive) s_killCamSwallow = true;
				if (!s_held[i]) s_killCamSwallow = false;
				if (s_killCamSwallow) s_held[i] = false;
			}
			if (!edges) s_wasHeld[i] = s_held[i];
		}
	}

	void SwallowActivate() { s_swallowActivate = true; }

	//a game control whose key or pad button a Drivables action owns in this
	//ride must not also act, unless that control is the action's own binding
	void Suppress(OSInputGlobals* input)
	{
		if (s_swallowActivate) {
			bool held = input && s_now.live && InputOpen()
				&& (KeySideHeld(s_now, {Source::Control, kActivate})
					|| PadSideHeld(s_now, {Source::Control, kActivate}));
			if (held) SuppressMappedControlDevices(input, (ControlCode)kActivate, true, true, true);
			else s_swallowActivate = false;
		}
#if DRIVABLES_RAIL
		if (input && InputOpen()) TrainCab::SuppressInput(input);
#endif
		if (!input || s_ride == Ride::OnFoot || !s_now.live || !InputOpen()) return;
		bool keyBound[MAX_CONTROL_BIND] = {}, padBound[MAX_CONTROL_BIND] = {};
		bool keyOwned[256] = {};
		bool padOwned[kPadCodeLimit] = {};
		for (unsigned i = 0; i < kActionCount; i++) {
			if (!s_layout.present[i]) continue;
			const Binding& key = s_keys[i];
			if (key.source == Source::Control && key.code < MAX_CONTROL_BIND) keyBound[key.code] = true;
			else if (key.source == Source::Key) keyOwned[key.code] = true;
			const PadBinding& pad = s_layout.pad[i];
			if (pad.source == Source::Control && pad.code < MAX_CONTROL_BIND) padBound[pad.code] = true;
			UInt8 code = ResolvePad(pad, s_now.padBinds);
			if (code != kPadNone) padOwned[code] = true;
		}
		for (unsigned control = 0; control < MAX_CONTROL_BIND; control++) {
			UInt8 key = s_now.keyBinds[control], pad = s_now.padBinds[control];
			bool keyClash = !keyBound[control] && key != 0xFF && keyOwned[key];
			bool padClash = !padBound[control] && pad < kPadCodeLimit && padOwned[pad];
			//a controller conflict must leave the native keyboard/mouse action intact
			if (keyClash || padClash)
				SuppressMappedControlDevices(input, (ControlCode)control, keyClash, false, padClash);
		}
		for (Control control : kWithheld) SuppressMappedControlDevices(input, (ControlCode)control, true, true, true);
		if (*(UInt8*)kVatsWaiting) {
			*(UInt8*)kVatsWaiting = 0;
			Log("ride controls: a vats request waiting on the player is dropped");
		}
		//the wheel steps the ride's chase views, the engine would zoom the boom into first person
		if (WheelOwned()) input->currMouseWheelScroll = input->lastMouseWheelScroll = 0;
		//the ride switches view itself on every device, the engine's pov tap reads the zoom it writes
		const Binding& camera = s_keys[(unsigned)Action::Camera];
		if (ViewControlOwned() && camera.source == Source::Control && camera.code < MAX_CONTROL_BIND)
			SuppressMappedControlDevices(input, (ControlCode)camera.code, true, true, true);
	}

	void ConsumeMenuInput(bool keyboard, bool mouse, bool pad)
	{
		BoardShortcut::Reset();
		//capture precedes the menu; discard its clicks from both gameplay snapshots too
		for (Snapshot* snap : {&s_now, &s_before}) {
			if (keyboard) memset(snap->keys, 0, sizeof snap->keys);
			if (mouse) {
				memset(snap->mouse, 0, sizeof snap->mouse);
				snap->wheel = 0;
			}
			if (pad) snap->pad = {};
		}
		Evaluate(false);
		CancelCameraInput();
	}

	Ride RideFor(const Config& c)
	{
		if (c.industrialMachine) return Ride::Industrial;
		if (IsBalloon(c)) return Ride::Balloon;
		if (IsHangGlider(c)) return Ride::Glider;
		return ClassifyRide(c.livingMount != 0, c.fixedWing != 0, c.boat != 0,
			IsVtolAircraft(c), c.hoverBike != 0, c.hopper != 0,
			c.deckPropulsion != 0, c.motorcycle != 0, IsPedalBike(c), c.tracked != 0);
	}

	//base overrides come from NewVegasDrivables.ini, user overrides from the F10 pad
	//page in NewVegasDrivables_settings.ini, the user list applies last
	static void Combined(std::vector<PadOverride>& out)
	{
		out = s_baseOverrides;
		out.insert(out.end(), s_userOverrides.begin(), s_userOverrides.end());
	}

	//a clashing override gives way to its action's default, an involved action never does and its clash returns false
	static bool Resolve(Ride ride, Mode mode, const std::vector<PadOverride>& overrides, const bool* involved,
		Layout& layout, Collision& clash)
	{
		const UInt8* binds = s_now.live ? s_now.padBinds : nullptr;
		Layout defaults = DefaultLayout(ride, mode);
		layout = defaults;
		ApplyPadOverrides(layout, ride, mode, overrides.data(), (unsigned)overrides.size());
		clash = {};
		for (Collision found; (found = FindPadCollision(ride, layout, binds, &defaults)).second != Action::Count;) {
			if (clash.second == Action::Count) clash = found;
			for (Action party : {found.first, found.second}) {
				unsigned i = (unsigned)party;
				if (party == Action::Count || ResolvePad(defaults.pad[i], binds) == found.code) continue;
				if (involved && involved[i]) {
					clash = found;
					return false;
				}
				layout.pad[i] = defaults.pad[i];
			}
		}
		return true;
	}

	static Layout BuildLayout(Ride ride, Mode mode)
	{
		if (s_baseOverrides.empty() && s_userOverrides.empty()) return DefaultLayout(ride, mode);
		std::vector<PadOverride> overrides;
		Combined(overrides);
		Layout layout;
		Collision clash;
		Resolve(ride, mode, overrides, nullptr, layout, clash);
		static unsigned s_warned[kRideCount] = {};
		if (clash.second != Action::Count && !s_warned[(unsigned)ride]++)
			Log("ride controls: [Pad] %s overrides put %s and %s on %s, the moved one keeps its default",
				kRideNames[(unsigned)ride], clash.first < Action::Count ? kActionNames[(unsigned)clash.first] : "the drive axes",
				kActionNames[(unsigned)clash.second], PadCodeName(clash.code));
		return layout;
	}

	static uint64_t MountAbsent(Ride ride, const Config& mount)
	{
		if (ride != Ride::Horse) return 0;
		return (MountAbility::Horn(mount) ? 0 : 1ull << (unsigned)Action::Horn)
			| (MountAbility::Jump(mount) ? 0 : 1ull << (unsigned)Action::Jump)
			| (MountAbility::Footwork(mount) ? 0 : 1ull << (unsigned)Action::Footwork);
	}

	static Layout RideLayout()
	{
		Layout layout = BuildLayout(s_ride, s_mode);
		if (s_ride == Ride::Car) {
			//kit cards cover readying in riding mode and firing in drawn mode
			s_kitLayout = s_mode == Mode::WeaponDrawn ? layout : BuildLayout(s_ride, Mode::WeaponDrawn);
			const Layout& riding = s_mode == Mode::Riding ? layout : BuildLayout(s_ride, Mode::Riding);
			unsigned toggle = (unsigned)Action::WeaponToggle;
			s_kitLayout.pad[toggle] = riding.pad[toggle];
			s_kitLayout.present[toggle] = riding.present[toggle];
		}
		for (unsigned i = 0; i < kActionCount; i++)
			if (s_absent & (1ull << i)) layout.present[i] = false;
		return layout;
	}

	static void IniPath(const char* file, char (&path)[MAX_PATH])
	{
		GetModuleFileNameA(nullptr, path, sizeof(path));
		if (char* slash = strrchr(path, '\\')) *slash = 0;
		strcat_s(path, "\\Data\\config\\");
		strcat_s(path, file);
	}

	static void ReadPadSection(const char* file, std::vector<PadOverride>& list)
	{
		char path[MAX_PATH];
		IniPath(file, path);
		static char section[8192];
		DWORD length = GetPrivateProfileSectionA("Pad", section, sizeof(section), path);
		for (char* line = section; length && *line; line += strlen(line) + 1) {
			char* equals = strchr(line, '=');
			if (!equals || *line == ';') continue;
			*equals = 0;
			if (BoardShortcut::Read(line, equals + 1, &list == &s_userOverrides)) continue;
			PadOverride entry;
			if (ParsePadOverride(line, equals + 1, entry)) {
				for (PadOverride& existing : list)
					if (existing.ride == entry.ride && existing.action == entry.action) existing.ride = Ride::Count;
				list.push_back(entry);
			} else Log("ride controls: [Pad] %s=%s in %s not understood", line, equals + 1, file);
		}
	}

	void LoadPadOverrides()
	{
		BoardShortcut::Clear(true, true);
		s_baseOverrides.clear();
		s_userOverrides.clear();
		ReadPadSection("NewVegasDrivables.ini", s_baseOverrides);
		ReadPadSection("NewVegasDrivables_settings.ini", s_userOverrides);
		s_layout = RideLayout();
		CancelCameraInput();
		Log("ride controls: %u base and %u user pad override(s)",
			(unsigned)s_baseOverrides.size(), (unsigned)s_userOverrides.size());
	}

	unsigned PadRows(Ride ride, PadRow* rows, unsigned capacity)
	{
		unsigned count = 0;
		Layout riding = BuildLayout(ride, Mode::Riding), drawn = BuildLayout(ride, Mode::WeaponDrawn);
		for (unsigned i = 0; i < kActionCount && count < capacity; i++) {
			Action action = (Action)i;
			if (!PadEligible(ride, action)) continue;
			const Layout& layout = OverrideTargets(ride, action, Mode::Riding) ? riding : drawn;
			PadRow& row = rows[count++];
			row.action = action;
			row.binding = layout.pad[i];
			row.code = ResolvePad(row.binding, s_now.live ? s_now.padBinds : nullptr);
			row.custom = false;
			for (const PadOverride& entry : s_userOverrides)
				if (entry.ride == ride && entry.action == action) row.custom = true;
		}
		return count;
	}

	void TipPadCodes(Ride ride, uint8_t (&codes)[kActionCount])
	{
		Layout riding = BuildLayout(ride, Mode::Riding), drawn = BuildLayout(ride, Mode::WeaponDrawn);
		OSInputGlobals* input = OSInputGlobals::GetSingleton();
		const uint8_t* binds = input ? input->controllerBinds : nullptr;
		for (unsigned i = 0; i < kActionCount; i++) {
			Action action = (Action)i;
			const Layout& layout = OverrideTargets(ride, action, Mode::Riding) ? riding : drawn;
			codes[i] = ActionPadCode(layout, action, binds);
		}
	}

	static void SetPadButton(Ride ride, Action action, UInt8 code)
	{
		for (PadOverride& entry : s_userOverrides) {
			if (entry.ride != ride || entry.action != action) continue;
			entry.code = code;
			return;
		}
		s_userOverrides.push_back({ride, action, code});
	}

	static void DropPadButton(Ride ride, Action action)
	{
		for (size_t i = s_userOverrides.size(); i--;)
			if (s_userOverrides[i].ride == ride && s_userOverrides[i].action == action)
				s_userOverrides.erase(s_userOverrides.begin() + i);
	}

	static bool LayoutClean(Ride ride, const bool* involved, Layout (&layouts)[(unsigned)Mode::Count], Collision& clash)
	{
		std::vector<PadOverride> overrides;
		Combined(overrides);
		for (unsigned m = 0; m < (unsigned)Mode::Count; m++)
			if (!Resolve(ride, (Mode)m, overrides, involved, layouts[m], clash)) return false;
		return true;
	}

	static bool Stranded(const Layout (&before)[(unsigned)Mode::Count], const Layout (&after)[(unsigned)Mode::Count], unsigned action)
	{
		const UInt8* binds = s_now.live ? s_now.padBinds : nullptr;
		for (unsigned m = 0; m < (unsigned)Mode::Count; m++)
			if (before[m].present[action] && ResolvePad(before[m].pad[action], binds) != kPadNone
				&& ResolvePad(after[m].pad[action], binds) == kPadNone) return true;
		return false;
	}

	bool SetUserPadOverride(Ride ride, Action action, UInt8 code, char* reason, size_t reasonSize)
	{
		if (action == Action::UseSkateboard || !PadEligible(ride, action)) return false;
		if (AxisOwned(ride, code)) {
			if (reason) snprintf(reason, reasonSize, "%s DRIVES THE %s", PadButtonLabel(code), kRideLabels[(unsigned)ride]);
			return false;
		}
		const UInt8* binds = s_now.live ? s_now.padBinds : nullptr;
		constexpr unsigned kModes = (unsigned)Mode::Count;
		Layout before[kModes], after[kModes];
		bool involved[kActionCount] = {};
		UInt8 vacated[kActionCount][kModes] = {};
		involved[(unsigned)action] = true;
		for (unsigned m = 0; m < kModes; m++) {
			before[m] = BuildLayout(ride, (Mode)m);
			Layout layout = before[m], defaults = DefaultLayout(ride, (Mode)m);
			UInt8 previous = ResolvePad(layout.pad[(unsigned)action], binds);
			if (!code || previous == code || !OverrideTargets(ride, action, (Mode)m)) continue;
			layout.pad[(unsigned)action] = PadButton(code);
			for (Collision clash; (clash = FindPadCollision(ride, layout, binds, &defaults)).second != Action::Count;) {
				if (clash.first != action && clash.second != action) break;
				Action other = clash.first == action ? clash.second : clash.first;
				if (other == Action::Count) break;
				involved[(unsigned)other] = true;
				vacated[(unsigned)other][m] = previous;
				layout.pad[(unsigned)other] = PadButton(kPadNone);
			}
		}
		std::vector<PadOverride> saved = s_userOverrides;
		auto stranding = [&](unsigned other) {
			s_userOverrides.swap(saved);
			if (reason)
				snprintf(reason, reasonSize, "%s WOULD LEAVE %s UNBOUND ON THE %s", PadButtonLabel(code),
					ActionLabel(ride, (Action)other), kRideLabels[(unsigned)ride]);
			return false;
		};
		for (unsigned i = 0; i < kActionCount; ++i)
			if (involved[i] && i != (unsigned)action) SetPadButton(ride, (Action)i, kPadNone);
		SetPadButton(ride, action, code);
		Collision clash;
		if (!LayoutClean(ride, involved, after, clash)) {
			Action other = clash.first == action ? clash.second : clash.first;
			if (reason) {
				if (other < Action::Count)
					snprintf(reason, reasonSize, "%s IS ALREADY %s ON THE %s", PadButtonLabel(clash.code),
						ActionLabel(ride, other), kRideLabels[(unsigned)ride]);
				else snprintf(reason, reasonSize, "%s DRIVES THE %s", PadButtonLabel(clash.code), kRideLabels[(unsigned)ride]);
			}
			s_userOverrides.swap(saved);
			return false;
		}
		//a displaced action takes the vacated button, else its own default, whichever keeps both modes clean
		auto fits = [&](unsigned other) {
			return LayoutClean(ride, involved, after, clash) && !Stranded(before, after, other);
		};
		for (unsigned i = 0; i < kActionCount; ++i) {
			if (!involved[i] || i == (unsigned)action) continue;
			bool placed = false;
			for (UInt8 offer : vacated[i]) {
				if (!offer) continue;
				SetPadButton(ride, (Action)i, offer);
				if ((placed = fits(i))) break;
			}
			if (!placed) {
				DropPadButton(ride, (Action)i);
				placed = fits(i);
			}
			if (!placed) return stranding(i);
		}
		for (unsigned i = 0; i < kActionCount; ++i)
			if (i != (unsigned)action && Stranded(before, after, i)) return stranding(i);
		if (!SaveUserPadOverrides()) {
			s_userOverrides.swap(saved);
			if (reason) snprintf(reason, reasonSize, "COULD NOT SAVE PAD BINDINGS");
			return false;
		}
		s_layout = RideLayout();
		CancelCameraInput();
		return true;
	}

	void ClearUserPadOverrides(Ride ride)
	{
		if (ride == Ride::OnFoot) BoardShortcut::Clear(false, true);
		for (PadOverride& entry : s_userOverrides)
			if (entry.ride == ride) entry.ride = Ride::Count;
		s_layout = RideLayout();
		CancelCameraInput();
	}

	unsigned UserPadLines(char* out, size_t size)
	{
		if (!size) return 0;
		unsigned lines = BoardShortcut::Write(out, size);
		size_t used = strlen(out);
		for (const PadOverride& entry : s_userOverrides) {
			if (entry.ride == Ride::Count || entry.action >= Action::Count) continue;
			int written = snprintf(out + used, size - used, "%s.%s=%s\n", kRideNames[(unsigned)entry.ride],
				kActionNames[(unsigned)entry.action], PadCodeName(entry.code));
			if (written < 0 || (size_t)written >= size - used) break;
			used += (size_t)written;
			lines++;
		}
		return lines;
	}

	bool SaveUserPadOverrides()
	{
		char path[MAX_PATH];
		IniPath("NewVegasDrivables_settings.ini", path);
		static char lines[8192];
		UserPadLines(lines, sizeof(lines));
		//WritePrivateProfileSection takes key=value pairs split by nulls
		static char section[8192];
		size_t length = 0;
		for (char* line = lines; *line && length + 2 < sizeof(section);) {
			char* end = strchr(line, '\n');
			size_t part = end ? (size_t)(end - line) : strlen(line);
			if (length + part + 2 >= sizeof(section)) break;
			memcpy(section + length, line, part);
			length += part;
			section[length++] = 0;
			line += part + (end ? 1 : 0);
		}
		section[length] = 0;
		bool saved = WritePrivateProfileSectionA("Pad", length ? section : "\0", path) != 0;
		Log("ride controls: pad overrides %s", saved ? "saved" : "failed to save");
		return saved;
	}

	void SetContext(Ride ride, Mode mode, const Config& config, const Config& global)
	{
		if (s_rideWeaponsOut && ride != Ride::OnFoot) mode = Mode::WeaponDrawn;
		for (unsigned i = 0; i < kActionCount; i++) s_keys[i] = DefaultKey((Action)i);
		s_keys[(unsigned)Action::Handbrake] = FromKey((UInt8)config.keyHandbrake);
		s_keys[(unsigned)Action::Boost] = FromKey((UInt8)config.keyBoost);
		s_keys[(unsigned)Action::AirLeanForward] = FromKey((UInt8)global.keyAirLeanForward);
		s_keys[(unsigned)Action::AirLeanBack] = FromKey((UInt8)global.keyAirLeanBack);
		s_keys[(unsigned)Action::Horn] = FromKey((UInt8)config.keyHorn);
		s_keys[(unsigned)Action::Lights] = FromKey((UInt8)config.keyLights);
		s_keys[(unsigned)Action::RadioPower] = FromKey((UInt8)config.keyRadioToggle);
		s_keys[(unsigned)Action::RadioNext] = FromKey((UInt8)config.keyRadioNext);
		s_keys[(unsigned)Action::LookBack] = FromKey((UInt8)config.keyLookBack);
		s_keys[(unsigned)Action::Ignition] = FromKey((UInt8)config.keyIgnition);
		s_keys[(unsigned)Action::Recover] = FromKey((UInt8)config.keyReset);
		s_keys[(unsigned)Action::WeaponToggle] = FromKey((UInt8)config.keyWeaponToggle);
		s_keys[(unsigned)Action::LandingGear] = FromKey((UInt8)global.keyLandingGear);
		s_keys[(unsigned)Action::Cruise] = FromKey((UInt8)global.keyCruise);
		s_keys[(unsigned)Action::Flare] = FromKey((UInt8)global.keyFlare);
		s_keys[(unsigned)Action::HorseCare] = FromKey((UInt8)global.keyHorseWhistle);
		s_keys[(unsigned)Action::Work] = FromKey((UInt8)global.keyWork);
		s_keys[(unsigned)Action::Thermal] = FromKey((UInt8)global.keyThermal);
		s_keys[(unsigned)Action::Payload] = FromKey((UInt8)global.keyPayload);
		s_keys[(unsigned)Action::TrimToggle] = FromKey((UInt8)global.keyTrimToggle);
		s_keys[(unsigned)Action::TrimUp] = FromKey((UInt8)global.keyTrimUp);
		s_keys[(unsigned)Action::TrimDown] = FromKey((UInt8)global.keyTrimDown);
		s_keys[(unsigned)Action::TrimIn] = FromKey((UInt8)global.keyTrimIn);
		s_keys[(unsigned)Action::TrimOut] = FromKey((UInt8)global.keyTrimOut);
		s_keys[(unsigned)Action::TrimReset] = FromKey((UInt8)global.keyTrimReset);
		uint64_t absent = MountAbsent(ride, config);
		if (ride == s_ride && mode == s_mode && absent == s_absent) return;
		BoardShortcut::Reset();
		CancelCameraInput();
		s_ride = ride;
		s_mode = mode;
		s_absent = absent;
		s_layout = RideLayout();
		for (unsigned i = 0; i < kActionCount; i++)
			s_padLatched[i] = !IsMove((Action)i) && PadSideHeld(s_now, s_layout.pad[i]);
		if (ride == Ride::OnFoot || !s_now.live) return;
		char binds[320] = {};
		int at = 0;
		for (unsigned i = 0; i < kActionCount && at < (int)sizeof(binds) - 32; i++) {
			const Binding& binding = s_keys[i];
			if (!s_layout.present[i] || binding.source != Source::Control || binding.code >= MAX_CONTROL_BIND) continue;
			at += snprintf(binds + at, sizeof(binds) - at, " %s %02X/%02X", kActionNames[i], s_now.keyBinds[binding.code], s_now.mouseBinds[binding.code]);
		}
		Log("ride controls: %s reads the game's key/mouse binds%s, pad %u", kRideNames[(unsigned)ride], binds, s_now.padConnected);
	}

	void SetRideWeaponsOut(bool out) { s_rideWeaponsOut = out; }

	void CancelCameraInput()
	{
		s_viewPress.Cancel();
		s_keyViewPress.Cancel();
		s_cameraTap = false;
		s_wheelSteps = 0;
		s_weaponWheelSteps = 0;
	}

	int TakeWheelSteps()
	{
		int steps = s_wheelSteps;
		s_wheelSteps = 0;
		return steps;
	}

	int TakeWeaponWheelSteps()
	{
		int steps = s_weaponWheelSteps;
		s_weaponWheelSteps = 0;
		return steps;
	}

	void SuppressWheel(OSInputGlobals* input)
	{
		if (input && s_now.live && WheelOwned() && InputOpen())
			input->currMouseWheelScroll = input->lastMouseWheelScroll = 0;
	}

	bool TakeSkateboardPress()
	{
		return BoardShortcut::Take() && SkateboardInputOpen();
	}

	void ResetSkateboardPress() { BoardShortcut::Reset(); }

	bool TakeCameraTap()
	{
		bool tap = s_cameraTap;
		s_cameraTap = false;
		return tap;
	}

	Ride CurrentRide() { return s_ride; }

	void EnterRide(Ride ride, const Config& profile, const Config& global)
	{
		s_now.dialogue = false;
		if (ride != Ride::OnFoot) s_swallowActivate = false;
		SetContext(ride, Mode::Riding, profile, global);
		if (s_now.live) Evaluate(false);
	}

	bool Held(Action action) { return action < Action::Count && s_held[(unsigned)action]; }

	bool Pressed(Action action)
	{
		unsigned i = (unsigned)action;
		return action < Action::Count && s_held[i] && !s_wasHeld[i];
	}

	bool Released(Action action)
	{
		unsigned i = (unsigned)action;
		return action < Action::Count && !s_held[i] && s_wasHeld[i];
	}

	UInt8 KeyFor(Action action)
	{
		const Binding& binding = s_keys[(unsigned)action];
		return action < Action::Count && binding.source == Source::Key ? binding.code : 0;
	}

	Binding KeyBinding(Action action) { return action < Action::Count ? s_keys[(unsigned)action] : Binding(); }

	//an action the ride does not hold is the game's own control, so it shows that control's pad bind
	uint8_t PadCode(Action action)
	{
		if (action >= Action::Count) return kPadNone;
		OSInputGlobals* input = OSInputGlobals::GetSingleton();
		const uint8_t* binds = input ? input->controllerBinds : nullptr;
		return ActionPadCode(s_layout, action, binds);
	}

	uint8_t KitPadCode(Action action)
	{
		if (s_ride != Ride::Car) return kPadNone;
		OSInputGlobals* input = OSInputGlobals::GetSingleton();
		return ActionPadCode(s_kitLayout, action, input ? input->controllerBinds : nullptr);
	}

	uint64_t PresentMask()
	{
		uint64_t mask = 0;
		for (unsigned i = 0; i < kActionCount; i++)
			if (s_layout.present[i]) mask |= 1ull << i;
		return mask;
	}

	bool PadHeldAction(Action action) { return action < Action::Count && s_padHeld[(unsigned)action]; }
	bool PadUsedLast() { return s_padLast; }
	bool KeyboardHeld(Action action) { return action < Action::Count && s_keyHeld[(unsigned)action]; }

	float MotorcycleAirLean(bool& boostReleased)
	{
		UInt8 boost = KeyFor(Action::Boost);
		if (!KeyDown(s_now, boost)) boostReleased = true;
		auto leaning = [&](Action action) {
			return KeyboardHeld(action) && (boostReleased || KeyFor(action) != boost);
		};
		bool forward = leaning(Action::AirLeanForward);
		bool back = leaning(Action::AirLeanBack);
		if (forward || back) return MotorcycleAirControl::Command(forward, back);
		if (!PadHeldAction(Action::AirLeanForward) && !PadHeldAction(Action::AirLeanBack)) return 0;
		int stick = s_now.pad.leftY;
		return ShapePadAxis(stick / (stick < 0 ? 32768.0f : 32767.0f));
	}

	bool KeyHeldRaw(unsigned key)
	{
		if (!s_now.live) {
			OSInputGlobals* input = OSInputGlobals::GetSingleton();
			return input && key < 256 && input->currKeyStates[key] != 0;
		}
		return key < 256 && s_now.keys[key] != 0;
	}

	bool MouseHeldRaw(unsigned button)
	{
		if (!s_now.live) {
			OSInputGlobals* input = OSInputGlobals::GetSingleton();
			return input && button < 8 && input->currButtonStates[button] != 0;
		}
		return button < 8 && s_now.mouse[button] != 0;
	}

	const PadState& Pad(bool previous) { return previous ? s_before.pad : s_now.pad; }

	unsigned MenuChord() { return s_cfgGlobal.padConfigMenu; }

	const XINPUT_GAMEPAD_EX* MenuPad(bool previous)
	{
		if (!s_now.live) return (const XINPUT_GAMEPAD_EX*)kCurrentPad;
		return previous ? &s_before.rawPad : &s_now.rawPad;
	}

	//the settings menu owns the pad while it is up, every ride reader sees it idle
	const XINPUT_GAMEPAD_EX* RawPad(bool previous)
	{
		static const XINPUT_GAMEPAD_EX kIdle = {};
		return ConfigMenu::IsOpen() ? &kIdle : MenuPad(previous);
	}

	//keyboard, mouse and pad together, unlike the engine read which drops the
	//keyboard whenever a pad is plugged in
	bool ControlHeld(unsigned control, bool previous)
	{
		if (control >= MAX_CONTROL_BIND) return false;
		const Snapshot& snap = previous ? s_before : s_now;
		if (!snap.live) {
			OSInputGlobals* input = OSInputGlobals::GetSingleton();
			return !previous && input && input->GetControlState((ControlCode)control, kKeyState_Held);
		}
		return KeySideHeld(snap, FromControl((UInt8)control)) || PadSideHeld(snap, PadControl((UInt8)control));
	}

	bool ControlKeyHeld(unsigned control)
	{
		return control < MAX_CONTROL_BIND && s_now.live && InputOpen()
			&& KeySideHeld(s_now, FromControl((UInt8)control));
	}

	bool ControlState(unsigned control, unsigned state)
	{
		bool held = ControlHeld(control, false), before = ControlHeld(control, true);
		switch (state) {
			case kKeyState_Held: return held;
			case kKeyState_Pressed: return held && !before;
			case kKeyState_Depressed: return !held && before;
			case kKeyState_Changed: return held != before;
			default: return false;
		}
	}

	bool ControlRawDown(OSInputGlobals* input, unsigned control)
	{
		if (!input || control >= MAX_CONTROL_BIND || !InputOpen()) return false;
		UInt8 key = input->keyBinds[control];
		if (key != 0xFF && (DeviceDown(key) || input->currKeyStates[key] != 0)) return true;
		UInt8 mouse = input->mouseBinds[control];
		if (mouse < 8) {
			UInt8 mapped = (mouse < 2 && input->ltrtButtonState) ? (1 - mouse) : mouse;
			if (DeviceDown(256u + mapped) || input->currButtonStates[mapped] != 0) return true;
		}
		return s_now.live && PadSideHeld(s_now, PadControl((UInt8)control));
	}

	void SuppressControlRaw(OSInputGlobals* input, unsigned control)
	{
		if (!input || control >= MAX_CONTROL_BIND || !s_deviceKeys) return;
		UInt8 key = input->keyBinds[control];
		if (key != 0xFF) {
			//clear raw/game/inserted/tap bytes only, leaving DIHookControl disable flags (+5/+6) intact
			s_deviceKeys[key * 7] = 0;
			s_deviceKeys[key * 7 + 1] = 0;
			s_deviceKeys[key * 7 + 2] = 0;
			s_deviceKeys[key * 7 + 4] = 0;
		}
		UInt8 mouse = input->mouseBinds[control];
		if (mouse < 8) {
			UInt8 mapped = (mouse < 2 && input->ltrtButtonState) ? (1 - mouse) : mouse;
			s_deviceKeys[(256u + mapped) * 7] = 0;
			s_deviceKeys[(256u + mapped) * 7 + 1] = 0;
			s_deviceKeys[(256u + mapped) * 7 + 2] = 0;
			s_deviceKeys[(256u + mapped) * 7 + 4] = 0;
		}
	}

	bool GrabRawDown(OSInputGlobals* input)
	{
		return ControlRawDown(input, eCtrlID_Grab);
	}

	void SuppressGrabRaw(OSInputGlobals* input)
	{
		SuppressControlRaw(input, eCtrlID_Grab);
	}
}
