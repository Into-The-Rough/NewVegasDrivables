"""Run production approach and root-motion chaining against native step/obstruction contracts."""
import ast
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT/'drivables/HorsePetting.cpp').read_text()
rider = (ROOT/'drivables/RiderAnim.cpp').read_text()


def block(text, signature):
    start = text.index(signature)
    end, depth = text.index('{', start)+1, 1
    while depth:
        depth += (text[end] == '{')-(text[end] == '}')
        end += 1
    return text[start:end]


module = ast.parse((ROOT/'tests/HorsePetHolsterHarness.py').read_text())
fixture = next(ast.literal_eval(node.value) for node in module.body
               if isinstance(node, ast.Assign) and isinstance(node.targets[0], ast.Name)
               and node.targets[0].id == 'fixture')
fixture = fixture.replace('void UpdateHorsePetApproach(PlayerCharacter*,Actor*,float){++approaches;}', '')
fixture = fixture.replace('float WrapAngle(float a){return a;}', 'float WrapAngle(float a){return std::remainder(a,6.28318530718f);}')
fixture += r'''
using UInt8=unsigned char;
#define __fastcall
unsigned s_petGeneration=0;
std::atomic<unsigned> s_petLimitedSteps{0};
namespace HorseReciprocalCare {bool Begin(unsigned,bool,bool){++strokes;return true;}}
unsigned angleCallbacks=0;
void StopHorsePetting(bool,const char*);
void SetAngleZ(PlayerCharacter* p,float x,float y,float z){
 p->rotation={x,y,z};
 if(angleCallbacks){angleCallbacks=0;StopHorsePetting(false,"angle callback");}
}
unsigned attention=0, completed=0;
namespace HorseReactions {void Touch(unsigned id){assert(id==horse.refID);++attention;}}
using RootMotionFn=bool(*)(UInt8*,NiVector3*,Actor*,unsigned,unsigned);
namespace HorseLead { void LimitPlayerStep(Actor*,NiVector3*){} }
namespace CowboyLasso { void LimitPlayerStep(Actor*,NiVector3*){} }
bool mounted=false,s_riderRootMotionLogged=false;
struct {bool bicycle=false,riderViewModel=false;} s_cfg;
namespace HorseMount {bool Active(){return mounted;}}
unsigned originalCalls=0;
unsigned rotatedCalls=0;
bool rootResult=true,resetOnRoot=false;
NiVector3 nativeStep;
bool Root(UInt8*,NiVector3* delta,Actor*,unsigned,unsigned){
 ++originalCalls;if(delta)*delta=nativeStep;
 if(resetOnRoot)StopHorsePetting(false,"root callback");
 return rootResult;
}
bool RotatedRoot(UInt8* a,NiVector3* d,Actor* p,unsigned r,unsigned z){++rotatedCalls;return Root(a,d,p,r,z);}
RootMotionFn s_originalPlayerRootMotionRotated=RotatedRoot,s_originalPlayerRootMotionZeroZ=Root;
'''
state = block(source, 'struct HorsePettingState')+';\nHorsePettingState s_horsePetting;\n'
support = r'''
void StopHorsePetting(bool success,const char* reason){
 completed+=success;++stops;++s_petGeneration;stoppedReason=reason;
 s_horsePetting={};s_petStepBudget.store(-1);
}
void PlayerCharacter::SetWantsWeaponOut(bool){assert(false);}
void Fresh(float sign=1,float yaw=0){
 player={};horse={};process={};ui={};s_horsePetting={};
 horse.position={-75000,129000,7600};horse.rotation.z=yaw;
 player.position={horse.position.x+std::cos(yaw)*sign*40.3f+std::sin(yaw)*59,
                  horse.position.y-std::sin(yaw)*sign*40.3f+std::cos(yaw)*59,7600};
 s_horsePetting.horseRefID=42;s_horsePetting.route=HorsePetApproach::Plan(sign*40.3f,59);
 s_horsePetting.horsePosition=horse.position;s_horsePetting.horseYaw=yaw;
 s_horsePetting.inputGate.sampled=true;s_horsePetting.holstering=false;
 attention=completed=stops=strokes=originalCalls=angleCallbacks=0;s_petGeneration=0;
 paused=mounted=s_driving=resetOnRoot=false;rootResult=available=true;
 s_petStepBudget.store(0);s_petLimitedSteps=0;
}
'''
production = '\n'.join(block(source, name) for name in (
    'void LimitHorsePetApproachStep(', 'static float PetRootScale(', 'static bool TurnForHorsePet(', 'static void UpdateHorsePetApproach('))
production += '\n'+ '\n'.join(block(rider, name) for name in (
    'static bool SuppressRiderRootMotion(', 'bool __fastcall PlayerRootMotionRotatedHook(',
    'bool __fastcall PlayerRootMotionZeroZHook('))
tests = r'''
void Frame(float dt,float speed,bool blocked=false,bool horseCollision=false){
 s_petStepBudget.store(0);
 UpdateHorsePetApproach(&player,&horse,dt);
 if(stops||strokes)return;
 nativeStep={0,s_horsePetting.walk?speed*dt:0,0};
 NiVector3 delta;
 assert(PlayerRootMotionZeroZHook(nullptr,nullptr,&delta,&player,0,1));
 //native player movement turns the local delta, then runs the collision controller.
 if(!blocked){
  player.position.x+=std::sin(player.rotation.z)*delta.y;
  player.position.y+=std::cos(player.rotation.z)*delta.y;
  if(horseCollision){
   float sn=std::sin(horse.rotation.z),cs=std::cos(horse.rotation.z);
   float dx=player.position.x-horse.position.x,dy=player.position.y-horse.position.y;
   float side=dx*cs-dy*sn,forward=dx*sn+dy*cs;
   //the failed native captures stop near side 39; this boundary is independent of our target.
   float h=horse.root.m_transformWorld.scale;
   float wall=19*h+20*std::fmax(1.f,player.root.m_transformWorld.scale);
   if(forward>28*h&&forward<88*h&&std::fabs(side)<wall){
    side=std::copysign(wall,side);
    player.position.x=horse.position.x+cs*side+sn*forward;
    player.position.y=horse.position.y-sn*side+cs*forward;
   }
  }
 }
}
int main(){
 for(float hz:{30.f,60.f,144.f})for(float turn:{-3.1f,-1.5f,1.5f,3.1f}){
  Fresh();float before=player.rotation.z;
  for(unsigned frame=0;frame<hz*2;++frame){
   TurnForHorsePet(&player,turn,1/hz);
   float step=std::fabs(player.rotation.z-before);
   assert(step<=3.0f/hz+.00001f);
   assert(std::fabs(turn-player.rotation.z)<=std::fabs(turn-before)+.00001f);
   before=player.rotation.z;
  }
  assert(std::fabs(turn-player.rotation.z)<.0001f);
 }
 Fresh();player.rotation.z=-1.5707963267948966f;
 s_horsePetting.route=HorsePetApproach::Plan(50,59);
 player.position.x=horse.position.x+45.5f;
 Frame(1.f/60,280);
 assert(std::fabs(player.position.x-horse.position.x-42.5f)<=.5f);
 unsigned arrivals=0;
 for(float sign:{-1.f,1.f})for(float yaw:{0.f,.6f,2.9f})
 for(float hz:{30.f,60.f,144.f})for(float speed:{70.f,140.f,280.f}){
  Fresh(sign,yaw);
  for(unsigned frame=0;frame<hz*8&&!strokes&&!stops;++frame)
   Frame(frame==20?.12f:1/hz,speed);
  assert(strokes==1&&!stops);
  assert(std::fabs(s_horsePetting.sideError)<=.5f&&std::fabs(s_horsePetting.forwardError)<=.5f);
 ++arrivals;
 }
 unsigned routedArrivals=0;
 for(float sign:{-1.f,1.f})for(float yaw:{0.f,.6f,2.9f})for(float hz:{30.f,60.f,144.f})
 for(auto point:{HorsePetApproach::Point{10,-120},{90,-120},{120,130}}){
  Fresh(sign,yaw);
  float sn=std::sin(yaw),cs=std::cos(yaw);
  player.position.x=horse.position.x+cs*sign*point.side+sn*point.forward;
  player.position.y=horse.position.y-sn*sign*point.side+cs*point.forward;
  s_horsePetting.route=HorsePetApproach::Plan(sign*point.side,point.forward);
  for(unsigned frame=0;frame<hz*12&&!strokes&&!stops;++frame)Frame(1/hz,140,false,true);
  assert(strokes==1&&!stops);++routedArrivals;
 }
 for(float p:{.8f,1.f,1.2f})for(float h:{.75f,1.f,1.25f})for(float sign:{-1.f,1.f}){
  Fresh(sign);
  player.root.m_transformWorld.scale=p;horse.root.m_transformWorld.scale=h;
  for(unsigned i=0;i<720&&!stops&&!strokes;++i)Frame(1.f/60,140,false,true);
  assert(!stops && !completed && !attention && strokes==1);
  assert(std::fabs(s_horsePetting.forwardError)<=.5f && std::fabs(s_horsePetting.sideError)<=.5f);
  assert(player.root.m_transformWorld.scale==p && horse.root.m_transformWorld.scale==h);
 }
 for(float invalid:{0.f,-.8f,NAN,INFINITY}){
  Fresh();player.root.m_transformWorld.scale=invalid;
  Frame(1.f/60,140);assert(stops==1&&!completed&&!attention&&!strokes);
 }
 Fresh();player.root.m_transformWorld.scale=.8f;
 for(unsigned i=0;i<720&&!stops;++i)Frame(1.f/60,140,true);
 assert(stops==1 && !completed && !attention && !strokes);
 unsigned collisionArrivals=0;
 for(float sign:{-1.f,1.f})for(float yaw:{0.f,.6f,2.9f})
 for(float hz:{30.f,60.f,144.f})for(float height:{0.f,.850f,-1.672f,7.790f,22.833f,4.034f,-5.313f,-4.290f,5.546f,-30.559f,8.747f,-40.f,40.f}){
  Fresh(sign,yaw);player.position.z+=height;
  float sn=std::sin(yaw),cs=std::cos(yaw);
  player.position.x=horse.position.x+cs*sign*60+sn*59;
  player.position.y=horse.position.y-sn*sign*60+cs*59;
  for(unsigned frame=0;frame<hz*8&&!strokes&&!stops;++frame)Frame(1/hz,140,false,true);
  assert(strokes==1&&!stops);++collisionArrivals;
 }
 Fresh();s_horsePetting.route.points[0].side=36.5f;
 for(unsigned i=0;i<400&&!stops&&!strokes;++i)Frame(1.f/60,140,false,true);
 assert(stops==1&&!strokes&&!std::strcmp(stoppedReason,"approach-blocked"));
 for(float height:{NAN,INFINITY,-INFINITY}){
  Fresh();player.position.z+=height;
  for(unsigned i=0;i<400&&!stops&&!strokes;++i)Frame(1.f/60,140,false,true);
  assert(stops==1&&!strokes&&!std::strcmp(stoppedReason,"invalid-position"));
 }
 Fresh();for(unsigned i=0;i<180&&!stops;++i)Frame(1.f/60,140,true);
 assert(stops==1&&!strokes&&!std::strcmp(stoppedReason,"approach-blocked"));
 assert(s_petStepBudget.load()==-1);
 Fresh();angleCallbacks=1;Frame(.02f,140);assert(stops==1&&s_petStepBudget.load()==-1);
 Fresh();nativeStep={3,4,7};NiVector3 delta;
 s_petStepBudget.store(1);
 assert(PlayerRootMotionZeroZHook(nullptr,nullptr,&delta,&player,0,1));
 assert(originalCalls==1&&std::fabs(delta.x-.6f)<.00001f&&std::fabs(delta.y-.8f)<.00001f&&delta.z==7);
 PlayerRootMotionZeroZHook(nullptr,nullptr,&delta,&player,0,1);
 assert(delta.x==0&&delta.y==0&&delta.z==7);
 s_petStepBudget.store(-1);PlayerRootMotionZeroZHook(nullptr,nullptr,&delta,&player,0,1);
 assert(delta.x==3&&delta.y==4&&delta.z==7);
 s_petStepBudget.store(0);PlayerRootMotionZeroZHook(nullptr,nullptr,&delta,&horse,0,1);
 assert(delta.x==3&&delta.y==4&&delta.z==7);
 PlayerRootMotionRotatedHook(nullptr,nullptr,&delta,&player,1,0);
 assert(delta.x==3&&delta.y==4&&delta.z==7&&rotatedCalls==1);
 rootResult=false;PlayerRootMotionZeroZHook(nullptr,nullptr,&delta,&player,0,1);
 assert(delta.x==3&&delta.y==4&&delta.z==7);rootResult=true;
 mounted=true;PlayerRootMotionZeroZHook(nullptr,nullptr,&delta,&player,0,1);
 assert(delta.x==0&&delta.y==0&&delta.z==0);mounted=false;
 resetOnRoot=true;s_petStepBudget.store(0);
 PlayerRootMotionZeroZHook(nullptr,nullptr,&delta,&player,0,1);
 assert(delta.x==3&&delta.y==4&&delta.z==7&&s_petStepBudget.load()==-1);
 std::printf("PASS: %u production arrivals, %u collision-bound arrivals, %u front/rear routes, eased turns, single-step finish, obstruction, callbacks and unchanged mounted/ordinary movement\n",arrivals,collisionArrivals,routedArrivals);
}
'''
with TemporaryDirectory(prefix='horse-pet-approach-') as temp:
    cpp=Path(temp)/'test.cpp'
    exe=cpp.with_suffix('')
    actions=block((ROOT/'nvse/GameProcess.h').read_text(),'enum AnimAction')+';\n'
    cpp.write_text(actions+fixture+state+support+production+tests)
    subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer',
                    '-I',str(ROOT),str(cpp),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
