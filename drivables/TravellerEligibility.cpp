#include "nvse/GameAPI.h"
#include "SceneApi.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "RiderPackageRefs.h"
#include "RideApi.h"
#include "TravellerEligibility.h"
#include "Log.h"

namespace Drivables::TravellerEligibility
{
	constexpr UInt32 kNCRFaction = 0x000A46E7;
	constexpr UInt32 kLegionFaction = 0x000EE68A;
	constexpr UInt32 kCivilianFactions[] = {
		0x00152E91, 0x0016ACA6, 0x001789EE, 0x000FED1D, 0x000E6050, 0x0013F8B6
	};
	constexpr UInt32 kScriptAssignedPackage = 0x4000;
	constexpr UInt32 kCreatedFormMask = 0xFF000000;
	constexpr UInt32 kRidingSitState = 3;
	constexpr UInt32 kMaxSnapshotWalk = 1024;

	bool InFaction(Actor* actor, TESFaction* faction)
	{
		if (!actor || !actor->IsActor() || !actor->baseForm || !faction
			|| faction->typeID != kFormType_TESFaction)
			return false;
		//native membership includes extra faction additions/removals; base rank alone does not
		return ThisCall<bool>(0x8B8E90, actor, faction);
	}

	static bool InFactionID(Actor* actor, UInt32 id)
	{
		TESForm* form = LookupForm(id);
		return form && form->typeID == kFormType_TESFaction
			&& InFaction(actor, static_cast<TESFaction*>(form));
	}

	static bool Classify(Actor* actor, Category& category)
	{
		if (InFactionID(actor, kLegionFaction)) {
			category = kLegion;
			return true;
		}
		for (UInt32 faction : kCivilianFactions) {
			if (InFactionID(actor, faction)) {
				category = kCivilian;
				return true;
			}
		}
		if (InFactionID(actor, kNCRFaction)) {
			category = kNCR;
			return true;
		}
		return false;
	}

	//why an actor cannot be read at all, null when it can
	static const char* Unavailable(Actor* actor)
	{
		if (!actor || !actor->IsActor() || actor->refID == playerRefID || actor->IsDeleted()) return "rider unavailable";
		if (actor->GetDisabled()) return "rider disabled";
		if (actor->lifeState != Actor::kLifeState_Alive) return "rider not alive";
		if (actor->isTeammate) return "rider is a teammate";
		if (actor->isInCombat) return "rider in combat";
		if (!actor->parentCell || actor->parentCell->IsInterior()) return "rider indoors";
		if (!actor->baseProcess || actor->baseProcess->processLevel) return "rider not in high process";
		if (!actor->GetRefNiNode()) return "rider has no model";
		return nullptr;
	}

	static bool Available(Actor* actor)
	{
		return !Unavailable(actor);
	}

	static TESPackage* Order(Actor* actor, bool riding)
	{
		TESPackage* interrupt = actor->baseProcess->GetInterruptPackage();
		if (interrupt && (!riding || (interrupt->packageFlags & kScriptAssignedPackage)
			|| (interrupt->type != TESPackage::kPackageType_InGameDialogue
				&& interrupt->type != TESPackage::kPackageType_MovementBlocked
				&& !(interrupt->type == TESPackage::kPackageType_Follow
					&& (interrupt->refID & kCreatedFormMask) == kCreatedFormMask)))) return nullptr;
		//0x8f7070 creates a temporary follow interrupt; the authored patrol remains the stable order
		TESPackage* package = actor->baseProcess->GetStablePackage();
		//addscriptpackage calls 0x674e00 to mark the package, even when it is travel/patrol
		if (!package || (package->packageFlags & kScriptAssignedPackage))
			return nullptr;
		switch (package->type) {
		case TESPackage::kPackageType_Travel:
		case TESPackage::kPackageType_Follow:
		case TESPackage::kPackageType_Patrol:
			return package;
		default:
			return nullptr;
		}
	}

	static TESObjectREFR* PatrolPoint(Actor* actor, TESPackage* package)
	{
		//0x8d0430 returns this field, the stable package's instance data
		PackageInfo& running = actor->baseProcess->currentPackage;
		ActorPackageData* data = running.package == package ? running.actorPkgData : nullptr;
		if (!data || data->GetPackageType() != TESPackage::kPackageType_Patrol) return nullptr;
		//patrolactorpackagedata current point: thiscall, no args, null for an empty chain
		return ThisCall<TESObjectREFR*>(0x9F3390, data);
	}

	static TESObjectREFR* Destination(Actor* actor, TESPackage* package, float& radius)
	{
		radius = 0;
		TESObjectREFR* destination = nullptr;
		if (package->type == TESPackage::kPackageType_Travel) {
			destination = RiderPackageRefs::Location(package, actor);
			radius = package->location ? (float)package->location->radius : 0;
		} else if (package->type == TESPackage::kPackageType_Patrol)
			destination = PatrolPoint(actor, package);
		if (!destination || destination == actor || destination->IsDeleted()
			|| !destination->parentCell || destination->parentCell->IsInterior()
			|| destination->parentCell->worldSpace != actor->parentCell->worldSpace) return nullptr;
		return destination;
	}

	//the snapshot holds npc references only, so creature followers are none of a leader's people
	UInt32 People(Actor* leader, UInt32* out, UInt32 capacity)
	{
		UInt32 ids[kMaxSnapshotWalk];
		UInt32 count = Snapshot(ids, kMaxSnapshotWalk), found = 0;
		for (UInt32 i = 0; i < count && found < capacity; ++i) {
			TESForm* form = LookupForm(ids[i]);
			if (!form || form == leader || !form->IsActor()) continue;
			Actor* follower = static_cast<Actor*>(form);
			if (!follower->IsDeleted() && !follower->GetDisabled()
				&& follower->lifeState == Actor::kLifeState_Alive
				&& RiderPackageRefs::Linked(follower) == leader) out[found++] = follower->refID;
		}
		return found;
	}

	bool Read(Actor* actor, Candidate& out, bool riding)
	{
		out = Candidate();
		out.rejection = Unavailable(actor);
		if (out.rejection) return false;
		out.rejection = "rider unavailable";
		if (!actor->baseForm || actor->baseForm->typeID != kFormType_TESNPC || actor->GetIsChildSize(true) || (!riding && actor->GetIsGhost()))
			return false;
		out.rejection = "rider seat state";
		if (actor->sitSleepState && (!riding || actor->sitSleepState != kRidingSitState))
			return false;
		out.rejection = "rider protected, quest base";
		if (actor->baseForm->IsPersistentOrQuestItem()) return false;
		//native essential check includes the resolved leveled base and runtime override
		out.rejection = "rider protected, essential";
		if (ThisCall<bool>(0x87F3D0, actor)) return false;
		out.rejection = "rider package changed";
		TESPackage* package = Order(actor, riding);
		if (!package) return false;
		TESObjectREFR* linked = RiderPackageRefs::Linked(actor);
		Actor* leader = actor;
		if (linked && linked->IsActor() && linked != actor) {
			leader = static_cast<Actor*>(linked);
			out.rejection = "leader unavailable";
			if (!Available(leader)) return false;
			//a mounted leader's own ride holds an interrupt package over his order
			out.rejection = "leader package changed";
			if (!Order(leader, riding || ActorIsRiding(leader->refID))) return false;
			out.rejection = "follow target changed";
			if (package->type == TESPackage::kPackageType_Follow
				&& RiderPackageRefs::Target(package, actor) != leader)
				return false;
		} else {
			out.rejection = "no leg destination";
			TESObjectREFR* destination = Destination(actor, package, out.radius);
			if (!destination) return false;
			out.destinationID = destination->refID;
		}
		Category category;
		out.rejection = "rider faction changed";
		if (!Classify(actor, category)) return false;
		out.actorID = actor->refID;
		out.leaderID = leader->refID;
		out.category = category;
		out.rejection = nullptr;
		return true;
	}

	void LogStop(Actor* actor, const char* role)
	{
		if (!actor) return;
		auto* process = actor->baseProcess;
		auto* package = process ? process->GetStablePackage() : nullptr;
		auto* interrupt = process ? process->GetInterruptPackage() : nullptr;
		Log("traveller stop: %s %08X life %u disabled %u combat %u process %u node %u seat %u package %08X/%u flags %08X interrupt %08X/%u flags %08X",
			role,actor->refID,actor->lifeState,actor->GetDisabled(),actor->isInCombat,
			process ? process->processLevel : 255,actor->GetRefNiNode() != nullptr,actor->sitSleepState,
			package ? package->refID : 0,package ? package->type : 255,package ? package->packageFlags : 0,
			interrupt ? interrupt->refID : 0,interrupt ? interrupt->type : 255,interrupt ? interrupt->packageFlags : 0);
	}

	UInt32 Snapshot(UInt32* out, UInt32 capacity)
	{
		if (!out || !capacity) return 0;
		UInt32 count = 0, walked = 0;
		//0x96e310 fills processmanager +0x80 with actor pointers; snapshot before any engine calls
		for (auto node = ProcessManager::Get()->highActors.Head();
			node && walked++ < kMaxSnapshotWalk && count < capacity; node = node->next) {
			Actor* actor = node->data;
			if (actor && actor->typeID == kFormType_Character && actor->refID != playerRefID)
				out[count++] = actor->refID;
		}
		return count;
	}
}
