#pragma once

struct hkCdBody;

namespace Drivables::HorseWalkingCollision
{
	void InitHooks();
	bool IgnoreMountedPair(const hkCdBody* first, const hkCdBody* second);
	void Dump();
}
