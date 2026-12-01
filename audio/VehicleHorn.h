#pragma once

namespace VehicleHorn
{
	void Reset();
	void Release();
	bool Press(unsigned vehicle, const char* loopPath, float loopDb);
	bool Looping();
}
