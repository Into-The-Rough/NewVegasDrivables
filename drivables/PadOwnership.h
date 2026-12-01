#pragma once

struct XINPUT_GAMEPAD_EX;

namespace Drivables::PadOwnership
{
	bool Install();
	bool Installed();
	void SetConsumed(unsigned short buttons);
	//the whole pad, buttons, sticks and triggers, is withheld from every reader in the process
	void SetClaimed(bool claimed);
	bool RawPad(XINPUT_GAMEPAD_EX& out);
}
