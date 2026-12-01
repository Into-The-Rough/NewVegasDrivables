#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "RiderStepsAside.h"
#include "HorseWhistle.h"
#include "JourneyStops.h"
#include "SceneApi.h"
#include "ReferenceMoveApi.h"
#include "SpawnRetirement.h"
#include "SeatOccupancy.h"
#include "RideApi.h"
#include "Log.h"
#include <cmath>

namespace Drivables::RiderStepsAside {
	constexpr UInt32 kXMarker = 0x3B;
	//setrefpersists updates cell membership and save flags, thiscall, ret 4
	constexpr UInt32 kSetRefPersists = 0x565480;
	//a rider further than this from the verge is not sent, one this near it has arrived
	constexpr float kReach = 1500.0f, kArrive = 96.0f;
	//the marker outlives the order by the cooldown so a package that let go of it late never sees it freed
	constexpr float kPatience = 20.0f, kCooldown = 30.0f;
	constexpr unsigned kSlots = 8;

	struct Slot {
		UInt32 rider = 0, marker = 0, packageID = 0, world = 0;
		TESPackage* package = nullptr;
		float verge[3] = {};
		float remaining = 0, cooldown = 0, patience = kPatience;
		//asked from inside a ride's lane sweep, the order itself is given from the next update
		bool pending = false;
	};

	static Slot s_slots[kSlots];

	static Actor* Resolve(UInt32 id)
	{
		TESForm* form = id ? LookupForm(id) : nullptr;
		return form && form->IsActor() && !((Actor*)form)->IsDeleted() ? (Actor*)form : nullptr;
	}

	static Actor* Live(UInt32 id)
	{
		Actor* actor = Resolve(id);
		return actor && !actor->GetDisabled() && actor->GetRefNiNode() ? actor : nullptr;
	}

	static const char* Unfit(Actor* rider)
	{
		if (rider == PlayerCharacter::GetSingleton() || rider->isTeammate) return "is the player's";
		if (rider->lifeState != Actor::kLifeState_Alive || rider->GetHasKnockedState()) return "is down";
		if (rider->IsInCombat(false)) return "is in a fight";
		if (rider->isTalking || rider->talkedToActor) return "is talking";
		if (rider->GetSitSleepState() || SeatOccupancy::IsSeatedOccupant(rider->refID) || RideVehicleForDriver(rider->refID)) return "is seated";
		if (RideDriverForVehicle(rider->refID) || GetPlayerVehicle() == rider->refID) return "is ridden";
		return nullptr;
	}

	static float Away(Actor* rider, const float* verge, bool level)
	{
		float dx = rider->position.x - verge[0], dy = rider->position.y - verge[1], dz = level ? 0 : rider->position.z - verge[2];
		return sqrtf(dx * dx + dy * dy + dz * dz);
	}

	static bool Owns(const Slot& slot, Actor* rider)
	{
		if (!slot.package || !rider || !rider->baseProcess || rider->baseProcess->processLevel != 0) return false;
		TESPackage* package = rider->baseProcess->GetInterruptPackage();
		return package == slot.package && package->refID == slot.packageID;
	}

	static void Release(UInt32 id)
	{
		TESObjectREFR* marker = JourneyStops::Marker(id);
		if (marker && marker->baseForm && marker->baseForm->refID == kXMarker && marker->refID >> 24 == 0xFF) SafeDeleteSpawnedRef(marker);
	}

	static void End(unsigned index, const char* why)
	{
		Slot ended = s_slots[index];
		s_slots[index] = {};
		s_slots[index].rider = ended.rider;
		s_slots[index].marker = ended.marker;
		s_slots[index].world = ended.world;
		s_slots[index].cooldown = kCooldown;
		Actor* rider = Resolve(ended.rider);
		if (Owns(ended, rider)) rider->baseProcess->StopInterruptPackage();
		Log("steps aside: %08X %s", ended.rider, why);
	}

	static bool Send(unsigned index)
	{
		const Slot order = s_slots[index];
		UInt32 markerID = 0;
		//a reset inside an engine call takes the slot, the marker is ours to drop only while its world stands
		auto lost = [&] {
			if (s_slots[index].rider == order.rider && SpawnedActorWorld() == order.world) return false;
			if (markerID && SpawnedActorWorld() == order.world && s_slots[index].marker != markerID) Release(markerID);
			return true;
		};
		Actor* rider = Live(order.rider);
		if (!rider || !rider->baseProcess || rider->baseProcess->processLevel != 0 || rider->baseProcess->GetInterruptPackage()) return false;
		auto created = CdeclCall<TESObjectREFR*>(kAddr_PlaceAtMe, static_cast<TESObjectREFR*>(rider), LookupForm(kXMarker), 1u, 0u, 0u, 1.0f);
		if (!created || SpawnedActorWorld() != order.world) return false;
		markerID = created->refID;
		if (lost()) return false;
		s_slots[index].marker = markerID;
		ThisCall(kSetRefPersists, created, true);
		rider = Live(order.rider);
		TESObjectREFR* marker = JourneyStops::Marker(markerID);
		if (lost() || !rider || !marker) return false;
		MoveToRef(marker, rider, order.verge[0] - rider->position.x, order.verge[1] - rider->position.y, order.verge[2] - rider->position.z);
		rider = Live(order.rider);
		marker = JourneyStops::Marker(markerID);
		if (lost() || !rider || !marker || !HorseWhistleSameSpace(rider, marker) || !rider->baseProcess
			|| rider->baseProcess->processLevel != 0 || rider->baseProcess->GetInterruptPackage()) return false;
		//the backup package keeps the marker as its location, no run flag so the rider walks
		BackUpPackage* sent = rider->AddBackUpPackage(marker, nullptr, 0);
		rider = Live(order.rider);
		TESPackage* package = rider && rider->baseProcess && rider->baseProcess->processLevel == 0 ? rider->baseProcess->GetInterruptPackage() : nullptr;
		if (sent && package == sent && s_slots[index].rider != order.rider) rider->baseProcess->StopInterruptPackage();
		if (lost() || !sent || package != sent) return false;
		s_slots[index].package = package;
		s_slots[index].packageID = package->refID;
		return true;
	}

	bool Ask(UInt32 riderID, const NiVector3& verge, float reach, float patience)
	{
		if (!riderID || !std::isfinite(verge.x) || !std::isfinite(verge.y) || !std::isfinite(verge.z) || !(patience > 0)) return false;
		unsigned index = kSlots;
		for (unsigned i = 0; i < kSlots; i++) {
			if (s_slots[i].rider == riderID) return false;
			if (!s_slots[i].rider && index == kSlots) index = i;
		}
		if (index == kSlots) return false;
		Actor* rider = Live(riderID);
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		if (!rider || Unfit(rider) || !player || !rider->parentCell || rider->parentCell->IsInterior()
			|| !HorseWhistleSameSpace(rider, player)) return false;
		const float at[3] = {verge.x, verge.y, verge.z};
		float distance = Away(rider, at, false);
		if (!(distance <= reach) || Away(rider, at, true) <= kArrive) return false;
		Slot& slot = s_slots[index];
		slot = {};
		slot.rider = riderID;
		slot.world = SpawnedActorWorld();
		slot.patience = patience;
		for (unsigned i = 0; i < 3; i++) slot.verge[i] = at[i];
		slot.pending = true;
		return true;
	}

	bool Ask(UInt32 riderID, const NiVector3& verge)
	{
		return Ask(riderID, verge, kReach, kPatience);
	}

	bool Walking(UInt32 riderID)
	{
		for (const Slot& slot : s_slots)
			if (riderID && slot.rider == riderID && (slot.pending || slot.package)) return true;
		return false;
	}

	void Update(float dt)
	{
		if (!std::isfinite(dt) || dt <= 0) return;
		for (unsigned i = 0; i < kSlots; i++) {
			Slot& slot = s_slots[i];
			if (!slot.rider) continue;
			if (slot.world != SpawnedActorWorld()) {
				slot = {};
				continue;
			}
			if (slot.pending) {
				UInt32 riderID = slot.rider;
				slot.pending = false;
				Actor* asked = Live(riderID);
				float distance = asked ? Away(asked, slot.verge, false) : 0;
				if (!asked || Unfit(asked) || !Send(i)) {
					if (s_slots[i].rider == riderID) End(i, "took no order");
					continue;
				}
				s_slots[i].remaining = s_slots[i].patience;
				Log("steps aside: %08X walks %.0f to the verge", riderID, distance);
				continue;
			}
			if (!slot.package) {
				if ((slot.cooldown -= dt) > 0) continue;
				UInt32 marker = slot.marker;
				slot = {};
				Release(marker);
				continue;
			}
			Actor* rider = Live(slot.rider);
			TESObjectREFR* marker = JourneyStops::Marker(slot.marker);
			const char* unfit = rider ? Unfit(rider) : "is gone";
			if (unfit) End(i, unfit);
			else if (!marker || !HorseWhistleSameSpace(rider, marker)) End(i, "left the verge's world");
			else if (Away(rider, slot.verge, true) <= kArrive) End(i, "reached the verge");
			else if (!Owns(slot, rider)) End(i, "took another order");
			else if ((slot.remaining -= dt) <= 0) End(i, "ran out of patience");
		}
	}

	void Reset()
	{
		for (Slot& slot : s_slots) slot = {};
	}

	UInt32 Markers(UInt32* ids, UInt32 capacity)
	{
		UInt32 count = 0;
		for (const Slot& slot : s_slots)
			if (slot.marker && count < capacity) ids[count++] = slot.marker;
		return count;
	}
}
