#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "SceneApi.h"
#include "WanderPeople.h"
#include "dynamics/WanderSteer.h"
#include "dynamics/FormationPeople.h"
#include "VehicleProfiles.h"
#include "VehicleCombat.h"
#include "SeatOccupancy.h"
#include "RideApi.h"
#include "Hostility.h"
#include <cmath>

namespace Drivables::WanderPeople
{
	constexpr unsigned kMaxScanned = 512;
	//a hostile further than this is not asked about, it is outside every lane the sensors fold
	constexpr float kRunDownReach = 3000.0f;
	static bool OnFoot(Actor* actor, TESObjectREFR* ride)
	{
		return actor != (Actor*)ride && actor->parentCell && !actor->IsDeleted() && !actor->GetDisabled()
			&& !actor->GetDead() && !actor->GetIsGhost();
	}

	static void Consider(WanderSteer::Inputs& in, Actor* actor, float reach, float nose, float tail, float halfWidth)
	{
		float dx = actor->position.x - in.x, dy = actor->position.y - in.y, dz = actor->position.z - in.z;
		if (std::fabs(dz) > kHeightBand || dx * dx + dy * dy > reach * reach) return;
		float s = std::sin(in.heading), c = std::cos(in.heading);
		WanderSteer::FoldPerson(in, dx * s + dy * c, dx * c - dy * s, nose, tail, halfWidth);
	}

	void Fold(WanderSteer::Inputs& in, TESObjectREFR* ride, float nose, float tail, float halfWidth)
	{
		if (!ride || !(in.feelerRange > 0)) return;
		float reach = in.feelerRange + (nose > tail ? nose : tail) + WanderSteer::kPersonRadius;
		UInt32 driverID = RideDriverForVehicle(ride->refID);
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		if (player && OnFoot(player, ride) && !GetPlayerVehicle() && !Hostility::RunDown(driverID, player->refID))
			Consider(in, player, reach, nose, tail, halfWidth);
		ProcessManager* manager = ProcessManager::Get();
		if (!manager) return;
		unsigned walked = 0;
		for (auto node = manager->highActors.Head(); node && walked++ < kMaxScanned; node = node->next) {
			Actor* actor = node->data;
			if (!actor || actor == player || !OnFoot(actor, ride)) continue;
			float dx = actor->position.x - in.x, dy = actor->position.y - in.y;
			if (dx * dx + dy * dy > reach * reach) continue;
			UInt32 id = actor->refID;
			if (IsRegisteredVehicleActor(actor) || IsCombatSurrogate(id) || SeatOccupancy::IsSeatedOccupant(id)
				|| RideVehicleForDriver(id) || Hostility::RunDown(driverID, id)) continue;
			Consider(in, actor, reach, nose, tail, halfWidth);
		}
	}

	//no body on its legs reaches further than this from its centre, whatever its model bound says
	constexpr float kMaxReach = 400.0f;

	//people on their own legs near at, each with its offset from at and the radius of its bounds, within culls by place
	//before the bounds and identity checks. saddled keeps riders and ridden mounts, which are left out otherwise
	template<class Near, class Visit>
	static void People(TESObjectREFR* ride, UInt32 driverID, NiVector3 at, bool saddled, Near&& within, Visit&& visit)
	{
		if (!ride || !ride->parentCell) return;
		ProcessManager* manager = ProcessManager::Get();
		if (!manager) return;
		//the ride and where it stands are read once, virtual queries below may take it away
		auto* cell = ride->parentCell;
		auto* world = cell->worldSpace;
		UInt32 ids[kMaxScanned + 1];
		unsigned count = 0, walked = 0;
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		if (player && !GetPlayerVehicle()) ids[count++] = player->refID;
		//0x96e310 fills the high-actor list; only ids leave the walk, before virtual queries
		for (auto node = manager->highActors.Head(); node && walked++ < kMaxScanned; node = node->next) {
			Actor* actor = node->data;
			if (actor && actor != player && actor != ride) ids[count++] = actor->refID;
		}
		for (unsigned i = 0; i < count; ++i) {
			TESForm* form = LookupForm(ids[i]);
			if (!form || !form->IsActor()) continue;
			Actor* actor = static_cast<Actor*>(form);
			if (!OnFoot(actor, ride) || !actor->baseProcess) continue;
			if (actor->parentCell != cell && (!world || actor->parentCell->worldSpace != world)) continue;
			float dx = actor->position.x - at.x, dy = actor->position.y - at.y, dz = actor->position.z - at.z;
			if (!within(dx, dy, dz)) continue;
			float radius = 100.0f;
			//native process vtable +0x5f0 (0x9ee020) returns the model's bsbound, not world bounds, the player's follows the first
			//person model and says nothing of where its body stands
			if (BSBound* bounds = actor != player ? actor->baseProcess->GetBoundingBox() : nullptr) {
				float x = std::fabs(bounds->centre.x) + std::fabs(bounds->dimensions.x);
				float y = std::fabs(bounds->centre.y) + std::fabs(bounds->dimensions.y);
				float measured = std::sqrt(x * x + y * y) * actor->GetScale();
				if (std::isfinite(measured) && measured > 0) radius = std::fmin(kMaxReach, std::fmax(25.0f, measured));
			}
			//a ridden mount is traffic the road coordinator settles, unless saddled only bodies on their own legs are waited for
			if (IsCombatSurrogate(ids[i]) || SeatOccupancy::IsSeatedOccupant(ids[i])
				|| (!saddled && (IsRegisteredVehicleActor(actor) || RideVehicleRidden(ids[i]) || RideVehicleForDriver(ids[i])))) continue;
			if (dx * dx + dy * dy < kRunDownReach * kRunDownReach && Hostility::RunDown(driverID, ids[i])) continue;
			visit(ids[i], dx, dy, dz, radius);
		}
	}

	void Following(FormationPeople::Clearance& out, TESObjectREFR* ride, float heading,
		float nose, float tail, float halfWidth)
	{
		if (!ride || !std::isfinite(heading)) return;
		float s = std::sin(heading), c = std::cos(heading);
		People(ride, RideDriverForVehicle(ride->refID), ride->position, false, [](float, float, float dz) { return std::fabs(dz) <= kHeightBand; }, [&](UInt32 id, float dx, float dy, float, float radius) { FormationPeople::Fold(out, dx * s + dy * c, dx * c - dy * s, radius, nose, tail, halfWidth, id); });
	}

	unsigned Bodies(Body* out, unsigned capacity, TESObjectREFR* ride, unsigned rider, float reach)
	{
		if (!ride || !capacity || !(reach > 0)) return 0;
		const NiVector3 at = ride->position;
		const UInt32 rideID = ride->refID;
		const float span = reach + kMaxReach;
		unsigned count = 0;
		People(ride, rider, at, true, [&](float dx, float dy, float dz) { return dx * dx + dy * dy <= span * span && std::fabs(dz) <= kHeightBand + span; }, [&](UInt32 id, float dx, float dy, float dz, float radius) {
			if (count < capacity && id != rider && RideVehicleForDriver(id) != rideID) out[count++] = {id, at.x + dx, at.y + dy, at.z + dz, radius}; });
		return count;
	}

	unsigned Afoot(Body* out, unsigned capacity, TESObjectREFR* ride, unsigned rider, float reach)
	{
		if (!ride || !capacity || !(reach > 0)) return 0;
		const NiVector3 at = ride->position;
		const float span = reach + kMaxReach;
		unsigned count = 0;
		//the player's bounds are not read, on their legs they take up what a standing person does
		const UInt32 onLegs = PlayerCharacter::GetSingleton() ? PlayerCharacter::GetSingleton()->refID : 0;
		People(ride, rider, at, false, [&](float dx, float dy, float dz) { return dx * dx + dy * dy <= span * span && std::fabs(dz) <= kHeightBand; }, [&](UInt32 id, float dx, float dy, float dz, float radius) {
			if (count < capacity && id != rider) out[count++] = {id, at.x + dx, at.y + dy, at.z + dz, id == onLegs ? WanderSteer::kPersonRadius : radius}; });
		return count;
	}
}
