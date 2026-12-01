"""Patrol halts: the pure rules (when a road group halts, how long it stands watch, when it leaves, the order its riders set
off in, the patience that keeps it from waiting for ever), the lane model turning a ride round when asked, the module's
glue run against stub engine state (the no-halt path unchanged, the brain's destinations, the watch leases, the turn
requests, the reserved seats, a recycled or vanished ride), and the wiring into the encounter, traffic and lane code."""
import os
import re
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def squash(text):
	return re.sub(r'\s+', '', text)


def block(source, signature):
	start = source.index(signature)
	brace = source.index('{', start)
	end, depth = brace + 1, 1
	while depth:
		depth += (source[end] == '{') - (source[end] == '}')
		end += 1
	return source[start:end]


def compile_run(tmp, name, sources, warnings=True):
	for mode, flags in [('release', ['-O2']), ('sanitizers', ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer'])]:
		binary = Path(tmp) / f'{name}-{mode}'
		strict = ['-Wall', '-Wextra', '-Wno-unused-parameter', '-Wno-unused-function'] if warnings else []
		subprocess.run([os.environ.get('CXX', 'g++'), '-std=c++17', *strict, '-I', str(ROOT), *flags, *map(str, sources), '-o', str(binary)],
			check=True)
		subprocess.run([str(binary)], check=True)


FIXTURE = r'''
#include <cassert>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>
typedef unsigned int UInt32;
typedef unsigned char UInt8;
struct NiVector3 {
	float x = 0, y = 0, z = 0;
};
class TESForm {
public:
	UInt32 refID = 0;
	bool actor = false;
	bool GetIsReference() { return true; }
	bool IsActor() { return actor; }
};
class TESObjectREFR : public TESForm {
public:
	NiVector3 position;
	TESForm* baseForm = nullptr;
};
class Actor : public TESObjectREFR {
public:
	bool dead = false;
	bool GetDead() { return dead; }
};
std::map<UInt32, TESForm*> g_forms;
TESForm* LookupForm(UInt32 id)
{
	auto it = g_forms.find(id);
	return it == g_forms.end() ? nullptr : it->second;
}
std::vector<std::string> g_log;
void Log(const char* fmt, ...)
{
	char text[512];
	va_list args;
	va_start(args, fmt);
	vsnprintf(text, sizeof text, fmt, args);
	va_end(args);
	g_log.push_back(text);
}
#include "src/RouteAccess.h"
#include "drivables/PatrolHalts.h"
#include "drivables/JourneyPackages.h"
namespace Drivables {
	enum { kState_None = 0, kState_Wander = 3 };
	std::map<UInt32, UInt32> g_state, g_seat;
	UInt32 RideStateForVehicle(UInt32 id) { return g_state.count(id) ? g_state[id] : 0; }
	UInt32 RideVehicleForDriver(UInt32 id) { return g_seat.count(id) ? g_seat[id] : 0; }
	struct Config {
		UInt32 routeClass = 0;
	};
	Config g_car;
	Config* ProfileForVehicle(TESObjectREFR*) { return &g_car; }
	namespace RiderBrain {
		std::set<UInt32> fighting;
		bool Fighting(Actor* a) { return a && fighting.count(a->refID); }
	}
	namespace Trailer {
		std::set<UInt32> towing;
		UInt32 TrailerOf(UInt32 id) { return towing.count(id) ? id + 1 : 0; }
	}
	namespace Traffic {
		std::set<UInt32> tracked;
		std::map<UInt32, UInt32> riders;
		bool Tracks(UInt32 id) { return tracked.count(id) != 0; }
		UInt32 RideOfRider(UInt32) { return 0; }
		UInt32 RiderOfRide(UInt32 id) { return riders.count(id) ? riders[id] : 0; }
	}
	namespace SpawnSafety {
		RideDestinations::Destination DestinationAt(unsigned id)
		{
			if (id == 0xE1) return {0xE1, 10000, 0, 0, 1500};
			if (id == 0xE0) return {0xE0, 0, 0, 0, 1500};
			return {};
		}
	}
	namespace PatrolRoads {
		struct Placement {
			NiVector3 at;
			float heading = 0;
			UInt32 road = 0, generation = 0;
			UInt8 direction = 0;
			float progress = 0;
			UInt32 destinationID = 0;
		};
		struct Bound {
			UInt32 vehID = 0, serial = 0, road = 0;
			UInt8 direction = 0;
			float along = 0, cruise = -1;
			bool held = false, turnRound = false;
		};
		std::vector<Bound> bound;
		RouteAccess::Policy policy;
		std::vector<UInt32> turns;
		UInt32 Bindings(Bound* out, UInt32 max)
		{
			UInt32 n = 0;
			for (const Bound& b : bound)
				if (n < max) out[n++] = b;
			return n;
		}
		RouteAccess::Policy Access(const Placement&) { return policy; }
		UInt32 Generation() { return 1; }
		const char* RoadName(UInt32) { return "the test road"; }
		UInt32 End(UInt32, UInt8 direction) { return direction ? 0xE0 : 0xE1; }
		void TurnRound(UInt32 id) { turns.push_back(id); }
	}
	namespace RideCrews {
		constexpr UInt32 kSeats = 3;
		std::map<UInt32, std::vector<UInt32>> crews;
		UInt32 Members(UInt32 vehicle, UInt32 (&out)[kSeats])
		{
			UInt32 count = 0;
			for (UInt32 seat = 0; seat < kSeats; ++seat) {
				auto it = crews.find(vehicle);
				out[seat] = it != crews.end() && seat < it->second.size() ? it->second[seat] : 0;
				count += out[seat] != 0;
			}
			return count;
		}
	}
	namespace SeatOccupancy {
		std::set<UInt32> seated;
		bool IsSeatedOccupant(UInt32 id) { return seated.count(id) != 0; }
	}
	namespace JourneyPackages {
		struct Lease {
			unsigned rider, base, target, radius;
			Kind kind;
			Pool pool;
		};
		std::vector<Lease> sets;
		std::vector<unsigned> ends;
		Result Set(unsigned rider, unsigned base, Kind kind, unsigned target, unsigned radius, Pool pool, bool)
		{
			sets.push_back({rider, base, target, radius, kind, pool});
			return Result::Installed;
		}
		void End(unsigned rider, Pool pool)
		{
			assert(pool == Pool::Walk);
			ends.push_back(rider);
		}
	}
}
'''

TESTS = r'''
using namespace Drivables;
static TESObjectREFR rides[4];
static Actor riders[4];
static TESForm base;

static void World()
{
	g_forms.clear();
	g_state.clear();
	g_seat.clear();
	Traffic::tracked.clear();
	Traffic::riders.clear();
	RiderBrain::fighting.clear();
	PatrolRoads::bound.clear();
	PatrolRoads::turns.clear();
	PatrolRoads::policy = RouteAccess::Policy();
	JourneyPackages::sets.clear();
	JourneyPackages::ends.clear();
	RideCrews::crews.clear();
	SeatOccupancy::seated.clear();
	g_log.clear();
	PatrolHalts::Reset();
	base.refID = 0x5000;
	for (UInt32 i = 0; i < 4; ++i) {
		rides[i] = TESObjectREFR();
		rides[i].refID = 0xFF000100 + i;
		riders[i] = Actor();
		riders[i].refID = 0xFF000200 + i;
		riders[i].actor = true;
		riders[i].baseForm = &base;
		g_forms[rides[i].refID] = &rides[i];
		g_forms[riders[i].refID] = &riders[i];
		Traffic::tracked.insert(rides[i].refID);
		Traffic::riders[rides[i].refID] = riders[i].refID;
		g_state[rides[i].refID] = kState_Wander;
		g_seat[riders[i].refID] = rides[i].refID;
	}
}

//three rides in column on road 2 way 0, the leader furthest along
static void Column()
{
	const float alongs[3] = {7000, 6300, 5600};
	for (UInt32 i = 0; i < 3; ++i) {
		PatrolRoads::Bound b;
		b.vehID = rides[i].refID;
		b.serial = i + 1;
		b.road = 2;
		b.along = alongs[i];
		PatrolRoads::bound.push_back(b);
		rides[i].position = {alongs[i], 0, 0};
	}
}

static PatrolRoads::Bound& BoundOf(UInt32 i)
{
	for (auto& b : PatrolRoads::bound)
		if (b.vehID == rides[i].refID) return b;
	assert(false);
	return PatrolRoads::bound[0];
}

static void Place(UInt32 i, float along, UInt8 direction)
{
	BoundOf(i).along = along;
	BoundOf(i).direction = direction;
	rides[i].position = {along, 0, 0};
}

static void Seconds(float s)
{
	for (float t = 0; t < s; t += 1) PatrolHalts::Update(1);
}

static void Dismount()
{
	for (UInt32 i = 0; i < 3; ++i) {
		g_state[rides[i].refID] = kState_None;
		g_seat[riders[i].refID] = 0;
	}
}

static RideDestinations::Destination Own(UInt8 way) { return way ? SpawnSafety::DestinationAt(0xE0) : SpawnSafety::DestinationAt(0xE1); }

static bool Same(const RideDestinations::Destination& a, const RideDestinations::Destination& b)
{
	return a.refID == b.refID && a.x == b.x && a.y == b.y && a.radius == b.radius;
}

static bool Logged(const char* text)
{
	for (const auto& line : g_log)
		if (line.find(text) != std::string::npos) return true;
	return false;
}

static void TestNoHaltUnchanged()
{
	World();
	Column();
	for (UInt32 i = 0; i < 3; ++i) PatrolHalts::Join(rides[0].refID, rides[i].refID, 0);
	Place(0, 9500, 0);
	Seconds(400);
	for (UInt32 i = 0; i < 3; ++i) {
		assert(Same(PatrolHalts::Destination(rides[i].refID, Own(0)), Own(0)));
		assert(!PatrolHalts::Halted(rides[i].refID));
	}
	assert(!PatrolHalts::Seats() && PatrolRoads::turns.empty() && JourneyPackages::sets.empty() && g_log.empty());
}

static void TestLoop()
{
	World();
	Column();
	for (UInt32 i = 0; i < 3; ++i) PatrolHalts::Join(rides[0].refID, rides[i].refID, 30);
	//riding short of the arrival nothing changes
	Seconds(5);
	assert(Same(PatrolHalts::Destination(rides[1].refID, Own(0)), Own(0)) && !PatrolHalts::Halted(rides[0].refID));
	//the leader inside its end's arrival halts the column: each brain reads arrival where its ride stands
	Place(0, 8600, 0);
	Seconds(1);
	assert(Logged("halts with 3 riders at the end of the test road"));
	for (UInt32 i = 0; i < 3; ++i) {
		auto d = PatrolHalts::Destination(rides[i].refID, Own(0));
		assert(PatrolHalts::Halted(rides[i].refID) && d.refID == 0xE1 && RideDestinations::Arrived(d, rides[i].position.x, rides[i].position.y));
	}
	//riders still seated hold their banks, once off they keep a seat and stand watch by their rides
	assert(!PatrolHalts::Seats() && JourneyPackages::sets.empty());
	Dismount();
	RiderBrain::fighting.insert(riders[2].refID);
	Seconds(1);
	assert(PatrolHalts::Seats() == 3 && JourneyPackages::sets.size() == 2);
	for (const auto& lease : JourneyPackages::sets)
		assert(lease.kind == JourneyPackages::Kind::Activity && lease.pool == JourneyPackages::Pool::Walk && lease.radius <= 1000
			&& lease.base == base.refID && Traffic::riders[lease.target] == lease.rider);
	RiderBrain::fighting.clear();
	//for at least the quest's seconds, at most twice them
	float stood = 2;
	while (PatrolRoads::turns.empty()) {
		PatrolHalts::Update(1);
		stood += 1;
		assert(stood <= 61);
	}
	assert(stood >= 30);
	assert(PatrolRoads::turns.size() == 1 && PatrolRoads::turns[0] == rides[0].refID && Logged("sets off back along the test road toward 000000E0"));
	assert(std::count(JourneyPackages::ends.begin(), JourneyPackages::ends.end(), riders[0].refID) == 1);
	//the leader's brain now wants the far end, its followers still stand watch
	assert(Same(PatrolHalts::Destination(rides[0].refID, Own(0)), Own(1)) && PatrolHalts::Halted(rides[0].refID));
	assert(PatrolHalts::Destination(rides[1].refID, Own(0)).refID == 0xE1 && PatrolHalts::Seats() == 3);
	//remounted it holds a real bank, turned round it rides back past its column
	g_state[rides[0].refID] = kState_Wander;
	assert(PatrolHalts::Seats() == 2);
	Place(0, 8500, 1);
	Seconds(2);
	assert(PatrolRoads::turns.size() == 1);
	Place(0, 6300 - PatrolHalts::kPassedBy, 1);
	Seconds(1);
	assert(PatrolRoads::turns.size() == 2 && PatrolRoads::turns[1] == rides[1].refID);
	assert(Same(PatrolHalts::Destination(rides[1].refID, Own(0)), Own(1)) && PatrolHalts::Destination(rides[2].refID, Own(0)).refID == 0xE1);
	Place(1, 5600 - PatrolHalts::kPassedBy, 1);
	Seconds(1);
	assert(PatrolRoads::turns.size() == 3 && PatrolRoads::turns[2] == rides[2].refID);
	Place(2, 5000, 1);
	Seconds(1);
	//once every ride turned the group rides on, the brains read their own destinations again
	for (UInt32 i = 0; i < 3; ++i) {
		assert(!PatrolHalts::Halted(rides[i].refID));
		assert(Same(PatrolHalts::Destination(rides[i].refID, Own(1)), Own(1)));
	}
	assert(!PatrolHalts::Seats());
	//and halts again at the other end
	Place(0, 1200, 1);
	Seconds(1);
	assert(PatrolHalts::Halted(rides[2].refID));
}

static void TestOpposingAndLifetime()
{
	World();
	Column();
	for (UInt32 i = 0; i < 3; ++i) PatrolHalts::Join(rides[0].refID, rides[i].refID, 10);
	PatrolRoads::policy.opposingClear = RouteAccess::kUnclassified;
	PatrolRoads::Bound other;
	other.vehID = rides[3].refID;
	other.road = 2;
	other.along = 2000;
	PatrolRoads::bound.push_back(other);
	Place(0, 8600, 0);
	Seconds(1);
	Dismount();
	//another ride of its kind driving at the halt holds it, the same ride parked does not
	Seconds(60);
	assert(PatrolRoads::turns.empty());
	g_state[rides[3].refID] = kState_None;
	Seconds(1);
	assert(PatrolRoads::turns.size() == 1);
	//a refid recycled under another rider is no member
	Traffic::riders[rides[1].refID] = 0xFF000999;
	assert(Same(PatrolHalts::Destination(rides[1].refID, Own(0)), Own(0)));
	Seconds(1);
	assert(!PatrolHalts::Halted(rides[1].refID));
	//every ride retired, the patrol is forgotten and its watch leases handed back
	Traffic::tracked.clear();
	JourneyPackages::ends.clear();
	Seconds(1);
	assert(Logged("every rider of its group is gone") && !PatrolHalts::Halted(rides[2].refID) && !PatrolHalts::Seats());
	assert(std::count(JourneyPackages::ends.begin(), JourneyPackages::ends.end(), riders[2].refID) == 1);
	//a road its rides may not ride back ends halts before the first
	World();
	Column();
	for (UInt32 i = 0; i < 3; ++i) PatrolHalts::Join(rides[0].refID, rides[i].refID, 10);
	PatrolRoads::policy.forwardOnly = RouteAccess::kUnclassified;
	Place(0, 8600, 0);
	Seconds(1);
	assert(Logged("may not ride the test road back") && !PatrolHalts::Halted(rides[0].refID));
	//a rig never turns round, a group with one in it ends its trip at the halt as convoys did before halts
	World();
	Column();
	for (UInt32 i = 0; i < 3; ++i) PatrolHalts::Join(rides[0].refID, rides[i].refID, 10);
	Trailer::towing.insert(rides[1].refID);
	Place(0, 8600, 0);
	Seconds(1);
	assert(!PatrolHalts::Halted(rides[0].refID) && !PatrolHalts::Halted(rides[1].refID) && PatrolRoads::turns.empty());
	Trailer::towing.clear();
	//a world reset forgets without touching the old world's leases
	World();
	Column();
	for (UInt32 i = 0; i < 3; ++i) PatrolHalts::Join(rides[0].refID, rides[i].refID, 10);
	Place(0, 8600, 0);
	Seconds(1);
	Dismount();
	Seconds(1);
	JourneyPackages::ends.clear();
	PatrolHalts::Reset();
	assert(!PatrolHalts::Halted(rides[0].refID) && !PatrolHalts::Seats() && JourneyPackages::ends.empty());
}

//the lead's crew gets out with it, stands watch beside the same ride and is let go when the ride sets off
static void TestCrewWatch()
{
	World();
	Column();
	static Actor crew[2];
	for (UInt32 i = 0; i < 2; ++i) {
		crew[i] = Actor();
		crew[i].refID = 0xFF000300 + i;
		crew[i].actor = true;
		crew[i].baseForm = &base;
		g_forms[crew[i].refID] = &crew[i];
	}
	RideCrews::crews[rides[0].refID] = {crew[0].refID, 0, crew[1].refID};
	SeatOccupancy::seated = {crew[0].refID, crew[1].refID};
	for (UInt32 i = 0; i < 3; ++i) PatrolHalts::Join(rides[0].refID, rides[i].refID, 10);
	Place(0, 8600, 0);
	Seconds(1);
	assert(JourneyPackages::sets.empty());
	//the ride ending takes the crew out with the driver, one still seated is never given a watch
	Dismount();
	SeatOccupancy::seated.erase(crew[0].refID);
	Seconds(1);
	auto watched = [&](UInt32 id) {
		for (const auto& lease : JourneyPackages::sets)
			if (lease.rider == id) return lease.target == rides[0].refID && lease.pool == JourneyPackages::Pool::Walk;
		return false;
	};
	assert(watched(crew[0].refID) && !watched(crew[1].refID) && watched(riders[0].refID));
	JourneyPackages::ends.clear();
	while (PatrolRoads::turns.empty()) PatrolHalts::Update(1);
	assert(std::count(JourneyPackages::ends.begin(), JourneyPackages::ends.end(), crew[0].refID) == 1);
	World();
}

int main()
{
	TestNoHaltUnchanged();
	TestLoop();
	TestOpposingAndLifetime();
	TestCrewWatch();
	puts("patrol halts glue: no halt unchanged, the column halts and stands watch, leaves leader first in column order, holds for the road, lets go of gone rides");
	return 0;
}
'''


def pure(tmp):
	compile_run(tmp, 'pure', [ROOT / 'tests/PatrolHaltsHarness.cpp', ROOT / 'src/LaneDrive.cpp', ROOT / 'src/LaneRoad.cpp'], False)


def glue(tmp):
	source = (ROOT / 'drivables/PatrolHalts.cpp').read_text(encoding='utf-8')
	body = '\n'.join(line for line in source.splitlines() if not line.startswith('#include'))
	path = Path(tmp) / 'glue.cpp'
	path.write_text(FIXTURE + '#include <algorithm>\n' + body + TESTS)
	compile_run(tmp, 'glue', [path, ROOT / 'drivables/RideDestinations.cpp', ROOT / 'drivables/SpawnPoints.cpp'])


def wiring():
	encounters = squash((ROOT / 'drivables/Encounters.cpp').read_text(encoding='utf-8'))
	assert '"fHaltSeconds"' in encounters and 'vHaltSeconds,' in encounters, 'the director reads fHaltSeconds by name'
	assert 'floathaltSeconds=(float)Num(quest,slot,vHaltSeconds,0);' in encounters, 'unset means no halts'
	spawn = encounters[encounters.index('autospawnAt=[&]'):encounters.index('boolfollower=leaderVeh&&!airborne;')]
	bind = spawn.index('if(ok&&roadCount&&!PatrolRoads::Bind(vehID,onRoad)){')
	join = spawn.index('if(ok&&roadCount)PatrolHalts::Join(leaderVeh?leaderVeh:vehID,vehID,haltSeconds);')
	assert bind < join < spawn.index('returnok;', join), 'only a bound road rider joins, under its leader'

	traffic = squash((ROOT / 'drivables/Traffic.cpp').read_text(encoding='utf-8'))
	update = squash(block((ROOT / 'drivables/Traffic.cpp').read_text(encoding='utf-8'), 'void Update(float dt)'))
	assert update.index('TakeTurns();') < update.index('PatrolHalts::Update(dt);') < update.index('Censuscensus=Count();')
	assert '*out=PatrolHalts::Destination(vehRefID,car.destination);' in traffic, 'the brain reads the halt as the ride destination'
	assert '(car.persistent&&car.huntTargetID)||PatrolHalts::Halted(car.vehID));' in traffic, 'a halted group still holds its group slot'
	assert 'if(!car.anchored||PatrolHalts::Halted(car.vehID)||Dist2(veh->position,car.anchor)>kMoveRadius*kMoveRadius){' in traffic, \
		'a halt is no stall'
	assert 'returnAiSessionsInUse()+PatrolHalts::Seats()+reserve+(riders?riders:1)<=s_aiSessionCap;' in traffic, 'halted riders keep their seats'
	reset = squash(block((ROOT / 'drivables/Traffic.cpp').read_text(encoding='utf-8'), 'void OnWorldReset()'))
	assert 's_cars.clear();PatrolHalts::Reset();' in reset

	roads = (ROOT / 'drivables/PatrolRoads.cpp').read_text(encoding='utf-8')
	controls = squash(block(roads, 'bool Controls(TESObjectREFR* veh'))
	assert 'b->direction=UInt8(1-b->direction);' in controls and 'b->retargetPending=true;b->turnRound=false;' in controls, \
		'a turn round done clears the ask'
	column = squash(block(roads, 'bool Column(UInt32 vehID, UInt32 leaderID)'))
	assert '(leader->direction==follower->direction||follower->turnRound)' in column, 'a follower turning onto its leader way keeps its lanes'
	assert 'b.held,b.turnRound,b.piloted||(b.away&&PatrolDetour::Away(b.vehID))};' in squash(block(roads, 'UInt32 Bindings(Bound* out, UInt32 max)'))
	assert 'boolturnRound=false;' in squash(block((ROOT / 'drivables/PatrolRoads.h').read_text(encoding='utf-8'), 'struct Bound'))
	lanes = squash((ROOT / 'drivables/LaneRuntime.cpp').read_text(encoding='utf-8'))
	assert 'ride.turnRound=b.turnRound;' in lanes
	model = squash((ROOT / 'dynamics/DriverModel.h').read_text(encoding='utf-8'))
	assert 'if(ride.turnRound&&rs.recovery==Recovery::None&&ride.kind!=Kind::Combination)rs.recovery=Recovery::TurnBack;' in model
	assert 'boolturnRound=false;' in squash(block((ROOT / 'src/LaneTraffic.h').read_text(encoding='utf-8'), 'struct Ride {'))
	project = (ROOT / 'DrivablesNVSE.vcxproj').read_text(encoding='utf-8-sig')
	assert 'drivables\\PatrolHalts.cpp' in project and 'drivables\\PatrolHalts.h' in project


def main():
	with tempfile.TemporaryDirectory(prefix='patrol-halts-') as tmp:
		pure(tmp)
		glue(tmp)
	wiring()
	print('patrol halts: pure rules, lane turn ask, module glue and wiring passed')


if __name__ == '__main__':
	main()
