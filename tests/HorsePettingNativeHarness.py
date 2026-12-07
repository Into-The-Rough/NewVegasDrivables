"""Exercise the production petting coordinator's paired outcome and cancellation wiring."""
import ast
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[1]
module = ast.parse((ROOT/'tests/HorsePetHolsterHarness.py').read_text())
values = {node.targets[0].id: ast.literal_eval(node.value) for node in module.body
          if isinstance(node,ast.Assign) and isinstance(node.targets[0],ast.Name)
          and isinstance(node.value,ast.Constant)}


def block(text, signature):
    start = text.index(signature)
    end = text.index('{',start)+1
    depth = 1
    while depth:
        depth += (text[end] == '{')-(text[end] == '}')
        end += 1
    return text[start:end]


source = (ROOT/'drivables/HorsePetting.cpp').read_text()
actions = block((ROOT/'nvse/GameProcess.h').read_text(),'enum AnimAction')+';\n'
controls = block((ROOT/'nvse/GameOSDepend.h').read_text(),'enum ControlCode')+';\n'
fixture = values['fixture'].replace('namespace HorseReciprocalCare {\n void Update(float){}\n bool Busy(){return false;}\n}', '')
fixture = fixture.replace('void Log(const char*,...){}', 'void Log(const char*,...){}\nvoid SetAngleZ(PlayerCharacter*,float,float,float){}')
fixture = fixture.replace('struct InterfaceManager {int currentMode=1;}', 'struct InterfaceManager {int currentMode=1;static InterfaceManager* GetSingleton();}')
fixture += r'''
#include "drivables/HorseReciprocalCare.h"
namespace HorseReciprocalCare = Drivables::HorseReciprocalCare;
unsigned s_petGeneration=0,withdrawals=0,contacts=0,completed=0;
bool resetOnUpdate=false,resetOnContact=false;
unsigned down=0,suppressed=0;
constexpr int kKeyState_Held=0;
struct OSInputGlobals {bool GetControlState(ControlCode code,int){return down&(1u<<code);}} input;
InterfaceManager* InterfaceManager::GetSingleton(){return &ui;}
HorseReciprocalCare::Sample next{HorseReciprocalCare::Status::Waiting,0,false};
void StopHorsePetting(bool,const char*);

namespace Drivables::HorseReciprocalCare {
 Sample Update(float){if(resetOnUpdate)StopHorsePetting(false,"callback");return next;}
 bool Busy(){return false;}
 void Withdraw(){++withdrawals;}
}
namespace HorseReactions {
 void StandingContact(unsigned, bool){++contacts;if(resetOnContact)StopHorsePetting(false,"contact callback");}
}
'''
state = block(source,'struct HorsePettingState')+';\nHorsePettingState s_horsePetting;\n'
support = r'''
void StopHorsePetting(bool success,const char* reason){++s_petGeneration;++stops;completed+=success;stoppedReason=reason;s_horsePetting={};}
void PlayerCharacter::SetWantsWeaponOut(bool){assert(false);}
void Fresh(){
 player={};horse={};process={};ui={};s_horsePetting={};
 horse.position={};player.position={42.5f,59,0};s_horsePetting.route=HorsePetApproach::Plan(50,59);
 s_horsePetting.horseRefID=42;s_horsePetting.approaching=s_horsePetting.holstering=false;
 s_horsePetting.inputGate.sampled=true;
 available=true;paused=false;resetOnContact=resetOnUpdate=false;
 stops=completed=contacts=withdrawals=0;s_petGeneration=0;
 down=suppressed=0;
 next={HorseReciprocalCare::Status::Waiting,0,false};
}
'''
holster = block(source,'static bool UpdateHorsePetHolster(PlayerCharacter* player, float dt)')
update = block(source,'static float PetRootScale(') + '\n' + block(source,'void UpdateHorsePetting(float dt, InterfaceManager* ui)')
control_list = source[source.index('\tstatic const ControlCode kHorsePetControls'):source.index('\tconstexpr UInt32 kHorsePetPreviousXInput')]
inject = block(source,'void InjectHorsePettingInput(OSInputGlobals* input)')
inject = inject[:inject.index('\t\tfor (ControlCode control : kHorsePetControls) SuppressMappedControl')]+'++suppressed;\n}\n'
tests = r'''
int main(){
 using Status=HorseReciprocalCare::Status;
 Fresh();UpdateHorsePetting(.1f,&ui);assert(!contacts&&!completed&&!stops);
 next={Status::Playing,1.2f,true};UpdateHorsePetting(.1f,&ui);assert(contacts==1&&!completed);
 next={Status::Playing,2,false};UpdateHorsePetting(.1f,&ui);assert(contacts==1&&!completed);
 next={Status::Completed,3.6f,false};UpdateHorsePetting(.1f,&ui);assert(completed==1&&stops==1);
 UpdateHorsePetting(.1f,&ui);assert(completed==1&&contacts==1);
 Fresh();s_horsePetting.cancelControl=0;next={Status::Withdrawing,1.5f,false};
 UpdateHorsePetting(.1f,&ui);assert(withdrawals==1&&stops==0&&completed==0);
 next={Status::Cancelled,1.5f,false};UpdateHorsePetting(.1f,&ui);assert(stops==1&&!completed);
 Fresh();s_horsePetting.cancelControl=0;next={Status::Completed,3.6f,false};
 UpdateHorsePetting(.1f,&ui);assert(stops==1&&!completed);
 Fresh();player.root.m_transformWorld.scale=.8f;s_horsePetting.route=HorsePetApproach::Plan(50,59,.8f,1);
 player.root.m_transformWorld.scale+=.000001f;
 next={Status::Playing,1.2f,true};UpdateHorsePetting(.1f,&ui);assert(contacts==1&&!stops);
 player.root.m_transformWorld.scale=1.2f;next={Status::Completed,3.6f,false};UpdateHorsePetting(.1f,&ui);assert(stops==1&&!completed);
 Fresh();next={Status::Failed,1.5f,false};UpdateHorsePetting(.1f,&ui);assert(stops==1&&!completed);
 Fresh();next={Status::Completed,3.6f,false};resetOnUpdate=true;UpdateHorsePetting(.1f,&ui);assert(stops==1&&!completed);
 Fresh();next={Status::Playing,1.2f,true};resetOnContact=true;UpdateHorsePetting(.1f,&ui);assert(stops==1&&contacts==1&&!completed);
 Fresh();paused=true;next={Status::Completed,3.6f,false};UpdateHorsePetting(.1f,&ui);assert(!stops&&!completed);
 Fresh();player.position.x=35.9f;next={Status::Playing,1.2f,true};UpdateHorsePetting(.1f,&ui);assert(stops==1&&!contacts);
 for(float height:{2.001f,7.790f,22.833f,4.034f,-5.313f,-4.290f,5.546f,-30.559f,8.747f,-40.f,40.f}){
  Fresh();player.position.z=height;
  next={Status::Playing,1.2f,true};UpdateHorsePetting(.1f,&ui);
  assert(!stops&&contacts==1&&s_horsePetting.seen);
  next={Status::Completed,3.6f,false};UpdateHorsePetting(.1f,&ui);
  assert(stops==1&&completed==1&&contacts==1);
 }
 for(float height:{NAN,INFINITY,-INFINITY}){
  Fresh();player.position.z=height;UpdateHorsePetting(.1f,&ui);assert(stops==1&&!contacts);
 }
 Fresh();horse.rotation.z=.001f;UpdateHorsePetting(.1f,&ui);assert(stops==1&&!contacts);
 Fresh();down=1u<<eCtrlID_Forward;InjectHorsePettingInput(&input);
 assert(s_horsePetting.cancelControl==eCtrlID_Forward&&suppressed==1);
 InjectHorsePettingInput(&input);assert(suppressed==2);
 Fresh();s_horsePetting.approaching=true;down=1u<<eCtrlID_Forward;InjectHorsePettingInput(&input);
 assert(s_horsePetting.cancelControl==eCtrlID_Forward&&!suppressed);
 Fresh();s_horsePetting.inputGate={};down=1u<<eCtrlID_Forward;InjectHorsePettingInput(&input);
 assert(s_horsePetting.cancelControl<0&&suppressed==1);
 puts("PASS: paired contact/reward wiring, withdrawal waits, pause, placement loss and callback invalidation");
}
'''
with TemporaryDirectory(prefix='horse-petting-native-') as tmp:
    cpp = Path(tmp)/'test.cpp'
    exe = cpp.with_suffix('')
    cpp.write_text(actions+controls+fixture+state+support+holster+update+control_list+inject+tests)
    subprocess.run(['g++','-std=c++17','-O1','-fsanitize=address,undefined','-I',str(ROOT),str(cpp),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
