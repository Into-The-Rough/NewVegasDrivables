#pragma once

class bhkRigidBody;

namespace Drivables::LoadedAreaFlightFix
{
	bool InitHooks();
	bool KeepFlightVelocity(bhkRigidBody* body);
}
