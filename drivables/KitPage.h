#pragma once

#include "NativeUI.h"

namespace Drivables::KitPage {
	struct Keys {
		int vertical = 0;
		bool accept = false;
		//a fitted weapon changes control
		bool alter = false;
		bool standard = false;
		bool review = false;
	};

	struct View {
		float mouseX = 0, mouseY = 0, wheel = 0, stickX = 0, stickY = 0, dt = 0;
		bool mouseDown = false, mousePressed = false;
	};

	enum class Action : UInt8 {
		None,
		Close,
		Plate,
	};

	bool Available(UInt32 vehicle);
	bool Offered(UInt32 vehicle);
	void Open(UInt32 vehicle);
	void Close();
	//puts the horn list away if it is out, else leaves the page
	void Back();
	bool IsOpen();
	UInt32 Vehicle();
	//the car's base form, the garage's row for it carries its name
	UInt32 Base();
	Action Step(const Keys& keys);
	//what the lettering box opens with, empty for a car with no plate
	void PlateText(char* text, unsigned size);
	//the plate goes on reading this, empty takes it off
	void Letter(const char* text);
	//main loop: carries out what the page asked for and keeps the display car dressed
	void Apply();
	Action Draw(ImDrawList* draw, const NativeUI::Canvas& canvas, const View& view, const char* status);
}
