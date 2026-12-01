#pragma once

namespace Drivables::HorseMovementTrace
{
	enum class Event { Sample, BeforePet, FinishedPet, CancelledPet };
	void Begin(unsigned horse);
	void Mark(unsigned horse, Event event);
	void Update(float dt, bool gameplay);
	void Reset();
}
