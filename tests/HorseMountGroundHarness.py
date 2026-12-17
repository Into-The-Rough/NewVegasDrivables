"""Production standing/riding transform handoff on continuous ground planes."""
import ast
import argparse
from pathlib import Path
import os
import subprocess
from tempfile import TemporaryDirectory

root = Path(__file__).resolve().parents[1]
path = root / 'tests/HorseStandingGroundHarness.py'
tree = ast.parse(path.read_text())
cut = next(i for i, n in enumerate(tree.body) if isinstance(n, ast.Assign)
           and any(isinstance(t, ast.Name) and t.id == 'source' for t in n.targets))
shared = {'__file__': str(path)}
exec(compile(ast.Module(body=tree.body[:cut], type_ignores=[]), str(path), 'exec'), shared)
fixture = shared['types'] + shared['math'] + shared['fixture']
fixture = fixture.replace('unsigned loadingStage=6;', 'unsigned refID=17,loadingStage=6;')
fixture = fixture.replace('void* worldSpace=nullptr;', 'struct World {unsigned refID;}; World* worldSpace=nullptr;')
fixture = fixture.replace('struct TESObjectREFR:TESForm {};', 'struct TESObjectREFR:TESForm { NiNode* root=nullptr; TESObjectCELL* parentCell=&cell; NiVector3 position,rotation; NiNode* GetRefNiNode(){return root;} };')
fixture = fixture.replace('TESForm* baseForm=&base;TESObjectCELL* parentCell=&cell;NiNode* root=nullptr;Process* baseProcess=&process;', 'TESForm* baseForm=&base;Process* baseProcess=&process;')
fixture = fixture.replace('NiVector3 position,rotation;bool dead=', 'bool dead=')
fixture = fixture.replace('struct Config {bool mountSlopeAlignment=true,horseAppearance=true;}', 'struct Config {bool mountSlopeAlignment=true,horseAppearance=true; char mountNode[16]="Saddle"; float mountRiderYaw=0,riderSideOffset=0,riderFwdOffset=0,riderZOffset=0,mountStandSide=37,mountStandDown=106;}')
source = (root / 'drivables/HorseMount.cpp').read_text()
parser = argparse.ArgumentParser()
parser.add_argument('--old-mount-gate', action='store_true')
args = parser.parse_args()


def block(text, name):
    start = text.index(name)
    end, depth = text.index('{', start) + 1, 1
    while depth:
        depth += (text[end] == '{') - (text[end] == '}')
        end += 1
    return text[start:end]


def stripped(path):
    return '\n'.join(line for line in path.read_text().splitlines() if not line.startswith('#include'))


fixture += stripped(root / 'drivables/HorseStandingGround.cpp').replace('0x4B4880', 'kInvert').replace('0x4B4500', 'kVector')
fixture += r'''
#include "drivables/HorseAction.h"
#include "drivables/MountStandPolicy.h"
Actor riderActor;
namespace Drivables {
 struct Bank {Config& cfg=profile;struct {float speed=0;}planarMotion;struct {unsigned livingMountSolo=255;}mountSolo;} bank;
 Bank* s_cur=&bank;
 unsigned s_mountPhase=0,s_livingMountSolo=255;
 bool s_livingMountSwimming=false,s_livingMountJumping=false;
 bool ProbeGround(float x,float y,float z,UInt32 filter,float* height,void*,void*,
  TESObjectREFR* a,TESObjectREFR*,void*,void*,NiVector3* normal){
  GroundProbePolicy policy;policy.ignoreWater=true;
  return SceneQueries::ProbeGroundSelected({},{{x,y,z},unsigned(filter),a,nullptr,&policy},{height,nullptr,nullptr,nullptr,nullptr,normal});
 }
}
namespace HorseMount {
@signals@;
@actions@;
@solos@;
struct Rider {
 HorseSlope::State slope; HorseSlope::Grounding ground;
 HorseSlope::Travel slopeTravel;
 UInt32 horseRefID=1,riderRefID=1,slopeRoot=0,slopeCell=0;
 float brakePose=0,slopeRoll=0,mountHold=0,dismountHold=0;
 bool active=true,deathActive=false,suspended=false,poseEverActive=true,hitActive=false,player=true;
 bool slopeWritten=false,slopeAttempted=false,slopeUnavailable=false;
 unsigned slopeLogCount=0,slopeLogReason=HorseSlope::kReleased,slopeLogGroup=~0u;
 float slopeLogWait=0,slopeLogPitch=0,slopeLogHeight=0;
 HorseAction::State action;const char* tag="test";
} mountedRider;
Rider* MountedRider(unsigned id){return riding&&id==1?&mountedRider:nullptr;}
void Log(const char*,...){}
'''
header = (root / 'drivables/HorseMount.h').read_text()
fixture = fixture.replace('@signals@', block(header, 'struct Signals'))
fixture = fixture.replace('@actions@', block(source, 'enum Action :'))
fixture = fixture.replace('@solos@', block(header, 'enum SoloClip :'))
for name in ('static NiVector3 SlopeVector(', 'static NiMatrix33 SlopeProduct(',
             'static NiMatrix33 Transposed(', 'static NiAVObject* SlopeNode(',
             'static void ForgetHorseSlope(', 'static void ResetHorseSlope(', 'static void BindHorseSlope(',
             'static HorseSlope::Reason SlopeContextReason(', 'static HorseSlope::Solution SampleHorseGround(',
             'static void TraceSlope(', 'static void UpdateSlope(', 'static bool ApplyHorseSlope(',
             'bool MountGroundPoint('):
    implementation = source
    if args.old_mount_gate and name == 'static HorseSlope::Reason SlopeContextReason(':
        implementation = subprocess.check_output(['git', 'show', '300a9d64:drivables/HorseMount.cpp'], cwd=root, text=True)
    fixture += '\n' + block(implementation, name).replace('0x4B4500', 'kVector').replace('0x4B4880', 'kInvert')
start = source.index('\t\tDrivables::HorseStandingGround::Pose standing;', source.index('static bool BeginRider('))
end = source.index('\t\tr.active = true;', start)
fixture += '\nvoid TakeStanding(Rider& r,Actor* horse){unsigned horseID=horse->refID;\n' + source[start:end] + '\n}\n}\n'
old_tests = next(ast.literal_eval(n.value) for n in tree.body if isinstance(n, ast.Assign)
                 and any(isinstance(t, ast.Name) and t.id == 'tests' for t in n.targets))
fixture += old_tests[:old_tests.index('int main()')]
fixture += r'''
void PlaneContact(){
 //side lean is capped at kMaxRoll, only the centre line meets a cross slope exactly
 for(float x:{0.f})for(float y:{-50.f,50.f}){
  NiVector3 point{x-8,y+3,-20},v;Vector(&bone.m_transformWorld.rotate,&v,&point);
  float px=bone.m_transformWorld.translate.x+v.x*bone.m_transformWorld.scale;
  float py=bone.m_transformWorld.translate.y+v.y*bone.m_transformWorld.scale;
  float pz=bone.m_transformWorld.translate.z+v.z*bone.m_transformWorld.scale;
  assert(std::fabs(pz-(groundZ+gx*(px-horse.position.x)+gy*(py-horse.position.y)))<.02f);
 }
 if(!G::s_state.written)return;
 assert(std::fabs(G::s_state.side.pitch)<=HorseSlope::kMaxRoll+.000001f);
 float side=gx*std::cos(horse.rotation.z)-gy*std::sin(horse.rotation.z);
 assert(std::fabs(G::s_state.side.pitch-HorseSlope::SideRoll(side,G::s_state.forward.pitch))<.00001f);
}
int main(){
 using namespace HorseMount;using namespace Drivables;
 unsigned cycles=0;
 for(float yaw:{0.f,.7f,1.57f,3.14f,5.f})for(float grade:{-.4f,0.f,.4f})
 for(float cross:{-.2f,0.f,.2f})for(float dt:{1.f/30,1.f/60,1.f/144}) {
  Fresh(yaw);gx=std::sin(yaw)*grade+std::cos(yaw)*cross;
  gy=std::cos(yaw)*grade-std::sin(yaw)*cross;Settle(dt);PlaneContact();
  waiting=false;pending=true;horse.lifeState=Actor::kLifeState_Alive;
  for(int i=0;i<20;++i){Tick(dt);PlaneContact();}
  pending=false;mounting=true;for(int i=0;i<20;++i){Tick(dt);PlaneContact();}
  NiTransform before=inserted.m_transformWorld;
  mountedRider={};auto& r=mountedRider;r.mountHold=1.6f;r.poseEverActive=false;
  riding=true;horse.lifeState=Actor::kLifeState_Restrained;s_mountPhase=1;
  TakeStanding(r,&horse);assert(!G::s_state.written&&r.slopeWritten);PlaneContact();
  assert(inserted.m_transformWorld.translate.z==before.translate.z);
  Signals signals{};signals.grounded=signals.controllerValid=true;signals.animationGroup=LivingMount::kIdleGroup;
  for(int i=0;i<100;++i){
   UpdateSlope(r,signals,dt);NiMatrix33 tilt,inverse;ApplyHorseSlope(r,&horse,&root,tilt,inverse);PlaneContact();
   NiMatrix33 identity;Product(&tilt,&identity,&inverse);
   for(int a=0;a<3;++a)for(int b=0;b<3;++b)assert(std::fabs(identity.cr[a][b]-(a==b?1.f:0.f))<.00001f);
  }
  r.mountHold=0;r.poseEverActive=true;s_mountPhase=0;
  for(int i=0;i<10;++i){UpdateSlope(r,signals,dt);NiMatrix33 a,b;ApplyHorseSlope(r,&horse,&root,a,b);PlaneContact();}
  r.dismountHold=1.73f;s_mountPhase=6;
  for(int i=0;i<100;++i){UpdateSlope(r,signals,dt);NiMatrix33 a,b;ApplyHorseSlope(r,&horse,&root,a,b);PlaneContact();}
  //mount points share the same terrain basis as the existing seated body.
  NiNode saddle;saddle.name="Saddle";saddle.m_transformWorld.translate={10,20,200};
  bone.child=&saddle;saddle.m_parent=&bone;
  for(bool right:{false,true}){
   NiVector3 feet;float facing;assert(MountGroundPoint(&horse,profile,right,feet,facing));
   NiMatrix33 local,heading,basis;Euler(&local,-r.slope.pitch,r.slopeRoll,0);Yaw(&heading,yaw);Product(&heading,&basis,&local);
   NiVector3 authored{right?37.f:-37.f,-5.6f,-106.f},expected;Vector(&basis,&expected,&authored);
   assert(std::fabs(feet.x-10-expected.x)<.0001f&&std::fabs(feet.y-20-expected.y)<.0001f&&std::fabs(feet.z-200-expected.z)<.0001f);
  }
  bone.child=nullptr;
  assert(G::Return(1,{r.slope.pitch,r.slopeRoll,r.slope.height,r.slopeRoot}));
  r.slopeWritten=false;ResetHorseSlope(r);PlaneContact();
  riding=false;horse.lifeState=Actor::kLifeState_Alive;s_mountPhase=2;
  for(int i=0;i<10;++i){Tick(dt);PlaneContact();}
  mounting=false;s_mountPhase=0;waiting=true;horse.lifeState=Actor::kLifeState_Restrained;
  Settle(dt);PlaneContact();assert(splices==1);++cycles;
 }
 Fresh();Settle();G::Pose pose;assert(G::Take(1,pose));
 horse.root=&replacement;assert(!G::Return(1,pose));horse.root=&root;
 HorseOwnership::command=HorseOwnership::kCommandFollow;assert(!G::Return(1,pose));
 HorseOwnership::command=HorseOwnership::kCommandWait;assert(G::Return(1,pose));
 waiting=false;mounting=false;for(int i=0;i<35;++i)Tick();Identity();
 Fresh();Settle();waiting=false;pending=true;horse.lifeState=0;Tick();PlaneContact();
 pending=false;Tick();Identity();
 for(float yaw:{0.f,.7f,1.57f,3.14f,5.f})for(bool right:{false,true}){
  Fresh(yaw);gx=gy=0;Settle();riding=false;
  NiNode saddle;saddle.name="Saddle";saddle.m_transformWorld.translate={10,20,200};bone.child=&saddle;
  profile.riderSideOffset=2;profile.riderFwdOffset=-30;profile.riderZOffset=-7.4f;profile.mountRiderYaw=15;
  NiVector3 feet;float facing;assert(MountGroundPoint(&horse,profile,right,feet,facing));
  float angle=yaw+15*.0174532925f,side=2+(right?37.f:-37.f),forward=-35.6f;
  assert(std::fabs(feet.x-(10+std::cos(angle)*side+std::sin(angle)*forward))<.0001f);
  assert(std::fabs(feet.y-(20-std::sin(angle)*side+std::cos(angle)*forward))<.0001f);
  assert(std::fabs(feet.z-(200-7.4f-106))<.0001f);
  //a profile's own stand moves the feet out and up by its numbers, back stays authored
  profile.mountStandSide=48.1f;profile.mountStandDown=97.5f;
  assert(MountGroundPoint(&horse,profile,right,feet,facing));
  side=2+(right?48.1f:-48.1f);
  assert(std::fabs(feet.x-(10+std::cos(angle)*side+std::sin(angle)*forward))<.0001f);
  assert(std::fabs(feet.y-(20-std::sin(angle)*side+std::cos(angle)*forward))<.0001f);
  assert(std::fabs(feet.z-(200-7.4f-97.5f))<.0001f);
  profile.mountStandSide=37;profile.mountStandDown=106;bone.child=nullptr;
 }
 Fresh();Settle();mountedRider={};auto& r=mountedRider;riding=true;TakeStanding(r,&horse);
 Signals safe{};safe.grounded=safe.controllerValid=true;safe.animationGroup=LivingMount::kIdleGroup;
 s_mountPhase=0;s_cur->planarMotion.speed=300;
 for(int i=0;i<300;++i)UpdateSlope(r,safe,.02f);
 float side = r.ground.gradientX*std::cos(horse.rotation.z)-r.ground.gradientY*std::sin(horse.rotation.z);
 assert(std::fabs(r.slopeRoll-HorseSlope::SideRoll(side,r.slope.pitch))<.00001f&&r.slope.pitch!=0);
 s_cur->planarMotion.speed=0;r.mountHold=1;s_mountPhase=1;
 for(unsigned failure=0;failure<5;++failure){
  Signals signals=safe;auto saved=r;r.slope.pitch=.2f;r.slope.height=-10;r.slopeRoll=.1f;
  if(failure==0)s_livingMountSwimming=true;
  if(failure==1)s_livingMountJumping=true;
  if(failure==2)signals.controllerValid=false;
  if(failure==3){signals.grounded=false;signals.airborne=true;}
  if(failure==4)r.hitActive=true;
  UpdateSlope(r,signals,.02f);assert(r.slope.target==0&&r.slope.targetHeight==0);
  assert(r.slopeRoll<.1f);r=saved;s_livingMountSwimming=s_livingMountJumping=false;
 }
 printf("%u ground handoff cycles: approach, climb, seated, dismount, Wait; both sides; stale graph and cancellation passed\n",cycles);
 puts("flat-ground mount points unchanged; moving side slope follows the ground; water, jump, controller, air and hit gates passed");
}
'''
with TemporaryDirectory(prefix='horse-mount-ground-') as folder:
    cpp = Path(folder) / 'test.cpp'
    cpp.write_text(fixture)
    for mode, flags in [('optimized', ['-O2']), ('sanitized', ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie'])]:
        binary = Path(folder) / mode
        subprocess.run(['g++', '-std=c++17', *flags, '-I', str(root), str(cpp), '-o', str(binary)], check=True)
        print(mode, flush=True)
        subprocess.run([str(binary)], env={**os.environ, 'ASAN_OPTIONS': 'detect_leaks=0'}, check=True)
