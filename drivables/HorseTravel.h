#pragma once
#include "HorseTravelPolicy.h"

class Actor;
class bhkCharacterController;

namespace Drivables::HorseTravel {
	uint32_t Bind(uint32_t horseID);
	uint32_t Invalidate();
	void Reset();
	uint32_t CurrentGeneration();
	bool CurrentBinding(uint32_t refID, uint32_t generation);
	uint32_t Continuity();
	void Tick(float dt);
	Snapshot CaptureAtEntry(Actor* actor, bhkCharacterController* controller,
		float dt, Vector commandDelta, float forwardSpeed);
	Ticket BeginStep(const Snapshot& snapshot);
	void CompleteStep(const Ticket& ticket, bool succeeded);
	bool TakeObservation(Observation& observation);
	uint32_t Rejected();
}
