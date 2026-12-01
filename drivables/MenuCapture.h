#pragma once

namespace Drivables::MenuCapture
{
	//the game's screenshot reads the back buffer before the late frame hook, this saves it after F10 drew
	void Request();
	void AfterDraw(void* device);
}
