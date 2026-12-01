#pragma once

#include "NativeUI.h"
#include "ClosePromptPolicy.h"

namespace Drivables::ConfigClosePrompt {
	//the clicked choice, Count when nothing was clicked
	ClosePromptPolicy::Choice Draw(ImDrawList* draw, const NativeUI::Canvas& canvas, const ImVec2& display,
		ClosePromptPolicy::Choice focus);
}
