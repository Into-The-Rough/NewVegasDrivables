#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "OwbHoverBike.h"
#include "Racing.h"
#include "ReferenceMoveApi.h"
#include "SceneApi.h"
#include "RideApi.h"
#include "Log.h"
#include <cmath>

namespace Drivables::OwbHoverBike
{
	//sdk GetParentWorld lives in the unlinked gameobjects translation unit
	constexpr UInt32 kGetParentWorld = 0x575D70;
	static TESQuest* s_quest;
	static UInt32 s_anchor, s_world, s_generation;
	enum Failure { None, MissingForms, ParentEnabled, Occupied, AnchorWorld, MissingAfterMove, WrongWorld, WrongPosition };
	static Failure s_failure;
	static bool s_attemptLogged;

	static bool Defer(Failure reason, UInt32 id)
	{
		static const char* const reasons[] = { "", "missing reference", "enable parent is on", "bike is occupied",
			"anchor world unavailable", "reference lost during move", "move did not reach Big MT", "move did not reach reward position" };
		if (s_failure != reason) Log("OWB reward: %08X waiting: %s", id, reasons[reason]);
		s_failure = reason;
		return false;
	}

	void Reset() { ++s_generation; s_failure = None; s_attemptLogged = false; }

	void Bind()
	{
		Reset();
		UInt32 id = Racing::ResolveForm("OldWorldBlues.esm", 0x2FCC);
		TESForm* quest = id ? LookupForm(id) : nullptr;
		s_quest = quest && quest->typeID == kFormType_TESQuest ? (TESQuest*)quest : nullptr;
		s_anchor = Racing::ResolveForm("OldWorldBlues.esm", 0xBE20);
		s_world = Racing::ResolveForm("OldWorldBlues.esm", 0xE81);
		Log("OWB reward: quest %08X flags %02X anchor %08X world %08X",
			id, s_quest ? s_quest->questFlags : 0, s_anchor, s_world);
		if (!s_quest) Log("distribution: OWB unavailable; Hover Bike reward remains gated");
	}

	bool Completed()
	{
		//stage 100 completes nvdlc03mq05; GetQuestCompleted (0x59E400) reads questFlags bit 2
		return s_quest && (s_quest->questFlags & (TESQuest::kFlag_Completed | TESQuest::kFlag_Failed))
			== TESQuest::kFlag_Completed;
	}

	static TESObjectREFR* Resolve(UInt32 id)
	{
		TESForm* form = id ? LookupForm(id) : nullptr;
		if (!form || !form->GetIsReference()) return nullptr;
		auto ref = (TESObjectREFR*)form;
		return ref->IsDeleted() ? nullptr : ref;
	}

	bool Place(unsigned refID, unsigned parentID)
	{
		if (!Completed()) return false;
		TESObjectREFR* bike = Resolve(refID);
		TESObjectREFR* anchor = Resolve(s_anchor);
		TESObjectREFR* parent = Resolve(parentID);
		if (!bike || !anchor || !parent) return Defer(MissingForms, refID);
		//GetDisabled reads this ref's flag/queues, not its unloaded enable parent's state
		if (!parent->GetDisabled()) return Defer(ParentEnabled, refID);
		if (VehicleBusy(refID)) return Defer(Occupied, refID);
		//GetWorldspace falls back to the persistent cell when parentCell is null
		TESWorldSpace* world = ThisCall<TESWorldSpace*>(kGetParentWorld, anchor);
		if (!world || world->refID != s_world) return Defer(AnchorWorld, refID);
		NiVector3 at(1998.58f, -19001.85f, -334.95f);
		UInt32 generation = s_generation;
		if (!s_attemptLogged) {
			Log("OWB reward: move %08X to world %08X at %.2f/%.2f/%.2f, anchor cell %p child disabled %u",
				refID, s_world, at.x, at.y, at.z, anchor->parentCell, bike->GetDisabled());
			s_attemptLogged = true;
		}
		//native MoveTo accepts an unloaded destination via its world, and handles loaded or unloaded containers
		MoveToRef(bike, anchor, at.x - anchor->position.x, at.y - anchor->position.y, at.z - anchor->position.z);
		if (generation != s_generation) return false;
		bike = Resolve(refID);
		if (!bike) return Defer(MissingAfterMove, refID);
		world = ThisCall<TESWorldSpace*>(kGetParentWorld, bike);
		if (!world || world->refID != s_world) return Defer(WrongWorld, refID);
		if (!(std::fabs(bike->position.x - at.x) <= 1.0f
			&& std::fabs(bike->position.y - at.y) <= 1.0f
			&& std::fabs(bike->position.z - at.z) <= 1.0f)) return Defer(WrongPosition, refID);
		SetAngleZ(bike, 0, 0, 1.570796327f);
		if (generation != s_generation) return false;
		s_failure = None;
		Log("OWB reward: positioned %08X in %08X at %.2f/%.2f/%.2f", refID, s_world, at.x, at.y, at.z);
		return true;
	}
}
