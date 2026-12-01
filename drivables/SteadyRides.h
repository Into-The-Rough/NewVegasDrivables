#pragma once

#include "RideControlsPolicy.h"
#include <cstdint>
#include <string>

//which rides steady their rider and their chase camera. a profile's own bSteadyRider or bSteadyCamera decides for it,
//one that sets neither follows the lists of ride classes in [Camera]
namespace Drivables::SteadyRides {
	//a profile flag left to its ride class
	constexpr std::uint32_t kByRide = 2;

	//a comma list of the pad list's ride names, None for no ride. false on a name that is no ride. mask is the caller's
	//own integer type, Config's UInt32 or a std::uint32_t
	template<class Mask>
	inline bool Parse(const std::string& value, Mask& mask)
	{
		Mask parsed = 0;
		size_t at = 0;
		while (at <= value.size()) {
			size_t end = value.find(',', at);
			if (end == std::string::npos) end = value.size();
			std::string name = value.substr(at, end - at);
			size_t first = name.find_first_not_of(" \t"), last = name.find_last_not_of(" \t");
			name = first == std::string::npos ? "" : name.substr(first, last - first + 1);
			if (!name.empty() && !RideControls::SameName(name.c_str(), "None")) {
				unsigned ride = RideControls::kRideCount;
				for (unsigned i = 0; i < RideControls::kRideCount; i++)
					if (RideControls::SameName(name.c_str(), RideControls::kRideNames[i])) ride = i;
				if (ride == RideControls::kRideCount) return false;
				parsed |= (Mask)(1u << ride);
			}
			at = end + 1;
		}
		mask = parsed;
		return true;
	}

	inline bool Listed(std::uint32_t mask, RideControls::Ride ride)
	{
		return (unsigned)ride < RideControls::kRideCount && ((mask >> (unsigned)ride) & 1u);
	}

	//the profile's own flag when it set one, else whether its ride class is listed
	inline bool On(std::uint32_t flag, std::uint32_t mask, RideControls::Ride ride)
	{
		return flag == kByRide ? Listed(mask, ride) : flag == 1;
	}
}
