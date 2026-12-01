#pragma once

namespace Drivables::SceneQueries { struct Context; }

namespace Drivables::RestingVehicle
{
	unsigned TyreMask(unsigned id);
	bool CurrentLift(unsigned id, float& lift);
	void InvalidateTyreVisual(unsigned id);
	SceneQueries::Context QueryContext();
}
