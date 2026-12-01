#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameData.h"
#include "RideTravelWatch.h"
#include "HorseGateTransit.h"
#include "HorseFastTravel.h"
#include "HopperGateTransit.h"
#include "SceneApi.h"
#include "DrivingPause.h"
#include "Log.h"

namespace Drivables::RideTravelWatch
{
	static bool s_queued = false;

	//0x5CCB20 queues a script or console moveto with its target ref, a door adds its callback, the map its marker
	static bool Summoned(const PositionRequest* request)
	{
		return request->destRef && !request->callback && !request->fastTravelRef;
	}

	//0x93BE30 parks a player move at player+0x1EC, 0x93BEA0 runs and clears it on a later frame
	bool Observe(PlayerCharacter* player, UInt32 vehicleID, bool livingMount)
	{
		HorseFastTravel::Observe(player, vehicleID != 0);
		PositionRequest* move = vehicleID && player && !HopperGateTransit::Active() ? player->posRequest : nullptr;
		if (move && Summoned(move)) {
			Log("travel: a script moves the player to %08X, world %08X cell %08X, ride %08X stays where it stands",
				move->destRef->refID, move->worldSpace ? move->worldSpace->refID : 0,
				move->cell ? move->cell->refID : 0, vehicleID);
			s_queued = false;
			DrivingPause::HoldForTravel(false);
			return true;
		}
		if (vehicleID && livingMount) {
			TESForm* horse = LookupForm(vehicleID);
			if (horse && horse->IsActor()) HorseGateTransit::ObserveTravel(player, (Actor*)horse);
		}
		//a gate transit owns its own door request
		PositionRequest* request = vehicleID && !livingMount && player && !HopperGateTransit::Active()
			? player->posRequest : nullptr;
		bool queued = request != nullptr;
		if (queued && !s_queued)
			Log("travel: player move queued for ride %08X, world %08X cell %08X to %.0f/%.0f/%.0f marker %08X, ride held",
				vehicleID, request->worldSpace ? request->worldSpace->refID : 0,
				request->cell ? request->cell->refID : 0,
				request->position.x, request->position.y, request->position.z,
				request->fastTravelRef ? request->fastTravelRef->refID : 0);
		else if (!queued && s_queued && player)
			Log("travel: queued player move done, player at %.0f/%.0f/%.0f cell %08X",
				player->position.x, player->position.y, player->position.z,
				player->parentCell ? player->parentCell->refID : 0);
		s_queued = queued;
		DrivingPause::HoldForTravel(queued);
		return false;
	}
}
