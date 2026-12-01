#pragma once

class PlayerCharacter;
class InterfaceManager;
struct NiVector3;
namespace VehicleAudio { struct PostLoadFade; }

namespace Drivables::DrivingPause
{
	struct Ride
	{
		bool ai, livingMount;
		unsigned vehicleID;
	};

	bool Prepare(float dt, PlayerCharacter* player, InterfaceManager* ui,
		const Ride& ride, VehicleAudio::PostLoadFade& fade);
	bool Paused();
	void ClearPause();
	void CancelTravel();
	void HoldForTravel(bool queued);
	void FollowRider(PlayerCharacter* player, const NiVector3& seat);
}
