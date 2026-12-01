#pragma once

#include "NativeUI.h"

namespace Drivables::TravellerPage
{
	void SetStatus(bool tldDetected, bool sourceAvailable);
	void Reset();
	void Input(int vertical, int horizontal, bool activate);
	void Draw(ImDrawList* draw, const NativeUI::Canvas& canvas);
}
