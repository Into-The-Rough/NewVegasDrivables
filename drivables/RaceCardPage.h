#pragma once

#include "NativeUI.h"
#include "Racing.h"

//the RACING page while a race runs: where you stand and the ways out of it
namespace Drivables::RaceCardPage
{
	enum class Action : UInt8 { None, Resume, Restart, Retire, Home };

	Action Draw(ImDrawList* draw, const NativeUI::Canvas& canvas, const Racing::LiveStatus& status, bool canReturn);
}
