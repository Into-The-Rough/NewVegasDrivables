"""Run the production launch and ripple bodies across native callback invalidation."""
import argparse
import ast
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
from core_inventory import inventory

parser = argparse.ArgumentParser()
parser.add_argument('--source', type=Path)
parser.add_argument('--revision')
args = parser.parse_args()
source = (args.source.read_text() if args.source else
          subprocess.check_output(['git', 'show', args.revision + ':Drivables.cpp'], cwd=ROOT, text=True)
          if args.revision else (ROOT / 'Drivables.cpp').read_text())
from DrivingWeaponsFixture import legacy_control_source
source = legacy_control_source(source)
spans = inventory(source)['functions']


def function(name):
    span = next(f for f in spans if f['short'] == name)
    return '\n'.join(source.splitlines()[span['start'] - 1:span['end']]) + '\n'


def block(text, marker):
    start = text.index(marker)
    opening = text.index('{', start)
    depth = 1
    end = opening + 1
    while depth:
        depth += (text[end] == '{') - (text[end] == '}')
        end += 1
    return text[start:end]


# Reuse the established native boundary doubles without running the other harness.
tree = ast.parse((ROOT / 'tests/HardpointRuntimeHarness.py').read_text())
fixture = next(ast.literal_eval(node.value) for node in tree.body
               if isinstance(node, ast.Assign)
               and any(isinstance(target, ast.Name) and target.id == 'fixture' for target in node.targets))
fixture = fixture.replace('std::function<void()> onRemove;',
                          'std::function<void()> onRemove, onFire, onBackblast; bool failCreated=false;')
if 's_cycleAPGeneration' not in fixture:
    fixture += 'unsigned s_cycleAPGeneration=0;\n'
fixture = fixture.replace('auto* s_cur=&bank;', 'auto* s_cur=&bank; decltype(bank) otherBank;')
fixture = fixture.replace('++shots;return {UInt32(100+shots),UInt32(shots)};',
                          '++shots;if(onFire)onFire();if(failCreated)return {};return {UInt32(100+shots),UInt32(shots)};')
fixture = fixture.replace('struct PlayerCharacter:TESObjectREFR{static PlayerCharacter* GetSingleton(){',
                          'struct PlayerCharacter:TESObjectREFR{inline static PlayerCharacter* current=nullptr;static PlayerCharacter* GetSingleton(){if(current)return current;')
fixture = fixture.replace('TESForm* LookupForm(UInt32 id){',
                          'unsigned lookupCalls=0;TESForm* LookupForm(UInt32 id){++lookupCalls;')
fixture = fixture.replace('constexpr uintptr_t kAddr_PlaceAtMe=0,kBackblastLow=1234;', r'''
TESObjectREFR effect;
TESObjectREFR* PlaceBackblast(TESObjectREFR*, TESForm*, UInt32, UInt32, UInt32, float) {
 if(onBackblast)onBackblast();return &effect;
}
const uintptr_t kAddr_PlaceAtMe=(uintptr_t)&PlaceBackblast,kBackblastLow=1234;
''')
fixture += r'''
namespace DashboardRuntime {
void ResetWeapons(){s_mslCue=nullptr;s_mslCueTimer=0;}
void MissileCue(const char* text,float time){s_mslCue=text;s_mslCueTimer=time;}
}
unsigned towCalls=0,continuations=0;
PlayerCharacter* lastStagePlayer=nullptr;
PlayerCharacter* lastFramePlayer=nullptr;
namespace Trailer{void UpdateDriving(TESObjectREFR*,float){++towCalls;}}
'''
if 'DrivingCameraMotion::WeaponImpulse()' in source:
    camera = (ROOT / 'camera/DrivingCameraMotion.cpp').read_text()
    start = camera.index('void WeaponImpulse()')
    end = camera.index('\n\t}', start) + len('\n\t}')
    fixture += '\nusing UInt8 = unsigned char;\n' + (ROOT / 'camera/DrivingCameraMotion.h').read_text().replace('#pragma once', '').replace('#include "', '#include "camera/')
    fixture += '\nnamespace Drivables::DrivingCameraMotion { static State s_state;\n' + camera[start:end] + '\n}\n'
    fixture += 'namespace DrivingCameraMotion = Drivables::DrivingCameraMotion;\n'
    fixture += '#define s_landCamKick Drivables::DrivingCameraMotion::s_state.landingKick\n'
    fixture += '#define s_camShakeZ Drivables::DrivingCameraMotion::s_state.shakeZ\n'
    fixture += '#define s_camShakeX Drivables::DrivingCameraMotion::s_state.shakeX\n'

for name in ('CurrentShipPayload', 'PayloadStores', 'PayloadFitted', 'ShipPayloadWeapon'):
    fixture += function(name)
if '\tnamespace MissileRideAccess' in source:
    from MissileFlightRuntimeFixture import append_owner
    fixture = append_owner(fixture, source)
    fixture += 'namespace MissileRideAccess = Drivables::MissileRideAccess;\n'
else:
    for name in ('FireShipMissile', 'StopMissileFlights', 'UpdateMissileFlights'):
        fixture += function(name)
weapons = function('UpdateDrivingWeapons')
fixture += block(source, '\tstruct DrivingFrame') + ';\n'
bindings = weapons[weapons.index('{') + 1:weapons.index('\t\t//fixed forward gun')]
fixture += 'bool TriggerStage(DrivingFrame& frame){' + bindings + 'bool mslPress=true;\n'
fixture += block(weapons, '\t\tif (mslPress &&') + '\nlastStagePlayer=pc;return true;\n}\n'
fixture += r'''
bool Trigger(TESObjectREFR* veh){
 DrivingFrame frame{1,PlayerCharacter::GetSingleton(),veh};
 bool result=TriggerStage(frame);lastFramePlayer=frame.player;return result;
}
'''
begin = weapons.index('\n', weapons.index('UpdateDriveByFire(pc, dt, false);')) + 1
end = weapons.index('\n', weapons.index('Trailer::UpdateDriving(veh, dt);', begin))
fixture += 'bool ContinueStage(DrivingFrame& frame){' + bindings
fixture += weapons[begin:end] + '\nlastStagePlayer=pc;++continuations;return true;}\n'
fixture += r'''
bool ContinueWeapons(TESObjectREFR* veh,float dt){
 DrivingFrame frame{dt,PlayerCharacter::GetSingleton(),veh};
 bool result=ContinueStage(frame);lastFramePlayer=frame.player;return result;
}
'''
fixture += r'''
unsigned failures=0,checks=0;
void Check(bool pass,const char* name){++checks;if(!pass)++failures;std::printf("%s %s\n",pass?"PASS":"FAIL",name);}
int main(){
 TESObjectREFR bird,replacement;bird.refID=replacement.refID=77;bird.position={10,20,3000};bird.scale=2;
 TESForm guided,rocket,nuke,ammo,blast;guided.refID=2;rocket.refID=VertibirdHardpoints::kRocketWeapon;
 nuke.refID=VertibirdHardpoints::kNukeWeapon;ammo.refID=VertibirdHardpoints::kNukeAmmo;blast.refID=kBackblastLow;
 auto reset=[&](){
  onFire={};onRemove={};onBackblast={};s_cur=&bank;++s_cycleAPGeneration;failCreated=false;
  PlayerCharacter::current=nullptr;lastStagePlayer=nullptr;
  StopMissileFlights();s_cfg={};s_cfgGlobal={};s_playerSession={};
  s_gunStowed=personal=console=ConfigMenu::open=RaceWeapons::blocked=false;s_mountPhase=0;
  s_missileTimer=0;shots=removed=MissileCamera::launches=0;failAfter=1000;ammunition=2;
  s_bounceVel=s_landCamKick=s_camShakeZ=s_camShakeX=s_fovPunch=0;towCalls=continuations=0;
  ThermalView::locked=false;ShipWeapons::targetLive=true;effect.position={};
  forms={{77,&bird},{2,&guided},{rocket.refID,&rocket},{nuke.refID,&nuke},{ammo.refID,&ammo}};
 };
 auto invalidate=[&](unsigned kind){
  if(kind==0){s_playerSession.driveActive=false;StopMissileFlights();}
  if(kind==1){++s_cycleAPGeneration;StopMissileFlights();s_playerSession={};s_missileRippleCount=9;}
  if(kind==2){s_cur=&otherBank;}
  if(kind==3){s_playerSession.vehRefID=88;}
  if(kind==4){forms[77]=&replacement;}
 };
 reset();s_cfg.vertibirdPayload=VertibirdHardpoints::kRockets;
 Check(Trigger(&bird)&&shots==1&&s_missileRippleCount==5&&s_missileTimer==4,"normal trigger publishes original cooldown and ripple");
 Check(ContinueWeapons(&bird,1)&&shots==2&&towCalls==1&&continuations==1&&s_missileRippleCount==4,"normal ripple continues to tow and later stages");
 failAfter=shots;
 Check(ContinueWeapons(&bird,1)&&shots==2&&!s_missileRippleCount&&towCalls==2,"benign native launch failure cancels burst and permits later stages");
 reset();lookupCalls=0;
 Check(ContinueWeapons(&bird,1)&&lookupCalls==0,"no-launch frame adds no vehicle lookup");
 PlayerCharacter refreshedPlayer;
 reset();s_cfg.vertibirdPayload=VertibirdHardpoints::kNuke;
 onRemove=[&](){PlayerCharacter::current=&refreshedPlayer;};
 Check(Trigger(&bird)&&lastStagePlayer==&refreshedPlayer&&lastFramePlayer==&refreshedPlayer,
  "initial bomb refreshes player for this and later frame stages after ammo callback");
 reset();s_cfg.vertibirdPayload=VertibirdHardpoints::kRockets;Trigger(&bird);
 onFire=[&](){PlayerCharacter::current=&refreshedPlayer;};
 Check(ContinueWeapons(&bird,1)&&lastStagePlayer==&refreshedPlayer&&lastFramePlayer==&refreshedPlayer,
  "ripple refreshes player for this and later frame stages");
 for(unsigned kind=0;kind<5;++kind){
  reset();s_cfg.vertibirdPayload=VertibirdHardpoints::kRockets;onFire=[&](){invalidate(kind);};
  bool allowed=Trigger(&bird);
  Check(!allowed&&s_missileTimer==0&&s_bounceVel==0,"initial native creation invalidation aborts before recoil and queue publication");
  if(kind==1)Check(s_missileRippleCount==9,"initial launch cannot overwrite a new ride's queued stores");
  reset();s_cfg.vertibirdPayload=VertibirdHardpoints::kRockets;Trigger(&bird);float bounce=s_bounceVel;
  onFire=[&](){invalidate(kind);};
  allowed=ContinueWeapons(&bird,1);
  Check(!allowed&&!towCalls&&!continuations&&s_bounceVel==bounce,"ripple callback invalidation aborts the production continuation before tow");
  if(kind==1)Check(s_missileRippleCount==9,"old ripple cannot clear a new ride's queued stores");
  reset();s_cfg.vertibirdPayload=VertibirdHardpoints::kRockets;Trigger(&bird);
  failCreated=true;onFire=[&](){invalidate(kind);};
  allowed=ContinueWeapons(&bird,1);
  Check(!allowed&&!towCalls&&!continuations,"failed projectile creation still aborts invalidated ripple continuation");
  if(kind==1)Check(s_missileRippleCount==9,"failed old launch cannot clear new ride stores");
  reset();s_cfg.vertibirdPayload=VertibirdHardpoints::kNuke;onRemove=[&](){invalidate(kind);};
  allowed=Trigger(&bird);
  Check(!allowed&&shots==1&&removed==1&&s_missileTimer==0,"post-ammo callback invalidation aborts cooldown publication");
  reset();s_cfg.vertibirdPayload=VertibirdHardpoints::kRockets;forms[blast.refID]=&blast;
  onBackblast=[&](){invalidate(kind);};
  allowed=Trigger(&bird);
  Check(!allowed&&s_bounceVel==0&&effect.position.z==0&&s_missileTimer==0,"backblast callback invalidation aborts before effect and recoil writes");
 }
 reset();s_cfg.vertibirdPayload=VertibirdHardpoints::kNuke;
 Check(Trigger(&bird)&&shots==1&&removed==1&&ammunition==1&&s_missileTimer==12&&!s_missileRippleCount,
  "normal bomb still removes exactly one round and applies its original cooldown");
 std::printf("MissileLifetime: %u checks, %u failures\n",checks,failures);
 return failures?1:0;
}
'''
with tempfile.TemporaryDirectory(prefix='drivables-missile-lifetime-') as folder:
    cpp = Path(folder) / 'fixture.cpp'
    cpp.write_text(fixture)
    for mode, flags in [('optimized', ['-O2']), ('sanitized', ['-O1', '-g', '-fsanitize=address,undefined',
                                                        '-fno-omit-frame-pointer', '-no-pie'])]:
        binary = Path(folder) / mode
        subprocess.run(['g++', '-std=c++17', *flags, '-I', str(ROOT), str(cpp), '-o', str(binary)], check=True)
        subprocess.run([str(binary)], check=True)
