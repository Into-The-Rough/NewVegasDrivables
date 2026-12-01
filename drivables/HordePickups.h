#pragma once

struct ImDrawList;
struct ImVec2;
namespace DrivingDynamics { struct Parameters; }

namespace Drivables::HordePickups
{
	void Begin(unsigned vehicle);
	void Update(float dt, bool playing);
	void Reset();
	bool BoostFor(unsigned vehicle);
	void TuneBoost(unsigned vehicle, DrivingDynamics::Parameters& parameters, bool engaged);
	void Draw(ImDrawList* draw, const ImVec2& display);
}
