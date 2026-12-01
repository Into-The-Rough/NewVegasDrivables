#pragma once
#include <cstdint>

namespace Drivables::HorseStandingGround
{
	struct Pose
	{
		float pitch = 0, roll = 0, height = 0;
		std::uintptr_t root = 0;
	};
	void Update(float dt, bool gameplay);
	void Reset();
	void Release(unsigned refID);
	bool Read(unsigned refID, Pose& pose);
	bool Take(unsigned refID, Pose& pose);
	bool Return(unsigned refID, const Pose& pose);
}
