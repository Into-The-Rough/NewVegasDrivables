"""Passive drivers under fire: the pure answer rolled once in equal thirds, the seat kept for flee and hunt and left
for step out, the flee point away from the attacker, the production brain decision for each answer, and the
tracking update's roll, pace and dismount wiring."""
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


def compile_run(tmp, name, sources):
	for mode, flags in [('release', ['-O2']), ('sanitizers', ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer'])]:
		binary = Path(tmp) / f'{name}-{mode}'
		subprocess.run([os.environ.get('CXX', 'g++'), '-std=c++17', '-Wall', '-Wextra', '-Wno-unused-parameter',
			'-Wno-unused-function', '-I', str(ROOT), *flags, *map(str, sources), '-o', str(binary)], check=True)
		subprocess.run([str(binary)], check=True)


FIXTURE = r'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <map>
using UInt32 = unsigned;
using UInt8 = unsigned char;
struct NiVector3 {
	float x = 0, y = 0, z = 0;
	NiVector3() = default;
	NiVector3(float a, float b, float c) : x(a), y(b), z(c) {}
};
enum { kFormType_TESObjectREFR = 58 };
class TESObjectCELL { public: bool IsInterior() { return false; } };
class TESForm { public: UInt32 refID = 0; UInt8 typeID = 0; bool actor = false; bool IsActor() { return actor; } };
class TESPackage : public TESForm {
public:
	enum { kPackageType_Find, kPackageType_Follow, kPackageType_Escort, kPackageType_Eat, kPackageType_Sleep,
		kPackageType_Wander, kPackageType_Travel, kPackageType_Accompany, kPackageType_UseItemAt, kPackageType_Ambush,
		kPackageType_Patrol, kPackageType_Guard, kPackageType_Dialogue, kPackageType_Activate,
		kPackageType_InGameDialogue, kPackageType_MovementBlocked };
	struct LocationData {
		enum { kPackLocation_NearReference, kPackLocation_InCell, kPackLocation_CurrentLocation };
		UInt8 locationType = 0;
		UInt32 radius = 0;
	};
	UInt32 packageFlags = 0;
	UInt8 type = 0;
	LocationData* location = nullptr;
};
class BaseProcess {
public:
	TESPackage* GetCurrentPackage() { return nullptr; }
	TESPackage* GetInterruptPackage() { return nullptr; }
	TESPackage* GetStablePackage() { return nullptr; }
};
class TESObjectREFR : public TESForm {
public:
	TESObjectCELL* parentCell = nullptr;
	NiVector3 position;
	bool IsDeleted() { return false; }
	bool GetDisabled() { return false; }
};
class Actor : public TESObjectREFR {
public:
	BaseProcess* baseProcess = nullptr;
	bool isInCombat = false, dead = false;
	Actor* combatTarget = nullptr;
	Actor* GetCombatTarget() { return combatTarget; }
	bool GetDead() { return dead; }
};
#include "drivables/UnderFire.h"
namespace Drivables {
	std::map<UInt32, RideDestinations::Destination> destinations;
	std::map<UInt32, UnderFire::Response> responses;
	std::map<UInt32, bool> hostiles;
	TESForm* LookupForm(UInt32) { return nullptr; }
	namespace Traffic {
		bool DestinationOf(UInt32 id, RideDestinations::Destination* out)
		{
			auto it = destinations.find(id);
			if (it == destinations.end() || !it->second.refID) return false;
			*out = it->second;
			return true;
		}
		UnderFire::Response UnderFireResponse(UInt32 id) { return responses.count(id) ? responses[id] : UnderFire::kUnrolled; }
		bool HuntsFights(UInt32 id) { return UnderFire::HuntsFight(UnderFireResponse(id), hostiles.count(id) != 0); }
	}
	namespace RiderPackageRefs {
		TESObjectREFR* Location(TESPackage*, Actor*) { return nullptr; }
		TESObjectREFR* Target(TESPackage*, Actor*) { return nullptr; }
	}
}
#include "drivables/RiderBrain.h"
namespace Drivables {
	namespace RiderBrain {
		static bool PackagePoint(TESPackage*, Actor*, NiVector3*) { return false; }
		static UInt32 PatrolRoute(TESObjectREFR*, NiVector3*, UInt32) { return 0; }
'''

TESTS = r'''
	}
}
using namespace Drivables;
static TESObjectCELL cell; static BaseProcess process; static Actor driver, attacker; static TESObjectREFR truck;
static void Fresh(UnderFire::Response response, bool fighting = true)
{
	destinations.clear(); responses.clear(); hostiles.clear();
	driver = {}; driver.refID = 0xFF000001; driver.actor = true; driver.parentCell = &cell; driver.baseProcess = &process;
	attacker = {}; attacker.refID = 0x14; attacker.actor = true; attacker.parentCell = &cell; attacker.position = {0, -800, 0};
	truck = {}; truck.refID = 0xFF000002; truck.parentCell = &cell;
	driver.isInCombat = fighting; driver.combatTarget = &attacker;
	if (response != UnderFire::kUnrolled) responses[truck.refID] = response;
}
static RiderBrain::Intent Run(bool exposed = false, bool traffic = true)
{
	RiderBrain::Intent intent;
	assert(RiderBrain::Decide(&driver, &truck, exposed, intent, traffic));
	return intent;
}
int main()
{
	const RideDestinations::Destination town{0x000EEC30, 40000, 0, 0, 3600};

	// a passive car's fight is a hunt only once it rolled the hunt
	Fresh(UnderFire::kHunt); destinations[truck.refID] = town;
	RiderBrain::Intent hunt = Run();
	assert(hunt.mode == RiderBrain::kHunt && hunt.targetRefID == attacker.refID && !strcmp(hunt.why, "combat"));
	// a passive driver never shot, or seated until it steps out, keeps its trip through the fight
	for (UnderFire::Response r : {UnderFire::kUnrolled, UnderFire::kStepOut}) {
		Fresh(r); destinations[truck.refID] = town;
		assert(Run().mode == RiderBrain::kTravel);
	}
	// a hostile car hunts every fight it is in
	Fresh(UnderFire::kUnrolled); destinations[truck.refID] = town; hostiles[truck.refID] = true;
	assert(Run().mode == RiderBrain::kHunt);

	// a fleeing driver keeps travelling for its destination through its fight, never hunting it
	Fresh(UnderFire::kFlee); destinations[truck.refID] = town;
	RiderBrain::Intent flee = Run();
	assert(flee.mode == RiderBrain::kTravel && flee.point.x == town.x && flee.radius == town.radius);
	assert(flee.targetRefID == town.refID && !strcmp(flee.why, "standing destination"));
	// and on reaching it parks at the edge like any population ride
	Fresh(UnderFire::kFlee); destinations[truck.refID] = town; truck.position = {40000 - 3000, 0, 0};
	assert(Run().mode == RiderBrain::kDismount);
	// a fleeing driver with no destination yet bound rides its package, never the fight
	Fresh(UnderFire::kFlee);
	RiderBrain::Intent loose = Run();
	assert(loose.mode == RiderBrain::kWander && loose.mode != RiderBrain::kHunt);
	// the flee point bound by the tracking update is travelled to like any destination
	Fresh(UnderFire::kFlee);
	float bearing = UnderFire::FleeBearing(0, truck.position.x, truck.position.y, attacker.position.x, attacker.position.y);
	destinations[truck.refID] = UnderFire::FleePoint(attacker.refID, truck.position.x, truck.position.y, 0, bearing);
	RiderBrain::Intent away = Run();
	assert(away.mode == RiderBrain::kTravel && away.point.y > 0 && away.targetRefID == attacker.refID);

	// an exposed rider fights on foot as before, it never rolls
	Fresh(UnderFire::kUnrolled); destinations[truck.refID] = town;
	assert(Run(true).mode == RiderBrain::kDismount && !strcmp(Run(true).why, "combat"));
	Fresh(UnderFire::kFlee); destinations[truck.refID] = town;
	assert(Run(true).mode == RiderBrain::kTravel);
	Fresh(UnderFire::kFlee); destinations[truck.refID] = town; hostiles[truck.refID] = true;
	assert(Run(true).mode == RiderBrain::kTravel);
	// the answer is a traffic ride's, a ride outside traffic hunts its fight whatever is recorded
	Fresh(UnderFire::kFlee); assert(Run(false, false).mode == RiderBrain::kHunt);
	// out of combat the destination rules every answer
	for (UnderFire::Response r : {UnderFire::kFlee, UnderFire::kHunt, UnderFire::kStepOut}) {
		Fresh(r, false); destinations[truck.refID] = town;
		assert(Run().mode == RiderBrain::kTravel);
	}
	puts("under fire brain: flee and unshot passive drivers travel through the fight, the rolled hunt and hostiles hunt it, exposed riders dismount");
	return 0;
}
'''


def pure(tmp):
	compile_run(tmp, 'pure', [ROOT / 'tests/UnderFireHarness.cpp', ROOT / 'drivables/RideDestinations.cpp',
		ROOT / 'drivables/SpawnPoints.cpp'])


def brain(tmp):
	source = (ROOT / 'drivables/RiderBrain.cpp').read_text(encoding='utf-8')
	constants = '\n'.join(line for line in source.splitlines() if re.match(r'\s*constexpr (float|UInt32) k', line))
	code = FIXTURE + constants + '\n' + block(source, 'bool Fighting(Actor* rider)') + '\n'
	code += block(source, 'bool Decide(Actor* driver') + TESTS
	path = Path(tmp) / 'brain.cpp'
	path.write_text(code)
	compile_run(tmp, 'brain', [path, ROOT / 'drivables/RideDestinations.cpp', ROOT / 'drivables/SpawnPoints.cpp'])


def wiring():
	traffic = (ROOT / 'drivables/Traffic.cpp').read_text(encoding='utf-8')
	car = squash(block(traffic, 'struct TrafficCar'))
	assert 'UnderFire::Responseresponse=UnderFire::kUnrolled;' in car, 'the answer lives on the tracked ride, past every re-decision'
	update = squash(block(traffic, 'static void UpdateTracked(PlayerCharacter* pc)'))
	roll = ('if(UnderFire::Answers(car.response,car.attacked,hostile,exposed,confidence)){'
		'car.response=UnderFire::Answer(confidence,Frand(0,1),Trailer::TrailerOf(car.vehID)!=0);'
		'SetRideAggression(car.vehID,UnderFire::Aggression(car.response));'
		'Log("traffic:%08Xunderfire,driver%sconfidence%.0f",car.vehID,UnderFire::Name(car.response),confidence);}')
	assert update.count(roll) == 1
	assert 'car.response==UnderFire::kUnrolled&&car.attacked' in update
	assert 'driver->avOwner.GetActorValue(kAVCode_Confidence)' in update
	exposed = update.index('boolexposed=RideIsExposed(car.vehID);')
	assert 'boolcombat=RiderBrain::Fighting(driver)&&exposed&&car.response!=UnderFire::kFlee;' in update
	bind = update.index('if(car.response==UnderFire::kFlee&&!car.destination.refID)BindFlee(car,veh,driver);')
	leaves = update.index('boolleaves=UnderFire::LeavesSeat(car.response,car.attacked,hostile,exposed);')
	dismount = update.index('if((combat||leaves)&&!car.stopRequested){')
	assert exposed < update.index(roll) < bind < leaves < dismount, 'rolled before the seat is judged'
	assert 'car.attacked&&!hostile' not in update, 'no blanket under-fire dismount past the answer'
	riding = update[update.index('if(RideStateForVehicle(car.vehID)!=kState_None){'):update.index('TESObjectREFR*driver=ResolveRef(car.driverID);booldriverDead')]
	assert roll in riding, 'only a driver in its seat answers fire'
	flee = squash(block(traffic, 'static void BindFlee(TrafficCar& car, TESObjectREFR* veh, Actor* driver)'))
	assert 'Actor*from=RiderBrain::Fighting(driver)?driver->GetCombatTarget():nullptr;' in flee
	assert 'UnderFire::FleeBearing(veh->rotation.z,veh->position.x,veh->position.y,from->position.x,from->position.y);' in flee
	assert 'car.destination=UnderFire::FleePoint(from->refID,veh->position.x,veh->position.y,veh->position.z,bearing);' in flee
	adopt = squash(block(traffic, 'bool AdoptRemount(RideRequest& request)'))
	assert 'request.aggression=UnderFire::Aggression(car.response);' in adopt, 'a remount keeps the pace'
	answer = squash(block(traffic, 'UnderFire::Response UnderFireResponse(UInt32 vehRefID)'))
	assert 'if(vehRefID&&car.vehID==vehRefID)returncar.response;' in answer and 'returnUnderFire::kUnrolled;' in answer
	hunts = squash(block(traffic, 'bool HuntsFights(UInt32 vehRefID)'))
	assert 'returnUnderFire::HuntsFight(car.response,car.huntTargetID||car.bailHull>0);' in hunts and hunts.endswith('returntrue;}')

	brain_source = squash(block((ROOT / 'drivables/RiderBrain.cpp').read_text(encoding='utf-8'), 'bool Decide(Actor* driver'))
	gate = brain_source.index('&&!fleeing&&(!traffic||exposedRide||Traffic::HuntsFights(vehicle->refID))){')
	assert gate < brain_source.index('out.why="combat";') < brain_source.index('Traffic::DestinationOf(vehicle->refID,&destination)')
	header = squash((ROOT / 'drivables/Traffic.h').read_text(encoding='utf-8'))
	assert '#include"drivables/UnderFire.h"' in header and 'UnderFire::ResponseUnderFireResponse(UInt32vehRefID);' in header
	assert 'drivables\\UnderFire.h' in (ROOT / 'DrivablesNVSE.vcxproj').read_text(encoding='utf-8-sig')


def main():
	with tempfile.TemporaryDirectory(prefix='under-fire-') as tmp:
		pure(tmp)
		brain(tmp)
	wiring()
	print('under fire: pure roll, seat and flee point, brain decisions, tracking wiring passed')


if __name__ == '__main__':
	main()
