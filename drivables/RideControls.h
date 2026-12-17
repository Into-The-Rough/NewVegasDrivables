#pragma once

#include "RideControlsPolicy.h"

class OSInputGlobals;
struct XINPUT_GAMEPAD_EX;

namespace Drivables
{
	struct Config;

	namespace RideControls
	{
		//xnvse's DIHookControl singleton, the device state behind the game's own
		void BindDeviceState(void* hook);
		void Capture(OSInputGlobals* input);
		void Suppress(OSInputGlobals* input);
		void SwallowActivate();
		void SuppressWheel(OSInputGlobals* input);
		void ConsumeMenuInput(bool keyboard, bool mouse, bool pad);
		void LoadPadOverrides();
		void CancelCameraInput();
		bool TakeCameraTap();
		bool TakeSkateboardPress();
		void ResetSkateboardPress();
		//wheel notches since the last take, up positive, the engine never sees them on a ride that owns the view
		int TakeWheelSteps();
		int TakeWeaponWheelSteps();

		struct PadRow
		{
			Action action;
			PadBinding binding;
			uint8_t code;
			bool custom;
		};
		unsigned PadRows(Ride ride, PadRow* rows, unsigned capacity);
		void TipPadCodes(Ride ride, uint8_t (&codes)[kActionCount]);
		bool SetUserPadOverride(Ride ride, Action action, uint8_t code, char* reason, size_t reasonSize);
		void ClearUserPadOverrides(Ride ride);
		unsigned UserPadLines(char* out, size_t size);
		bool SaveUserPadOverrides();
		void EnterRide(Ride ride, const Config& profile, const Config& global);
		void SetContext(Ride ride, Mode mode, const Config& profile, const Config& global);
		//a ride with its own weapons out takes the gun-out layout
		void SetRideWeaponsOut(bool out);
		Ride CurrentRide();
		Ride RideFor(const Config& config);

		bool Held(Action action);
		bool Pressed(Action action);
		bool Released(Action action);
		bool PadHeldAction(Action action);
		bool PadUsedLast();
		bool KeyboardHeld(Action action);
		float MotorcycleAirLean(bool& boostReleased);
		uint8_t KeyFor(Action action);
		Binding KeyBinding(Action action);
		uint8_t PadCode(Action action);
		uint8_t KitPadCode(Action action);
		uint64_t PresentMask();

		bool KeyHeldRaw(unsigned key);
		bool MouseHeldRaw(unsigned button);
		const PadState& Pad(bool previous = false);
		const XINPUT_GAMEPAD_EX* RawPad(bool previous = false);
		const XINPUT_GAMEPAD_EX* MenuPad(bool previous = false);
		//which of kMenuChords opens the settings menu on a pad
		unsigned MenuChord();
		bool ControlHeld(unsigned control, bool previous = false);
		bool ControlKeyHeld(unsigned control);
		bool ControlState(unsigned control, unsigned state);
		bool ControlRawDown(OSInputGlobals* input, unsigned control);
		void SuppressControlRaw(OSInputGlobals* input, unsigned control);
		bool GrabRawDown(OSInputGlobals* input);
		void SuppressGrabRaw(OSInputGlobals* input);
	}
}
