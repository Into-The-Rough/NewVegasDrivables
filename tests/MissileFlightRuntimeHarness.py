"""Replay the complete flight owner against the separately fixed core baseline."""
import argparse
import ast
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
from core_inventory import inventory

BASELINE = '7582b791'


def revision(path):
    return subprocess.check_output(['git', 'show', BASELINE + ':' + path], cwd=ROOT, text=True)


def function(source, name):
    span = next(f for f in inventory(source)['functions'] if f['short'] == name)
    return '\n'.join(source.splitlines()[span['start'] - 1:span['end']]) + '\n'


def namespace(source, marker):
    start = source.index(marker)
    opening = source.index('{', start)
    end, depth = opening + 1, 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


def base_fixture():
    tree = ast.parse(revision('tests/HardpointRuntimeHarness.py'))
    fixture = next(ast.literal_eval(n.value) for n in tree.body if isinstance(n, ast.Assign)
                   and any(isinstance(t, ast.Name) and t.id == 'fixture' for t in n.targets))
    fixture = fixture.replace('#include <functional>', '#include <functional>\n#include <vector>\n#include <string>\n#include <cstdarg>')
    fixture = fixture.replace('using UInt32=uintptr_t;', r'''
#ifdef _MSC_VER
using UInt32=unsigned long;
#define STUB_THIS __fastcall
#define STUB_EDX ,void*
#define STUB_EDX_VALUE ,nullptr
#else
using UInt32=uintptr_t;
#define STUB_THIS
#define STUB_EDX
#define STUB_EDX_VALUE
#endif
using UInt8=unsigned char;
std::vector<std::string> events;
std::uint32_t FloatBits(float value){std::uint32_t bits;std::memcpy(&bits,&value,sizeof(bits));return bits;}
''')
    fixture = fixture.replace('#define __cdecl\n#define __thiscall',
                              '#ifndef _MSC_VER\n#define __cdecl\n#define __thiscall\n#endif')
    fixture = fixture.replace('auto* s_cur=&bank;', 'auto* s_cur=&bank;decltype(bank) otherBank;')
    fixture = fixture.replace('std::function<void()> onRemove;', 'std::function<void()> onRemove,onFire,onBackblast;bool failCreated=false;')
    fixture = fixture.replace('TESForm* LookupForm(UInt32 id){', 'TESForm* LookupForm(UInt32 id){events.push_back("lookup "+std::to_string(id));')
    fixture = fixture.replace('void Log(const char*,...){}', r'''
void Log(const char* format,...){char text[1024];va_list args;va_start(args,format);vsnprintf(text,sizeof(text),format,args);va_end(args);events.push_back(text);}
''')
    fixture = fixture.replace('void PlayOneShotVol(const char*,float){}',
                              'void PlayOneShotVol(const char* file,float v){Log("one %s %.5f",file,v);}')
    fixture = fixture.replace('void PlayAttachedVehicleSound(const char* path,float){',
                              'void PlayAttachedVehicleSound(const char* path,float v){Log("attached %s %.5f",path,v);')
    fixture = fixture.replace('void StartLoop3DAt(void*,const char*,float,const NiVector3&){}', '')
    fixture = fixture.replace('void StopLoopHandle(SoundHandle& h){',
                              'void StopLoopHandle(SoundHandle& h){Log("stop %u",h.soundKey);')
    fixture = fixture.replace('void SoundPosition(SoundHandle*,float,float,float){}',
                              'void STUB_THIS SoundPosition(SoundHandle* h STUB_EDX,float x,float y,float z){Log("position %u %.5f %.5f %.5f",h->soundKey,x,y,z);}')
    fixture = fixture.replace('void SoundVolume(SoundHandle*,float){}',
                              'void STUB_THIS SoundVolume(SoundHandle* h STUB_EDX,float v){Log("volume %u %.5f",h->soundKey,v);}')
    fixture = fixture.replace('constexpr uintptr_t kAddr_PlaceAtMe=0,kBackblastLow=1234;', r'''
TESObjectREFR effect;
TESObjectREFR* PlaceBackblast(TESObjectREFR*,TESForm*,UInt32,UInt32,UInt32,float){events.push_back("backblast");if(onBackblast)onBackblast();return &effect;}
const uintptr_t kAddr_PlaceAtMe=(uintptr_t)&PlaceBackblast,kBackblastLow=0xB60;
struct NiAVObject {struct {NiVector3 translate;} m_transformWorld;};
NiAVObject podNode;bool nodePresent=true,rootPresent=true;
UInt8* GetVehicleNode(TESObjectREFR*){events.push_back("node root");return rootPresent?(UInt8*)&podNode:nullptr;}
UInt8* ObjectByName(UInt8*,const char*){events.push_back("node name");return nodePresent?(UInt8*)&podNode:nullptr;}
const uintptr_t kAddr_GetObjectByName=(uintptr_t)&ObjectByName;
unsigned nextSound=1;
void StartLoop3DAt(SoundHandle* h,const char* file,float v,const NiVector3& p){Log("loop %s %.5f %.5f %.5f %.5f",file,v,p.x,p.y,p.z);h->soundKey=nextSound++;}
namespace Drivables::SoundPlayback {
void StartLoop3DAt(SoundHandle* h,const char* file,float v,const NiVector3& p){::StartLoop3DAt(h,file,v,p);}
void SetPosition(SoundHandle& h,const NiVector3& p){SoundPosition(&h STUB_EDX_VALUE,p.x,p.y,p.z);}
void SetVolume(SoundHandle& h,float v){SoundVolume(&h STUB_EDX_VALUE,v);}
float ListenerGain(float);
}
''')
    fixture = fixture.replace('float ListenerGain(float){return 1;}', 'float ListenerGain(float d){Log("gain %.5f",d);return d>1000?.25f:1;}\nfloat Drivables::SoundPlayback::ListenerGain(float d){return ::ListenerGain(d);}')
    fixture = fixture.replace('NiVector3 MissilePodPosition(TESObjectREFR* vehicle){return vehicle->position;}', '')
    fixture = fixture.replace('void Reset(const char*){active=false;}', 'void Reset(const char* why){Log("camera reset %s",why);active=false;}')
    fixture = fixture.replace('void OnLaunch(UInt32,ShipWeapons::Shot,float){++launches;}',
                              'void OnLaunch(UInt32 id,ShipWeapons::Shot shot,float chance){Log("camera %u %u %.5f",id,shot.serial,chance);++launches;}')
    fixture = fixture.replace('bool Position(Shot,NiVector3& p){p={0,0,100};return true;}bool TakeImpactCue(UInt32){return false;}',
                              'bool positionLive=true,impact=false;bool Position(Shot shot,NiVector3& p){Log("flight %u",shot.serial);p={float(shot.serial*100),0,100};return positionLive;}bool TakeImpactCue(UInt32){events.push_back("impact poll");bool result=impact;impact=false;return result;}')
    fixture = fixture.replace('++shots;return {UInt32(100+shots),UInt32(shots)};',
                              '++shots;Log("fire %u %u %.6f %.6f %.6f %u %.5f %.5f %.5f",weapon->refID,target,direction[0],direction[1],direction[2],options.overrideOrigin,options.origin.x,options.origin.y,options.origin.z);if(onFire)onFire();if(failCreated)return {};return {UInt32(100+shots),UInt32(shots)};')
    fixture += r'''
namespace DashboardRuntime {
void ResetWeapons(){events.push_back("dashboard reset");s_mslCue=nullptr;s_mslCueTimer=0;}
void MissileCue(const char* text,float t){Log("cue %s %.5f",text,t);s_mslCue=text;s_mslCueTimer=t;}
}
namespace Drivables::DrivingCameraMotion {
void WeaponImpulse(){s_landCamKick-=3.5f;s_camShakeZ+=4;s_camShakeX+=2;}
}
'''
    return fixture


baseline = revision('Drivables.cpp')
common = base_fixture()
common += function(baseline, 'CurrentShipPayload')
common += function(baseline, 'ShipPayloadWeapon')
old = common + function(baseline, 'MissilePodPosition')
for name in ('FireShipMissile', 'StopMissileFlights', 'UpdateMissileFlights'):
    old += function(baseline, name)
weapons = function(baseline, 'UpdateDrivingWeapons')
queue = namespace(weapons, 'if (fired && aimValid)')
queue = queue[queue.index('{') + 1:queue.rindex('}')]
old += 'void Queue(UInt32 hullID,UInt32 weaponID,UInt32 targetID,VertibirdHardpoints::Payload payload,const float* aim){' + queue + '}\n'
old += 'void Cancel(){s_missileRippleCount=0;}\n'
old += r'''
void Dump(){
 Log("state %.5f %u %u %u %u %u %u %.6f %.6f %.6f",s_missileRippleTimer,s_missileRippleTarget,s_missileRippleHull,s_missileRippleWeapon,s_missileRippleCount,s_missileRippleShot,s_missileRipplePayload,s_missileRippleDir[0],s_missileRippleDir[1],s_missileRippleDir[2]);
 Log("state bits %08X %08X %08X %08X",FloatBits(s_missileRippleTimer),FloatBits(s_missileRippleDir[0]),FloatBits(s_missileRippleDir[1]),FloatBits(s_missileRippleDir[2]));
 for(auto& f:s_missileFlights)Log("slot %u %u %u",f.shot.refID,f.shot.serial,f.loop.soundKey);
}
'''

parser = argparse.ArgumentParser()
parser.add_argument('--core', type=Path, default=ROOT / 'Drivables.cpp')
parser.add_argument('--native', action='store_true')
args = parser.parse_args()
core = args.core.read_text()
if '\tnamespace MissileRideAccess' not in core:
    raise RuntimeError('the selected core must contain the missile owner integration')
bridge = namespace(core, '\tnamespace MissileRideAccess')
owner = (ROOT / 'drivables/MissileFlightRuntime.cpp').read_text()
owner = '\n'.join(line for line in owner.splitlines() if not line.startswith('#include'))
new = common + '#include "drivables/MissileFlightRuntime.h"\n#include "drivables/MissileRideAccess.h"\n'
from MissileFlightRuntimeFixture import append_fov
new = append_fov(new, core)
#the sight owns the launch state, the fixture releases straight down from under the hull
bomb_sight = 'namespace BombSight{void Release(TESObjectREFR* v,NiVector3& o,float* d,float& s){o={v->position.x,v->position.y,v->position.z-30*v->scale};d[0]=d[1]=0;d[2]=-1;s=300;}void NoteRelease(UInt32){}}\n'
new += 'UInt32 SharedVehicleForm(UInt32 low){return low;}\nnamespace Drivables {\n' + bridge + '\n}\n' + bomb_sight + owner
new += r'''
bool FireShipMissile(TESObjectREFR* v,TESForm* w,const float* d,bool valid,UInt32 target,VertibirdHardpoints::Payload payload){return Drivables::MissileFlightRuntime::Fire(v,w,d,valid,target,payload);}
void StopMissileFlights(){MissileCamera::Reset("ride end or world reset");s_landingGearKeyPrev=false;Drivables::MissileFlightRuntime::Stop();}
bool UpdateMissileFlights(TESObjectREFR*& v,PlayerCharacter*& pc,float dt){return Drivables::MissileFlightRuntime::Update(v,pc,dt,CurrentShipPayload(),s_gunStowed,s_mountPhase!=0);}
void Queue(UInt32 hull,UInt32 weapon,UInt32 target,VertibirdHardpoints::Payload payload,const float* d){Drivables::MissileFlightRuntime::Queue(hull,weapon,target,payload,d);}
void Cancel(){Drivables::MissileFlightRuntime::CancelRipple();}
void Dump(){
 using namespace Drivables::MissileFlightRuntime;
 Log("state %.5f %u %u %u %u %u %u %.6f %.6f %.6f",s_rippleTimer,s_rippleTarget,s_rippleHull,s_rippleWeapon,s_rippleCount,s_rippleShot,s_ripplePayload,s_rippleDir[0],s_rippleDir[1],s_rippleDir[2]);
 Log("state bits %08X %08X %08X %08X",FloatBits(s_rippleTimer),FloatBits(s_rippleDir[0]),FloatBits(s_rippleDir[1]),FloatBits(s_rippleDir[2]));
 for(auto& f:s_flights)Log("slot %u %u %u",f.shot.refID,f.shot.serial,f.loop.soundKey);
}
'''
#the pre-rack owner already includes inherited bomb velocity and the current shared-form resolver
PAYLOAD_BASELINE = 'b9cfd6fe'
prior = subprocess.check_output(['git', 'show', PAYLOAD_BASELINE + ':drivables/MissileFlightRuntime.cpp'], cwd=ROOT, text=True)
prior = '\n'.join(line for line in prior.splitlines() if not line.startswith('#include'))
prior = prior.replace('bool valid, UInt32 targetID, VertibirdHardpoints::Payload payload)',
                      'bool valid, UInt32 targetID, VertibirdHardpoints::Payload payload, bool loadedBomb)')
old = new.replace(owner, prior)
new = '#define RACK_TEST\n#include <cassert>\n' + new
scenarios = r'''
int main(){
 TESObjectREFR bird,replacement;bird.refID=replacement.refID=77;bird.position={10,20,3000};bird.scale=2;
 TESForm guided,rocket,nuke,ammo,blast;guided.refID=2;rocket.refID=VertibirdHardpoints::kRocketWeapon;nuke.refID=VertibirdHardpoints::kNukeWeapon;ammo.refID=VertibirdHardpoints::kNukeAmmo;blast.refID=kBackblastLow;
 float aim[3]={.2f,.8f,.1f};unsigned scenario=0;
 auto reset=[&](){
  onFire={};onRemove={};onBackblast={};s_cur=&bank;++s_cycleAPGeneration;StopMissileFlights();
  s_cfg={};s_cfgGlobal={};s_playerSession={};s_gunStowed=personal=console=ConfigMenu::open=false;s_mountPhase=0;
  shots=removed=MissileCamera::launches=0;failAfter=1000;failCreated=false;ammunition=2;
  s_bounceVel=s_landCamKick=s_camShakeZ=s_camShakeX=s_fovPunch=0;
  ShipWeapons::targetLive=ShipWeapons::positionLive=true;ShipWeapons::impact=false;
  effect.position={};podNode.m_transformWorld.translate={20,40,600};nodePresent=rootPresent=true;nextSound=1;
  forms={{77,&bird},{2,&guided},{rocket.refID,&rocket},{nuke.refID,&nuke},{ammo.refID,&ammo},{blast.refID,&blast}};
  events.clear();Log("scenario %u",++scenario);
 };
 auto publish=[&](){Dump();Log("result %d %d %.5f %.5f %.5f %.5f %.5f %.5f %d",shots,removed,s_bounceVel,s_landCamKick,s_camShakeZ,s_camShakeX,s_fovPunch,effect.position.z,MissileCamera::launches);Log("aim bits %08X %08X %08X",FloatBits(lastDirection[0]),FloatBits(lastDirection[1]),FloatBits(lastDirection[2]));for(auto& e:events)std::puts(e.c_str());events.clear();};
 auto update=[&](float dt){TESObjectREFR* v=&bird;auto pc=PlayerCharacter::GetSingleton();Log("continue %d",UpdateMissileFlights(v,pc,dt));};
 for(unsigned payload=0;payload<3;++payload)for(unsigned target=0;target<2;++target){
  reset();s_cfg.vertibirdPayload=payload;auto p=CurrentShipPayload();auto w=forms[ShipPayloadWeapon(&bird,p)];
  Log("launch %d",FireShipMissile(&bird,w,aim,true,target?99:0,p));Queue(77,w->refID,target?99:0,p,aim);
  for(unsigned i=0;i<20;++i)update(.1f);publish();StopMissileFlights();publish();
 }
 for(unsigned cancel=0;cancel<9;++cancel){
  reset();s_cfg.vertibirdPayload=1;FireShipMissile(&bird,&rocket,aim,true,99,CurrentShipPayload());Queue(77,rocket.refID,99,CurrentShipPayload(),aim);
  if(cancel==0)ConfigMenu::open=true;if(cancel==1)s_cfg.vertibirdPayload=2;if(cancel==2)s_gunStowed=true;
  if(cancel==3)s_mountPhase=1;if(cancel==4)personal=true;if(cancel==5)ShipWeapons::targetLive=false;
  if(cancel==6)forms.erase(rocket.refID);if(cancel==7)failAfter=shots;if(cancel==8)Cancel();
  update(1);publish();
 }
 reset();for(unsigned i=0;i<18;++i)FireShipMissile(&bird,&guided,aim,true,0,VertibirdHardpoints::kGuided);
 update(.1f);ShipWeapons::impact=true;update(.1f);ShipWeapons::positionLive=false;update(.1f);publish();
 for(unsigned absent=0;absent<2;++absent){
  reset();nodePresent=false;if(absent)rootPresent=false;FireShipMissile(&bird,&guided,aim,true,0,VertibirdHardpoints::kGuided);publish();
 }
 for(unsigned edge=0;edge<3;++edge)for(unsigned kind=0;kind<5;++kind)for(unsigned failure=0;failure<2;++failure){
  reset();s_cfg.vertibirdPayload=edge==2?2:1;
  auto invalidate=[&](){if(kind==0)s_playerSession.driveActive=false;if(kind==1){++s_cycleAPGeneration;StopMissileFlights();Queue(77,rocket.refID,42,VertibirdHardpoints::kRockets,aim);}if(kind==2)s_cur=&otherBank;if(kind==3)s_playerSession.vehRefID=88;if(kind==4)forms[77]=&replacement;};
  if(edge==0)onFire=invalidate;if(edge==1)onBackblast=invalidate;if(edge==2)onRemove=invalidate;
  failCreated=failure;auto p=CurrentShipPayload();auto w=forms[ShipPayloadWeapon(&bird,p)];
  Log("launch %d",FireShipMissile(&bird,w,aim,true,0,p));publish();
 }
 reset();s_cfg.vertibirdPayload=1;Queue(77,rocket.refID,0,CurrentShipPayload(),aim);
 onFire=[&](){++s_cycleAPGeneration;StopMissileFlights();Queue(77,rocket.refID,42,VertibirdHardpoints::kRockets,aim);};
 update(1);publish();
#ifdef RACK_TEST
 reset();ammunition=0;onRemove=[](){assert(false);};
 assert(Drivables::MissileFlightRuntime::Fire(&bird,&nuke,aim,true,0,VertibirdHardpoints::kNuke,true));
 assert(shots==1&&removed==0&&lastDirection[2]==-1);
 reset();ammunition=0;assert(!Drivables::MissileFlightRuntime::Fire(&bird,&nuke,aim,true,0,VertibirdHardpoints::kNuke));assert(shots==0);
 reset();ammunition=0;failCreated=true;assert(!Drivables::MissileFlightRuntime::Fire(&bird,&nuke,aim,true,0,VertibirdHardpoints::kNuke,true));assert(removed==0);
#endif
}
'''

work = ROOT / 'build/core_to_5000/missile_owner'
if args.native:
    work.mkdir(parents=True, exist_ok=True)
with tempfile.TemporaryDirectory(prefix='drivables-missile-owner-', dir=work if args.native else None) as folder:
    folder = Path(folder)
    modes = ([('win32', ['/O2', '/fp:precise']), ('win32_rtc', ['/Od', '/RTC1'])]
             if args.native else
             [('optimized', ['-O2']), ('sanitized', ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie'])])
    for mode, flags in modes:
        outputs = []
        for name, code in [('baseline', old), ('owner', new)]:
            cpp = folder / (name + '.cpp')
            exe = folder / (name + '-' + mode + ('.exe' if args.native else ''))
            cpp.write_text(code + scenarios)
            if args.native:
                def windows(path):
                    return subprocess.check_output(['wslpath', '-w', str(path)], text=True).strip()

                bat = folder / (name + '-' + mode + '.bat')
                command = subprocess.list2cmdline(['cl', '/nologo', '/std:c++17', '/EHsc', *flags,
                                                 '/I' + windows(ROOT), windows(cpp), '/Fe:' + windows(exe)])
                bat.write_text('@echo off\ncall "C:\\Program Files\\Microsoft Visual Studio\\2022\\Community'
                               '\\VC\\Auxiliary\\Build\\vcvars32.bat" >nul\n' + command + '\nexit /b %errorlevel%\n')
                subprocess.run(['/mnt/c/Windows/System32/cmd.exe', '/c', windows(bat)], cwd=folder, check=True)
            else:
                subprocess.run(['g++', '-std=c++17', *flags, '-I', str(ROOT), str(cpp), '-o', str(exe)], check=True)
            outputs.append(subprocess.check_output([str(exe)]))
        if outputs[0] != outputs[1]:
            import difflib
            diff = ''.join(difflib.unified_diff(outputs[0].decode().splitlines(True), outputs[1].decode().splitlines(True), fromfile='baseline', tofile='owner'))
            raise AssertionError(diff[:12000])
        print(mode + ': exact native/event/state replay matches ' + PAYLOAD_BASELINE + ' (' + str(len(outputs[0].splitlines())) + ' records)')
