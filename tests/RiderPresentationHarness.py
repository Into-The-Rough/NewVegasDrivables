"""Replay the corrected rider stage against the three production presentation owners."""
from pathlib import Path
import argparse
import ast
import re
import subprocess
from RiderPresentationFixture import adapt, migrate
from SuspensionFixtureSchema import legacy_bank_schema
from TransitionFixtureSchema import legacy_transition_schema
from seated_rider_names import modernise

ROOT = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser()
parser.add_argument('--source', type=Path)
parser.add_argument('--native', action='store_true')
args = parser.parse_args()
WORK = ROOT / 'build/core_to_5000/rider_presentation/replay' / ('native' if args.native else 'host')
WORK.mkdir(parents=True, exist_ok=True)
old = modernise(subprocess.check_output(['git', 'show', '3e49cbee:Drivables.cpp'], cwd=ROOT, text=True))
new = legacy_transition_schema(legacy_bank_schema((args.source or ROOT / 'Drivables.cpp').read_text()))


def function(source, marker):
    start = source.index(marker);opening = source.index('{', start);depth = 1
    for end in range(opening + 1, len(source)):
        depth += (source[end] == '{') - (source[end] == '}')
        if not depth:
            return source[start:end + 1]
    raise AssertionError(marker)


tree = ast.parse((ROOT / 'tests/RiderLifetimeHarness.py').read_text())
fixture = next(ast.literal_eval(n.value) for n in tree.body if isinstance(n, ast.Assign)
               and any(isinstance(t, ast.Name) and t.id == 'fixture' for t in n.targets))
fixture = adapt(fixture)
fixture = '#include <cstring>\n#include <cstdarg>\n#include <string>\n' + fixture
fixture = fixture.replace('bool HkActive(){return false;}',
    'bool physical=false,exposed=false,bound=false,groundHit=false;float probeZ=0;bool filterShift=false;\n'
    'NiVector3 exposedPoint,teleported;CycleAnim::Signals cycleSignals;DeckAnim::Signals deckSignals;\n'
    'bool HkActive(){event(22);return physical;}')
fixture = fixture.replace('bool ExposedRiderPosition(PlayerCharacter*,TESObjectREFR*,NiVector3&){return false;}',
    'bool ExposedRiderPosition(PlayerCharacter*,TESObjectREFR*,NiVector3& out){event(23);out=exposedPoint;return exposed;}')
fixture = fixture.replace('bool BindVehicle(PlayerCharacter*,TESObjectREFR*,UInt32){return false;}',
    'bool BindVehicle(PlayerCharacter*,TESObjectREFR*,UInt32 id){event(24);calls.push_back((unsigned)id);return bound;}')
fixture = fixture.replace('constexpr UInt32 kFakeKeyJump=1,kFakeKeyBoost=2,kFakeKeyRight=3,kFakeKeyLeft=4,kFakeKeyBack=5,kFakeKeyForward=17,kFakeKeyCrouch=29;',
    'constexpr UInt32 kFakeKeyJump=1,kFakeKeyBoost=2,kFakeKeyRight=3,kFakeKeyLeft=4,kFakeKeyBack=5,kFakeKeyForward=6,kFakeKeyCrouch=7;')
fixture = fixture.replace('bool KeyHeld(UInt32 key){assert(key<256);return keys[key];}',
    'bool KeyHeld(UInt32 key){assert(key<256);calls.push_back(1000+(unsigned)key);return keys[key];}')
fixture = fixture.replace('default:assert(false);return false;}}}',
    'default:calls.push_back(2000+(unsigned)action);assert(false);return false;}}}')
fixture = fixture.replace('void TeleportActor(PlayerCharacter* pc,const NiVector3&){event(15,pc);}',
    'void TeleportActor(PlayerCharacter* pc,const NiVector3& position){teleported=position;event(15,pc);}')
fixture = fixture.replace('const Signals&,float){event(3,pc);}',
    'const Signals& sig,float){cycleSignals=sig;event(3,pc);}')
fixture = fixture.replace('const Signals&,float){event(2,pc);}',
    'const Signals& sig,float){deckSignals=sig;event(2,pc);}')
fixture = fixture.replace('*value=0;return value;',
    '*value=0x12340007;event(25);if(filterShift){s_lastCameraWorld.z+=10;player.worldFOV+=5;}return value;')
fixture = fixture.replace('bool ProbeGround(float,float,float,UInt32,float*,void*,void*,TESObjectREFR*,void*){return false;}',
    'bool ProbeGround(float x,float y,float z,UInt32 filter,float* out,void*,void*,TESObjectREFR* veh,void*){'
    'event(27);assert(filter==0x12340025&&veh==resolved);'
    'assert(x==s_lastCameraWorld.x&&y==s_lastCameraWorld.y&&z==s_lastCameraWorld.z);'
    '*out=probeZ;return groundHit;}')
# The old facade gets the same context only after the filter getter and coordinate reads.
fixture = fixture.replace('event(27);assert(filter', 'event(26);event(27);assert(filter')
fixture = fixture.replace('void Log(const char*,...){}',
    'std::vector<std::string> logs;void Log(const char* format,...){char buffer[512];va_list args;'
    'va_start(args,format);vsnprintf(buffer,sizeof(buffer),format,args);va_end(args);'
    'logs.emplace_back(buffer);event(28);}')
baseline = migrate(function(old, 'static bool PresentDrivingRider('))
for field, fake in [('keyForward', 'kFakeKeyForward'), ('keyBack', 'kFakeKeyBack'), ('keyLeft', 'kFakeKeyLeft'), ('keyRight', 'kFakeKeyRight'),
                    ('keyCrouch', 'kFakeKeyCrouch'), ('keyAction', 'kFakeKeyJump'), ('keyBoost', 'kFakeKeyBoost')]:
    baseline = baseline.replace('s_cfg.' + field, fake)
candidate = function(new, 'static bool PresentDrivingRider(')
#the per-second seat diagnostic is development logging the frozen baseline never had
candidate = re.sub(r'\n\t+static float s_seatLogTimer = 0;.*?\n\t\t\t\}\n', '\n', candidate, count=1, flags=re.S)
assert 'DrivingSeat::Place(' in candidate
fixture += '\nnamespace Frozen {\n' + baseline + '\n}\nnamespace Current {\n' + candidate + '\n}\n'
fixture += r'''
std::vector<unsigned> snapshot(){
 std::vector<unsigned> out=calls;
 auto number=[&](float value){unsigned bits;static_assert(sizeof(bits)==sizeof(value));memcpy(&bits,&value,4);out.push_back(bits);};
 for(float value:{bank.riderSeat.lift,bank.riderSeat.cameraOffset.x,bank.riderSeat.cameraOffset.y,
  bank.riderSeat.cameraOffset.z,bank.cyclePresentation.wheelieTime,teleported.x,teleported.y,teleported.z,
  cycleSignals.speedMS,cycleSignals.topSpeedMS,cycleSignals.steer,deckSignals.speedMS,deckSignals.kickPhase,
  deckSignals.steer,deckSignals.balanceStrain,s_lastCameraWorld.z,player.worldFOV})number(value);
 for(bool value:{cycleSignals.brake,cycleSignals.sprint,cycleSignals.wheelie,cycleSignals.jump,cycleSignals.airborne,
  deckSignals.kicking,deckSignals.brake,deckSignals.crouch,deckSignals.airborne,deckSignals.flipping,s_airborne})out.push_back(value);
 return out;
}
void prepare(unsigned i){
 bank=Bank();otherBank=Bank();s_cur=&bank;++s_cycleAPGeneration;PlayerCharacter::current=&player;
 resolved=&vehicle;vehicle.refID=77;vehicle.actor=true;vehicle.position={float(int(i%23)-11),float(i%29),float(i%113)};
 player.thirdPerson=i%3!=0;player.byte64C=i%5!=0;player.worldFOV=10+(i%151);
 s_cfg.bicycle=i%7!=0;s_cfg.riderViewModel=i%11!=0;s_cfg.deckPropulsion=i%4==0;
 s_cfg.motorcycle=i%13==0;s_cfg.actionWheelie=i%6!=0;s_cfg.riderBalanceHoldTime=i%2?1.5f:0;
 s_cfg.seat1stFwd=float(int(i%7)-3);s_cfg.seatFwdOffset=float(int(i%71)-35);
 s_cfg.seat1stZ=float(int(i%61)-30);s_cfg.seatZOffset=float(i%500);s_cfg.topSpeed=70.f*(i%17);
 for(unsigned j=0;j<256;++j)keys[j]=(i>>(j%13))&1;
 cycleActive=i%5!=0;deckActive=i%7!=0;s_aiDriving=i%17==0;s_dbDrawn=i%3==0;
 s_seatedRiderActive=false;s_heading=float(int(i%41)-20)*.15f;
 s_airborne=i%7==0;s_jumpGrace=(i%5)*.025f;s_boostActive=i%3==0;
 s_dynamics.forward=float(int(i%39)-19)*.25f;bank.cyclePresentation.wheelieTime=float(i%31)*.1f;
 bank.deck.velocity=float(int(i%47)-23);bank.deck.kickPhase=(i%11)*.1f;bank.deckFlipTime=i%3?.2f:0;
 s_riderBalance.overloadTime=(i%17)*.1f;s_landingGate.flight=i%8<3;
 s_hkProxyID=88;physical=i%2;exposed=i%3==0;bound=i%5!=0;exposedPoint={float(i%17),float(i%31),float(i%29)};
 DrivingCameraMotion::state.lookBack=i%3==0;s_lastCameraValid=i%5!=0;
 s_lastCameraWorld={float(i%13),float(i%19),float(int(i%31)-15)};
 s_lastCameraRotation={};s_lastCameraRotation.cr[0][0]=(i%8)*.25f;
 for(unsigned j=0;j<4;++j)s_fGndZ[j]=float(int((i+j)%17)-8);
 groundHit=i%3!=0;probeZ=float(int(i%17)-8);filterShift=i%11==0;
 static Interface testInterface;static Menu menu;ui=i%9?&testInterface:nullptr;
 testInterface.currentMode=i%7==0?257:i%3;menu.id=i%4;testInterface.activeMenu=i%3?&menu:nullptr;
 teleported={};cycleSignals={};deckSignals={};calls.clear();logs.clear();callback={};callbackAt=3;
 if(i%2)callback=[] {s_airborne=!s_airborne;};invalidated=false;stale=callbacks=0;
}
int main(){
 for(unsigned i=0;i<12000;++i){
  prepare(i);if(i%19==0)s_cycleJumpFired=true;
  DrivingFrame before{.005f*(1+i%9),&player,&vehicle,(Actor*)&vehicle};
  bool oldOkay=Frozen::PresentDrivingRider(before,0);auto expected=snapshot();auto expectedLogs=logs;
  prepare(i);if(i%19==0)CycleRiderPresentation::NotifyJump();
  DrivingFrame after{.005f*(1+i%9),&player,&vehicle,(Actor*)&vehicle};
  DrivingCameraMotion::placed=-1;
  bool newOkay=Current::PresentDrivingRider(after,0);
  //a placed player rider hands that placement's lift to the camera, an ai ride places none
  if(DrivingCameraMotion::placed!=(s_aiDriving?-1:bank.riderSeat.lift)){std::printf("FAIL seat lift frame %u\n",i);return 1;}
  if(oldOkay!=newOkay||expected!=snapshot()||expectedLogs!=logs){std::printf("FAIL rider frame %u\n",i);return 1;}
 }
 puts("RiderPresentation: 12000 exact stage/state/signal/native-order/log replays passed");
}
'''
cpp = WORK / 'rider.cpp'
cpp.write_text(fixture)
for name, flags in ([] if args.native else [('optimized', ['-O2']),
        ('sanitized', ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie'])]):
    exe = WORK / name
    subprocess.run(['g++', '-std=c++17', *flags, '-I', str(ROOT), str(cpp), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
if args.native:
    def windows(path):
        return subprocess.check_output(['wslpath', '-w', str(path)], text=True).strip()
    for name, flags in [('win32', ['/O2', '/fp:precise']), ('win32_rtc', ['/Od', '/RTC1'])]:
        exe = WORK / (name + '.exe');bat = WORK / (name + '.bat')
        command = subprocess.list2cmdline(['cl', '/nologo', '/std:c++17', '/EHsc', *flags,
            '/I' + windows(ROOT), windows(cpp), '/Fe:' + windows(exe)])
        bat.write_text('@echo off\ncall "C:\\Program Files\\Microsoft Visual Studio\\2022\\Community\\VC\\Auxiliary\\Build\\vcvars32.bat" >nul\n'
                       + command + '\nexit /b %errorlevel%\n')
        subprocess.run(['/mnt/c/Windows/System32/cmd.exe', '/c', windows(bat)], cwd=WORK, check=True)
        subprocess.run([str(exe)], check=True)
