#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameExtraData.h"
#include "nvse/GameProcess.h"
#include "nvse/GameUI.h"
#include "drivables/RideContinuation.h"
#include "drivables/Log.h"
#include "dynamics/ContactFilter.h"
#include "dynamics/DynamicsCore.h"
#include "dynamics/TumbleCore.h"
#include "dynamics/HavokBody.h"
#include "dynamics/GroundHitSelection.h"
#include "dynamics/TyrePatch.h"
#include "dynamics/SkidMarks.h"
#include "audio/BicycleAudioState.h"
#include "audio/VehicleImpactProfile.h"
#include "drivables/Config.h"
#include "drivables/CoreState.h"
#include "drivables/CompanionPassenger.h"
#include "drivables/Hostility.h"
#include "drivables/HudApi.h"
#include "drivables/PilotAim.h"
#include "drivables/PlayerSeat.h"
#include "drivables/RideApi.h"
#include "drivables/RideRequests.h"
#include "drivables/SceneApi.h"
#include "drivables/SeatBoarding.h"
#include "drivables/SeatOccupancy.h"
#include "drivables/VehicleAccess.h"
#include "drivables/VehicleInteractionAccess.h"
#include <cmath>

namespace Drivables::SeatBoarding {
	static bool LookedAt(const NiBound& bound, PlayerCharacter* player)
	{
		NiVector3 origin, direction;
		if (!std::isfinite(bound.radius) || bound.radius <= 0 || !CameraAimRay(origin, direction)) return false;
		float x = bound.center.x - player->position.x, y = bound.center.y - player->position.y, z = bound.center.z - player->position.z;
		float reach = bound.radius + kDoorReach;
		if (x * x + y * y + z * z > reach * reach) return false;
		x = bound.center.x - origin.x;
		y = bound.center.y - origin.y;
		z = bound.center.z - origin.z;
		float along = x * direction.x + y * direction.y + z * direction.z;
		return along > 0 && x * x + y * y + z * z - along * along <= bound.radius * bound.radius;
	}

	//the npc at the controls, 0 with rules set for a ride that stands empty and is the player's to crew
	static UInt32 Pilot(TESObjectREFR* ride, const Config*& rules)
	{
		const VehicleSessionState* bank = SessionForVehicle(ride->refID);
		rules = nullptr;
		if (bank) {
			if (IsAiBank(bank) && bank->driving && bank->aiDriving && bank->aiNpc.RefID()) rules = &bank->cfg;
			return rules ? bank->aiNpc.RefID() : 0;
		}
		if (!RideRequests::Contains(ride->refID) && !VehicleAccess::Prompt(ride, nullptr)) rules = ProfileForVehicle(ride);
		return 0;
	}

	UInt32 Offered(TESObjectREFR* ride)
	{
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		if (!player || !ride || VehicleInteractionAccess::PlayerRideBlocksPrompt()) return 0;
		const Config* rules = nullptr;
		UInt32 pilotID = Pilot(ride, rules);
		UInt8* root = rules ? GetVehicleNode(ride) : nullptr;
		if (!root) return 0;
		SeatOccupancy::OccupantInfo info;
		for (UInt32 seat = 0; seat < kPassengerCapacity; seat++) {
			const PassengerSeatConfig& place = rules->passengerSeats[seat];
			if (!place.doorNode[0] || SeatOccupancy::Inspect(ride->refID, seat, info)) continue;
			NiAVObject* door = (NiAVObject*)((UInt8 * (__cdecl*)(UInt8*, const char*)) kAddr_GetObjectByName)(root, place.doorNode);
			static UInt32 s_measuredID = 0;
			if (s_measuredID != ride->refID) {
				s_measuredID = ride->refID;
				if (door && door->m_kWorldBound)
					Log("seat boarding: %08X seat %u door %s bound radius %.0f at %.0f %.0f %.0f, player at %.0f %.0f %.0f", ride->refID, seat + 1,
						place.doorNode, door->m_kWorldBound->radius, door->m_kWorldBound->center.x, door->m_kWorldBound->center.y,
						door->m_kWorldBound->center.z, player->position.x, player->position.y, player->position.z);
				else Log("seat boarding: %08X seat %u door %s has no bound", ride->refID, seat + 1, place.doorNode);
			}
			if (!door || !door->m_kWorldBound || !LookedAt(*door->m_kWorldBound, player)) continue;
			return pilotID && Hostility::Attacks(pilotID, player->refID) ? 0 : seat + 1;
		}
		return 0;
	}

	//the nearest human companion with the player who is not already riding
	static Actor* Companion(PlayerCharacter* player)
	{
		Actor* nearest = nullptr;
		float best = 0;
		for (auto it = player->teammates.Begin(); (bool)it; ++it) {
			TESObjectREFR* ref = it.Get();
			if (!ref || ref == player || !ref->IsActor() || !ref->baseForm || ref->baseForm->typeID != kFormType_TESNPC) continue;
			Actor* actor = (Actor*)ref;
			if (actor->GetDead() || !actor->isTeammate || actor->lifeState != Actor::kLifeState_Alive || !TeammatePresent(actor)
				|| IsAiSessionDriver(actor->refID) || SeatOccupancy::IsSeatedOccupant(actor->refID))
				continue;
			float x = actor->position.x - player->position.x, y = actor->position.y - player->position.y, z = actor->position.z - player->position.z;
			float range = x * x + y * y + z * z;
			if (nearest && range >= best) continue;
			nearest = actor;
			best = range;
		}
		return nearest;
	}

	void Board(TESObjectREFR* ride)
	{
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		UInt32 seat = Offered(ride);
		if (!seat || !player) return;
		const Config* rules = nullptr;
		const char* error = nullptr;
		UInt32 rideID = ride->refID;
		if (Pilot(ride, rules) || !rules) {
			if (PlayerSeat::Take(ride, seat, &error)) Log("seat boarding: seat %u of %08X taken at its door", seat, rideID);
			else CornerMessage(error && *error ? error : "That seat cannot be taken now.");
			return;
		}
		Actor* companion = Companion(player);
		UInt32 companionID = companion ? companion->refID : 0;
		UInt32 pilotID = AppointDriver(ride, companion, &error);
		if (!pilotID) {
			CornerMessage(error && *error ? error : "No one can take the controls now.");
			Log("seat boarding: no pilot for %08X, %s", rideID, error ? error : "refused");
			return;
		}
		PilotAim::Grounded(rideID);
		PlayerSeat::Resume(rideID, seat);
		Log("seat boarding: %08X given the pilot %08X, %s, seat %u waits for it", rideID, pilotID, companionID ? "a companion" : "spawned", seat);
	}
}
