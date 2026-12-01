#pragma once

class Actor;
class TESObjectREFR;
struct NiVector3;

namespace Drivables {
	//runs in the ride's bank scope while the bank still holds its driver, alive is false only for a dead body
	void ReleaseSeatBody(Actor* body, TESObjectREFR* veh, bool alive);
	//a passenger who died in its seat, moved beside the vehicle at its seat's exit, outside the save window
	void ReleaseOccupantBody(Actor* body, TESObjectREFR* veh, const NiVector3& exit);

	namespace SeatBodyRelease {
		void Update(float dt);
		void Clear();
	}
}
