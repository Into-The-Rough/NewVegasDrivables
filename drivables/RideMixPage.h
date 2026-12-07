#pragma once

#include "NativeUI.h"

//the F10 WORLD tab's ride mix: each traffic ride group's share of the riders on the roads
namespace Drivables::RideMixPage {
	void Reset();
	void Input(int vertical, int horizontal, bool activate);
	//what Enter does on the selected row
	const char* ActionLabel();
	void Draw(ImDrawList* draw, const NativeUI::Canvas& canvas);
}
