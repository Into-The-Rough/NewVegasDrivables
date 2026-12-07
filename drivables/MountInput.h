#pragma once

struct XINPUT_GAMEPAD_EX;

namespace Drivables::MountInput
{
	void Begin();
	void Reset();
	bool Active();
	void CaptureInput();
	bool KeyHeld(unsigned key);
	bool MouseHeld(unsigned button);
	bool ControlState(unsigned control, unsigned state);
	const XINPUT_GAMEPAD_EX* Pad(bool previous = false);
}
