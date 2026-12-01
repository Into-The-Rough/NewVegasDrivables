#pragma once
#include "NativeUI.h"
#include "HordeChallenge.h"

namespace Drivables::HordeChallengePage
{
	HordeChallenge::Action Draw(ImDrawList* draw, const NativeUI::Canvas& canvas, const HordeChallenge::Status& status);
	void DrawHUD(ImDrawList* draw, const ImVec2& display, const HordeChallenge::Status& status);
}
