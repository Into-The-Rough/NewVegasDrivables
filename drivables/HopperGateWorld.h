#pragma once

namespace Drivables::HopperGateWorld
{
	struct Gate
	{
		UInt32 vehicleID = 0, doorID = 0, linkedDoorID = 0;
		UInt32 sourceWorldID = 0, destinationWorldID = 0;
		NiVector3 origin = {}, destination = {};
		float originHeading = 0;
		float halfWidth = 36, height = 200, lift = 0;
	};

	//clear fits the rider too, hull leaves only the rider's envelope touching, support is ground alone
	enum class ArrivalFit { None, Clear, Hull, Support };
	struct Arrival
	{
		NiVector3 position = {};
		float heading = 0, clearance = 0;
		ArrivalFit fit = ArrivalFit::None;
	};

	enum class Observation { Missing, Dead, Source, Destination, Elsewhere, DoorRequest, ForeignRequest, DoorFade, Loading };
	bool Find(UInt32 vehicleID, UInt32 crosshairID, Gate& gate);
	bool Eligible(const Gate& gate);
	bool VehicleValid(UInt32 vehicleID);
	Observation Observe(const Gate& gate);
	bool Activate(const Gate& gate);
	bool FindArrival(const Gate& gate, bool lastResort, Arrival& arrival);
	bool Move(const Gate& gate, const NiVector3& position, float heading, bool returning);
	bool Ready(const Gate& gate, const NiVector3& position, bool returning);
	bool Place(const Gate& gate, const NiVector3& position, float heading, bool returning, float clearance);
	bool Orient(const Gate& gate, float heading);
}
