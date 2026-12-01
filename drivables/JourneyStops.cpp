#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "JourneyStops.h"
#include "SceneApi.h"
#include "ReferenceMoveApi.h"
#include "SpawnRetirement.h"
#include "Log.h"
#include <cmath>

namespace Drivables::JourneyStops
{
	constexpr unsigned kXMarker = 0x3B;
	//setrefpersists updates cell membership and save flags, thiscall, ret 4
	constexpr unsigned kSetRefPersists = 0x565480;

	TESObjectREFR* Marker(unsigned id)
	{
		TESForm* form = id ? LookupForm(id) : nullptr;
		if (!form || !form->GetIsReference()) return nullptr;
		auto ref = static_cast<TESObjectREFR*>(form);
		return ref->IsDeleted() || ref->GetDisabled() ? nullptr : ref;
	}
	static TESObjectREFR* Anchor(unsigned id)
	{
		TESObjectREFR* ref = Marker(id);
		return ref && ref->GetParentWorld() ? ref : nullptr;
	}
	static bool At(TESObjectREFR* marker, const float* at, TESObjectREFR* anchor)
	{
		return std::fabs(marker->position.x-at[0]) < 1 && std::fabs(marker->position.y-at[1]) < 1
			&& std::fabs(marker->position.z-at[2]) < 1 && marker->GetParentWorld() == anchor->GetParentWorld();
	}
	bool Place(JourneyLedger::Entry& entry, const JourneyContent::Trip& trip)
	{
		if (!trip.valid) return false;
		for (unsigned i = 0; i < 2; ++i) {
			const auto& stop = trip.stops[i];
			//the pilot manifest places its own stop markers
			unsigned anchorID = stop.anchor ? stop.anchor : stop.activity;
			TESObjectREFR* anchor = Anchor(anchorID);
			if (!anchor) return false;
			if (!stop.anchor) { entry.markers[i] = stop.activity; continue; }
			TESObjectREFR* marker = Marker(entry.markers[i]);
			if (marker && marker->baseForm && marker->baseForm->refID != kXMarker) marker = nullptr;
			if (!marker) {
				unsigned world = SpawnedActorWorld();
				auto created = CdeclCall<TESObjectREFR*>(kAddr_PlaceAtMe, anchor, LookupForm(kXMarker), 1u, 0u, 0u, 1.0f);
				if (world != SpawnedActorWorld() || !created) return false;
				ThisCall(kSetRefPersists, created, true);
				if (world != SpawnedActorWorld()) return false;
				entry.markers[i] = created->refID;
				marker = Marker(created->refID);
				anchor = Anchor(anchorID);
				if (!marker || !anchor) return false;
				Log("journey: activity marker %08X created for stop %u at %s", created->refID, i, anchor->GetParentWorld() ? "world" : "none");
			}
			if (At(marker, stop.activityAt, anchor)) continue;
			MoveToRef(marker, anchor, stop.activityAt[0]-anchor->position.x, stop.activityAt[1]-anchor->position.y, stop.activityAt[2]-anchor->position.z);
			if (!Marker(entry.markers[i]) || !Anchor(anchorID)) return false;
		}
		return true;
	}
	void Retire(JourneyLedger::Entry& entry)
	{
		for (unsigned& id : entry.markers) {
			TESObjectREFR* marker = Marker(id);
			id = 0;
			//a shared manifest marker is not ours to delete
			if (!marker || !marker->baseForm || marker->baseForm->refID != kXMarker || !(marker->refID >> 24 == 0xFF)) continue;
			ThisCall(kSetRefPersists, marker, false);
			if (TESObjectREFR* again = Marker(marker->refID)) SafeDeleteSpawnedRef(again);
		}
	}
}
