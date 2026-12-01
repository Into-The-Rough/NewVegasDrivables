#include "nvse/GameAPI.h"
#include "nvse/GameOSDepend.h"
#include "internal/xinput.h"
#include "PlayerDriveInput.h"
#include "MountInput.h"
#include "RideControls.h"
#include "EngineUI.h"
#include "Log.h"
#include <cmath>

namespace Drivables
{
	UInt32 DrivablesFrame();

	static float s_testDriveMps = 0;
	static UInt32 s_testDriveUntil = 0;

	void PlayerDriveInput::HoldTestDrive(float targetMps, UInt32 frames)
	{
		s_testDriveMps = targetMps;
		s_testDriveUntil = DrivablesFrame() + frames;
	}

	float ShapePadAxis(float raw)
	{
		float mag = fabsf(raw);
		if (mag <= 0.18f) return 0;
		mag = (mag - 0.18f) / 0.82f;
		float shaped = powf(mag, 1.35f);
		return raw < 0 ? -shaped : shaped;
	}

	DriveActions PlayerDriveInput::Sample(const Config& config, bool driving, float speed)
	{
		using RideControls::Action;
		DriveActions a;
		bool fwd = RideControls::KeyboardHeld(Action::MoveForward);
		bool back = RideControls::KeyboardHeld(Action::MoveBack);
		bool left = RideControls::KeyboardHeld(Action::MoveLeft);
		bool right = RideControls::KeyboardHeld(Action::MoveRight);
		bool keyHandbrake = RideControls::KeyboardHeld(Action::Handbrake);
		bool keyBoost = config.boostOn && RideControls::KeyboardHeld(Action::Boost);
		a.handbrake = keyHandbrake ? 1.0f : 0;
		a.boost = keyBoost;
		if (fwd && back) {
			a.throttle = config.boat ? 0 : 1.0f;
			a.brake = config.boat ? 0 : 1.0f;
		}
		else if (fwd) a.throttle = 1.0f;
		else if (back) a.reverse = 1.0f;
		if (left) a.steer -= 1.0f;
		if (right) a.steer += 1.0f;
		bool keyboardActive = fwd || back || left || right || keyHandbrake || keyBoost;
		//input blackout diagnostic, one line per transition while driving
		static bool s_keysWereActive = false;
		if (driving && s_keysWereActive && !keyboardActive) {
			OSInputGlobals* dbgIn = OSInputGlobals::GetSingleton();
			Log("input lost: console %d rawA %u rawD %u rawW %u",
				ConsoleIsOpen() ? 1 : 0,
				dbgIn ? dbgIn->currKeyStates[0x1E] : 99,
				dbgIn ? dbgIn->currKeyStates[0x20] : 99,
				dbgIn ? dbgIn->currKeyStates[0x11] : 99);
		}
		s_keysWereActive = keyboardActive;

		const volatile XINPUT_GAMEPAD_EX* pad = MountInput::Pad();
		float rawSteer = pad->sThumbLX < 0 ? pad->sThumbLX * (1.0f / 32768.0f) : pad->sThumbLX * (1.0f / 32767.0f);
		if (rawSteer < -1.0f) rawSteer = -1.0f; else if (rawSteer > 1.0f) rawSteer = 1.0f;
		a.padRawSteer = rawSteer;
		if (RideControls::TriggersDrive(RideControls::CurrentRide())) {
			a.padRawThrottle = pad->bRightTrigger * (1.0f / 255.0f);
			a.padRawBrake = pad->bLeftTrigger * (1.0f / 255.0f);
			a.padThrottle = a.padRawThrottle < 0.05f ? 0 : (a.padRawThrottle - 0.05f) / 0.95f;
			a.padBrake = a.padRawBrake < 0.05f ? 0 : (a.padRawBrake - 0.05f) / 0.95f;
		}
		else {
			float rawLift = pad->sThumbLY < 0 ? pad->sThumbLY * (1.0f / 32768.0f) : pad->sThumbLY * (1.0f / 32767.0f);
			float lift = ShapePadAxis(rawLift);
			a.padRawThrottle = rawLift > 0 ? rawLift : 0;
			a.padRawBrake = rawLift < 0 ? -rawLift : 0;
			a.padThrottle = lift > 0 ? lift : 0;
			a.padBrake = lift < 0 ? -lift : 0;
		}
		a.padSteer = ShapePadAxis(a.padRawSteer);
		bool padHandbrake = RideControls::PadHeldAction(Action::Handbrake);
		bool padBoost = config.boostOn && RideControls::PadHeldAction(Action::Boost);
		if (a.padThrottle > a.throttle) a.throttle = a.padThrottle;
		if (a.padBrake > 0) {
			if (!config.boat && (a.padThrottle > 0 || speed > 70.0f)) {
				if (a.padBrake > a.brake) a.brake = a.padBrake;
			}
			else if (a.padBrake > a.reverse) a.reverse = a.padBrake;
		}
		a.steer += a.padSteer;
		if (a.steer < -1.0f) a.steer = -1.0f;
		else if (a.steer > 1.0f) a.steer = 1.0f;
		if (padHandbrake) a.handbrake = 1.0f;
		if (padBoost) a.boost = true;
		a.analogueSteer = !left && !right && a.padSteer != 0;
		bool controllerActive = a.padThrottle > 0 || a.padBrake > 0 || a.padSteer != 0
			|| padHandbrake || padBoost;
		a.source = keyboardActive ? (controllerActive ? kInputMixed : kInputKeyboard)
			: (controllerActive ? kInputController : kInputNone);
		//DrvTestDrive owns the pedals only, steering stays with the player
		if (DrivablesFrame() < s_testDriveUntil) {
			a.throttle = speed < s_testDriveMps * 70.0f ? 1.0f : 0;
			a.brake = a.reverse = 0;
			if (a.throttle > 0 && a.source == kInputNone) a.source = kInputKeyboard;
		}
		return a;
	}
}
