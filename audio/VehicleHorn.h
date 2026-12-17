#pragma once

namespace VehicleHorn
{
	void Reset();
	void Silence();
	void Release();
	bool Press(unsigned vehicle, const char* loopPath, const char* blastPath, float db);
	bool Looping();
}
