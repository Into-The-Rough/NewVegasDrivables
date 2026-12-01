#pragma once

#include "NativeUI.h"

//the F10 WORLD tab: what the mod puts in the game, a preset over one row per kind of content
namespace Drivables::WorldPage {
	//the lists a row opens, in the order the menu's settings table holds them
	enum List : unsigned {
		Switches,
		Finds,
		Carts,
		Encounters,
		Supplies,
		ListCount
	};

	//the menu's settings table as the page reads and changes it
	struct Host {
		unsigned (*count)(unsigned list);
		const char* (*label)(unsigned list, unsigned row);
		const char* (*note)(unsigned list, unsigned row);
		const char* (*key)(unsigned list, unsigned row);
		bool (*toggle)(unsigned list, unsigned row);
		float (*value)(unsigned list, unsigned row);
		void (*set)(unsigned list, unsigned row, float value);
		//flips a toggle or moves a slider one step
		void (*step)(unsigned list, unsigned row, int direction);
		//the value as the settings page prints it
		void (*print)(unsigned list, unsigned row, char* text, size_t size);
		float wheel = 0;
		const char* status = nullptr;
		//the debug spawning row shows only with bSpawnDebug, the row does nothing without it
		bool debugSpawning = false;
		bool insaneActive = false;
		unsigned insaneCount = 0;
		void (*requestInsane)(bool enable) = nullptr;
		NativeUI::Prompt back = {};
	};

	void Reset();
	//leaves an open list, false on the page itself
	bool Back();
	void Input(const Host& host, int vertical, int horizontal, bool activate);
	void Draw(ImDrawList* draw, const NativeUI::Canvas& canvas, const Host& host);
}
