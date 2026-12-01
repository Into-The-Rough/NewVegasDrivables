#pragma once

class NiNode;
namespace Drivables::OccupantSway { struct State; }

namespace HorseRiderTrace
{
	void Eligibility(unsigned slot, bool enabled, bool eligible);
	void Capture(unsigned slot, NiNode* root);
	void Adjustment(unsigned slot, const Drivables::OccupantSway::State& pose);
}
