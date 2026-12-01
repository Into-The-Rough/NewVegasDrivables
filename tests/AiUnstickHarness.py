"""Exercise the production stuck repair for traffic rides: no headway while asking to move for the stuck time is
stuck whatever the steering mode, a ride in view waits and keeps trying, out of view it goes back on the road it
last drove or is freed on clear ground, a hunter pressed on its target is never stuck, and the repair budget
lets a wedge end the ride. a living mount goes back on its road with its rider as a pair moved from the player,
stands braked until the pair settles, is never moved in view nor freed off its road, and its wedge ends the ride
where no put-back can be made."""
from pathlib import Path
from tempfile import TemporaryDirectory
import os
import subprocess

root = Path(__file__).resolve().parents[1]
source = (root / 'drivables/AiUnstick.cpp').read_text(encoding='utf-8')
module = source[source.index('namespace Drivables::AiUnstick'):]

fixture = r'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
using UInt32 = unsigned;
enum { kFormType_TESObjectREFR = 58 };
struct NiVector3 { float x = 0, y = 0, z = 0; NiVector3() = default; NiVector3(float a, float b, float c) : x(a), y(b), z(c) {} };
struct TESWorldSpace {};
struct TESObjectCELL { TESWorldSpace* worldSpace = nullptr; };
struct TESForm { UInt32 refID = 0; unsigned typeID = kFormType_TESObjectREFR; bool actor = false; bool IsActor() { return actor; } };
struct TESObjectREFR : TESForm { TESObjectCELL* parentCell = nullptr; NiVector3 position; TESForm* baseForm = nullptr; };
struct Actor : TESObjectREFR {};
struct PlayerCharacter : TESObjectREFR { static PlayerCharacter* GetSingleton(); };
static PlayerCharacter s_player;
PlayerCharacter* PlayerCharacter::GetSingleton() { return &s_player; }
namespace Drivables {
	struct Config { bool livingMount = false, fixedWing = false, boat = false; };
	bool IsVtolAircraft(const Config&) { return false; }
	struct DriveActions { float throttle = 0, reverse = 0, brake = 0, pace = 0; };
	namespace WanderSteer {
		enum Phase { kDriving, kDone, kAborted };
		struct State {
			Phase phase = kDriving; int strikes = 0; float stuckTime = 0, reverseTime = 0, escapeTime = 0;
			bool refused = false, rejoining = false, roadKnown = false; float roadX = 0, roadY = 0, roadHeading = 0;
			const char* abortReason = "";
		};
	}
	namespace AiSteering {
		enum Phase { kIdle, kDriving, kReversing, kAborted };
		struct PursuitState { Phase phase = kIdle; int strikes = 0; float stuckTime = 0, reverseTime = 0, lostTime = 0; const char* abortReason = ""; };
		struct State { int strikes = 0; float stuckTime = 0, reverseTime = 0; };
	}
	namespace RideNavigation {
		struct State {
			AiSteering::State route; AiSteering::PursuitState pursuit; WanderSteer::State wander;
			UInt32 chaseTargetID = 0; bool destinationValid = false, trafficWaiting = false; NiVector3 destination;
		};
	}
	std::map<UInt32, TESObjectREFR*> forms;
	TESForm* LookupForm(UInt32 id) { auto it = forms.find(id); return it == forms.end() ? nullptr : it->second; }
	template <class... A> void Log(const char*, A...) {}
	bool hullRide = true, journeyOwned = false;
	namespace OneBody { bool IsHull(UInt32) { return hullRide; } }
	namespace RiderJourneys { bool Owns(UInt32) { return journeyOwned; } }
	bool patrolRoad = false; float reseated = -1; unsigned reseats = 0;
	namespace PatrolRoads {
		constexpr float kGroundTilt = .4716f;
		bool Ahead(UInt32, float distance, NiVector3* at, float* heading, float* progress)
		{
			if (!patrolRoad) return false;
			*at = NiVector3(-2000, 0, 0); *heading = 0; *progress = 1000 + distance; return true;
		}
		void Reseat(UInt32, float progress) { if (patrolRoad) { reseated = progress; ++reseats; } }
	}
	bool vehicleSeen = false, pointSeen = false, groundFits = true, recoverFits = true, relocateFits = true;
	int relocations = 0, recoveries = 0;
	NiVector3 placedAt;
	namespace SpawnSafety {
		bool InView(TESObjectREFR*) { return vehicleSeen; }
		bool PointInView(const NiVector3&) { return pointSeen; }
	}
	namespace VehicleDelivery {
		bool ClearGround(PlayerCharacter*, TESForm*, const Config&, NiVector3&, float, float, float, float* pitch, float* roll, float* plane, float = 0)
		{
			if (pitch) *pitch = 0;
			if (roll) *roll = 0;
			if (plane) *plane = 0;
			return groundFits;
		}
		TESObjectREFR* restHull = nullptr;
		float RestZ(TESForm*, const Config&, float floor, TESObjectREFR* hull) { restHull = hull; return floor + 40; }
		float FootprintRadius(TESForm*) { return 200; }
	}
	bool RelocateDrivenVehicle(TESObjectREFR* veh, const NiVector3& at, float, float, float)
	{
		if (!relocateFits) return false;
		++relocations; placedAt = at; veh->position = at; return true;
	}
	float askedShift = -1;
	bool RecoverVehicle(float leastShift)
	{
		askedShift = leastShift;
		if (!recoverFits) return false;
		++recoveries; return true;
	}
	int pairMoves = 0, pairChecks = 0; bool pairReady = true; UInt32 pairAnchor = 0, pairIndex = 99; float pairHeading = -1; NiVector3 pairAt;
	namespace CompanionMountCatchup {
		enum class PairMove { Refused, Moved, Lost };
		PairMove pairResult = PairMove::Moved;
		PairMove MovePair(const Config&, UInt32 index, Actor* mount, UInt32 anchorID, const NiVector3& point, float heading)
		{
			++pairMoves; pairIndex = index; pairAnchor = anchorID; pairAt = point; pairHeading = heading;
			if (pairResult == PairMove::Moved) mount->position = point;
			return pairResult;
		}
		bool PairReady(UInt32, Actor*) { ++pairChecks; return pairReady; }
	}
}
'''

tests = r'''
using namespace Drivables;
static TESWorldSpace mojave, interior; static TESObjectCELL cell, playerCell, otherCell; static Actor truck; static TESObjectREFR target; static TESForm base;
static RideNavigation::State nav; static Config config; static DriveActions lastActions;
static void Fresh(UInt32 id)
{
	truck = {}; truck.refID = id; truck.parentCell = &cell; truck.baseForm = &base;
	cell.worldSpace = playerCell.worldSpace = &mojave; otherCell.worldSpace = &interior;
	s_player.refID = 0x14; s_player.parentCell = &playerCell;
	nav = {}; vehicleSeen = pointSeen = false; groundFits = recoverFits = relocateFits = true; relocations = recoveries = 0;
	patrolRoad = false; reseated = -1; reseats = 0;
	config = {}; hullRide = true; journeyOwned = false; VehicleDelivery::restHull = nullptr;
	pairMoves = pairChecks = 0; pairReady = true; pairAnchor = 0; pairIndex = 99; pairHeading = -1;
	CompanionMountCatchup::pairResult = CompanionMountCatchup::PairMove::Moved;
	forms.clear(); forms[id] = &truck;
}
static void Mount(UInt32 id)
{
	Fresh(id); config.livingMount = true; truck.actor = true; hullRide = false;
}
static const char* Step(float seconds, float throttle, const char* reason = nullptr, float dt = 0.1f, float pace = 0,
	float brake = 0, bool unsupported = false)
{
	const char* end = reason;
	for (float t = 0; t < seconds; t += dt) {
		DriveActions actions; actions.throttle = throttle; actions.pace = pace; actions.brake = brake;
		end = reason;
		AiUnstick::Frame(&truck, config, 0, nav, actions, dt, end, unsupported);
		lastActions = actions;
	}
	return end;
}
static bool Braked() { return lastActions.brake == 1 && lastActions.throttle == 0 && lastActions.pace == 0; }
int main()
{
	// asking to move without headway for under the stuck time is not stuck, past it out of view is repaired
	Fresh(0xFF000001); Step(9.5f, 1.0f); assert(relocations + recoveries == 0);
	Step(1.0f, 1.0f); assert(recoveries == 1 && relocations == 0);
	// freed on clear ground is held to the shift a road placement must make, never a repair that leaves it where it stuck
	assert(askedShift == VehicleDelivery::FootprintRadius(nullptr) + AiUnstick::kMinShift);

	// a ride hanging with no wheel on the ground is stuck while it brakes
	Fresh(0xFF000009); Step(9.5f, 0, nullptr, 0.1f, 0, 1, true); assert(relocations + recoveries == 0);
	Step(1.0f, 0, nullptr, 0.1f, 0, 1, true); assert(recoveries == 1);

	// moving forgives the wait, standing without asking to move forgives it too
	Fresh(0xFF000002);
	for (int i = 0; i < 40; i++) { truck.position.x += 40; Step(0.5f, 1.0f); }
	assert(relocations + recoveries == 0);
	Fresh(0xFF000003); Step(8, 1.0f); Step(2, 0); Step(8, 1.0f); assert(relocations + recoveries == 0);
	// a creep at a set pace asks to move on a light throttle, a ride braked for a person at no pace does not
	Fresh(0xFF00000F); Step(10.5f, 0.15f, nullptr, 0.1f, 2.0f); assert(recoveries == 1);
	Fresh(0xFF000010); Step(20, 0, nullptr, 0.1f, 0, 1.0f); assert(relocations + recoveries == 0);

	// a road it last drove nearby is where it goes, along the road towards its destination
	Fresh(0xFF000004); nav.wander.roadKnown = true; nav.wander.roadX = 500; nav.wander.roadY = 0; nav.wander.roadHeading = 0;
	nav.destinationValid = true; nav.destination = NiVector3(500, -20000, 0);
	Step(10.5f, 1.0f); assert(relocations == 1 && recoveries == 0 && placedAt.y < 0 && fabsf(placedAt.x - 500) < 0.5f);
	// a patrol ride goes onto its own road ahead before any road it merely drove, its place on the road follows
	Fresh(0xFF00000E); patrolRoad = true; nav.wander.roadKnown = true; nav.wander.roadX = 500;
	Step(10.5f, 1.0f); assert(relocations == 1 && placedAt.x == -2000 && reseated > 1000);
	Fresh(0xFF000020); patrolRoad = true; groundFits = false;
	assert(Step(.1f, 0, "wedged") == nullptr && recoveries == 1 && reseats == 1 && reseated == -1);
	Fresh(0xFF000023); patrolRoad = true; relocateFits = false;
	assert(Step(.1f, 0, "wedged") == nullptr && recoveries == 1 && reseats == 1 && reseated == -1);
	Fresh(0xFF000021); patrolRoad = true; groundFits = recoverFits = false;
	Step(.1f, 0, "wedged"); assert(!recoveries && !reseats);
	Fresh(0xFF000022); patrolRoad = true; vehicleSeen = true;
	Step(.1f, 0, "wedged"); assert(!recoveries && !reseats);
	// a road point in view, or too far, falls back to clearing where it stands
	Fresh(0xFF000005); nav.wander.roadKnown = true; nav.wander.roadX = 500; pointSeen = true;
	Step(10.5f, 1.0f); assert(relocations == 0 && recoveries == 1);
	Fresh(0xFF000006); nav.wander.roadKnown = true; nav.wander.roadX = 9000;
	Step(10.5f, 1.0f); assert(relocations == 0 && recoveries == 1);

	// in view it waits, and a wedge end is held off so the ride keeps trying until the player looks away
	Fresh(0xFF000007); vehicleSeen = true;
	assert(Step(11, 1.0f, "wedged") == nullptr && relocations + recoveries == 0);
	assert(nav.wander.phase == WanderSteer::kDriving && nav.wander.strikes == 0);
	vehicleSeen = false; assert(Step(0.2f, 1.0f, "wedged") == nullptr && recoveries == 1);

	// a ride the player keeps watching is repaired in view once its patience runs out, a road point in view is then fine
	Fresh(0xFF000024); vehicleSeen = true; pointSeen = true; nav.wander.roadKnown = true; nav.wander.roadX = 500;
	Step(11, 1.0f); Step(Drivables::AiUnstick::kViewPatience - 3, 1.0f); assert(relocations + recoveries == 0);
	Step(3, 1.0f); assert(relocations == 1 && recoveries == 0);
	vehicleSeen = pointSeen = false;
	// a wedge out of view is repaired at once, without waiting the stuck time
	Fresh(0xFF000008); assert(Step(0.1f, 1.0f, "wedged") == nullptr && recoveries == 1);
	// other end reasons are left alone
	Fresh(0xFF000009); assert(!strcmp(Step(0.1f, 1.0f, "lost"), "lost") && recoveries == 0);

	// a hunter pressed against its target has arrived, it is never stuck
	Fresh(0xFF00000A); target = {}; target.refID = 0x14; target.parentCell = &cell; target.position = NiVector3(300, 0, 0);
	forms[0x14] = &target; nav.chaseTargetID = 0x14;
	Step(20, 1.0f); assert(relocations + recoveries == 0);

	// three repairs inside the window, then a wedge ends the ride
	Fresh(0xFF00000B);
	for (int i = 0; i < 3; i++) { assert(Step(0.1f, 1.0f, "wedged") == nullptr); Step(12.5f, 0); }
	assert(recoveries == 3 && !strcmp(Step(0.1f, 1.0f, "wedged"), "wedged"));

	// the wait for the player to look away is no part of the window: three repairs made in view, then a wedge ends the ride
	Fresh(0xFF000025); vehicleSeen = true;
	for (int i = 0; i < 3; i++) { Step(Drivables::AiUnstick::kViewPatience + 1, 1.0f, "wedged"); Step(12.5f, 0); }
	assert(recoveries == 3 && !strcmp(Step(0.1f, 1.0f, "wedged"), "wedged"));
	vehicleSeen = false;

	// nowhere to go out of view keeps the ride trying
	Fresh(0xFF00000C); recoverFits = false; assert(Step(0.1f, 1.0f, "wedged") == nullptr && recoveries == 0);

	// aircraft, boats and journeys' rides are never repaired
	Fresh(0xFF00000D); config.fixedWing = true; Step(11, 1.0f); assert(relocations + recoveries == 0);
	Fresh(0xFF00001D); config.boat = true; assert(!strcmp(Step(.1f, 1.0f, "stuck"), "stuck") && relocations + recoveries == 0);
	Mount(0xFF00002D); journeyOwned = true; patrolRoad = true;
	assert(!strcmp(Step(.1f, 0, "stuck"), "stuck") && !pairMoves && !reseats);

	// a patrol mount its road gave up on goes back on its road ahead out of view with its rider, moved as a pair from the player
	Mount(0xFF000030); patrolRoad = true; nav.wander.roadKnown = true; nav.wander.roadX = 500;
	assert(Step(.1f, 0, "stuck") == nullptr && pairMoves == 1 && relocations + recoveries == 0);
	assert(pairAnchor == s_player.refID && pairIndex == 0 && pairHeading == 0 && pairAt.x == -2000 && pairAt.z == 40);
	assert(VehicleDelivery::restHull == nullptr && reseats == 1 && reseated > 1000);
	// the pair stands braked, unstuck and not given up again until it is stable, then rides on
	assert(Braked()); pairReady = false;
	assert(Step(1, 1.0f, "stuck") == nullptr && Braked() && pairMoves == 1 && pairChecks > 0);
	pairReady = true; Step(.1f, 1.0f); assert(!Braked() && pairMoves == 1);
	assert(!strcmp(Step(.1f, 1.0f, "lost"), "lost"));
	// a hull is moved as a body with its own rest pose and rides on at once
	Fresh(0xFF000031); patrolRoad = true; assert(Step(.1f, 0, "stuck") == nullptr && relocations == 1 && !pairMoves);
	assert(VehicleDelivery::restHull == &truck && !Braked() && !pairChecks);

	// a pair that never settles is let go after the settle time
	Mount(0xFF000032); patrolRoad = true; pairReady = false; Step(.1f, 0, "stuck");
	Step(Drivables::AiUnstick::kSettleTime - .5f, 1.0f); assert(Braked());
	Step(1, 1.0f); assert(!Braked() && pairMoves == 1);

	// a mount the player watches is never moved, it waits for him to look away and its wedge ends the ride once its patience is spent
	Mount(0xFF000033); patrolRoad = true; vehicleSeen = true;
	assert(Step(Drivables::AiUnstick::kViewPatience - 1, 1.0f, "stuck") == nullptr && !pairMoves);
	assert(!strcmp(Step(2, 1.0f, "stuck"), "stuck") && !pairMoves && !reseats && !relocations && !recoveries);
	vehicleSeen = false; assert(!strcmp(Step(.1f, 1.0f, "stuck"), "stuck") && !pairMoves);
	// headway gives it a fresh look once the cooldown of its last try is over
	truck.position.x += 400; Step(.1f, 1.0f); Step(12.5f, 0); assert(Step(.1f, 1.0f, "stuck") == nullptr && pairMoves == 1);

	// a mount with no road spot out of view is not freed off its road without its rider, its wedge ends the ride
	Mount(0xFF000034); patrolRoad = true; groundFits = false;
	assert(!strcmp(Step(.1f, 0, "stuck"), "stuck") && !pairMoves && !recoveries && !reseats);
	assert(!strcmp(Step(13, 1.0f, "stuck"), "stuck") && !recoveries);
	Mount(0xFF000035); patrolRoad = true; pointSeen = true;
	assert(!strcmp(Step(.1f, 0, "stuck"), "stuck") && !pairMoves && !recoveries);
	// the pair mover refusing, or the player in another world, is the same
	Mount(0xFF000036); patrolRoad = true; CompanionMountCatchup::pairResult = CompanionMountCatchup::PairMove::Refused;
	assert(!strcmp(Step(.1f, 0, "stuck"), "stuck") && pairMoves == 1 && !reseats && !recoveries);
	Mount(0xFF000037); patrolRoad = true; s_player.parentCell = &otherCell;
	assert(!strcmp(Step(.1f, 0, "stuck"), "stuck") && !pairMoves && !reseats);
	// a ride lost inside the move is left alone, its caller's continuation ends the frame, and it is not tried again at once
	Mount(0xFF000038); patrolRoad = true; CompanionMountCatchup::pairResult = CompanionMountCatchup::PairMove::Lost;
	Step(.1f, 0, "stuck"); assert(pairMoves == 1 && !reseats && !pairChecks);
	assert(Step(.1f, 0, "stuck") == nullptr && pairMoves == 1);

	// a wandering mount is put back on the road it last drove, towards its goal
	Mount(0xFF000039); nav.wander.roadKnown = true; nav.wander.roadX = 500; nav.destinationValid = true; nav.destination = NiVector3(500, -20000, 0);
	Step(10.5f, 1.0f); assert(pairMoves == 1 && pairAt.y < 0 && fabsf(pairAt.x - 500) < 0.5f && !relocations);

	// three put-backs inside the window, then a wedge ends a mount's ride as it does a hull's
	Mount(0xFF00003A); patrolRoad = true;
	for (int i = 0; i < 3; i++) { assert(Step(0.1f, 1.0f, "stuck") == nullptr); Step(12.5f, 0); truck.position = NiVector3(); }
	assert(pairMoves == 3 && !strcmp(Step(0.1f, 1.0f, "stuck"), "stuck"));

	// the give-up line says what follows for each kind of ride
	Fresh(0xFF00003B);
	assert(!strcmp(AiUnstick::GiveUpAnswer(&truck, config, false), "put back further along unseen, else freed where it stands"));
	assert(strstr(AiUnstick::GiveUpAnswer(&truck, config, true), "its rider gets out"));
	Mount(0xFF00003C);
	assert(strstr(AiUnstick::GiveUpAnswer(&truck, config, false), "with its rider") && strstr(AiUnstick::GiveUpAnswer(&truck, config, false), "gets off"));
	assert(strstr(AiUnstick::GiveUpAnswer(&truck, config, true), "its rider gets off"));
	journeyOwned = true; assert(strstr(AiUnstick::GiveUpAnswer(&truck, config, false), "no repair"));
	puts("ai unstick: stuck time, headway and idle forgiveness, paced creeps, road placement towards the goal, view wait holds the wedge until its patience runs out, hunters at their target, repair budget in and out of view, mounts put back with their riders and held until the pair settles, never moved in view or off the road, their wedge ending the ride where no put-back is made");
	return 0;
}
'''


def main():
	with TemporaryDirectory(prefix='ai-unstick-') as tmp:
		path = Path(tmp) / 'test.cpp'
		path.write_text(fixture + module + tests)
		for name, flags in [('release', ['-O2']), ('sanitizers', ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer'])]:
			binary = Path(tmp) / name
			subprocess.run([os.environ.get('CXX', 'g++'), '-std=c++17', '-Wall', '-Wno-unused-function', *flags, str(path), '-o', str(binary)], check=True)
			subprocess.run([str(binary)], check=True)
	wiring = (root / 'Drivables.cpp').read_text(encoding='utf-8')
	assert 'bool unsupported = !drive.grounded[0] && !drive.grounded[1] && !drive.grounded[2] && !drive.grounded[3];' in wiring
	assert 'AiUnstick::Frame(veh, s_cfg, (UInt32)(s_cur - s_aiSessions), s_cur->navigation, actions, dt, navigationEnd,\n\t\t\t\tunsupported);' in wiring
	#the unstick frame can move a mount pair through package events, the ride is re-checked before its end reason is taken
	frame = ''.join(wiring[wiring.index('AiUnstick::Frame(veh, s_cfg'):].split())
	assert frame.startswith('AiUnstick::Frame(veh,s_cfg,(UInt32)(s_cur-s_aiSessions),s_cur->navigation,actions,dt,navigationEnd,unsupported);'
		'if(!RideContinuation::Current(continuation)){DriveActionsstopped;stopped.brake=1;returnstopped;}}')
	patrol = ''.join((root / 'drivables/PatrolRoads.cpp').read_text(encoding='utf-8').split())
	assert 'AiUnstick::GiveUpAnswer(veh,config,b->reseats!=0)' in patrol
	catchup = ''.join((root / 'drivables/CompanionMountCatchup.cpp').read_text(encoding='utf-8').split())
	assert 'if(MovePair(config,index,mount,leader->refID,point,CompanionCatchupAccess::ReadDestination().heading)!=PairMove::Moved)' in catchup
	project = (root / 'DrivablesNVSE.vcxproj').read_text(encoding='utf-8-sig')
	assert 'drivables\\AiUnstick.cpp' in project and 'drivables\\AiUnstick.h' in project
	#the ranked search drops every spot nearer than the shift asked for, its own spot included
	recovery = ''.join((root / 'drivables/VehicleRecovery.cpp').read_text(encoding='utf-8').split())
	search = recovery[recovery.index('staticboolFindRecoveryTarget(TESObjectREFR*veh,RecoveryTarget&target,floatleastShift)'):recovery.index('constexprfloatkFleetMargin')]
	assert '||candidate.distance<leastShift)return;' in search and 'FindRecoveryTarget(veh,target,leastShift)' in recovery


if __name__ == '__main__':
	main()
