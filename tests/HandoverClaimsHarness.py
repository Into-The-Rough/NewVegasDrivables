"""A ride the player claimed from its npc: the handover is checked again when it fires, it lapses
when the player takes any other ride, and the mount approach that follows lands the player on
the ground at the standing point however far it had to close."""
import re
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
core = (root / 'Drivables.cpp').read_text()
entry = (root / 'drivables/RideEntry.cpp').read_text()
claims = (root / 'drivables/RideClaims.cpp').read_text()
strip = lambda text: '\n'.join(line for line in text.splitlines() if not line.startswith('#include'))


def block(source, signature):
    start = source.index(signature)
    brace = source.index('{', start)
    end, depth = brace + 1, 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


#the fire-time check runs before the teardown and gates both the mount and the rob
stop = block(core, 'static void StopAiRide(bool careen = false)')
assert stop.index('AiRideEnd::HandoverFires(AiRideEnd::ReadClaimant(handover))') < stop.index('StopDriving(')
assert 'careen && !fires' in stop and 'if (fires) HandRideToPlayer(handover, robbed);' in stop

#any ride the player starts drops the handovers pending elsewhere, after every refusal
begin = block(entry, 'void Begin(State& state, TESObjectREFR* veh, bool atDoor, bool prepared)')
drop = begin.index('RideClaims::DropHandovers(veh->refID);')
assert begin.index('Access::DeferAiHandover(veh, mountConfig)') < drop < begin.index('state.phase = 1;')
assert begin.count('return;', 0, drop) == begin.count('return;', 0, begin.index('state.phase = 1;'))

#both approach teleports land through the standing point helper
approach = block(entry, 'void UpdateApproach(State& state, float dt)')
assert approach.count('TeleportActor(pc, ApproachSpot(pc, mountRef,') == 2
assert 'spot.x = approachFeet.x' not in approach
spot = block(entry, 'static NiVector3 ApproachSpot(PlayerCharacter* pc, TESObjectREFR* mount, float arrive)')

#one side flag: the player's side rule is the shared one, the step off clip and the release placement
#both read the bank's flag, which the handover claim sets until the clip starts
assert 'AiRideEnd::PlayerMountsRight(Access::DefaultConfig().mountFromRight != 0,' in begin
seat = block(core, 'static void AiHorseSeatHold(UInt32 index, Actor* mount, float dt)\n\t{')
assert 'RideStopRuntime::Frame(index, dt);' in seat
stop = (root / 'drivables/RideStopRuntime.cpp').read_text()
assert 'HorseMount::AiBeginDismountClip(index, s_cur->aiMountRight)' in block(stop, 'static float BeginExitClip(uint32_t index, const RideStop::Plan& plan)')
assert re.sub(r'\s+', '', 'AiRideEnd::Place(npc, vehicle, s_cfg, s_prevPos, s_heading, s_cur->aiMountRight, s_cur->aiStop.clipSeconds > 0)') \
	in re.sub(r'\s+', '', core)
claim = block(core, 'static bool ClaimAiHandover()')
assert 'if (s_cfg.livingMount && s_cur->aiDismountStage < 2)' in claim
assert 's_cur->aiMountRight = AiRideEnd::HandoverStepOffRight(mount, s_cfg, s_cur->aiMountRight);' in claim
assert core.count('s_cur->aiMountRight =') == 2

#a claimed ride is nobody else's: every npc start asks NpcMayUse, the parked rider lets go when the
#player's mount begins, and the leftover sweep never deletes it mid claim
access = (root / 'drivables/VehicleAccess.cpp').read_text()
assert 'if (!vehicle || Fault(vehicle->refID) || RideClaims::PlayerClaims(vehicle->refID)) return false;' in block(access, 'bool NpcMayUse(')
brain = (root / 'drivables/RiderBrain.cpp').read_text()
assert block(brain, 'static bool TryMount(').index('VehicleAccess::NpcMayUse(veh, npc)') < block(brain, 'static bool TryMount(').index('StartRide(')
assert begin.index('RiderBrain::ForgetVehicle(veh->refID);') < begin.index('state.phase = 1;')
assert begin.index('RideClaims::DropHandovers(veh->refID);') < begin.index('RiderBrain::ForgetVehicle(veh->refID);')
leftovers = (root / 'drivables/TrafficLeftovers.cpp').read_text()
assert 'RideClaims::PlayerClaims(refID)' in block(leftovers, 'static bool InSession(UInt32 refID)')
assert 'bool HorseCareMounting(UInt32 refID)\n\t{\n\t\treturn refID && RideTransition::Requested(s_playerSession.transition, refID);' in core
assert 'AiRideEnd::StandHeight(pc, mount, spot.x, spot.y, approachFeet.z)' in spot

fixture = r'''
#include <cassert>
#include <cstdio>
#include <cmath>
using UInt32 = unsigned long;
namespace Drivables {
namespace HorseTakeover { UInt32 reserved=0; bool Reserved(UInt32 id){return id && id==reserved;} }
constexpr UInt32 kMaxAiSessions = 4;
struct VehicleSessionState { bool driving = false; UInt32 aiHandoverMountID = 0; bool aiHandoverRob = false; };
VehicleSessionState s_aiSessions[kMaxAiSessions];
template <class... A> void Log(const char*, A...) {}
UInt32 mounting = 0;
bool HorseCareMounting(UInt32 refID) { return refID && refID == mounting; }
}
struct NiVector3 { float x = 0, y = 0, z = 0; };
struct TESObjectREFR { NiVector3 position; };
struct PlayerCharacter : TESObjectREFR {};
NiVector3 approachFeet;
float groundAt = 0; unsigned probes = 0;
namespace Drivables::AiRideEnd {
float StandHeight(PlayerCharacter*, TESObjectREFR*, float, float, float z) { ++probes; return groundAt; }
}
using namespace Drivables;
'''

tests = r'''
int main()
{
	HorseTakeover::reserved=0x99;
	assert(RideClaims::HandoverPending(0x99) && RideClaims::PlayerClaims(0x99));
	HorseTakeover::reserved=0;
	s_aiSessions[0] = { true, 0x20, true };
	s_aiSessions[1] = { true, 0x21, false };
	assert(RideClaims::HandoverPending(0x20) && RideClaims::HandoverPending(0x21));
	assert(!RideClaims::HandoverPending(0x22) && !RideClaims::HandoverPending(0));
	//the ride being taken keeps its handover, every other lapses
	RideClaims::DropHandovers(0x21);
	assert(!s_aiSessions[0].aiHandoverMountID && !s_aiSessions[0].aiHandoverRob);
	assert(s_aiSessions[1].aiHandoverMountID == 0x21);
	RideClaims::DropHandovers(0);
	assert(!RideClaims::HandoverPending(0x21));
	//a bank that stopped driving holds no claim
	s_aiSessions[2] = { false, 0x30, false };
	assert(!RideClaims::HandoverPending(0x30));
	//the player's own transition claims its ride, a pending handover claims its ride
	s_aiSessions[3] = { true, 0x40, false };
	mounting = 0x41;
	assert(RideClaims::PlayerClaims(0x40) && RideClaims::PlayerClaims(0x41));
	assert(!RideClaims::PlayerClaims(0x30) && !RideClaims::PlayerClaims(0));
	mounting = 0; s_aiSessions[3] = {};
	assert(!RideClaims::PlayerClaims(0x40) && !RideClaims::PlayerClaims(0x41));

	//a long blocked walk lands on the ground under the standing point, up a slope or down it
	PlayerCharacter pc; pc.position = { 0, 0, 100 };
	approachFeet = { 1800, 600, 900 }; groundAt = 880;
	NiVector3 at = ApproachSpot(&pc, nullptr, 6.0f);
	assert(at.x == 1800 && at.y == 600 && at.z == 880 && probes == 1);
	pc.position = { 0, 0, 2000 }; groundAt = 860;
	at = ApproachSpot(&pc, nullptr, 6.0f);
	assert(at.z == 860 && probes == 2);
	//the last few units keep the player's own height, the turn on the spot never re-probes
	pc.position = { 1797, 601, 905 };
	at = ApproachSpot(&pc, nullptr, 6.0f);
	assert(at.x == 1800 && at.y == 600 && at.z == 905 && probes == 2);
	std::puts("handover claims: pending, player claims, dropped for another ride, grounded approach passed");
	return 0;
}
'''

with TemporaryDirectory(prefix='handover-claims-') as directory:
    path = Path(directory)
    code = fixture + strip(claims) + '\n' + spot + '\n' + tests
    (path / 'test.cpp').write_text(code)
    exe = path / 'test'
    subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Wno-unused-parameter', '-O1', '-I', str(root),
                    str(path / 'test.cpp'), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
assert 'RideClaims.cpp' in (root / 'DrivablesNVSE.vcxproj').read_text()
print('PASS handover claims')
