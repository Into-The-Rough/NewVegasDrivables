#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "drivables/PatrolHalts.h"
#include "drivables/JourneyPackages.h"
#include "drivables/Log.h"
#include "drivables/PatrolRoads.h"
#include "drivables/RideCrews.h"
#include "drivables/SeatOccupancy.h"
#include "drivables/RideApi.h"
#include "drivables/RiderBrain.h"
#include "drivables/SceneApi.h"
#include "drivables/SpawnSafety.h"
#include "drivables/Traffic.h"
#include "drivables/Trailer.h"
#include "drivables/VehicleProfiles.h"
#include <cstdlib>

namespace Drivables::PatrolHalts {
	constexpr uint32_t kMaxPatrols = 8;
	constexpr uint32_t kMaxBound = 16;
	constexpr float kTick = 1.0f;
	//the crew sandboxes this near its ride while it stands watch
	constexpr unsigned kWatchRadius = 400;

	struct Patrol {
		Group group;
		RideDestinations::Destination ends[2];
		bool watching[kMaxMembers] = {};
		uint32_t crew[kMaxMembers][RideCrews::kSeats] = {}; //the crew standing watch with each rider
		bool used = false;
	};

	static Patrol s_patrols[kMaxPatrols];
	static float s_tick = 0;

	static TESObjectREFR* Ref(uint32_t id)
	{
		TESForm* form = id ? LookupForm(id) : nullptr;
		return form && form->GetIsReference() ? static_cast<TESObjectREFR*>(form) : nullptr;
	}

	static Actor* Rider(uint32_t id)
	{
		TESForm* form = id ? LookupForm(id) : nullptr;
		return form && form->IsActor() ? static_cast<Actor*>(form) : nullptr;
	}

	static uint32_t ClassOf(TESObjectREFR* vehicle)
	{
		const Config* config = vehicle ? ProfileForVehicle(vehicle) : nullptr;
		return config && config->routeClass ? config->routeClass : RouteAccess::kUnclassified;
	}

	static RouteAccess::Policy Access(uint32_t road)
	{
		PatrolRoads::Placement placement;
		placement.road = road;
		placement.generation = PatrolRoads::Generation();
		return PatrolRoads::Access(placement);
	}

	static const PatrolRoads::Bound* BindingOf(const PatrolRoads::Bound* bound, uint32_t count, uint32_t vehicle)
	{
		for (uint32_t i = 0; i < count; ++i)
			if (vehicle && bound[i].vehID == vehicle) return &bound[i];
		return nullptr;
	}

	static bool InGroup(const Group& g, uint32_t vehicle)
	{
		for (uint32_t i = 0; i < g.count; ++i)
			if (g.members[i].vehicle == vehicle) return true;
		return false;
	}

	static void EndWatch(Patrol& p, uint32_t i)
	{
		for (uint32_t& member : p.crew[i]) {
			if (member) JourneyPackages::End(member, JourneyPackages::Pool::Walk);
			member = 0;
		}
		if (!p.watching[i]) return;
		p.watching[i] = false;
		JourneyPackages::End(p.group.members[i].rider, JourneyPackages::Pool::Walk);
	}

	//the crew sandboxes beside its ride with the rider, each by its own actor
	static void WatchCrew(Patrol& p, uint32_t i)
	{
		const Member& m = p.group.members[i];
		UInt32 crew[RideCrews::kSeats];
		RideCrews::Members(m.vehicle, crew);
		for (uint32_t seat = 0; seat < RideCrews::kSeats; ++seat) {
			uint32_t id = crew[seat];
			if (p.crew[i][seat] && p.crew[i][seat] != id) {
				JourneyPackages::End(p.crew[i][seat], JourneyPackages::Pool::Walk);
				p.crew[i][seat] = 0;
			}
			Actor* member = Rider(id);
			if (!member || !member->baseForm || member->GetDead() || SeatOccupancy::IsSeatedOccupant(id)
				|| RideVehicleForDriver(id) || RiderBrain::Fighting(member)) continue;
			auto result = JourneyPackages::Set(id, member->baseForm->refID, JourneyPackages::Kind::Activity, m.vehicle, kWatchRadius,
				JourneyPackages::Pool::Walk);
			if (result == JourneyPackages::Result::Installed || result == JourneyPackages::Result::Busy) p.crew[i][seat] = id;
		}
	}

	static void Forget(Patrol& p)
	{
		for (uint32_t i = 0; i < p.group.count; ++i) EndWatch(p, i);
		p = Patrol();
	}

	//a ride of a kind that waits for the road to clear, not of this group, driven along the road toward the halt
	static bool Opposing(const Group& g, const RouteAccess::Policy& access, const PatrolRoads::Bound* bound, uint32_t count)
	{
		uint32_t mine = 0;
		for (uint32_t i = 0; i < g.count; ++i)
			if (g.members[i].present && g.members[i].stage == Stage::Halted) mine |= ClassOf(Ref(g.members[i].vehicle));
		if (!(mine & access.opposingClear)) return false;
		for (uint32_t i = 0; i < count; ++i) {
			const PatrolRoads::Bound& b = bound[i];
			if (b.road != g.road || b.direction != g.way || InGroup(g, b.vehID) || RideStateForVehicle(b.vehID) == kState_None) continue;
			if (ClassOf(Ref(b.vehID)) & access.opposingClear) return true;
		}
		return false;
	}

	static void Watch(Patrol& p)
	{
		for (uint32_t i = 0; i < p.group.count; ++i) {
			const Member& m = p.group.members[i];
			if (!m.present || m.stage != Stage::Halted) {
				EndWatch(p, i);
				continue;
			}
			WatchCrew(p, i);
			Actor* rider = Rider(m.rider);
			if (!rider || !rider->baseForm || rider->GetDead() || RideVehicleForDriver(m.rider) || RiderBrain::Fighting(rider)) continue;
			//the engine puts the rider's own package back whenever it reevaluates, the lease is set again each tick
			auto result = JourneyPackages::Set(m.rider, rider->baseForm->refID, JourneyPackages::Kind::Activity, m.vehicle, kWatchRadius,
				JourneyPackages::Pool::Walk);
			if (result == JourneyPackages::Result::Installed || result == JourneyPackages::Result::Busy) p.watching[i] = true;
		}
	}

	static void Advance(Patrol& p, const PatrolRoads::Bound* bound, uint32_t count, float dt)
	{
		Group& g = p.group;
		const RouteAccess::Policy access = Access(g.road);
		bool anyone = false;
		for (uint32_t i = 0; i < g.count; ++i) {
			Member& m = g.members[i];
			const PatrolRoads::Bound* b = BindingOf(bound, count, m.vehicle);
			TESObjectREFR* vehicle = Ref(m.vehicle);
			m.present = b && vehicle && b->road == g.road && Traffic::Tracks(m.vehicle) && Traffic::RiderOfRide(m.vehicle) == m.rider;
			if (!m.present) continue;
			anyone = true;
			m.along = b->along;
			m.direction = b->direction;
			//a rig never turns round, its group ends the trip at the halt
			m.mayReturn = access.AllowsWay(ClassOf(vehicle), uint8_t(1 - b->direction)) && !Trailer::TrailerOf(m.vehicle);
		}
		if (!anyone) {
			Log("patrol halts: %08X no longer halts, every rider of its group is gone", g.members[0].vehicle);
			Forget(p);
			return;
		}
		Seen seen;
		const int32_t head = Head(g);
		if (head >= 0 && g.phase == Phase::Riding) {
			const Member& h = g.members[head];
			TESObjectREFR* vehicle = Ref(h.vehicle);
			const RideDestinations::Destination& end = p.ends[h.direction];
			seen.headArrived = vehicle && end.refID && RideDestinations::Arrived(end, vehicle->position.x, vehicle->position.y);
		}
		if (g.phase == Phase::Halted && g.clock + dt >= g.length) seen.opposing = Opposing(g, access, bound, count);
		const bool wasHalted = g.phase == Phase::Halted;
		const Events ev = Step(g, seen, dt, (double)rand() / RAND_MAX);
		if (ev.dropped) {
			Log("patrol halts: %08X no longer halts, a rider of its group may not ride %s back", g.members[0].vehicle,
				PatrolRoads::RoadName(g.road));
			Forget(p);
			return;
		}
		if (ev.halted)
			Log("patrol halts: %08X halts with %u riders at the end of %s, standing watch %.0fs", g.members[head].vehicle, g.ordered,
				PatrolRoads::RoadName(g.road), g.length);
		for (uint32_t i = 0; i < g.count; ++i) {
			if (!(ev.departed & (1u << i))) continue;
			const Member& m = g.members[i];
			EndWatch(p, i);
			if (m.direction == m.from) PatrolRoads::TurnRound(m.vehicle);
			if (wasHalted)
				Log("patrol halts: %08X sets off back along %s toward %08X after %.0fs%s, %u riders follow in column order", m.vehicle,
					PatrolRoads::RoadName(g.road), p.ends[1 - m.from].refID, g.clock, g.waited > 0 ? " and a wait for the road" : "",
					g.ordered ? g.ordered - 1 : 0);
			else if (ev.late & (1u << i))
				Log("patrol halts: %08X sets off without the rider before it going by", m.vehicle);
		}
		Watch(p);
	}

	void Join(uint32_t leaderVehicle, uint32_t vehicle, float seconds)
	{
		if (!Halts(seconds) || !leaderVehicle || !vehicle) return;
		Patrol* patrol = nullptr;
		for (Patrol& p : s_patrols)
			if (p.used && p.group.count && p.group.members[0].vehicle == leaderVehicle) patrol = &p;
		if (vehicle == leaderVehicle) {
			PatrolRoads::Bound bound[kMaxBound];
			const PatrolRoads::Bound* b = BindingOf(bound, PatrolRoads::Bindings(bound, kMaxBound), vehicle);
			if (!b) return;
			if (patrol) Forget(*patrol);
			for (Patrol& p : s_patrols)
				if (!patrol && !p.used) patrol = &p;
			if (!patrol) {
				Log("patrol halts: %08X rides without halts, %u patrols halt already", vehicle, kMaxPatrols);
				return;
			}
			patrol->used = true;
			patrol->group.road = b->road;
			patrol->group.way = b->direction;
			patrol->group.seconds = seconds;
			for (UInt8 d = 0; d < 2; ++d) patrol->ends[d] = SpawnSafety::DestinationAt(PatrolRoads::End(b->road, d));
		}
		if (!patrol || patrol->group.count >= kMaxMembers || InGroup(patrol->group, vehicle)) return;
		Member& m = patrol->group.members[patrol->group.count++];
		m.vehicle = vehicle;
		m.rider = Traffic::RiderOfRide(vehicle);
		m.present = true;
	}

	void Update(float dt)
	{
		bool any = false;
		for (const Patrol& p : s_patrols) any = any || p.used;
		if (!any) return;
		if (std::isfinite(dt) && dt > 0) s_tick += dt;
		if (s_tick < kTick) return;
		const float step = s_tick;
		s_tick = 0;
		PatrolRoads::Bound bound[kMaxBound];
		const uint32_t count = PatrolRoads::Bindings(bound, kMaxBound);
		for (Patrol& p : s_patrols)
			if (p.used) Advance(p, bound, count, step);
	}

	RideDestinations::Destination Destination(uint32_t vehicle, const RideDestinations::Destination& own)
	{
		for (const Patrol& p : s_patrols) {
			if (!p.used) continue;
			for (uint32_t i = 0; i < p.group.count; ++i) {
				const Member& m = p.group.members[i];
				if (!vehicle || m.vehicle != vehicle || !m.present || Traffic::RiderOfRide(vehicle) != m.rider) continue;
				//a halted ride has reached its halt wherever it stands
				TESObjectREFR* ride = Ref(vehicle);
				if (m.stage == Stage::Halted && ride) return {own.refID, ride->position.x, ride->position.y, ride->position.z, float(kWatchRadius)};
				if (m.stage == Stage::Leaving && p.ends[1 - m.from].refID) return p.ends[1 - m.from];
				return own;
			}
		}
		return own;
	}

	bool Halted(uint32_t vehicle)
	{
		for (const Patrol& p : s_patrols)
			for (uint32_t i = 0; p.used && i < p.group.count; ++i)
				if (vehicle && p.group.members[i].vehicle == vehicle) return p.group.members[i].present && p.group.members[i].stage != Stage::Riding;
		return false;
	}

	uint32_t Seats()
	{
		uint32_t seats = 0;
		for (const Patrol& p : s_patrols)
			for (uint32_t i = 0; p.used && i < p.group.count; ++i) {
				const Member& m = p.group.members[i];
				if (m.present && m.stage != Stage::Riding && RideStateForVehicle(m.vehicle) == kState_None) ++seats;
			}
		return seats;
	}

	void Reset()
	{
		for (Patrol& p : s_patrols) p = Patrol();
		s_tick = 0;
	}
}
