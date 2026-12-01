#pragma once
#include "Config.h"
namespace Drivables::BodyHeaveRuntime
{
	struct State
	{
		float bodyOff = 0;
		float fVertVel2 = 0;
		float fVertAcc = 0;
		bool iStuck = false;
	};
	struct Support
	{
		const float (&force)[4], (&penetration)[4], (&length)[4];
		float (&effectiveLength)[4];
		const bool (&grounded)[4];
		bool airborne;
		float incline;
	};
	struct Landing { bool candidate; float captureTime, reboundTime; };
	struct Diagnostics
	{
		float penetrationMax = 0, target = 0;
		UInt32 constraints = 0, settled = 0;
	};
	extern Diagnostics diagnostics;
	void Advance(State& state, const Config& c, const Support& support, Landing landing, float dt);
}
