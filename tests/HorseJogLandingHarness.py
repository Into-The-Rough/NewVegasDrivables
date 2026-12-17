"""Replay release, native KF text keys, raw controls, interruptions and collision handoff."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
source = (root/'drivables/HorseJogLanding.cpp').read_text()
source = source[source.index('namespace Drivables::HorseJogLanding'):]
source = source.replace('*(const UInt8*)0x11F35C8', 'padActive')
fixture = r'''
#include <cassert>
#include <cmath>
#include <cstring>
#include <initializer_list>
#include <strings.h>
#include "drivables/LivingMount.h"
#include "drivables/HorseJogLanding.h"
#include "drivables/ExitClearancePolicy.h"
#include "drivables/RideControlsPolicy.h"
#define _strnicmp strncasecmp
using UInt32=unsigned;
unsigned ticks=0;
unsigned long GetTickCount(){return ticks;}
bool padActive=false,paused=false,config=false,command=false,riding=false,mounting=false,clear=true;
bool down[32]{},pressed[32]{};
enum {eCtrlID_Forward,eCtrlID_Backward,eCtrlID_Left,eCtrlID_Right,eCtrlID_Attack,eCtrlID_Activate,eCtrlID_AimBlock,eCtrlID_ReadyItem,eCtrlID_Crouch,eCtrlID_Run,eCtrlID_AlwaysRun,eCtrlID_AutoMove,eCtrlID_Jump,kKeyState_Pressed};
struct NiVector3 {float x=0,y=0,z=0;};
struct Cell {unsigned refID=1;} cell;
struct ActorMover {enum {kMoveFlag_Sneaking=1,kMoveFlag_Jump=2,kMoveFlag_Fall=4,kMoveFlag_Flying=8,kMoveFlag_Swimming=16};unsigned flags=0;unsigned GetMovementFlags(){return flags;}} mover;
struct NiControllerSequence {enum {kCycle_Loop};};
struct Name {const char* name;const char* Get()const{return name;}};
struct Key {float m_fTime;Name m_kText;};
struct Keys {unsigned m_uiNumKeys;Key* m_pKeys;};
struct Group {unsigned groupIndex=7;} group;
Key markers[]={{.167f,{"Enum: Left\r\n"}},{.567f,{"Enum: Right\r\n"}}};
Keys keys{2,markers};
struct BSAnimGroupSequence {Group* animGroup=&group;int cycleType=0; float lastScaledTime=0,beginKeyTime=0,endKeyTime=.8f;Keys* textKeyData=&keys;} sequence,fpsequence;
struct Data {enum {kSequence_Movement=1};BSAnimGroupSequence* animSequence[2]={nullptr,&sequence};} data,fp;
using AnimData=Data;
struct Process {Data* GetAnimData(){return &data;}} process;
class PlayerCharacter {public:enum {kControlFlag_Movement=1};unsigned pcControlFlags=0;ActorMover* actorMover=&mover;Process* baseProcess=&process;
 NiVector3 position{},rotation{};Cell* parentCell=&cell;bool dead=false,knocked=false,alwaysRun=true,third=true;
 Data* animData1stPerson=&fp;bool IsThirdPerson(){return third;}bool GetDead(){return dead;}bool GetHasKnockedState(){return knocked;}static PlayerCharacter* GetSingleton();
} player;
PlayerCharacter* PlayerCharacter::GetSingleton(){return &player;}
struct Horse {Cell* parentCell=&cell;} animal;
struct InterfaceManager {unsigned currentMode=1,pipBoyMode=0;static InterfaceManager* GetSingleton();} ui;
InterfaceManager* InterfaceManager::GetSingleton(){return &ui;}
struct OSInputGlobals {unsigned forward=0,run=0;void ForceControl(unsigned code){if(code==eCtrlID_Forward)++forward;else if(code==eCtrlID_Run)++run;else assert(false);}} input;
namespace Drivables {
 bool HorseCareDriving(){return riding;} bool HorseCareMounting(){return mounting;}
 Horse* ResolveVehicleRef(unsigned h){return h==8?&animal:nullptr;}
 bool ConsoleIsOpen(){return paused;}
 namespace ConfigMenu{bool IsOpen(){return config;}}
 namespace HorseCommandMenu{bool IsOpen(){return command;}}
 namespace ExitClearance {bool invalidate=false;bool HorseLane(Horse*,const NiVector3&,float,float range){
  assert(range>=190);if(invalidate)HorseJogLanding::Reset();return clear;}}
 namespace RideControls {PadState pad; const PadState& Pad(){return pad;}
 bool ControlHeld(unsigned c){return down[c];} bool ControlState(unsigned c,unsigned){return pressed[c];}}
 void Log(const char*,...){}
}
'''
tests = r'''
using namespace Drivables;
using namespace Drivables::HorseJogLanding;
void Start(){
 Reset();player={};ui={};input={};mover={};sequence={};fpsequence={};fp.animSequence[1]=&fpsequence;
 padActive=paused=config=command=riding=mounting=ExitClearance::invalidate=false;
 clear=true;RideControls::pad={};memset(down,0,sizeof(down));memset(pressed,0,sizeof(pressed));ticks=0;
}
int main(){
 for(int hz:{30,60,144})for(bool first:{false,true})for(bool pad:{false,true}){
  Start();padActive=pad;player.third=!first;player.alwaysRun=false;
  Begin(&player,8,{},{0,1,0});assert(s_landing.active);
  for(int i=0; i<hz && s_landing.active; ++i){
   float t=float(i)/hz;
   auto& seq=first?fpsequence:sequence;seq.lastScaledTime=std::fmod(t,.8f);
   if(pad)down[eCtrlID_Attack]=true;
   ticks=unsigned(1000*t);player.position.y=t*160;
   Inject(&input);
  }
  assert(!s_landing.active && ticks>=560 && ticks<610 && input.forward);
  assert(pad?input.run==0:input.run==input.forward);
  unsigned count=input.forward;Inject(&input);assert(input.forward==count);
 }
 for(unsigned why=0;why<21;++why){
  Start();Begin(&player,8,{},{0,1,0});
  switch(why){
  case 0: down[eCtrlID_Left]=true; break;case 1:down[eCtrlID_Backward]=true;break;
  case 2:down[eCtrlID_Jump]=true;break;case 3:down[eCtrlID_Right]=true;break;
  case 4:pressed[eCtrlID_Activate]=true;break;case 5:pressed[eCtrlID_Attack]=true;break;
  case 6:paused=true;break; case 7:config=true;break;case 8:ui.currentMode=2;break;
  case 9:riding=true;break;case 10:mounting=true;break;case 11:player.position.x=80;break;
  case 12:padActive=true;RideControls::pad.leftY=12000;break;case 13:player.dead=true;break;
  case 14:player.rotation.z=.5f;break;case 15:mover.flags=ActorMover::kMoveFlag_Fall;break;
  case 16:player.position.y=250;break;case 17:ticks=1000;break;
  case 18:player.pcControlFlags=1;break;case 19:command=true;break;case 20:Reset();break;
  }
  Inject(&input);assert(!s_landing.active&&!input.forward);
 }
 for(unsigned why=0;why<7;++why){
  Start();NiVector3 v{0,1,0};
  if(why==0)player.position.z=20;
  if(why==1)player.position.x=32;
  if(why==2)clear=false;
  if(why==3)player.rotation.z=1;
  if(why==4)v.x=v.y=0;
  if(why==5)v.x=NAN;
  if(why==6)ExitClearance::invalidate=true;
  Begin(&player,8,{},v);Inject(&input);assert(!input.forward);
 }
 Start(); sequence.lastScaledTime=.5f; Begin(&player,8,{},{0,1,0});Inject(&input);
 sequence.lastScaledTime=.6f;Inject(&input);sequence.lastScaledTime=.06f;Inject(&input);
 assert(s_landing.active);sequence.lastScaledTime=.2f;Inject(&input);assert(!s_landing.active);
 Start();Begin(&player,8,{},{0,1,0});sequence.lastScaledTime=.2f;Inject(&input);
 sequence.lastScaledTime=.18f;Inject(&input);assert(s_landing.active&&!s_landing.planted);
 group.groupIndex=3;unsigned count=input.forward;Inject(&input);assert(!s_landing.active&&input.forward==count);
}
'''
with TemporaryDirectory() as folder:
    cpp = Path(folder)/'jog.cpp'
    binary = cpp.with_suffix('')
    cpp.write_text(fixture + source + tests)
    subprocess.run(['g++','-std=c++17','-O1','-g','-Wall','-Werror','-fsanitize=address,undefined',
                    '-I',str(root),str(cpp),'-o',str(binary)],check=True)
    subprocess.run([str(binary)],check=True)
print('jog release: native two plants, held RT, POV, 30/60/144 Hz, cancellation and unsafe endpoint gates passed')
