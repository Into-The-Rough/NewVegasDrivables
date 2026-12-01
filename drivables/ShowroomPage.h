#pragma once

#include "MenuDraw.h"

namespace Drivables { struct Config; }

namespace Drivables::ShowroomPage
{
	struct Input
	{
		float mouseX = 0, mouseY = 0, wheel = 0, stickX = 0, stickY = 0, dt = 0;
		bool mouseDown = false, mousePressed = false;
	};

	struct Vehicle
	{
		UInt32 formID = 0;
		const char* name = "";
		const Config* config = nullptr;
		bool canSpawn = false;
	};

	enum class Action : UInt8 { None, Close, Spawn };

	void Open();
	void Close();
	bool IsOpen();
	//records or logbook in the side column
	void CycleView(int direction);
	Action Draw(ImDrawList* draw, const MenuDraw::Canvas& canvas, const ImVec2& display, float fade,
		const Vehicle& vehicle, const Input& input);
}
