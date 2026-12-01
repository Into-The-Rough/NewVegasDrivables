#pragma once

class TESObjectREFR;
struct NiVector3;

namespace Drivables::Boarding
{
	void SeatChange(TESObjectREFR* vehicle, const NiVector3& seat, bool leaving);
	//mask is the doors this pose moves, present the doors the ride still has
	void DoorPose(TESObjectREFR* vehicle, float open, unsigned mask, unsigned present = 15);
	void Restore();
	void Update(float dt);
	void Present();
	void Reset();
}
