"""Replay the recorded cinematic return through the production handoff and rotation blend."""
import ast
import csv
import re
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
boundary = ast.parse((ROOT / 'tests/DrivingCameraObstructionHarness.py').read_text())
stubs = next(ast.literal_eval(n.value) for n in boundary.body
             if isinstance(n, ast.Assign) and any(isinstance(t, ast.Name) and t.id == 'stubs' for t in n.targets))
stubs = stubs.replace('float cr[3][3]={{1,0,0},{0,1,0},{0,0,1}};', '''float cr[3][3]={{1,0,0},{0,1,0},{0,0,1}};
 operator float*(){return &cr[0][0];} operator const float*()const{return &cr[0][0];}''')
stubs = stubs.replace('NiMatrix33 rotate;NiVector3 translate;float scale=1;', '''NiMatrix33 rotate;NiVector3 translate;float scale=1;
 void operator=(const NiTransform& other){rotate=other.rotate;translate=other.translate;}''')
stubs = stubs.replace('CameraCollision* cameaCollision=nullptr;', 'NiVector3 position; CameraCollision* cameaCollision=nullptr;')
camera = (ROOT / 'drivables/DriveCamera.cpp').read_text()


def function(name):
    match = re.search(r'\t(?:static )?(?:CameraQuaternion|void) ' + name + r'\(', camera)
    assert match, name
    start = camera.index('{', match.start())
    depth = 1
    end = start + 1
    while depth:
        depth += (camera[end] == '{') - (camera[end] == '}')
        end += 1
    return camera[match.start():end]


rotation = '\n'.join(function(n) for n in ('CameraQuaternionFromMatrix', 'CameraQuaternionSlerp',
                                           'CameraMatrixFromQuaternion', 'BlendCameraRotation'))
source = re.sub(r'^#include "[^"\n]+"\n', '', (ROOT / 'camera/DrivingCameraHandoff.cpp').read_text(), flags=re.M)
before = r'''
#include "camera/DrivingCameraHandoff.h"
#include "camera/CameraTransitionMotion.h"
namespace Drivables {
struct CameraQuaternion {float w=1,x=0,y=0,z=0;};
unsigned begins=0,completions=0,blockedLogs=0;
template<class... T>void Log(const char* text,T...){
 begins+=std::strstr(text,"begin")!=nullptr;completions+=std::strstr(text,"complete")!=nullptr;
 blockedLogs+=std::strstr(text,"path blocked")!=nullptr;
}
'''
after = r'''
}
static bool blocked=false,resetQuery=false,reenterQuery=false,changeRide=false;
static unsigned queries=0,refuseFrom=0;
static NiAVObject* currentCamera=nullptr;
namespace Drivables::DrivingCameraClearance {
bool HandoffPath(PlayerCharacter* p,const NiVector3& from,const NiVector3& to){
 assert(p==&player && std::isfinite(from.x) && std::isfinite(to.x));++queries;
 if(reenterQuery){reenterQuery=false;assert(!DrivingCameraHandoff::Apply(currentCamera,p,ride,frameNumber,.01f));}
 if(resetQuery)DrivingCameraHandoff::Reset();
 if(changeRide)++ride;
 return !blocked&&!(refuseFrom&&frameNumber>=refuseFrom);
}
bool HorseExitPath(PlayerCharacter* p,unsigned horse,const NiVector3&,const NiVector3&,const NiVector3&){
 assert(p==&player&&horse==7);++queries;
 if(resetQuery)DrivingCameraHandoff::Reset();
 return !blocked;
}
}
'''
checks = r'''
float Distance(const NiVector3& a,const NiVector3& b){return std::sqrt((a.x-b.x)*(a.x-b.x)+(a.y-b.y)*(a.y-b.y)+(a.z-b.z)*(a.z-b.z));}
float Angle(const NiMatrix33& a,const NiMatrix33& b){float dot=0;for(unsigned i=0;i<9;++i)dot+=((const float*)a)[i]*((const float*)b)[i];return std::acos(std::fmax(-1.f,std::fmin(1.f,(dot-1)/2)));}
int main(){
 using namespace Drivables;
 using namespace DrivingCameraHandoff;
 NiAVObject camera,parent;currentCamera=&camera;
 NiTransform native,target;
 RECORDED_POSES
 target.scale=native.scale=1;
 auto begin=[&](){
  Reset();ride=7;frameNumber+=10;player.position={0,0,0};
  Copy(camera.m_transformWorld,native);Capture(&camera,&player,ride,frameNumber);
  Copy(camera.m_transformLocal,target);
 };
 for(float dt:{1.f/30,1.f/60,1.f/75,1.f/144}){
  begin();NiTransform previous;Copy(previous,native);unsigned steps=0;
  for(float t=0;t<.7f;t+=dt){
   ++frameNumber;player.position.x+=100*dt;Copy(camera.m_transformLocal,target);camera.m_transformLocal.translate.x+=player.position.x;
   bool blending=Apply(&camera,&player,ride,frameNumber,dt);
   assert(Distance(previous.translate,camera.m_transformLocal.translate)<70);
   assert(Angle(previous.rotate,camera.m_transformLocal.rotate)<.15f);
   Copy(previous,camera.m_transformLocal);steps+=blending;
   for(unsigned r=0;r<3;++r){float n=0;for(unsigned c=0;c<3;++c)n+=camera.m_transformLocal.rotate.cr[r][c]*camera.m_transformLocal.rotate.cr[r][c];assert(std::fabs(n-1)<.002f);}
  }
  assert(steps>0 && !s_state.active && Angle(camera.m_transformLocal.rotate,target.rotate)<.002f);
  assert(std::fabs(camera.m_transformLocal.translate.x-target.translate.x-player.position.x)<.02f);
 }
 assert(begins==4 && completions==4);
 begin();++frameNumber;assert(Apply(&camera,&player,ride,frameNumber,.02f));
 auto elapsed=s_state.motion.elapsed;auto count=queries;NiTransform applied;Copy(applied,camera.m_transformLocal);
 Copy(camera.m_transformLocal,target);assert(Apply(&camera,&player,ride,frameNumber,.02f));
 assert(queries==count && s_state.motion.elapsed==elapsed && Distance(applied.translate,camera.m_transformLocal.translate)<.01f);
 begin();blocked=true;++frameNumber;assert(Apply(&camera,&player,ride,frameNumber,.02f));
 assert(Distance(camera.m_transformLocal.translate,target.translate)<.01f && Angle(camera.m_transformLocal.rotate,target.rotate)>.5f);
 assert(blockedLogs==1);blocked=false;
 begin();++frameNumber;resetQuery=true;assert(!Apply(&camera,&player,ride,frameNumber,.02f));resetQuery=false;
 assert(!s_state.active&&!s_busy&&Distance(camera.m_transformLocal.translate,target.translate)<.01f);
 begin();++frameNumber;reenterQuery=true;assert(Apply(&camera,&player,ride,frameNumber,.02f)&&!s_busy);
 begin();++frameNumber;changeRide=true;assert(!Apply(&camera,&player,ride,frameNumber,.02f));changeRide=false;
 begin();++frameNumber;ride=8;assert(!Apply(&camera,&player,ride,frameNumber,.02f));
 begin();frameNumber+=5;assert(!Apply(&camera,&player,ride,frameNumber,.02f));
 begin();++frameNumber;player.position.x=2000;assert(!Apply(&camera,&player,ride,frameNumber,.02f));
 begin();++frameNumber;assert(!Apply(&camera,&player,ride,frameNumber,NAN));
 begin();Reset();++frameNumber;assert(!Apply(&camera,&player,ride,frameNumber,.02f));
 begin();camera.m_parent=&parent;parent.m_transformWorld.scale=2;parent.m_transformWorld.translate={100,200,300};
 parent.m_transformWorld.rotate.FromEulerPRY(_mm_set_ps(0,.8f,0,0));
 NiTransform inverse;parent.m_transformWorld.GetInverse(inverse);
 camera.m_transformLocal.rotate=inverse.rotate;camera.m_transformLocal.rotate.MultiplyMatrices(target.rotate);
 camera.m_transformLocal.translate.SetPS((inverse.rotate*target.translate.PS())*_mm_set1_ps(inverse.scale)+inverse.translate.PS());
 camera.m_transformLocal.scale=.5f;++frameNumber;assert(Apply(&camera,&player,ride,frameNumber,.02f));
 NiTransform world;assert(World(&camera,world));assert(world.scale==1&&Distance(world.translate,native.translate)<5);
 camera.m_parent=nullptr;
 //the shared blend must take the short arc across the angle wrap
 NiMatrix33 left,right,mid;left.FromEulerPRY(_mm_set_ps(0,3.12f,0,0));right.FromEulerPRY(_mm_set_ps(0,-3.12f,0,0));
 BlendCameraRotation(left,right,.5f,mid);assert(Angle(left,mid)<.03f&&Angle(mid,right)<.03f);
 //the recorded return refused on its second frame converges instead of snapping 806 units
 for(float hz:{30.f,144.f}){
  begin();refuseFrom=frameNumber+2;NiTransform previous;Copy(previous,native);float worst=0,time=0;unsigned logs=blockedLogs;
  float bound=6*Distance(native.translate,target.translate)/hz+.01f;
  do{
   ++frameNumber;time+=1/hz;Copy(camera.m_transformLocal,target);Apply(&camera,&player,ride,frameNumber,1/hz);
   worst=std::fmax(worst,Distance(previous.translate,camera.m_transformLocal.translate));Copy(previous,camera.m_transformLocal);
  }while(s_state.active&&time<1);
  assert(!s_state.active&&blockedLogs==logs+1&&worst<bound&&time<=DrivingCameraHandoffPolicy::kDuration+1/hz);
  assert(Distance(camera.m_transformLocal.translate,target.translate)<.01f&&Angle(camera.m_transformLocal.rotate,target.rotate)<.002f);
  printf("recorded refusal at %.0f Hz: worst step %.1f, bound %.1f\n",hz,worst,bound);
  refuseFrom=0;
 }
 //saddle and first on-foot samples straddle the visible cut
 for(float hz:{30.f,60.f,75.f,144.f}){
  begin();camera.m_transformWorld.translate={-66678.9f,705.8f,8610.6f};
  camera.m_transformWorld.rotate.FromEulerPRY(_mm_set_ps(0,.15f,0,.65f));
  Capture(&camera,&player,7,frameNumber,true);
  FinishRide(7,frameNumber);assert(HorseExitActive());
  ride=0;player.position.z-=75;target.translate={-66630.8f,553.4f,8467.4f};target.rotate={};
  NiTransform previous;Copy(previous,camera.m_transformWorld);
  for(int i=0;i<int(hz*.6f);++i){
   ++frameNumber;Copy(camera.m_transformLocal,target);camera.m_transformLocal.translate.x+=i;
   bool applied=ApplyHorseExit(&camera,&player,frameNumber,1/hz);
   if(!i)assert(applied&&Distance(camera.m_transformLocal.translate,previous.translate)<.01f&&Angle(camera.m_transformLocal.rotate,previous.rotate)<.001f);
   assert(Distance(previous.translate,camera.m_transformLocal.translate)<29.f && Angle(previous.rotate,camera.m_transformLocal.rotate)<.1f);
   Copy(previous,camera.m_transformLocal);
  }
  assert(!HorseExitActive()&&Angle(previous.rotate,target.rotate)<.001f);
 }
 native.translate={-66678.9f,705.8f,8610.6f};
 auto exitHorse=[&](){
  begin();player.position={-66630,399,8369};Capture(&camera,&player,7,frameNumber,true);FinishRide(7,frameNumber);ride=0;++frameNumber;
 };
 exitHorse();assert(ApplyHorseExit(&camera,&player,frameNumber,.016f));
 auto first=camera.m_transformLocal.translate; ++frameNumber;
 Copy(camera.m_transformLocal,target);camera.m_transformLocal.translate.z+=11.2f;
 player.position.x+=4.f;
 assert(ApplyHorseExit(&camera,&player,frameNumber,.013f));
 assert(std::fabs(camera.m_transformLocal.translate.x-first.x-4)<1.f && std::fabs(camera.m_transformLocal.translate.z-first.z)<1.f);
 exitHorse();assert(ApplyHorseExit(&camera,&player,frameNumber,.016f));
 auto steps=queries;Copy(camera.m_transformLocal,target);assert(ApplyHorseExit(&camera,&player,frameNumber,.016f)&&queries==steps);
 ++frameNumber;target.rotate.FromEulerPRY(_mm_set_ps(0,.3f,0,0));Copy(camera.m_transformLocal,target);
 NiMatrix33 expected(target.rotate);expected.MultiplyMatrices(native.rotate);
 assert(ApplyHorseExit(&camera,&player,frameNumber,.016f)&&Angle(camera.m_transformLocal.rotate,expected)<.02f);
 exitHorse();camera.m_transformLocal.translate.x+=2000;assert(!ApplyHorseExit(&camera,&player,frameNumber,.016f)&&!HorseExitActive());
 exitHorse();blocked=true;assert(!ApplyHorseExit(&camera,&player,frameNumber,.016f)&&!HorseExitActive());blocked=false;
 exitHorse();resetQuery=true;assert(!ApplyHorseExit(&camera,&player,frameNumber,.016f)&&!HorseExitActive());resetQuery=false;
 begin();Capture(&camera,&player,7,frameNumber,true);FinishRide(8,frameNumber);assert(!HorseExitActive());
 begin();Capture(&camera,&player,7,frameNumber,true);FinishRide(7,frameNumber+3);assert(!HorseExitActive());
 puts("PASS horse dismount: rendered position and pitch on first foot frame, live look and movement, exact native endpoint, collision, stale owner and reset");
 MOUNT_POSES
 for(float hz:{30.f,60.f,75.f,144.f}){
  begin();NiTransform previous;Copy(previous,native);
  //the last displayed mount frame replaces earlier pending captures
  for(unsigned pass=0;pass<8;++pass){++frameNumber;Copy(camera.m_transformWorld,native);Capture(&camera,&player,ride,frameNumber);}
  for(float time=0;time<.7f;time+=1/hz){
   ++frameNumber;Copy(camera.m_transformLocal,target);Apply(&camera,&player,ride,frameNumber,1/hz);
   assert(Distance(previous.translate,camera.m_transformLocal.translate)<.1f);
   assert(Angle(previous.rotate,camera.m_transformLocal.rotate)<.005f);
   Copy(previous,camera.m_transformLocal);
  }
  assert(!s_state.active&&Distance(camera.m_transformLocal.translate,target.translate)<.001f);
  assert(Angle(camera.m_transformLocal.rotate,target.rotate)<.001f);
 }
 puts("PASS cinematic handoff: recorded 635-unit/59-degree return, 30/60/75/144 Hz, collision priority, parent transform, duplicate frame, owner, teleport and reentry/reset, recorded mid-blend refusal converges at 30/144 Hz");
 puts("PASS bicycle mount handoff: recorded last mount/first chase frames, fresh captures, smooth position and rotation at 30/60/75/144 Hz");
}
'''
with (ROOT / 'tests/data/BuggyCameraHandoff.csv').open() as stream:
    recorded = list(csv.DictReader(stream))
assert [r['vats_mode'] for r in recorded] == ['4', '0']
pose_code = []
for name, row in zip(('native', 'target'), recorded):
    pose_code += [f'((float*){name}.rotate)[{i}]={row[f"rendered_r{i}"]}f;' for i in range(9)]
    pose_code += [f'{name}.translate.{axis}={row[f"rendered_{axis}"]}f;' for axis in 'xyz']
checks = checks.replace('RECORDED_POSES', '\n'.join(pose_code))
with (ROOT / 'tests/data/CycleCameraMount.csv').open() as stream:
    mount = list(csv.DictReader(stream))[-2:]
assert [r['camera_flags'] for r in mount] == ['384', '8']
mount_code = []
for name, row in zip(('native', 'target'), mount):
    mount_code += [f'((float*){name}.rotate)[{i}]={float(row[f"rendered_r{i}"])}f;' for i in range(9)]
    mount_code += [f'{name}.translate.{axis}={float(row[f"rendered_{axis}"])}f;' for axis in 'xyz']
checks = checks.replace('MOUNT_POSES', '\n'.join(mount_code))
assert camera.index('DrivingCameraHandoff::Apply') > camera.index('DrivingCameraClearance::Apply')
assert camera.index('DrivingCameraHandoff::Capture') > camera.index('RideContinuation::Current(continuation)')
assert re.search(r'if\s*\(nativeCamera\s*\|\|\s*bicycleHandoff\s*\|\|\s*\(ordinaryCamera && horseStepDown\)\)\s*DrivingCameraHandoff::Capture', camera)
with tempfile.TemporaryDirectory(prefix='camera-handoff-') as directory:
    cpp = Path(directory) / 'handoff.cpp'
    cpp.write_text('#include <initializer_list>\n#include "camera/DrivingCameraHandoffPolicy.h"\n' + stubs + before + rotation + after + source + checks)
    for name, flags in [('release', ['-O2']), ('sanitized', ['-O1', '-g', '-fsanitize=address,undefined', '-fno-pie', '-no-pie'])]:
        exe = Path(directory) / name
        subprocess.run(['g++', '-std=c++17', *flags, '-Wall', '-Wextra', '-Werror',
                        '-Wno-unused-function', '-Wno-unused-variable', '-I', str(ROOT), str(cpp), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
    policy = Path(directory) / 'policy'
    subprocess.run(['g++', '-std=c++17', '-O1', '-Wall', '-Wextra', '-Werror', '-I', str(ROOT),
                    str(ROOT / 'tests/DrivingCameraHandoffPolicyHarness.cpp'), '-o', str(policy)], check=True)
    subprocess.run([str(policy)], check=True)
