#pragma once
#include "RideRequests.h"
#include <cstddef>

namespace Drivables::RideRequestsAccess
{
	enum class Claim { Free, Player, Other };
	Claim ClaimForVehicle(UInt32 vehicle);
	bool Begin(TESObjectREFR* vehicle, const RideRequests::Request& request, const char** error);
	enum class Redirect {
		NotLive,
		Done,
		Refused
	};
	//a scripted ride already driving the vehicle takes the request's route or destination without stopping, its
	//driver and its seats stay as they are
	Redirect RedirectLive(const RideRequests::Request& request, const char** error);
	void DefaultRoutePath(char* out, size_t size);
	//a scripted ride or a hotkey chase, the sessions worth carrying across a save
	bool ReadResumableRide(unsigned index, RideRequests::SavedRide& out);
}
