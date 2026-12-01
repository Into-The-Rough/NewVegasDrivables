#pragma once

#include "NativeUI.h"
#include "ResetPromptPolicy.h"

namespace Drivables::ConfigResetPrompt {
	//the clicked choice, Count when nothing was clicked
	ResetPromptPolicy::Choice Draw(ImDrawList* draw, const NativeUI::Canvas& canvas, const ImVec2& display,
		ResetPromptPolicy::Choice focus);
}
