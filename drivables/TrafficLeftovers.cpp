#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameData.h"
#include "nvse/PluginAPI.h"
#include "drivables/Log.h"
#include "drivables/HeapWatch.h"
#include "drivables/NativeOwnership.h"
#include "drivables/OneBody.h"
#include "drivables/ReferenceLifetimeApi.h"
#include "drivables/RideApi.h"
#include "drivables/RideRequests.h"
#include "drivables/RideClaims.h"
#include "drivables/SceneApi.h"
#include "drivables/SpawnRetirement.h"
#include "drivables/SpawnSafety.h"
#include "drivables/Traffic.h"
#include "drivables/TrafficGates.h"
#include "drivables/TrafficLeftovers.h"
#include "drivables/JourneyPackages.h"
#include "drivables/TrafficOwnership.h"
#include "drivables/VehicleAccess.h"
#include <cmath>
#include <vector>

namespace Drivables::TrafficLeftovers
{
	constexpr UInt32 kMaxEntries = 64;
	constexpr float kCheckInterval = 1.0f;
	//seconds a delete may stay in flight before the entry stops holding a ledger slot
	constexpr double kRemovalTimeout = 120.0;
	//seconds a pair just let go is left for its rider to get back on and ride off before it may clear
	constexpr double kRideOffGrace = 30.0;
	//units from the player an abandoned ride or rider is kept within, where the despawn distance is longer
	constexpr float kAbandonedDistance = 5000.0f;
	//units from the player a ref blocking traffic is kept within, room to loot a body and walk round a car
	constexpr float kBesideDistance = 1000.0f;
	constexpr UInt32 kRecordVersion = 2;
	constexpr UInt32 kEntryBytesV1 = 4 + 1 + 1 + 8;
	constexpr UInt32 kEntryBytes = kEntryBytesV1 + 4;

	static std::vector<Entry> s_entries;
	static float s_awayDays = 3.0f;
	static float s_check = 0;
	static double s_clock = 0;

	void Configure(float awayDays)
	{
		s_awayDays = std::isfinite(awayDays) && awayDays > 0 ? awayDays : 0;
	}

	//GameDaysPassed keeps partial days and saves with the game, so stamps survive a load
	double Now()
	{
		GameTimeGlobals* time = GameTimeGlobals::Get();
		if (!time->daysPassed) return 0;
		double days = time->daysPassed->data;
		return std::isfinite(days) ? days : 0;
	}

	static TESObjectREFR* Resolve(UInt32 refID)
	{
		TESForm* form = refID ? LookupForm(refID) : nullptr;
		if (!form || (form->typeID != kFormType_TESObjectREFR
			&& form->typeID != kFormType_Character
			&& form->typeID != kFormType_Creature)) return nullptr;
		TESObjectREFR* ref = (TESObjectREFR*)form;
		return ref->IsDeleted() ? nullptr : ref;
	}

	static TESWorldSpace* SpaceOf(TESObjectREFR* ref)
	{
		return ref->parentCell ? ref->parentCell->worldSpace : nullptr;
	}

	static bool Near(TESObjectREFR* ref, PlayerCharacter* pc, float nearDistance)
	{
		if (!ref->parentCell || !pc->parentCell) return false;
		if (ref->parentCell->IsInterior() || pc->parentCell->IsInterior()) {
			if (ref->parentCell != pc->parentCell) return false;
		}
		else if (SpaceOf(ref) != SpaceOf(pc)) return false;
		float dx = ref->position.x - pc->position.x, dy = ref->position.y - pc->position.y;
		return dx * dx + dy * dy <= nearDistance * nearDistance;
	}

	static bool InSession(UInt32 refID)
	{
		return RideStateForVehicle(refID) != kState_None || RideVehicleForDriver(refID)
			|| GetPlayerVehicle() == refID || RideRequests::Contains(refID) || RideClaims::PlayerClaims(refID);
	}

	static bool Remove(TESObjectREFR* ref, bool vehicle, UInt32 partner)
	{
		UInt32 id = ref->refID;
		HeapWatch::Expect(id);
		if (vehicle) OneBody::ForgetHull(id);
		else {
			TrafficOwnership::Release(partner, ref, true);
			JourneyPackages::End(id, JourneyPackages::Pool::Walk);
		}
		bool queued = SafeDeleteSpawnedRef(ref);
		if (vehicle) ForgetVehicleRef(id);
		return queued;
	}

	//a delete that never completed leaves its ref neither persistent nor owned, a ride the player has is left alone
	static void Abandon(const Entry& e, TESObjectREFR* ref)
	{
		bool kept = e.vehicle && VehicleAccess::IsRetained(e.refID);
		if (!kept) {
			ReleasePersistence(ref);
			if (e.vehicle && ref->GetOwner()) NativeOwnership::Set(ref, nullptr);
		}
		Log("traffic leftovers: %08X still not deleted after %.0fs, no longer tracked, %s", e.refID,
			kRemovalTimeout, kept ? "the player has it" : "persistence and owner released");
	}

	void Add(UInt32 refID, Kind kind, bool vehicle, UInt32 partner)
	{
		if (!refID) return;
		for (Entry& e : s_entries)
			if (e.refID == refID) {
				RetainForRetirement(Resolve(refID));
				//a wreck keeps its days, a retiree its rider gives up on is abandoned
				if (kind == kLeftover || e.kind == kRetiree) e.kind = kind;
				if (partner) e.partner = partner;
				return;
			}
		//a full list hurries its stalest entry out rather than forgetting it, a forgotten ref would stay in the save
		if (s_entries.size() >= kMaxEntries) {
			auto stalest = s_entries.end();
			for (auto it = s_entries.begin(); it != s_entries.end(); ++it)
				if (!it->removing && !it->urgent && !it->blocking && (stalest == s_entries.end() || it->lastNear < stalest->lastNear))
					stalest = it;
			if (stalest != s_entries.end()) {
				stalest->urgent = true;
				Log("traffic leftovers: full, %08X cleared once unseen", stalest->refID);
			}
			if (s_entries.size() >= kMaxEntries * 2) {
				if (TESObjectREFR* ref = Resolve(refID)) ReleasePersistence(ref);
				Log("traffic leftovers: full, %08X not tracked", refID);
				return;
			}
		}
		s_entries.push_back({ refID, (UInt8)kind, (UInt8)(vehicle ? 1 : 0), Now(), partner });
		RetainForRetirement(Resolve(refID));
		Log("traffic leftovers: %08X %s %s partner %08X", refID, vehicle ? "vehicle" : "actor",
			kind == kLeftover ? "left behind" : kind == kAbandoned ? "abandoned"
																   : "retiring",
			partner);
	}

	//a rider entry saved without a partner finds its ride by the owner its base left on it
	static UInt32 PartnerOf(Entry& rider, TESObjectREFR* ref)
	{
		if (rider.vehicle || rider.partner || !ref || !ref->baseForm) return rider.partner;
		for (Entry& e : s_entries) {
			if (!e.vehicle || e.partner) continue;
			TESObjectREFR* ride = Resolve(e.refID);
			if (!ride || ride->GetOwner() != ref->baseForm) continue;
			rider.partner = e.refID;
			e.partner = rider.refID;
			Log("traffic leftovers: rider %08X paired with %08X by owner", rider.refID, e.refID);
			break;
		}
		return rider.partner;
	}

	//the other half of a retiring pair while it still stands and nobody has it, a wreck or a body keeps its own days
	static Entry* Mate(Entry& e, TESObjectREFR* ref)
	{
		if (e.kind == kLeftover) return nullptr;
		UInt32 partner = e.vehicle ? e.partner : PartnerOf(e, ref);
		for (Entry& other : s_entries)
			if (partner && other.refID == partner)
				return other.kind == kLeftover || other.removing || InSession(other.refID) ? nullptr : &other;
		return nullptr;
	}

	static bool InReach(const Entry& e, TESObjectREFR* ref, PlayerCharacter* pc, float nearDistance, bool blocking)
	{
		if (blocking) return Near(ref, pc, (std::min)(nearDistance, kBesideDistance));
		//a retired or abandoned ride at the loaded grid's edge is out of the player's range however near it stands
		return (e.kind == kLeftover || !Traffic::NearGridEdge(ref->position))
			&& Near(ref, pc, e.kind == kAbandoned ? (std::min)(nearDistance, kAbandonedDistance) : nearDistance);
	}

	void NoteBlocking(UInt32 refID)
	{
		for (Entry& e : s_entries)
			if (refID && e.refID == refID && e.kind != kLeftover && !e.urgent && !e.blocking) {
				e.blocking = true;
				Log("traffic leftovers: %08X is blocking traffic, cleared once unseen", refID);
			}
	}

	void LetGo(UInt32 refID)
	{
		for (Entry& e : s_entries)
			if (refID && e.refID == refID) e.letGo = s_clock;
	}

	bool Clearing(UInt32 refID)
	{
		for (const Entry& e : s_entries)
			if (refID && e.refID == refID) return e.urgent || e.blocking || e.removing;
		return false;
	}

	UInt32 List(bool vehicles, UInt32* ids, UInt32* partners, UInt32 capacity)
	{
		UInt32 count = 0;
		for (const Entry& e : s_entries) {
			if (count == capacity) break;
			if (e.removing || (e.vehicle != 0) != vehicles) continue;
			ids[count] = e.refID;
			partners[count++] = e.partner;
		}
		return count;
	}

	bool Tracks(UInt32 refID)
	{
		for (const Entry& e : s_entries)
			if (refID && e.refID == refID) return true;
		return false;
	}

	UInt32 RideOf(UInt32 riderID)
	{
		for (Entry& e : s_entries)
			if (e.refID == riderID && !e.vehicle) return PartnerOf(e, Resolve(riderID));
		return 0;
	}

	void Update(PlayerCharacter* pc, float dt, float nearDistance)
	{
		if (s_entries.empty()) return;
		if (std::isfinite(dt) && dt > 0) s_clock += dt;
		s_check -= dt;
		if (s_check > 0) return;
		s_check = kCheckInterval;
		if (TrafficGates::DespawnHeld()) return;
		double now = Now();
		for (UInt32 i = 0; i < s_entries.size();) {
			Entry& e = s_entries[i];
			TESObjectREFR* ref = Resolve(e.refID);
			if (!ref) {
				s_entries.erase(s_entries.begin() + i);
				continue;
			}
			//the entry outlives the delete request so a save inside the actor fuse retries it
			if (e.removing) {
				if (s_clock - e.removingSince < kRemovalTimeout) { i++; continue; }
				Abandon(e, ref);
				s_entries.erase(s_entries.begin() + i);
				continue;
			}
			RetainForRetirement(ref);
			if (e.vehicle && VehicleAccess::IsRetained(e.refID)) {
				Log("traffic leftovers: %08X taken by the player, kept", e.refID);
				s_entries.erase(s_entries.begin() + i);
				continue;
			}
			if (InSession(e.refID) || s_clock - e.letGo < kRideOffGrace) {
				i++;
				continue;
			}
			//a rider and its ride go together, neither until both are away and unseen, what hurries one hurries both
			Entry* mate = Mate(e, ref);
			TESObjectREFR* other = mate ? Resolve(mate->refID) : nullptr;
			bool urgent = e.urgent || (other && mate->urgent);
			bool blocking = e.blocking || (other && mate->blocking);
			if (!urgent && InReach(e, ref, pc, nearDistance, blocking)) {
				e.lastNear = now;
				i++;
				continue;
			}
			bool due = urgent || blocking || e.kind != kLeftover || now - e.lastNear >= s_awayDays;
			if (!due || SpawnSafety::InView(ref)) { i++; continue; }
			if (other && (s_clock - mate->letGo < kRideOffGrace || (!urgent && InReach(*mate, other, pc, nearDistance, blocking)) || SpawnSafety::InView(other))) {
				i++;
				continue;
			}
			const char* hurry = urgent ? "urgent, " : blocking ? "blocking, "
															   : "";
			Log("traffic leftovers: removed %08X (%s%s, away %.2f days)", e.refID, hurry,
				e.kind == kLeftover ? "left behind" : e.kind == kAbandoned ? "abandoned"
																		   : "retired",
				now - e.lastNear);
			bool vehicle = e.vehicle != 0;
			UInt32 refID = e.refID, partner = vehicle ? e.partner : PartnerOf(e, ref);
			e.removing = true;
			e.removingSince = s_clock;
			bool queued = Remove(ref, vehicle, partner);
			if (i < s_entries.size() && s_entries[i].refID == refID) {
				if (queued) i++;
				else s_entries.erase(s_entries.begin() + i);
			}
		}
	}

	void Clear()
	{
		s_entries.clear();
		s_check = 0;
	}

	void Forget(UInt32 refID)
	{
		if (!refID) return;
		for (UInt32 i = 0; i < s_entries.size();) {
			if (s_entries[i].partner == refID) s_entries[i].partner = 0;
			if (s_entries[i].refID == refID) s_entries.erase(s_entries.begin() + i);
			else i++;
		}
	}

	void Save(NVSESerializationInterface* ser, const Entry* live, UInt32 liveCount)
	{
		UInt32 count = (UInt32)s_entries.size() + liveCount;
		if (!count || !ser->OpenRecord(kRecordType, kRecordVersion)) return;
		ser->WriteRecordData(&count, 4);
		auto write = [&](const Entry& e) {
			ser->WriteRecordData(&e.refID, 4);
			ser->WriteRecordData(&e.kind, 1);
			ser->WriteRecordData(&e.vehicle, 1);
			ser->WriteRecordData(&e.lastNear, 8);
			ser->WriteRecordData(&e.partner, 4);
		};
		for (const Entry& e : s_entries) write(e);
		for (UInt32 i = 0; i < liveCount; i++) write(live[i]);
	}

	void Load(NVSESerializationInterface* ser, unsigned version, unsigned length)
	{
		s_entries.clear();
		UInt32 count = 0;
		UInt32 entryBytes = version == 1 ? kEntryBytesV1 : version == kRecordVersion ? kEntryBytes : 0;
		if (!entryBytes || length < 4 || ser->ReadRecordData(&count, 4) != 4
			|| length != 4 + count * entryBytes) {
			Log("traffic leftovers: rejected save record version %u length %u", version, length);
			return;
		}
		for (UInt32 i = 0; i < count; i++) {
			Entry e = {};
			if (ser->ReadRecordData(&e.refID, 4) != 4 || ser->ReadRecordData(&e.kind, 1) != 1
				|| ser->ReadRecordData(&e.vehicle, 1) != 1 || ser->ReadRecordData(&e.lastNear, 8) != 8)
				break;
			if (version >= 2 && ser->ReadRecordData(&e.partner, 4) != 4) break;
			UInt32 resolved = 0, partner = 0;
			if (!e.refID || !ser->ResolveRefID(e.refID, &resolved) || !resolved) continue;
			if (e.kind > kAbandoned || !std::isfinite(e.lastNear)) continue;
			e.refID = resolved;
			e.partner = e.partner && ser->ResolveRefID(e.partner, &partner) ? partner : 0;
			//traffic does not outlive a load, every restored ref goes as soon as it is unseen and none is dropped untracked
			e.urgent = true;
			s_entries.push_back(e);
			if (!e.vehicle && e.partner) TrafficOwnership::Track(e.partner, e.refID);
		}
		Log("traffic leftovers: %u restored", (UInt32)s_entries.size());
	}
}
