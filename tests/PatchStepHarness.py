"""Replay the production solver/publication tail before and after extraction."""
from pathlib import Path
import re
import subprocess
from seated_rider_names import modernise

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT / 'build/patch_step'
WORK.mkdir(parents=True, exist_ok=True)
BASELINE = '56d38ace'


def tail(source):
    marker = '\t\treturn DrivetrainRuntime::Step(' if 'DrivetrainRuntime::Step(' in source else '\t\tUInt8 oldGear'
    start = source.index(marker, source.index('static bool StepPatchDynamics('))
    end = source.index('\n\t}', start)
    return source[start:end]


core = (ROOT / 'dynamics/DynamicsCore.h').read_text()


def compare_fields(kind, path=''):
    start = core.index(f'\tstruct {kind}\n')
    body = core[core.index('{', start) + 1:core.index('\n\t};', start)]
    checks = []
    for line in body.splitlines():
        if not line.strip() or line.strip().startswith('//'):
            continue
        match = re.fullmatch(r'\s*([\w:]+) (\w+)(?:\[(\w+)\])?(?: = [^;]*)?;(?:\s*//.*)?', line)
        assert match, line
        field_type, name, count = match.groups()
        field = path + name
        if field_type in ('float', 'bool', 'std::uint32_t', 'std::int32_t'):
            checks.append(f'assert(!std::memcmp(&a.{field}, &b.{field}, sizeof(a.{field})));')
        elif count:
            assert count == 'kPatchCount'
            for index in range(4):
                checks.extend(compare_fields(field_type, f'{field}[{index}].'))
        else:
            checks.extend(compare_fields(field_type, field + '.'))
    return checks


baseline = modernise(subprocess.check_output(['git', 'show', f'{BASELINE}:Drivables.cpp'], cwd=ROOT, text=True))
current = (ROOT / 'Drivables.cpp').read_text()
include = '#include "dynamics/PatchDynamicsStep.h"\n' if (ROOT / 'dynamics/PatchDynamicsStep.h').exists() else ''
source = include + r'''
#include "dynamics/DynamicsCore.h"
#include "drivables/DrivetrainRuntime.h"
#include "drivables/PlanarMotionRuntime.h"
#include <cassert>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <limits>
#include <string>
#include <vector>
using namespace DrivingDynamics;
using UInt8=unsigned char; using UInt32=unsigned long;using SInt32=signed long;
#include "audio/VehicleAudioFrame.h"
namespace VehicleAudioFrame=Drivables::VehicleAudioFrame;
namespace DrivetrainRuntime=Drivables::DrivetrainRuntime;
namespace PlanarMotionRuntime=Drivables::PlanarMotionRuntime;
struct Bank {
 State dynamics;
 DrivetrainRuntime::State drivetrain;
 struct {VehicleAudioFrame::State frame;} audio;
 float fSpeedAlpha=0;PlanarMotionRuntime::State planarMotion;
 bool profile=false,mutateOnNotify=false;
 Drivables::Config cfg;
 Bank(){drivetrain.rpm=777;drivetrain.clutch=.4f;drivetrain.driveWheelMS=3;drivetrain.torqueNorm=.75f;planarMotion.speed=100;std::strcpy(cfg.sndClutch,"clutch");}
};
Bank* s_cur;
std::vector<std::string> events;
unsigned notifications=0,sounds=0,resets=0,comparisons=0;
#define s_dynamics s_cur->dynamics
#define s_rpm s_cur->drivetrain.rpm
#define s_gear s_cur->drivetrain.gear
#define s_clutch s_cur->drivetrain.clutch
#define s_driveWheelMS s_cur->drivetrain.driveWheelMS
#define s_torqueNorm s_cur->drivetrain.torqueNorm
#define s_prevShiftTimer s_cur->audio.frame.prevShiftTimer
#define s_prevDirection s_cur->audio.frame.prevDirection
#define s_shiftStartPending s_cur->audio.frame.shiftStartPending
#define s_shiftReversalPending s_cur->audio.frame.shiftReversalPending
#define s_fSpeedAlpha s_cur->fSpeedAlpha
#define s_speed s_cur->planarMotion.speed
#define s_cfg s_cur->cfg
constexpr float kClutchVolume=VehicleAudioFrame::kClutchVolume;
std::uint32_t Bits(float f){std::uint32_t bits;std::memcpy(&bits,&f,sizeof(bits));return bits;}
void Trace(const char* event) {
 char text[256];
 std::snprintf(text,sizeof(text),"%s:%u:%x:%x:%x:%x:%x:%d:%d:%d",event,unsigned(s_gear),
  Bits(s_rpm),Bits(s_clutch),Bits(s_driveWheelMS),Bits(s_torqueNorm),Bits(s_prevShiftTimer),
  int(s_prevDirection),s_shiftStartPending,s_shiftReversalPending);
 events.emplace_back(text);
}
void NotifySeatedRiderGear(){++notifications;Trace("notify");if(s_cur->mutateOnNotify)s_cur->audio.frame.dismountAudioStarted=true;}
bool ProfileAudio(){Trace("profile");return s_cur->profile;}
void PlayAttachedVehicleSound(const char* file,float volume){assert(!std::strcmp(file,"clutch")&&volume==kClutchVolume);++sounds;Trace("sound");}
const char* ShiftReasonName(UInt32){return "reason";}
namespace Drivables::DynamicsDiagnostics {using ::ShiftReasonName;}
namespace DynamicsDiagnostics=Drivables::DynamicsDiagnostics;
void Log(const char* format,...) {
 char text[256];va_list args;va_start(args,format);std::vsnprintf(text,sizeof(text),format,args);va_end(args);
 events.emplace_back(text);Trace("log");
}
'''
frame_owner = (ROOT / 'audio/VehicleAudioFrame.cpp').read_text()
start = frame_owner.index('\tvoid ObserveShift(')
end = frame_owner.index('\n\t}', start) + len('\n\t}')
source += '\nnamespace Drivables::VehicleAudioFrame {\n' + frame_owner[start:end] + '\n}\n'
source += '\nnamespace Drivables {void PlayAttachedVehicleSound(const char* p,float v){::PlayAttachedVehicleSound(p,v);}}\n'
source += '\n'.join(line for line in (ROOT/'drivables/DrivetrainRuntime.cpp').read_text().splitlines() if not line.startswith('#include')) + '\n'
baseline = baseline.replace('s_cur->dismountAudioStarted', 's_cur->audio.frame.dismountAudioStarted')
for name, text in [('Before', baseline), ('After', current)]:
    source += f'bool {name}(const Parameters& p,const FrameInput& input,float forward,float left) {{\n{tail(text)}\n}}\n'
source += 'void CompareState(const State& a,const State& b) {\n' + '\n'.join(compare_fields('State')) + '\n}\n'
source += r'''
void CompareBank(const Bank& a,const Bank& b) {
 CompareState(a.dynamics,b.dynamics);
 assert(Bits(a.drivetrain.rpm)==Bits(b.drivetrain.rpm) && a.drivetrain.gear==b.drivetrain.gear && Bits(a.drivetrain.clutch)==Bits(b.drivetrain.clutch));
 assert(Bits(a.drivetrain.driveWheelMS)==Bits(b.drivetrain.driveWheelMS) && Bits(a.drivetrain.torqueNorm)==Bits(b.drivetrain.torqueNorm));
 assert(Bits(a.audio.frame.prevShiftTimer)==Bits(b.audio.frame.prevShiftTimer) && a.audio.frame.prevDirection==b.audio.frame.prevDirection);
 assert(a.audio.frame.shiftStartPending==b.audio.frame.shiftStartPending && a.audio.frame.shiftReversalPending==b.audio.frame.shiftReversalPending);
 assert(a.audio.frame.dismountAudioStarted==b.audio.frame.dismountAudioStarted);
}
bool Compare(Bank& bank,const Parameters& p,const FrameInput& input) {
 Bank old=bank,now=bank;
 const float forward=bank.dynamics.forward,left=bank.dynamics.left;
 old.fSpeedAlpha=now.fSpeedAlpha=-bank.dynamics.yawRate;
 s_cur=&old;events.clear();const bool oldOK=Before(p,input,forward,left);const auto oldEvents=events;
 s_cur=&now;events.clear();const bool newOK=After(p,input,forward,left);
 assert(oldOK==newOK && events==oldEvents);CompareBank(old,now);
 if(!newOK){++resets;assert(Bits(now.drivetrain.torqueNorm)==Bits(bank.drivetrain.torqueNorm));
  assert(now.audio.frame.prevShiftTimer==bank.audio.frame.prevShiftTimer && now.audio.frame.prevDirection==bank.audio.frame.prevDirection);
  assert(now.audio.frame.shiftStartPending==bank.audio.frame.shiftStartPending && now.audio.frame.shiftReversalPending==bank.audio.frame.shiftReversalPending);
  assert(now.drivetrain.gear==1 && now.drivetrain.rpm==p.engineIdleRPM && now.drivetrain.clutch==.12f);
  assert(now.dynamics.forward==forward && now.dynamics.left==left && now.dynamics.yawRate==bank.dynamics.yawRate);
 }
 bank=now;s_cur=nullptr;++comparisons;return newOK;
}
int main() {
 for(unsigned mode=0;mode<6;++mode) for(int hz:{30,60,144}) {
  Parameters p;p.bicycle=mode==1||mode==2;p.motorcycle=mode==2;p.differentialSteering=mode==3;
  if(p.bicycle){p.mass=mode==1?100.f:300.f;p.engineTorque=mode==1?30.f:100.f;}
  Bank bank;bank.cfg.bicycle=p.bicycle;bank.cfg.motorcycle=p.motorcycle;Reset(bank.dynamics,p);
  bank.dynamics.forward=12;bank.dynamics.left=.3f;bank.dynamics.yawRate=.1f;
  for(int frame=0;frame<hz*8;++frame) {
   FrameInput input;input.dt=1.f/hz;input.integrate=true;input.drivetrain=mode!=4;
   input.engineOn=mode!=5;input.throttle=frame<hz*4?.8f:0;input.brake=frame>=hz*4?.4f:0;
   input.positivePowerAllowed=input.throttle>0;input.driveDirection=1;
   input.steering=frame<hz*2?.1f:-.1f;input.differentialSteering=.2f;
   input.motorcycleRiderCommand=.3f;input.motorcycleLateralG=.4f;
   input.loadTargetLong=bank.dynamics.contactAccelerationLong;input.loadTargetLat=bank.dynamics.contactAccelerationLat;
   bank.dynamics.heading=bank.dynamics.positionX=bank.dynamics.positionY=0;
   for(int w=0;w<4;++w){input.supported[w]=input.hit[w]=true;input.support[w]=1;input.surfaceFriction[w]=.9f;input.freeRolling[w]=true;}
   assert(Compare(bank,p,input));
  }
 }
 //zero-dt solver success isolates publication and every audio/shift gate
 for(unsigned flags=0;flags<256;++flags) for(unsigned gear:{0u,1u,2u,6u,257u}) {
  Parameters p;p.bicycle=flags&1;p.motorcycle=flags&2;p.engineTorque=(flags&4)?0:300;
  Bank bank;Reset(bank.dynamics,p);bank.cfg.bicycle=p.bicycle;bank.cfg.motorcycle=p.motorcycle;
  bank.profile=flags&8;bank.audio.frame.dismountAudioStarted=flags&16;bank.mutateOnNotify=flags&32;
  bank.audio.frame.shiftStartPending=flags&64;bank.audio.frame.shiftReversalPending=flags&128;
  bank.dynamics.gear=gear;bank.dynamics.engineOmega=200;bank.dynamics.clutch=.7f;
  bank.dynamics.patch[2].wheelOmega=10;bank.dynamics.patch[3].wheelOmega=30;
  bank.dynamics.engineOutputTorque=75;bank.dynamics.direction=-1;bank.dynamics.shiftTimer=.2f;
  FrameInput input;assert(Compare(bank,p,input));
  assert(bank.drivetrain.gear==UInt8(gear) && bank.audio.frame.shiftStartPending && bank.audio.frame.shiftReversalPending);
  assert(bank.drivetrain.driveWheelMS==(p.bicycle?10.f:20.f)*p.wheelRadiusR);
  assert(bank.drivetrain.torqueNorm==(p.engineTorque>0?75.f/p.engineTorque:0));
 }
 //failure must retain publication history while resetting the solver itself
 for(unsigned flags=0;flags<16;++flags) for(float dt:{1.f/30,1.f/60,1.f/144}) {
  Parameters p;Bank bank;Reset(bank.dynamics,p);
  bank.dynamics.forward=7;bank.dynamics.left=-2;bank.dynamics.yawRate=.3f;
  bank.dynamics.engineOmega=std::numeric_limits<float>::quiet_NaN();bank.dynamics.nanCount=11;
  bank.audio.frame.prevShiftTimer=(flags&1)?.1f:0;bank.audio.frame.prevDirection=(flags&2)?-1:1;
  bank.audio.frame.shiftStartPending=flags&4;bank.audio.frame.shiftReversalPending=flags&8;
  FrameInput input;input.dt=dt;
  assert(!Compare(bank,p,input));assert(bank.dynamics.nanCount==0);
  assert(events.size()==2 && events[0]=="dyn: solver reset, invalid output 12");
 }
 assert(notifications>0 && sounds>0 && resets==48);
 std::printf("patch step: %u production comparisons, %u recovery cases, callback/order checks passed\n",comparisons,resets);
}
'''
cpp = WORK / 'main.cpp'
cpp.write_text(source)
for name, flags in [('optimized', ['-O2']), ('sanitized', ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie'])]:
    exe = WORK / name
    subprocess.run(['g++', '-std=c++17', *flags, '-I', str(ROOT), str(cpp), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
