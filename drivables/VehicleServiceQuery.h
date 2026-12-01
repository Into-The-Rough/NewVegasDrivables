#pragma once

#include "Config.h"
#include <cstdint>

class TESObjectREFR;

namespace Drivables::VehicleServiceQuery
{
	struct Token
	{
		TESObjectREFR* vehicle;
		UInt32 refID;
		std::uint64_t profiles;
		std::uint64_t session;
	};
	Token Capture(TESObjectREFR* vehicle);
	bool SameSession(const Token& token);
	bool Current(const Token& token);
}
