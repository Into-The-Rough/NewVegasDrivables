#include "nvse/GameAPI.h"
#include "nvse/GameOSDepend.h"
#include "nvse/GameUI.h"
#include "internal/xinput.h"
#include "MountInput.h"
#include "RideControls.h"
#include "ConfigMenu.h"
#include "EngineUI.h"
#include <cstring>

namespace Drivables { void SuppressMappedControl(OSInputGlobals*, ControlCode); }

namespace Drivables::MountInput
{
	constexpr unsigned kCurrentPad = 0x11F35A8;
	constexpr unsigned kGameMode = 1;
	static const ControlCode kControls[] = {
		eCtrlID_Forward, eCtrlID_Backward, eCtrlID_Left, eCtrlID_Right,
		eCtrlID_Attack, eCtrlID_Activate, eCtrlID_AimBlock, eCtrlID_ReadyItem,
		eCtrlID_Crouch, eCtrlID_Run, eCtrlID_AlwaysRun, eCtrlID_AutoMove, eCtrlID_Jump
	};
	struct Snapshot
	{
		UInt8 keys[sizeof(OSInputGlobals::currKeyStates)]{};
		UInt8 mouse[sizeof(OSInputGlobals::currButtonStates)]{};
		bool held[MAX_CONTROL_BIND]{}, previous[MAX_CONTROL_BIND]{};
		XINPUT_GAMEPAD_EX pad{}, previousPad{};
		bool valid = false;
	};
	static Snapshot s_input;
	static bool s_active = false;

	void Reset()
	{
		s_active = false;
		s_input = {};
	}

	void Begin()
	{
		Reset();
		s_active = true;
		CaptureInput();
	}

	bool Active() { return s_active; }

	void CaptureInput()
	{
		if (!s_active) return;
		OSInputGlobals* input = OSInputGlobals::GetSingleton();
		InterfaceManager* ui = InterfaceManager::GetSingleton();
		if (!input || !ui || ui->currentMode != kGameMode || DialogMenu::Get() || ConsoleIsOpen() || ConfigMenu::IsOpen()) {
			s_input = {};
			return;
		}
		bool hadInput = s_input.valid;
		memcpy(s_input.keys, input->currKeyStates, sizeof(s_input.keys));
		memcpy(s_input.mouse, input->currButtonStates, sizeof(s_input.mouse));
		s_input.previousPad = s_input.pad;
		memcpy(&s_input.pad, (const void*)kCurrentPad, sizeof(s_input.pad));
		if (!hadInput) s_input.previousPad = s_input.pad;
		//native previous states were cleared last poll; keep our own edges
		for (ControlCode control : kControls) {
			bool held = input->GetControlState(control, kKeyState_Held);
			s_input.previous[control] = hadInput ? s_input.held[control] : held;
			s_input.held[control] = held;
		}
		s_input.valid = true;
		for (ControlCode control : kControls) SuppressMappedControl(input, control);
	}

	bool KeyHeld(unsigned key)
	{
		if (key >= sizeof(s_input.keys)) return false;
		if (s_active) return s_input.keys[key] != 0;
		return RideControls::KeyHeldRaw(key);
	}

	bool MouseHeld(unsigned button)
	{
		if (button >= sizeof(s_input.mouse)) return false;
		if (s_active) return s_input.mouse[button] != 0;
		return RideControls::MouseHeldRaw(button);
	}

	bool ControlState(unsigned control, unsigned state)
	{
		if (control >= MAX_CONTROL_BIND) return false;
		if (!s_active) return RideControls::ControlState(control, state);
		bool held = s_input.held[control], previous = s_input.previous[control];
		switch (state) {
		case kKeyState_Held: return held;
		case kKeyState_Pressed: return held && !previous;
		case kKeyState_Depressed: return !held && previous;
		case kKeyState_Changed: return held != previous;
		default: return false;
		}
	}

	const XINPUT_GAMEPAD_EX* Pad(bool previous)
	{
		if (s_active) return previous ? &s_input.previousPad : &s_input.pad;
		return RideControls::RawPad(previous);
	}
}
