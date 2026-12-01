#pragma once

namespace Drivables::HopperGateTransitAccess
{
	struct Rider
	{
		UInt8 controlFlags = 0;
		bool wasThirdPerson = false, rotationValid = false;
		NiVector3 rotation = {};
	};
	UInt32 CurrentRide();
	Rider Capture();
	bool Suspend(UInt32 vehicleID);
	bool Resume(UInt32 vehicleID, const Rider& rider);
}
