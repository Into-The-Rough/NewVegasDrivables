#pragma once

namespace Drivables::AlienRecovery
{
	constexpr UInt32 kShip = 0x174383;
	void Bind(UInt8 modIndex);
	void Reset();
	void Update(float dt);
	bool IsCraft(UInt32 baseID);
	const char* Refusal(UInt32 baseID);
	void Request();
}
