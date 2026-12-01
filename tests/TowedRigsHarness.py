"""towed rigs: an ai ride pulls its trailer from the same pair as the player, a rig's trailer is placed with its coupler on
the tug's hitch and couples once its hull is ready, the shafts-for-a-mount and lunette-for-a-hull rule picks the
trailer, and the debug couple and rig spawn commands sit in the debug build only."""
from pathlib import Path
from tempfile import TemporaryDirectory
import re
import subprocess

root = Path(__file__).resolve().parents[1]
read = lambda name: (root / name).read_text(encoding='utf-8')
squash = lambda text: re.sub(r'\s+', '', text)
core, registry, joint, rigs, main = (read(n) for n in ('Drivables.cpp', 'drivables/Trailer.cpp', 'drivables/TowJoint.cpp',
	'drivables/TowedRigs.cpp', 'main.cpp'))
commands, project, traffic = read('commands/TowCommands.cpp'), read('DrivablesNVSE.vcxproj'), read('drivables/Traffic.cpp')


def block(text, signature):
	start = text.index(signature)
	brace = text.index('{', start)
	end, depth = brace + 1, 1
	while depth:
		depth += (text[end] == '{') - (text[end] == '}')
		end += 1
	return squash(text[start:end])


for name in ('drivables\\TowedRigs.cpp', 'drivables\\TowedRigs.h', 'commands\\TowCommands.cpp'):
	assert name in project, name
#the ai car frame pulls its trailer where the player's frame runs the hitch
weapons = block(core, 'static bool UpdateDrivingWeapons(')
assert weapons.index('Trailer::UpdateDriving(veh,dt);') < weapons.index('}elseTrailer::Tow(veh,dt,fmaxf(s_actions.brake,s_actions.handbrake));')
#the ai mount frame pulls it once its rider sits, with the ride's own brake
mount = block(core, 'static void UpdateAiLivingMount(')
assert mount.index('AiNpcSeatFrame(mount,dt);') < mount.index('Trailer::Tow(mount,dt,') < mount.index('UpdateAiCombatSurrogate(')
tow = block(registry, 'void Tow(TESObjectREFR* vehicle, float dt, float brake)')
assert 'if(Engage(tug,trailer,dt))Pull(tug,trailer,dt,brake);' in tow and 'TrackMount(p->mount,vehicle,dt)' in tow
#a pair formed by a spawn is checked at the ball on its first ride frame, the player's own latch is not
assert 'p.relatchPending=verify;' in squash(registry)
assert 'Trailer::Couple(tug.ref->refID,trailer.ref->refID,closing,false)' in squash(read('drivables/TrailerHitching.cpp'))
#a rig's pair forms at once and lays its trailer before any joint runs, the player's latch engages at once
assert 'Trailer::Couple(tug->refID,trailer->refID,0,false,true)' in squash(rigs)
couple = block(registry, 'bool Couple(UInt32 tugRefID, UInt32 trailerRefID, float closing, bool verify, bool laying)')
assert 'p.laying=laying;' in couple and 'elseEngaged(tugRefID,trailerRefID,closing);' in couple
assert 'if(p.laying||!HitchedPair(p,tug,trailer,"driving"))returnfalse;' in squash(registry)
#a laying rig holds its horse and runs no joint
pair = block(registry, 'static void UpdatePair(UInt32 index, float dt)')
assert pair.index('if(p.laying){') < pair.index('HoldMount(tug);') < pair.index('return;}') < pair.index('HitchedPair(p,tug,trailer,"update")')
#a dead or disabled mount stops resolving as a tug and is gone, so its cart is released like a wreck's trailer
assert '||ref->GetDisabled()||((Actor*)ref)->GetDead())returnfalse;' in squash(joint)
assert 'ref->IsDeleted()||ref->GetDisabled()||(ref->IsActor()&&((Actor*)ref)->GetDead());' in squash(registry)
#the layout reads the tug as the joint resolves it, its hull configured and its hitch still, lays the trailer with its
#coupler on that hitch in height too, and engages only once the measured gap is inside the tolerance
advance = block(rigs, 'static bool Advance(Pending& p, float dt)')
hitch = block(rigs, 'static bool HitchOf(const Pending& p, TowJoint::Body& tug, TowJoint::Vec& hitch)')
assert 'OneBody::IsHull(p.tug)&&!OneBody::ReadyForDrive(p.tug)' in hitch and 'TowJoint::ResolveTug(p.tug,tug,Trailer::MountTrackFor(p.tug))' in hitch
assert 'hitch=tug.pose.Point(TowJoint::HitchLocal(*tug.profile));' in hitch
assert advance.index('OneBody::ReadyForDrive(p.trailer)') < advance.index('if(p.still<2)returntrue;') < advance.index('TowJoint::HitchGap(')
assert 'if(level<=kLayTolerance&&std::fabs(height)<=kLayTolerance){Trailer::Laid(p.tug);' in advance
assert advance.index('TowJoint::LayBehind(tug.pose,TowJoint::HitchLocal(*tug.profile),TowJoint::CouplerLocal(rc),') < advance.index('OneBody::Relocate(ref,at,heading,pitch,0);')
assert 'constexprfloatkLayTolerance=12.0f;' in squash(rigs)
#an ai ride never starts off stretched: a rig's tug is not ready while its trailer is laid out
ready = block(read('drivables/RideReadiness.cpp'), 'bool AiVehicleReady(TESObjectREFR* veh)')
assert '&&!Trailer::Laying(veh->refID);' in ready
assert 'TowedRigs::Update(dt);' in squash(traffic) and 'TowedRigs::Reset();' in squash(traffic)
#the debug commands register in the debug builds only, two slots from 0x40E9
gate = main[main.index('#if DRIVABLES_BUILD_MODE != 2'):main.index('#endif', main.index('#if DRIVABLES_BUILD_MODE != 2'))]
assert 'Drivables::RegisterTowCommands(nvse)' in gate
assert 'nvse->SetOpcodeBase(0x40E9);' in commands
assert squash(commands).index('RegisterCommand(&kCommandInfo_DrvCoupleTrailer)') < squash(commands).index('RegisterCommand(&kCommandInfo_DrvSpawnRig)')
#a traffic ride draws its trailer from the spawn, keeps it on its record, and leaves it with the tug wherever the ride ends
spawn = block(traffic, 'bool SpawnRide(const NiVector3& requested')
assert spawn.index('TrafficOwnership::Assign(veh,driver);') < spawn.index('UInt32trailerID=options&&options->trailer?TowedRigs::Attach(veh,options->trailer,heading,driver):0;')
assert spawn.index('TowedRigs::Attach(') < spawn.index('request.cruise=RideCruise(veh);') < spawn.index('StartRide(request,&error)')
assert spawn.index('if(!started){') < spawn.index('TowedRigs::Discard(trailerID);') < spawn.index('car.trailerID=trailerID;')
tracked = block(traffic, 'static void UpdateTracked(PlayerCharacter* pc)')
assert tracked.count('TowedRigs::Leave(car.trailerID,car.vehID,') == 3
assert tracked.index('TrafficLeftovers::Add(car.vehID,kind,true,driver?car.driverID:0);') < tracked.index('TowedRigs::Leave(car.trailerID,car.vehID,kind);')
assert 'if(car.trailerID)live.push_back({car.trailerID,TrafficLeftovers::kRetiree,1,now,car.vehID});' in block(traffic, 'void Save(NVSESerializationInterface* ser)')
leave = block(rigs, 'void Leave(UInt32 trailer, UInt32 tug, UInt8 kind)')
assert leave.index('VehicleAccess::IsRetained(trailer))return;') < leave.index('TrafficLeftovers::Add(trailer,')
assert 'Trailer::TrailerOf(tug)==trailer&&VehicleAccess::IsRetained(tug)' in leave
#the trailer belongs to the tug's rider like the tug, so taking from it is theft
assert 'if(owner)TrafficOwnership::Assign(trailer,owner);' in block(rigs, 'UInt32 Attach(TESObjectREFR* tug')
#a road group rolls its quest's trailer chance, its lead drawn from the pool's vehicles that can tow on a road that
#admits the rig as tug plus trailer with an all-bits test, the rig's length kept in its column and its road reserve
encounters = read('drivables/Encounters.cpp')
assert '"rTrailers","fTrailerChance"' in squash(encounters)
#the riders are placed one turn at a time, the lead's turn after the group's planning
fire = block(encounters, 'static UInt32 Fire(TESQuest* quest, Slot& slot') + block(encounters, 'static RiderOutcome SpawnRider(')
assert fire.index('Roll()<Num(quest,slot,vTrailerChance,0)') < fire.index('autotugs=TowedRigs::Tugs(leaders,trailersID);')
assert fire.index('if(towing)leaders=tugs;') < fire.index('PatrolRoads::Candidates(')
assert 'kRoadColumn*(count-1+kFollowerStepBacks+(towing?1:0))' in fire
assert 'admitted=PatrolRoads::Access(roadPoints[r]).AllowsAll(rig);' in fire
assert 'options.trailer=leaderVeh?nullptr:leadTrailer;' in fire
assert 'aheadRadius=!i&&leadTrailer?(std::max)(radius,TowedRigs::Reach(vehBase->refID,leadTrailer->refID)):radius;' in fire
#the lanes see a rig as a combination, as long as its trailer reaches, which never reverses or turns back
assert 'if(towing)returnKind::Combination;' in squash(read('dynamics/DriverModel.h'))
assert 'ride.kind=Lanes::KindOf(snapshot.halfWidth,snapshot.horse,snapshot.towing);' in squash(read('drivables/LaneRuntime.cpp'))
access = block(read('src/RoadTrafficAccess.cpp'), 'Snapshot Read(uint32_t vehicle)')
assert access.index('out.turnRadius=') < access.index('out.rear=std::fmax(out.rear,TowedRigs::Reach(out.base,')
#a rig at a halt may not ride back, its group ends the trip there
assert '&&!Trailer::TrailerOf(m.vehicle);' in squash(read('drivables/PatrolHalts.cpp'))
#one merchant group in ten draws its trailer, every population script declares the two variables
tool = squash(read('tools/add_population_records.py'))
assert '("DrvPopMerchantTrailers",["DrvTrailerM8A1","DrvCartWooden"])' in tool
assert '("ref","rTrailers"),("float","fTrailerChance")' in tool
assert '("rTrailers","DrvPopMerchantTrailers"),("fTrailerChance",0.1)]' in tool
opcodes = (root.parent / 'opcodes.txt').read_text(encoding='utf-8')
assert '0x40E9: DrivablesNVSE DrvCoupleTrailer' in opcodes and '0x40EA: DrivablesNVSE DrvSpawnRig' in opcodes

#a horse that loses its cart rides at its own pace again
assert 'if(car.trailerID&&!car.trailerLost&&Trailer::TrailerOf(car.vehID)!=car.trailerID){car.trailerLost=true;if(IsLivingMountActor(veh))SetRideCruise(car.vehID,RideCruise(veh));}' in tracked
#the debug rig takes an optional driver base and drives off once laid out
assert '{"driverbase",kParamType_AnyForm,1},' in squash(commands)
spawnrig = block(rigs, 'UInt32 SpawnRig(TESForm* tugBase, TESForm* trailerBase, TESForm* driverBase, const char** error)')
assert spawnrig.index('Attach(tug,trailerBase,heading,nullptr)') < spawnrig.index('AddDriver(tug,driverBase,&refusal)')
assert 'SetAngleZ(tug,0,0,heading);' in spawnrig

checks = r'''
#include "drivables/TowedRigs.h"
#include "drivables/TowJoint.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <initializer_list>
using namespace Drivables::TowedRigs;
int main() {
 //shafts take a living mount, a lunette a hull, and only a tug with a hitch draws a trailer
 assert(Fits(true, true, true, true) && Fits(true, false, true, false));
 assert(!Fits(true, false, true, true) && !Fits(true, true, true, false));
 assert(!Fits(false, false, true, false) && !Fits(true, false, false, false));
 //old rusty's ball 240 behind its datum, the m8a1's eye 157 ahead of its axle: the axle stands 397 behind the car
 assert(std::fabs(Offset(-240, 157) + 397) < 1e-3f);
 //a horse's harness 10 behind it, the cart's shafts bear 189 ahead of its axle
 assert(std::fabs(Offset(-10, 189) + 199) < 1e-3f);
 assert(std::fabs(Reach(-240, 157, 120) - 517) < 1e-3f);
 //a trailer laid behind a tug, rotated and moved anywhere and pitched on a slope, stands with its coupler on the hitch
 using namespace Drivables::TowJoint;
 struct Trailer { float cx, cz; } trailers[] = {{157, 57}, {189, 71}};
 struct Tug { Vec hitch; bool mount; } tugs[] = {{{-240, 0, 35}, false}, {{-410, 0, 70}, false}, {{-174, 0, 33}, false}, {{-10, 0, 70}, true}};
 for (const Tug& t : tugs)
  for (const Trailer& r : trailers)
   for (float heading : {0.0f, 1.22f, 2.07f, 3.23f, -2.5f})
    for (float slope : {0.0f, 0.38f, -0.25f, 0.13f}) {
      //the ground rises along +x at the slope, a hull sits pitched on it along its heading, a horse stands upright on it
      //the probe reaches only its window round the height it is asked from, as the game's ray does
      auto ground = [&](float x, float, float from, float& z) {
       z = 6300 + (x + 68000) * slope;
       return z <= from + kLayProbeAbove && z >= from - kLayProbeBelow;
      };
      float tugZ = 0, tilt = std::atan(slope * std::sin(heading));
      ground(-68689, 0, 0, tugZ);
      Pose tug = t.mount ? MountPose(-68689, -88050, tugZ, heading) : TrailerPose({-68689, -88050, tugZ}, heading, tilt);
      Vec origin;
      float faced = 0, pitch = 0;
      Vec coupler = {r.cx, 0, r.cz};
      assert(LayBehind(tug, t.hitch, coupler, 0.6f, ground, origin, faced, pitch));
      Pose laid = TrailerPose(origin, faced, pitch);
      float level = 99, height = 99;
      HitchGap(tug, t.hitch, laid, coupler, level, height);
      assert(level < 0.5f && std::fabs(height) < 0.5f);
      //its datum stands on the ground and its axis in line with the tug's
      float z = 0;
      ground(origin.x, origin.y, 0, z);
      assert(std::fabs(origin.z - z) < 1e-2f);
      Vec a = tug.Axis(0), b = laid.Axis(0);
      assert(std::fabs(std::atan2(a.x * b.y - a.y * b.x, a.x * b.x + a.y * b.y)) < 1e-3f);
     }
 //a horse's harness stands 70 above its hooves: the window round the hitch must reach the ground under the cart,
 //the old probe from 300 above the hitch reached only 350 down and stopped 20 short of it
 assert(70 - kLayProbeBelow < 0 && 70 + 300 - 350 > 0);
 //the refusal names the condition that refused
 {
  LayTrace trace;
  Pose horse = MountPose(52097, -111361, 12770, 3.83f);
  auto short_ = [](float, float, float from, float& z) { z = 12776; return z >= from + 300 - 350; };
  Vec o;
  float f = 0, p = 0;
  assert(!LayBehind(horse, {-10, 0, 70}, {189, 0, 71}, 0.6f, short_, o, f, p, &trace) && trace.refusal == LayRefusal::Ground);
  assert(std::fabs(trace.probeZ - 12840) < 1e-2f && std::fabs(trace.flat - 1) < 1e-4f);
  auto window = [](float, float, float from, float& z) { z = 12776; return z <= from + kLayProbeAbove && z >= from - kLayProbeBelow; };
  assert(LayBehind(horse, {-10, 0, 70}, {189, 0, 71}, 0.6f, window, o, f, p, &trace) && trace.refusal == LayRefusal::None);
  //the cart's datum stands 199 behind the horse along its heading, the actor faces its y column
  assert(std::fabs(o.x - (52097 - std::sin(3.83f) * 199)) < 2 && std::fabs(o.y - (-111361 - std::cos(3.83f) * 199)) < 2);
 }
 //a slope steeper than a seated hull takes, or no ground, lays nothing
 Pose flat = TrailerPose({0, 0, 0}, 0, 0);
 Vec origin;
 float faced = 0, pitch = 0;
 auto cliff = [](float, float, float, float& z) { z = -400; return true; };
 auto none = [](float, float, float, float&) { return false; };
 assert(!LayBehind(flat, {-240, 0, 35}, {157, 0, 57}, 0.6f, cliff, origin, faced, pitch));
 assert(!LayBehind(flat, {-240, 0, 35}, {157, 0, 57}, 0.6f, none, origin, faced, pitch));
 std::puts("towed rig contracts passed");
}
'''

with TemporaryDirectory() as tmp:
	cpp, exe = Path(tmp) / 'test.cpp', Path(tmp) / 'test'
	cpp.write_text(checks, encoding='utf-8')
	subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-O2', f'-I{root}', str(cpp), '-o', str(exe)], check=True)
	subprocess.run([str(exe)], check=True)
print('towed rigs PASS')
