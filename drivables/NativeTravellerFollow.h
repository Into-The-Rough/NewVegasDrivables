#pragma once

class Actor;

namespace Drivables::NativeTravellerFollow
{
	struct Frame
	{
		unsigned group = 0;
		float frequency = 1, yawRate = 0;
	};

	void Begin(unsigned slot, Actor* horse);
	const char* Update(unsigned slot, Actor* horse, unsigned leaderID, bool hold, float dt, Frame& frame);
	void End(unsigned slot);
	void BeforeSave(unsigned slot);
	void Reset();
	bool Active(unsigned refID);
	bool Moving(unsigned refID);
}
