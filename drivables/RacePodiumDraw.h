#pragma once

#include "NativeUI.h"

//the podium strip above the race results board, drawn on the board's canvas
namespace Drivables::RacePodiumDraw {
	//canvas units the board moves down to make room, nothing without a podium
	float BoardDrop();
	void Draw(ImDrawList* draw, const NativeUI::Canvas& canvas);
}
