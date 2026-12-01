#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "RideEvents.h"
#include "CapturedFuel.h"
#include "VehicleAccess.h"
#include "WorldDistribution.h"
#include <vector>

namespace Drivables
{
	static std::vector<VehicleEvent> s_vehicleEvents;
	static RideEndEvent s_rideEndEvents[16];
	static UInt32 s_rideEndCount = 0;
	static std::vector<WaypointEvent> s_waypointEvents;

	void QueueVehicleEvent(UInt32 vehRefID, UInt32 actorRefID, UInt8 kind)
	{
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (kind == kVev_Mount && pc && actorRefID == pc->refID) {
			CapturedFuel::PlayerMounts(vehRefID);
			VehicleAccess::Mounted(vehRefID);
			WorldDistribution::Claim(vehRefID);
		}
		if (s_vehicleEvents.size() < 64)
			s_vehicleEvents.push_back({ vehRefID, actorRefID, kind });
	}

	UInt32 DrainVehicleEvents(VehicleEvent* out, UInt32 max)
	{
		UInt32 n = 0;
		while (n < max && !s_vehicleEvents.empty()) {
			out[n++] = s_vehicleEvents.front();
			s_vehicleEvents.erase(s_vehicleEvents.begin());
		}
		return n;
	}

	UInt32 DrainRideEndEvents(RideEndEvent* out, UInt32 max)
	{
		UInt32 n = s_rideEndCount < max ? s_rideEndCount : max;
		for (UInt32 i = 0; i < n; i++) out[i] = s_rideEndEvents[i];
		for (UInt32 i = n; i < s_rideEndCount; i++) s_rideEndEvents[i - n] = s_rideEndEvents[i];
		s_rideEndCount -= n;
		return n;
	}

	void RideEvents::QueueEnd(UInt32 vehicle, UInt32 driver, UInt8 reason)
	{
		if (s_rideEndCount < 16) {
			s_rideEndEvents[s_rideEndCount].vehRefID = vehicle;
			s_rideEndEvents[s_rideEndCount].driverRefID = driver;
			s_rideEndEvents[s_rideEndCount].reason = reason;
			s_rideEndCount++;
		}
	}

	void RideEvents::QueueWaypoint(UInt32 vehicle, UInt32 driver, const char* name, bool stands)
	{
		if (s_waypointEvents.size() >= 64) return;
		WaypointEvent event = {vehicle, driver, {}, stands};
		for (size_t i = 0; name && name[i] && i + 1 < sizeof event.name; i++) event.name[i] = name[i];
		s_waypointEvents.push_back(event);
	}

	UInt32 DrainWaypointEvents(WaypointEvent* out, UInt32 max)
	{
		UInt32 n = 0;
		for (; n < max && n < s_waypointEvents.size(); n++) out[n] = s_waypointEvents[n];
		s_waypointEvents.erase(s_waypointEvents.begin(), s_waypointEvents.begin() + n);
		return n;
	}

	void RideEvents::ClearEnds()
	{
		s_rideEndCount = 0;
	}

	void RideEvents::ClearVehicles()
	{
		s_vehicleEvents.clear();
		s_waypointEvents.clear();
	}
}
