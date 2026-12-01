#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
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
#include "drivables/NpcPassengers.h"
#include "drivables/RideApi.h"
#include "drivables/RideCrews.h"
#include "drivables/RideCrewsPolicy.h"
#include "drivables/RiderBrain.h"
#include "drivables/SeatOccupancy.h"
#include "drivables/SessionLimits.h"
#include "drivables/SpawnRetirement.h"
#include "drivables/Traffic.h"
#include "drivables/TrafficLeftovers.h"
#include <cmath>
#include <cstdint>

namespace Drivables::RideCrews {
	static_assert(kSeats == kPassengerCapacity, "a crew fills the passenger seats");

	struct Record {
		UInt32 vehicle = 0;
		UInt32 members[kSeats] = {};
		uintptr_t identity[kSeats] = {}; //0 until a restored id is first resolved
		UInt32 pool = 0, orders = 0;
		UInt32 wanted = 0;
		bool live = false;
	};

	static Record s_records[kMaxAiSessions];
	static UInt32 s_spawnFrame = 0;

	static Record* Find(UInt32 vehicle)
	{
		for (Record& r : s_records)
			if (vehicle && r.vehicle == vehicle) return &r;
		return nullptr;
	}

	static Record* Claim(UInt32 vehicle)
	{
		if (Record* r = Find(vehicle)) return r;
		for (Record& r : s_records)
			if (!r.vehicle) {
				r = Record();
				r.vehicle = vehicle;
				return &r;
			}
		Log("ride crews: %08X has no crew record, %u rides carry crews already", vehicle, (UInt32)kMaxAiSessions);
		return nullptr;
	}

	static TESObjectREFR* Vehicle(UInt32 id)
	{
		TESForm* form = id ? LookupForm(id) : nullptr;
		TESObjectREFR* ref = form && form->GetIsReference() ? (TESObjectREFR*)form : nullptr;
		return ref && !ref->IsDeleted() ? ref : nullptr;
	}

	static Actor* Member(Record& r, UInt32 seat)
	{
		TESForm* form = r.members[seat] ? LookupForm(r.members[seat]) : nullptr;
		if (!form || !form->IsActor() || ((Actor*)form)->IsDeleted()) return nullptr;
		if (r.identity[seat] && r.identity[seat] != (uintptr_t)form) return nullptr;
		r.identity[seat] = (uintptr_t)form;
		return (Actor*)form;
	}

	static bool Live(UInt32 vehicle)
	{
		VehicleSessionState* bank = SessionForVehicle(vehicle);
		return bank && IsAiBank(bank) && bank->driving && bank->aiDriving;
	}

	//a crew outlives its ride's stops: kept while the ride drives, waits to start or resume, its driver is parked
	//beside it or traffic still tracks it
	static bool Kept(UInt32 vehicle)
	{
		return RideStateForVehicle(vehicle) != kState_None || Traffic::Tracks(vehicle) || RiderBrain::ParkedVehicle(vehicle);
	}

	static void ReleaseMember(UInt32 id, uintptr_t identity = 0)
	{
		TESForm* form = id ? LookupForm(id) : nullptr;
		if (!form || !form->IsActor() || ((Actor*)form)->IsDeleted()) return;
		if (identity && identity != (uintptr_t)form) return;
		ReleasePersistence((TESObjectREFR*)form);
	}

	static void ReleaseMembers(const Record& copy)
	{
		for (UInt32 seat = 0; seat < kSeats; seat++)
			ReleaseMember(copy.members[seat], copy.identity[seat]);
	}

	static void Drop(Record& r, UInt32 seat, const char* why, bool leftover)
	{
		UInt32 id = r.members[seat];
		uintptr_t identity = r.identity[seat];
		r.members[seat] = 0;
		r.identity[seat] = 0;
		if (!id) return;
		if (leftover && Traffic::Tracks(r.vehicle)) TrafficLeftovers::Add(id, TrafficLeftovers::kLeftover, false, r.vehicle);
		else ReleaseMember(id, identity);
		Log("ride crews: %08X seat %u %08X %s", r.vehicle, seat + 1, id, why);
	}

	//the ride has set off: every living crew member in reach takes its seat again, the rest are left behind
	static void Board(Record& r)
	{
		const UInt32 ride = r.vehicle;
		for (UInt32 seat = 0; seat < kSeats; seat++) {
			if (!r.members[seat]) continue;
			TESObjectREFR* vehicle = Vehicle(r.vehicle);
			if (!vehicle) return;
			Actor* actor = Member(r, seat);
			RideCrewsPolicy::Member m;
			m.resolved = actor != nullptr;
			if (actor) {
				m.dead = actor->GetDead();
				UInt32 seatedIn = SeatOccupancy::OccupantVehicle(actor->refID);
				m.seated = seatedIn == r.vehicle;
				m.elsewhere = (seatedIn && seatedIn != r.vehicle) || IsAiSessionDriver(actor->refID);
				m.loaded = actor->parentCell && actor->GetRefNiNode() && !actor->GetDisabled();
				m.down = actor->baseProcess && actor->baseProcess->GetKnockedState() != 0;
				float dx = actor->position.x - vehicle->position.x, dy = actor->position.y - vehicle->position.y,
					  dz = actor->position.z - vehicle->position.z;
				m.distance = sqrtf(dx * dx + dy * dy + dz * dz);
			}
			const char* error = nullptr;
			switch (RideCrewsPolicy::Boarding(m)) {
				case RideCrewsPolicy::Board::Keep:
				case RideCrewsPolicy::Board::Wait:
					break;
				case RideCrewsPolicy::Board::Seat:
					if (!NpcPassengers::Seat(vehicle, actor, seat + 1, &error)) {
						Log("ride crews: %08X seat %u %08X not seated again (%s)", r.vehicle, seat + 1, actor->refID,
							error ? error : "refused");
						Drop(r, seat, "left behind", true);
					}
					break;
				case RideCrewsPolicy::Board::LeaveBehind:
					Log("ride crews: %08X seat %u %08X is %.0f from its ride", r.vehicle, seat + 1, r.members[seat], m.distance);
					Drop(r, seat, "left behind", true);
					break;
				case RideCrewsPolicy::Board::Drop:
					Drop(r, seat, m.resolved ? "is dead" : "is gone", m.resolved);
					break;
			}
			//seating moves the actor and can dispatch its package events, the record is read again
			if (r.vehicle != ride) return;
		}
	}

	static void SpawnOne(Record& r)
	{
		TESObjectREFR* vehicle = Vehicle(r.vehicle);
		TESForm* pool = r.pool ? LookupForm(r.pool) : nullptr;
		TESForm* orders = r.orders ? LookupForm(r.orders) : nullptr;
		UInt32 seat = 0;
		const char* error = nullptr;
		const UInt32 ride = r.vehicle;
		const UInt32 world = SpawnedActorWorld();
		s_spawnFrame = DrivablesFrame();
		r.wanted--;
		UInt32 actor = vehicle && pool ? NpcPassengers::Spawn(vehicle, pool, 0, orders, &seat, &error) : 0;
		//the spawn can dispatch package events that end the ride and free or reuse its record
		if (r.vehicle != ride) {
			if (actor && world == SpawnedActorWorld()) TrafficLeftovers::Add(actor, TrafficLeftovers::kLeftover, false, ride);
			return;
		}
		if (!actor || !seat || seat > kSeats) {
			if (actor && world == SpawnedActorWorld()) TrafficLeftovers::Add(actor, TrafficLeftovers::kLeftover, false, r.vehicle);
			Log("ride crews: %08X crew spawn refused (%s), %u more not spawned", r.vehicle, error ? error : "no vehicle or pool",
				r.wanted);
			r.wanted = 0;
			return;
		}
		r.members[seat - 1] = actor;
		r.identity[seat - 1] = (uintptr_t)LookupForm(actor);
		RetainForRetirement((TESObjectREFR*)LookupForm(actor));
	}

	bool Order(UInt32 vehicle, UInt32 pool, UInt32 count, UInt32 orders)
	{
		if (!vehicle || !pool || !count) return false;
		Record* r = Claim(vehicle);
		if (!r) return false;
		r->pool = pool;
		r->orders = orders;
		r->wanted = count < kSeats ? count : kSeats;
		Log("ride crews: %08X crew of %u ordered from %08X", vehicle, r->wanted, pool);
		return true;
	}

	void Join(UInt32 vehicle, UInt32 seat, UInt32 actor)
	{
		if (!seat || seat > kSeats || !actor) return;
		Record* r = Claim(vehicle);
		if (!r) return;
		r->members[seat - 1] = actor;
		r->identity[seat - 1] = (uintptr_t)LookupForm(actor);
		r->live = Live(vehicle);
	}

	void Restore(UInt32 vehicle, const UInt32 (&members)[kSeats])
	{
		bool any = false;
		for (UInt32 id : members) any = any || id;
		if (!any) return;
		Record* r = Claim(vehicle);
		if (!r) return;
		for (UInt32 seat = 0; seat < kSeats; seat++) {
			r->members[seat] = members[seat];
			r->identity[seat] = 0;
		}
		r->live = false;
		Log("ride crews: %08X crew %08X/%08X/%08X waits for its ride to resume", vehicle, members[0], members[1], members[2]);
	}

	UInt32 Members(UInt32 vehicle, UInt32 (&out)[kSeats])
	{
		Record* r = Find(vehicle);
		UInt32 count = 0;
		for (UInt32 seat = 0; seat < kSeats; seat++) {
			out[seat] = r ? r->members[seat] : 0;
			if (out[seat]) count++;
		}
		return count;
	}

	void Leave(UInt32 vehicle, UInt8 kind)
	{
		Record* r = Find(vehicle);
		if (!r) return;
		UInt32 members[kSeats];
		for (UInt32 seat = 0; seat < kSeats; seat++) members[seat] = r->members[seat];
		*r = Record();
		SeatOccupancy::ReleaseVehicle(vehicle, true, "its ride left traffic");
		for (UInt32 seat = 0; seat < kSeats; seat++) {
			if (!members[seat]) continue;
			TrafficLeftovers::Add(members[seat], (TrafficLeftovers::Kind)kind, false, vehicle);
			Log("ride crews: %08X seat %u %08X left with its ride", vehicle, seat + 1, members[seat]);
		}
	}

	void Forget(UInt32 refID)
	{
		if (!refID) return;
		for (Record& r : s_records) {
			if (!r.vehicle) continue;
			if (r.vehicle == refID) {
				Log("ride crews: %08X reused, its crew record dropped", refID);
				Record copy = r;
				r = Record();
				ReleaseMembers(copy);
				continue;
			}
			for (UInt32 seat = 0; seat < kSeats; seat++)
				if (r.members[seat] == refID) {
					r.members[seat] = 0;
					r.identity[seat] = 0;
				}
		}
	}

	void Update(float)
	{
		for (Record& r : s_records) {
			if (!r.vehicle) continue;
			UInt32 vehicle = r.vehicle;
			bool live = Live(vehicle);
			if (!live) {
				r.live = false;
				if (!Kept(vehicle)) {
					Log("ride crews: %08X ride over, its crew stays where it stands", vehicle);
					Record copy = r;
					r = Record();
					ReleaseMembers(copy);
				}
				continue;
			}
			if (!r.live) {
				r.live = true;
				Board(r);
				if (r.vehicle != vehicle) continue;
			}
			//a ride pulling up to let its crew out seats nobody new
			VehicleSessionState* bank = SessionForVehicle(vehicle);
			bool stopping = bank && bank->aiDismountStage;
			if (RideCrewsPolicy::SpawnDue(!stopping, r.wanted, s_spawnFrame == DrivablesFrame(), SeatOccupancy::HasRoom(vehicle)))
				SpawnOne(r);
		}
	}

	void Reset()
	{
		for (Record& r : s_records) r = Record();
		s_spawnFrame = 0;
	}
}
