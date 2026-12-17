#pragma once

#include "NativeUI.h"

namespace Drivables { struct Config; }

namespace Drivables::GaragePage
{
	struct Ride
	{
		const char* name = "";
		const Config* config = nullptr;
		UInt32 formID = 0;
	};

	struct Model
	{
		const Ride* rides = nullptr;
		UInt32 count = 0;
		UInt32 selected = 0;
		UInt32 scroll = 0;
		const char* const* families = nullptr;
		UInt32 familyCount = 0;
		UInt32 family = 0;
		UInt32 totalRides = 0;
		UInt32 speedUnits = 0;
		bool canSpawn = false;
		const char* spawnLabel = "SPAWN";
		bool canRecover = false;
		//the player sits in a car with parts made for it
		bool canKit = false;
		//the selected row is a ride the player owns
		bool canManage = false;
		const char* status = nullptr;
		const char* search = "";
		bool searchFocused = false;
	};

	enum class Action : UInt8 {
		None,
		Select,
		Family,
		Scroll,
		Spawn,
		Recover,
		Tuning,
		Showroom,
		Close,
		FocusSearch,
		ClearSearch,
		Stable,
		Kit,
		Manage
	};

	struct Result
	{
		Action action = Action::None;
		UInt32 value = 0;
	};

	constexpr UInt32 kVisibleRows = 12;

	Result Draw(ImDrawList* draw, const NativeUI::Canvas& canvas, const Model& model, float wheel);
}
