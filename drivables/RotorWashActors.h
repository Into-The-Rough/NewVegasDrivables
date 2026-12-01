#pragma once

namespace Drivables::RotorWashActors
{
	struct Field
	{
		UInt32 hullID = 0;
		NiVector3 surface = { 0, 0, 0 };
		NiVector3 hub = { 0, 0, 0 };
		float strength = 0;
	};
	void Update(const Field* fields, unsigned count, float dt);
	void Reset();
}
