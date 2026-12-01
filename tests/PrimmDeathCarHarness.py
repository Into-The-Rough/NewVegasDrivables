"""Run the production cover interaction with native engine boundaries substituted."""
import os
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / 'drivables/PrimmDeathCar.cpp').read_text()
source = source[source.index('namespace Drivables::PrimmDeathCar'):]
source = source.replace('(_ShowMessageBox)0x703E80', 'NativeShow')
source = source.replace('(_ShowMessageBox_Callback)0x5B4A70', 'NativeReadButton')
source = source.replace('(UInt8*)0x118C684', '&nativeButton').replace('(UInt32*)0x11CAC64', '&nativeScriptRef')
stubs = r'''
#include <cmath>

#include <cassert>
#include <cstdio>
#include <cstring>
#include <limits>
#include <string>
#define __cdecl
using UInt32=unsigned;using UInt8=unsigned char;using SInt32=long;
constexpr int _TRUNCATE=-1;
constexpr unsigned kFormType_TESObjectMISC=31,kAVCode_Repair=34;
using _ShowMessageBox_Callback=void(*)();
using _ShowMessageBox=bool(*)(const char*,unsigned,unsigned,_ShowMessageBox_Callback,unsigned,unsigned,float,float,...);
template<size_t N>void strncpy_s(char(&dst)[N],const char*src,int){std::strncpy(dst,src,N-1);dst[N-1]=0;}
struct TESWorldSpace { unsigned refID=0xDA726; };
struct TESObjectCELL { unsigned refID=0xD7845; };
static TESObjectCELL casino;
static TESWorldSpace worldspace;
struct TESForm {unsigned refID=0,typeID=0;bool reference=true;bool GetIsReference(){return reference;}};
constexpr unsigned kFormType_TESQuest=0x47;
struct TESQuest:TESForm {enum { kFlag_Completed=2,kFlag_Failed=0x40 }; unsigned questFlags=2;};
static TESQuest quest;
struct TESObjectREFR:TESForm{
 TESObjectCELL* parentCell=&casino;bool deleted=false,disabled=false,loaded=true;TESWorldSpace*world=&worldspace;
 struct {float x=0,y=0,z=0;} position;
 bool IsDeleted(){return deleted;}bool GetDisabled(){return disabled;}void*GetRefNiNode(){return loaded?this:nullptr;}
};
struct PlayerCharacter:TESObjectREFR{
 struct {float repair=100;float GetActorValue(unsigned){return repair;}}avOwner;
 static PlayerCharacter*GetSingleton();void AddItem(TESForm*,void*,int);
};
static PlayerCharacter player;
static TESObjectREFR wreck,car,parent,arrival,enabler;
static unsigned travels,travelMutation;
static bool missingArrival,missingQuest,missingEnabler,missingParent;
static TESForm tools;
static bool missingWreck,missingCar,missingTools,available,busy,blocked,recovered;
static unsigned world,mutation,removals,refunds,commits,reentries;
static long inventory,partial;
static bool removeFail,finishFail,showFail;
static std::string fault;
static unsigned recipeRepair,recipeTools;
static bool menu;
static UInt8 nativeButton;
static unsigned nativeScriptRef;
static void(*callback)();
static float alpha;
static bool tileMissing,riding;
static unsigned notifications;
struct InterfaceManager {unsigned currentMode=1; static InterfaceManager*GetSingleton();};
static InterfaceManager ui;
InterfaceManager*InterfaceManager::GetSingleton(){return &ui;}
struct MessageMenu{static void*Get(){return menu?&menu:nullptr;}};
PlayerCharacter*PlayerCharacter::GetSingleton(){return &player;}
TESForm*LookupForm(unsigned id){
 if(id==0x000D7892)return missingWreck?nullptr:&wreck;
 if(id==0x01000CBC)return missingCar?nullptr:&car;
 if(id==0x01000CA0)return missingTools?nullptr:&tools;
 if(id==20)return &player;
 if(id==0xDA115)return missingQuest?nullptr:&quest;
 if(id==0x161FD0)return missingEnabler?nullptr:&enabler;
 if(id==0x01000CBD)return missingParent?nullptr:&parent;
 if(id==0x01000CBF)return missingArrival?nullptr:&arrival;
 return nullptr;
}
template<class R>R ThisCall(unsigned address,TESObjectREFR*ref){assert(address==0x575D70);return ref->world;}
int NativeCallback(){return nativeButton;}
bool NativeShow(const char*,unsigned,unsigned,_ShowMessageBox_Callback cb,unsigned,unsigned,float,float,...){
 assert(!menu);callback=cb;menu=!showFail;return menu;
}
void NativeReadButton(){}

namespace Drivables{
unsigned SpawnedActorWorld(){return world;}
bool VehicleBusy(unsigned){return busy;}
namespace Racing{bool ServiceBlocked(unsigned){return blocked;}}
namespace VehicleServicePolicy{constexpr unsigned kCarRepairToolsLocal=0xCA0;}
namespace WorldDistribution{
 bool DeathCarRepairAvailable(unsigned id){return id==0x01000CBC&&available&&!recovered&&!fault.empty();}
 unsigned RestorationCount(unsigned,unsigned){return 1;}
 bool FinishDeathCarRepair(unsigned id){assert(id==0x01000CBC);if(finishFail)return false;assert(alpha==255);++commits;recovered=true;fault.clear();return true;}
}
namespace VehicleAccess{
 const char*Fault(unsigned){return fault.empty()?nullptr:fault.c_str();}
 unsigned RestorationPart(unsigned,unsigned&repair){repair=recipeRepair;return fault.empty()?0:recipeTools;}
}
long RefItemCount(PlayerCharacter*,TESForm*){return inventory;}
void RefRemoveItem(PlayerCharacter*,TESForm*,long);
void MoveToRef(TESObjectREFR*,TESObjectREFR*,float,float,float);
void Log(const char*,...){}
void CornerMessage(const char*){++notifications;}
bool ActorIsRiding(unsigned){return riding;}
UInt8*HudRootTile(){return tileMissing?nullptr:&nativeButton;}
UInt8*HudTileChild(UInt8*t,const char*name){assert(!strcmp(name,"vehPrimmRecoverySCR"));return t;}
void TileFloat(UInt8*t,const char*trait,float value){assert(t&&!strcmp(trait,"alpha"));alpha=value;}

}
'''
checks = r'''

void PlayerCharacter::AddItem(TESForm*,void*,int n){inventory+=n;++refunds;}
void Drivables::RefRemoveItem(PlayerCharacter*,TESForm*,long count){
 assert(alpha==255);
 ++removals;if(!removeFail)inventory-=partial?partial:count;
 switch(mutation){
 case 1: ++world;break;
 case 2: car.deleted=true;break;
 case 3: missingWreck=true;break;
 case 4: recipeRepair=50;break;
 case 5: player.avOwner.repair=74;break;
 case 6: player.position.x=1000;break;
 case 7: available=false;break;
 case 8: parent.disabled=false;break;
 case 9: car.loaded=true;break;
 case 10: fault="changed fault";break;
 case 11: ++reentries;assert(!PrimmDeathCar::Repair());PrimmDeathCar::Activate(&wreck,&player);PrimmDeathCar::Update(.1f);break;
 case 12: PrimmDeathCar::Reset();++world;break;
 case 13: missingTools=true;break;
 case 14: wreck.disabled=true;break;
 case 15: PrimmDeathCar::Reset();break;
 case 16: recipeTools=0;break;
 case 17: riding=true;break;
 case 18: blocked=true;break;
 case 19: enabler.disabled=false;break;
 case 20: quest.questFlags=0;break;
 case 21: missingArrival=true;break;
 case 22: missingParent=true;break;
 case 23: player.parentCell=nullptr;break;
 case 24: arrival.world=nullptr;break;
 }
}
void Drivables::MoveToRef(TESObjectREFR* who,TESObjectREFR* where,float x,float y,float z){
 assert(who==&player&&where==&arrival&&x==0&&y==0&&z==0);
 assert(PrimmDeathCar::s_phase==PrimmDeathCar::WaitScene&&alpha==255&&commits==1);++travels;
 if(travelMutation==1){PrimmDeathCar::Reset();++world;}
 if(travelMutation==2){PrimmDeathCar::Update(.1f);PrimmDeathCar::Activate(&wreck,&player);}
}
static void Reset(){
 using namespace Drivables;
 world=1;travels=travelMutation=0;missingArrival=missingQuest=missingEnabler=missingParent=false;
 quest=TESQuest();quest.typeID=kFormType_TESQuest;quest.reference=false;
 parent=TESObjectREFR();parent.disabled=true;arrival=TESObjectREFR();enabler=TESObjectREFR();enabler.disabled=true;
 player=PlayerCharacter();player.world=nullptr;player.refID=20;player.avOwner.repair=75;
 car=TESObjectREFR();car.refID=0x01000CBC;
 car.disabled=true;car.loaded=false;wreck=TESObjectREFR();wreck.refID=0x000D7892;
 tools=TESForm();tools.refID=0x01000CA0;tools.typeID=kFormType_TESObjectMISC;tools.reference=false;
 inventory=1;recipeRepair=75;recipeTools=tools.refID;fault="engine unfinished";
 available=true;missingCar=missingWreck=missingTools=busy=blocked=recovered=removeFail=finishFail=showFail=menu=false;
 removals=refunds=commits=mutation=partial=reentries=notifications=0;nativeButton=0xFF;
 tileMissing=riding=false;ui.currentMode=1;alpha=0;PrimmDeathCar::Bind(1);
}
namespace H=Drivables::PrimmDeathCar;
static void Click(unsigned button){nativeButton=button;callback();menu=false;H::Update(.1f);}
static void Start(){assert(H::Activate(&wreck,&player)&&menu);Click(0);}
static void Commit(){
 Start();assert(inventory==1&&commits==0&&alpha==0);
 for(unsigned i=0;i<4;++i){H::Update(.1f);assert(commits==0&&removals==0);}
 assert(alpha==255);H::Update(.1f);
}
static void Finish(bool stream=true){
 if(stream){wreck.disabled=true;wreck.loaded=false;car.disabled=false;car.loaded=true;parent.disabled=false;player.world=&worldspace;player.parentCell=nullptr;player.position=arrival.position;}
 for(unsigned i=0;i<120;++i)H::Update(.1f);
 assert(alpha==0&&H::s_phase==H::Idle);
}
int main(){
 Reset();assert(!H::Activate(nullptr,&player));TESObjectREFR other;
 assert(!H::Activate(&other,&player));assert(H::Activate(&wreck,&other)&&!menu);
 assert(H::Activate(&wreck,&player));Click(1);assert(inventory==1&&removals==0&&alpha==0);
 Reset();Commit();assert(inventory==0&&commits==1&&recovered&&alpha==255);Finish();assert(notifications==1);
 assert(H::Activate(&wreck,&player)&&!menu&&removals==1);
 Reset();inventory=0;Start();assert(removals==0&&commits==0&&alpha==0&&H::s_phase==H::Idle);
 Reset();player.avOwner.repair=74;Start();assert(removals==0&&H::s_phase==H::Idle);
 Reset();player.avOwner.repair=std::numeric_limits<float>::quiet_NaN();Start();assert(removals==0);
 for(unsigned m=1;m<=24;++m){
  Reset();mutation=m;Commit();
  if(m==11){assert(commits==1&&removals==1&&reentries==1&&!menu);Finish();continue;}
  assert(commits==0);
  if(m==1||m==12||m==13){assert(refunds==0);}else assert(inventory==1&&refunds==1);
  Finish(false);
 }
 Reset();removeFail=true;Commit();assert(inventory==1&&refunds==0&&commits==0);Finish(false);
 Reset();finishFail=true;Commit();assert(inventory==1&&refunds==1&&!fault.empty());Finish(false);
 Reset();partial=2;Commit();assert(refunds==0&&commits==0);Finish(false);
 Reset();tileMissing=true;Start();assert(removals==0&&alpha==0&&H::s_phase==H::Idle);
 Reset();Start();H::Update(.1f);assert(alpha>0);tileMissing=true;H::Update(.1f);assert(removals==0&&H::s_phase==H::Idle);
 Reset();Start();H::Update(.1f);ui.currentMode=2;H::Update(.1f);assert(alpha==0&&removals==0);
 Reset();Start();++world;H::Update(.1f);assert(alpha==0&&removals==0);
 Reset();Start();H::Reset();H::Update(.1f);assert(alpha==0&&removals==0);
 Reset();assert(H::Activate(&wreck,&player));H::Reset();Click(0);assert(removals==0);
 Reset();assert(H::Activate(&wreck,&player));menu=false;H::Update(.1f);assert(removals==0);
 Reset();showFail=true;assert(H::Activate(&wreck,&player)&&!menu);H::Update(.1f);assert(removals==0);
 Reset();Start();H::Update(-1);H::Update(std::numeric_limits<float>::quiet_NaN());assert(alpha==0&&removals==0);
 H::Update(100);assert(alpha>0&&alpha<255&&removals==0);
 Reset();Start();player.position.x=1000;for(unsigned i=0;i<20;++i)H::Update(.1f);assert(removals==0&&alpha==0);
 Reset();Commit();Finish(false);assert(commits==1&&inventory==0&&alpha==0);
 Reset();Commit();H::Reset();H::Update(.1f);assert(commits==1&&inventory==0&&recovered&&alpha==0);
 Reset();available=false;assert(H::Activate(&wreck,&player)&&!menu);
 Reset();car.loaded=true;assert(H::Activate(&wreck,&player)&&!menu);
 Reset();wreck.parentCell=nullptr;assert(H::Activate(&wreck,&player)&&!menu);
 Reset();tools.typeID=0;Start();assert(removals==0);
 Reset();riding=true;assert(H::Activate(&wreck,&player)&&!menu);
 for(unsigned flags:{0u,64u,66u}){Reset();quest.questFlags=flags;assert(H::Activate(&wreck,&player)&&!menu&&removals==0);}
 Reset();enabler.disabled=false;assert(H::Activate(&wreck,&player)&&!menu&&removals==0);
 Reset();missingQuest=true;H::Bind(1);assert(H::Activate(&wreck,&player)&&!menu);
 Reset();missingEnabler=true;assert(H::Activate(&wreck,&player)&&!menu);
 Reset();missingArrival=true;assert(H::Activate(&wreck,&player)&&!menu);
 Reset();missingParent=true;assert(H::Activate(&wreck,&player)&&!menu);
 Reset();Commit();assert(travels==1&&H::s_phase==H::WaitScene);
 ui.currentMode=2;for(unsigned i=0;i<100;++i)H::Update(.1f);assert(alpha==255&&commits==1);
 ui.currentMode=1;Finish();assert(travels==1&&inventory==0);
 Reset();travelMutation=1;Commit();assert(H::s_phase==H::Idle&&alpha==0&&commits==1);H::Update(.1f);assert(travels==1);
 Reset();travelMutation=2;Commit();Finish();assert(commits==1&&travels==1&&!menu);
 Reset();Commit();player.world=&worldspace;player.position.x=10000;car.loaded=true;car.disabled=false;
 H::Update(.1f);H::Update(.1f);assert(H::s_phase==H::WaitScene);Finish(false);
 puts("Primm Death Car: opaque commit, streaming/timeout, exact payment, rollback, reentry and load cancellation passed");
}
'''
with tempfile.TemporaryDirectory(prefix='primm-death-car-') as directory:
    path = Path(directory)
    header = (ROOT / 'drivables/PrimmDeathCar.h').read_text().split('namespace Drivables::PrimmDeathCar')[1]
    (path / 'test.cpp').write_text(stubs + '\nnamespace Drivables::PrimmDeathCar' + header + source + checks)
    for flags in (['-O2'], ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie']):
        subprocess.run([os.environ.get('CXX', 'g++'), '-std=c++17', *flags, str(path / 'test.cpp'), '-o', str(path / 'test')], check=True)
        subprocess.run([str(path / 'test')], check=True)
