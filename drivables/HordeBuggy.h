#pragma once

namespace Drivables::HordeBuggy
{
	bool Available();
	bool OwnsVehicle();
	bool Destroyed();
	void Begin();
	void Update(float dt, bool playing, bool here, bool travelling);
	bool Ready();
	bool Failed();
	void Cancel();
	void Reset();
}
