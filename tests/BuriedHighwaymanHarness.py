"""Run the production wreck interaction and payment with native calls substituted at boundaries."""
import os
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / 'drivables/BuriedHighwayman.cpp').read_text()
source = source[source.index('namespace Drivables::BuriedHighwayman'):]
source = source.replace('*(UInt8*)kMessageButton', 'nativeButton').replace('*(UInt32*)0x11CAC64', 'nativeScriptRef')
source = source.replace('((int(__cdecl*)())0x5B4A70)()', 'NativeCallback()')
source = source.replace('((ShowMessage)0x703E80)', 'Show')
stubs = r'''
#include <cassert>
#include <cstdio>
#include <cstring>
#include <limits>
#include <string>
#define __cdecl
using UInt32=unsigned;using UInt8=unsigned char;using SInt32=long;
constexpr int _TRUNCATE=-1;
constexpr unsigned kFormType_TESObjectMISC=31,kAVCode_Repair=34;
template<size_t N>void strncpy_s(char(&dst)[N],const char*src,int){std::strncpy(dst,src,N-1);dst[N-1]=0;}
struct TESWorldSpace {};
static TESWorldSpace worldspace;
struct TESForm {unsigned refID=0,typeID=0;bool reference=true;bool GetIsReference(){return reference;}};
struct TESObjectREFR:TESForm{
 bool deleted=false,disabled=false,loaded=true;TESWorldSpace*world=&worldspace;
 struct {float x=0,y=0,z=0;} position;
 bool IsDeleted(){return deleted;}bool GetDisabled(){return disabled;}void*GetRefNiNode(){return loaded?this:nullptr;}
};
struct PlayerCharacter:TESObjectREFR{
 struct {float repair=100;float GetActorValue(unsigned){return repair;}}avOwner;
 static PlayerCharacter*GetSingleton();void AddItem(TESForm*,void*,int);
};
static PlayerCharacter player;
static TESObjectREFR wreck,car;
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
static int(*callback)();
struct MessageMenu{static void*Get(){return menu?&menu:nullptr;}};
PlayerCharacter*PlayerCharacter::GetSingleton(){return &player;}
TESForm*LookupForm(unsigned id){
 if(id==0x15492B)return missingWreck?nullptr:&wreck;
 if(id==0x01000CAA)return missingCar?nullptr:&car;
 if(id==0x01000CA0)return missingTools?nullptr:&tools;
 if(id==20)return &player;
 return nullptr;
}
template<class R>R ThisCall(unsigned address,TESObjectREFR*ref){assert(address==0x575D70);return ref->world;}
int NativeCallback(){return nativeButton;}
bool Show(const char*,unsigned,unsigned,void*cb,unsigned,unsigned,float,float,const char*a,const char*b,void*){
 assert(!menu&&!strcmp(a,"Repair")&&!strcmp(b,"Leave"));callback=(int(*)())cb;menu=!showFail;return menu;
}
namespace Drivables{
unsigned SpawnedActorWorld(){return world;}
bool VehicleBusy(unsigned){return busy;}
namespace Racing{bool ServiceBlocked(unsigned){return blocked;}}
namespace VehicleServicePolicy{constexpr unsigned kCarRepairToolsLocal=0xCA0;}
namespace WorldDistribution{
 bool HighwaymanRepairAvailable(unsigned id){return id==0x01000CAA&&available&&!recovered&&!fault.empty();}
 bool FinishHighwaymanRepair(unsigned id){assert(id==0x01000CAA);if(finishFail)return false;++commits;recovered=true;fault.clear();return true;}
}
namespace VehicleAccess{
 const char*Fault(unsigned){return fault.empty()?nullptr:fault.c_str();}
 unsigned RestorationPart(unsigned,unsigned&repair){repair=recipeRepair;return fault.empty()?0:recipeTools;}
}
long RefItemCount(PlayerCharacter*,TESForm*){return inventory;}
void RefRemoveItem(PlayerCharacter*,TESForm*,long);
void Log(const char*,...){}
void CornerMessage(const char*){}
}
'''
checks = r'''
void PlayerCharacter::AddItem(TESForm*,void*,int n){inventory+=n;++refunds;}
void Drivables::RefRemoveItem(PlayerCharacter*,TESForm*,long count){
 ++removals;if(!removeFail)inventory-=partial?partial:count;
 switch(mutation){
 case 1: ++world;break;
 case 2: car.deleted=true;break;
 case 3: missingWreck=true;break;
 case 4: recipeRepair=50;break;
 case 5: player.avOwner.repair=99;break;
 case 6: player.position.x=1000;break;
 case 7: available=false;break;
 case 8: car.disabled=false;break;
 case 9: car.loaded=true;break;
 case 10: fault="changed fault";break;
 case 11: ++reentries;assert(!BuriedHighwayman::Repair());BuriedHighwayman::Activate(&wreck,&player);break;
 case 12: BuriedHighwayman::Reset();++world;break;
 case 13: missingTools=true;break;
 case 14: wreck.disabled=true;break;
 }
}
static void Reset(){
 using namespace Drivables;
 world=1;player=PlayerCharacter();player.refID=20;car=TESObjectREFR();car.refID=0x01000CAA;
 car.disabled=true;car.loaded=false;wreck=TESObjectREFR();wreck.refID=0x15492B;
 tools=TESForm();tools.refID=0x01000CA0;tools.typeID=kFormType_TESObjectMISC;tools.reference=false;
 inventory=2;recipeRepair=100;recipeTools=tools.refID;fault="engine seized";
 available=true;missingCar=missingWreck=missingTools=busy=blocked=recovered=removeFail=finishFail=showFail=menu=false;
 removals=refunds=commits=mutation=partial=reentries=0;nativeButton=0xFF;
 BuriedHighwayman::Bind(1);
}
static void Click(unsigned button){nativeButton=button;callback();menu=false;Drivables::BuriedHighwayman::Update();}
int main(){
 namespace H=Drivables::BuriedHighwayman;
 Reset();assert(H::Activate(&wreck,&player)&&menu&&commits==0&&inventory==2);Click(1);
 assert(commits==0&&inventory==2&&!recovered&&!fault.empty());
 Reset();assert(H::Activate(&wreck,&player));Click(0);assert(commits==1&&inventory==0&&recovered);
 assert(!H::Repair()&&removals==1&&commits==1);
 Reset();inventory=1;assert(H::Activate(&wreck,&player));Click(0);assert(inventory==1&&removals==0&&commits==0);
 Reset();player.avOwner.repair=99;assert(!H::Repair()&&removals==0);
 Reset();player.avOwner.repair=std::numeric_limits<float>::quiet_NaN();assert(!H::Repair());
 for(unsigned m=1;m<=14;++m){
  Reset();mutation=m;bool ok=H::Repair();
  if(m==11){assert(ok&&commits==1&&removals==1&&reentries==1&&!menu);continue;}
  assert(!ok&&commits==0);
  if(m==1||m==12||m==13){assert(refunds==0);}else assert(inventory==2&&refunds==1);
 }
 Reset();partial=1;assert(!H::Repair()&&inventory==2&&refunds==1&&commits==0);
 Reset();removeFail=true;assert(!H::Repair()&&inventory==2&&refunds==0);
 Reset();finishFail=true;assert(!H::Repair()&&inventory==2&&refunds==1&&!fault.empty());
 Reset();assert(H::Activate(&wreck,&player));++world;Click(0);assert(removals==0&&commits==0);
 Reset();assert(H::Activate(&wreck,&player));H::Reset();Click(0);assert(removals==0);
 Reset();assert(H::Activate(&wreck,&player));menu=false;H::Update();assert(removals==0);
 Reset();showFail=true;assert(H::Activate(&wreck,&player)&&!menu);H::Update();assert(removals==0);
 Reset();available=false;assert(H::Activate(&wreck,&player)&&!menu);
 Reset();car.loaded=true;assert(H::Activate(&wreck,&player)&&!menu);
 Reset();wreck.world=nullptr;assert(!H::Repair());
 Reset();tools.typeID=0;assert(!H::Repair()&&removals==0);
 Reset();TESObjectREFR other;assert(!H::Activate(&other,&player));assert(H::Activate(&wreck,&other)&&!menu);
 puts("buried Highwayman: UI, exact payment, cancel/failure, reentry, load and callback lifetime passed");
}
'''
with tempfile.TemporaryDirectory(prefix='highwayman-wreck-') as directory:
    path = Path(directory)
    header = (ROOT / 'drivables/BuriedHighwayman.h').read_text().split('namespace Drivables::BuriedHighwayman')[1]
    (path / 'test.cpp').write_text(stubs + '\nnamespace Drivables::BuriedHighwayman' + header + source + checks)
    for flags in (['-O2'], ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie']):
        subprocess.run([os.environ.get('CXX', 'g++'), '-std=c++17', *flags, str(path / 'test.cpp'), '-o', str(path / 'test')], check=True)
        subprocess.run([str(path / 'test')], check=True)
