#pragma once

class bhkRigidBody;

namespace Drivables
{
	UInt32 DrivablesFrame();
}

namespace Drivables::LoadedAreaFlightFix
{
	struct Flight
	{
		UInt32 vehicle;
		bhkRigidBody* body;
		bool fixedWing;
	};
	bool ReadOwnedFlight(Flight& flight);
}
