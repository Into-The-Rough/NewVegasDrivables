#pragma once

struct hkCdBody;

namespace Drivables::HorseWalkingCollision
{
	void InitHooks();
	unsigned ApproachHorse();
	void SetApproachHorse(unsigned refID);
	bool IgnoreMountedPair(const hkCdBody* first, const hkCdBody* second);
	void Dump();
}
