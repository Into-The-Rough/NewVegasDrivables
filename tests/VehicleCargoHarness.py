"""Run the production cargo hook with native transfer/weight boundaries replaced."""
from pathlib import Path
import re
import subprocess

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT / 'build/cargo_limits_20260912'
WORK.mkdir(parents=True, exist_ok=True)
source = (ROOT / 'drivables/VehicleCargo.cpp').read_text()
source = re.sub(r'^#include .*\n', '', source, flags=re.M)
start = source.index('\t__declspec(naked) static void TransferOriginal()')
end = source.index('\n\tstatic double ItemWeight', start)
source = source[:start] + '\tstatic void TransferOriginal() {}\n' + source[end:]

prefix = r'''
#include "drivables/Config.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <limits>
#include <vector>
#include <sys/mman.h>
#define __thiscall
#define __fastcall
template<size_t N, class... A> void sprintf_s(char (&s)[N], const char* fmt, A... a) { std::snprintf(s,N,fmt,a...); }
constexpr UInt32 kFormType_TESObjectWEAP = 40;
constexpr UInt32 kPerkEntry_AdjustHeavyWeaponWeight = 73;
struct TESForm {
 UInt32 refID=1, typeID=0; double weight=10; bool quest=false, ammo=false;
 bool IsPersistentOrQuestItem() { return quest; }
};
struct TESObjectWEAP : TESForm {
 enum { kWeaponModEffect_DecreaseWeight=4 };
 double reduction=0;
};
struct TESObjectREFR : TESForm {
 Drivables::Config* config=nullptr; float cargo=0; bool deleted=false;
 bool IsDeleted() { return deleted; }
};
struct PlayerCharacter : TESObjectREFR {
 UInt32 isHardcore=0;
 static PlayerCharacter* GetSingleton();
};
struct ContChangesEntry {
 union { TESForm* type; TESObjectWEAP* weapon; };
 SInt32 countDelta=1; bool modified=false;
 bool HasWeaponMod(UInt32 effect) { assert(effect==4); return modified; }
};
struct Tile {};
struct MenuItemEntryList {
 std::vector<std::pair<ContChangesEntry*,Tile*>> rows;
 Tile* GetTileFromItem(ContChangesEntry** entry) {
  for (auto r:rows) if (r.first==*entry) return r.second;
  return nullptr;
 }
};
struct ContainerMenu {
 TESObjectREFR* containerRef=nullptr; MenuItemEntryList leftItems,rightItems;
 MenuItemEntryList* currentItems=nullptr;
 static ContainerMenu* Get();
};
static ContainerMenu* activeMenu;
static PlayerCharacter* activePlayer;
static TESObjectREFR* liveVehicle;
static float perkMultiplier=1;
static bool weightAvailable=true;
static int transfers=0, reads=0, messages=0, patches=0;
static std::function<void()> perkCallback, weightCallback, transferCallback;
PlayerCharacter* PlayerCharacter::GetSingleton() { return activePlayer; }
ContainerMenu* ContainerMenu::Get() { return activeMenu; }
TESForm* LookupForm(UInt32 id) { return liveVehicle && id==liveVehicle->refID ? liveVehicle : nullptr; }
template<class T> T ThisCall(UInt32 address,TESObjectWEAP* weapon,bool mod) {
 assert(address==0x4BE380); return T(weapon->weight-(mod?weapon->reduction:0));
}
template<class T> T CdeclCall(UInt32 address,TESForm* form,bool hardcore) {
 assert(address==0x48EBC0); return T(form->ammo&&!hardcore?-1:form->weight);
}
void ApplyPerkModifiers(UInt32 effect,TESObjectREFR* player,float* value) {
 assert(effect==73 && player==activePlayer); *value=perkMultiplier;
 if(perkCallback) perkCallback();
}
void Log(const char*,...) {}
void WriteRelJump(UInt32 address,UInt32) { ++patches; std::memset((void*)address,0xE9,5); }
void SafeWrite8(UInt32 address,UInt32 value) { ++patches; *(unsigned char*)address=value; }
namespace Drivables {
 Config* ProfileForVehicle(TESObjectREFR* ref) { return ref->config; }
 void CornerMessage(const char*) { ++messages; }
 bool VehicleCargoWeight(TESObjectREFR* vehicle,float& weight) {
  ++reads; weight=vehicle->cargo; if(weightCallback) weightCallback(); return weightAvailable;
 }
}
'''

suffix = r'''
using namespace Drivables::VehicleCargo;
static double Effective(ContChangesEntry* e) {
 if(e->type->quest) return 0;
 if(e->type->typeID==kFormType_TESObjectWEAP) {
  double w=e->weapon->weight-(e->modified?e->weapon->reduction:0);
  return w>=10?w*perkMultiplier:w;
 }
 return e->type->ammo&&!activePlayer->isHardcore?0:std::max(0.0,e->type->weight);
}
static void NativeTransfer(ContainerMenu* menu,void*,ContChangesEntry* entry,SInt32 count) {
 ++transfers;
 if(menu && entry && count>0) {
  double amount=Effective(entry)*count;
  menu->containerRef->cargo += float(menu->currentItems==&menu->leftItems?amount:-amount);
 }
 if(transferCallback) transferCallback();
}
struct Fixture {
 Drivables::Config config; TESObjectREFR vehicle; PlayerCharacter player;
 ContainerMenu menu; TESForm form; ContChangesEntry entry; Tile tile;
 Fixture() {
  perkCallback=weightCallback=transferCallback={}; transfers=reads=messages=0;
  perkMultiplier=1; weightAvailable=true; config.cargoLimit=400;
  vehicle.refID=42; vehicle.config=&config; liveVehicle=&vehicle; activePlayer=&player;
  menu.containerRef=&vehicle; menu.currentItems=&menu.leftItems; activeMenu=&menu;
  entry.type=&form; menu.leftItems.rows.push_back({&entry,&tile}); s_transfer=NativeTransfer;
  assert(!s_transferring);
 }
 void Put(SInt32 count=1) { TransferHook(&menu,nullptr,&tile,&entry,count); assert(!s_transferring); }
};
int main() {
 auto page = mmap((void*)(kTransferEntry & ~UInt32(4095)),4096,PROT_READ|PROT_WRITE,
  MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED_NOREPLACE,-1,0);
 assert(page!=MAP_FAILED);
 s_transfer=nullptr; InitHooks(); assert(!Ready() && patches==0);
 unsigned char bytes[]={0x55,0x8B,0xEC,0x83,0xEC,0x54,0x89};
 std::memcpy((void*)kTransferEntry,bytes,sizeof(bytes)); InitHooks();
 assert(Ready() && patches==2 && *(unsigned char*)(kTransferEntry+5)==0x90
  && *(unsigned char*)(kTransferEntry+6)==0x89);
 InitHooks(); assert(patches==2); munmap(page,4096);
 {Fixture f; f.vehicle.cargo=390;f.Put();assert(transfers==1 && f.vehicle.cargo==400);}
 {Fixture f; f.vehicle.cargo=391;f.Put();assert(!transfers && messages==1 && f.vehicle.cargo==391);}
 {Fixture f; f.vehicle.cargo=370;f.Put(4);assert(!transfers && f.vehicle.cargo==370);f.Put(3);assert(transfers==1 && f.vehicle.cargo==400);}
 {Fixture f; f.vehicle.cargo=700;f.Put();assert(!transfers);f.menu.currentItems=&f.menu.rightItems;f.Put(5);assert(transfers==1 && f.vehicle.cargo==650 && reads==1);}
 {Fixture f; f.vehicle.cargo=401;f.form.weight=0;f.Put();assert(!transfers && f.vehicle.cargo==401);}
 {Fixture f; f.vehicle.cargo=400;f.form.weight=0;f.Put(100000);assert(transfers==1 && f.vehicle.cargo==400);}
 {Fixture f; f.vehicle.cargo=400;f.form.ammo=true;f.Put(100);assert(transfers==1);f.player.isHardcore=1;f.Put();assert(transfers==1 && messages==1);}
 {Fixture f; f.vehicle.cargo=400;f.form.quest=true;f.Put();assert(transfers==1 && f.vehicle.cargo==400);}
 {Fixture f; f.form.weight=-1;f.Put();assert(transfers==1 && f.vehicle.cargo==0);}
 {Fixture f; f.form.weight=-2;f.Put();assert(!transfers && messages==1);}
 {Fixture f; TESObjectWEAP weapon;weapon.typeID=kFormType_TESObjectWEAP;weapon.weight=20;weapon.reduction=8;
  f.entry.weapon=&weapon;f.entry.modified=true;perkMultiplier=.5f;f.vehicle.cargo=394;f.Put();assert(transfers==1 && f.vehicle.cargo==400);}
 {Fixture f; TESObjectWEAP weapon;weapon.typeID=kFormType_TESObjectWEAP;weapon.weight=20;weapon.reduction=15;
  f.entry.weapon=&weapon;f.entry.modified=true;perkMultiplier=.5f;f.vehicle.cargo=395;f.Put();assert(transfers==1 && f.vehicle.cargo==400);}
 {Fixture f; f.form.weight=std::numeric_limits<double>::quiet_NaN();f.Put();assert(!transfers && messages==1);}
 {Fixture f; f.vehicle.cargo=std::numeric_limits<float>::infinity();f.Put();assert(!transfers && messages==1);}
 {Fixture f; weightAvailable=false;f.Put();assert(!transfers && messages==1);f.menu.currentItems=&f.menu.rightItems;f.Put();assert(transfers==1 && reads==1);}
 {Fixture f; f.config.cargoLimit=0;weightAvailable=false;f.Put();assert(transfers==1 && reads==0);}
 {Fixture f; f.vehicle.config=nullptr;f.Put();assert(transfers==1 && reads==0);}
 {Fixture f; f.config.bicycle=1;f.Put();assert(transfers==1 && reads==0);}
 {Fixture f; f.config.bicycle=f.config.motorcycle=1;f.config.cargoLimit=5;
  f.form.weight=2.5;f.Put(2);assert(transfers==1 && f.vehicle.cargo==5);
  f.Put();assert(transfers==1 && messages==1 && f.vehicle.cargo==5);
  f.menu.currentItems=&f.menu.rightItems;f.Put();assert(transfers==2 && f.vehicle.cargo==2.5);}
 {Fixture f; f.config.bicycle=f.config.motorcycle=1;f.config.cargoLimit=0;
  assert(!Drivables::HasVehicleStorage(f.config));}
 {Fixture f; f.config.bicycle=f.config.motorcycle=f.config.hoverBike=1;f.config.cargoLimit=5;
  assert(!Drivables::HasVehicleStorage(f.config));}
 {Fixture f; f.config.hoverBike=f.config.hoverRigidFlight=f.config.rotorcraftPresentation=1;
  f.config.cargoLimit=2000;f.vehicle.cargo=1990;f.Put();assert(transfers==1 && f.vehicle.cargo==2000);
  f.Put();assert(transfers==1 && messages==1 && f.vehicle.cargo==2000);
  f.vehicle.cargo=2100;f.menu.currentItems=&f.menu.rightItems;f.Put(20);
  assert(transfers==2 && f.vehicle.cargo==1900);}
 {Fixture f; f.config.hoverBike=f.config.hoverRigidFlight=f.config.rotorcraftPresentation=1;
  f.config.cargoLimit=2000;f.vehicle.cargo=1990;f.Put(2);assert(!transfers && f.vehicle.cargo==1990);}
 {Fixture f; f.Put(0);f.Put(-1);assert(!transfers && !reads);f.Put(2147483647);assert(!transfers && messages==1);}
 {Fixture f; weightCallback=[&]{activeMenu=nullptr;};f.Put();assert(!transfers && !messages);}
 {Fixture f; TESObjectWEAP weapon;weapon.typeID=kFormType_TESObjectWEAP;weapon.weight=20;
  f.entry.weapon=&weapon;perkCallback=[&]{activePlayer=nullptr;};f.Put();assert(!transfers && !reads);}
 {Fixture f; weightCallback=[&]{liveVehicle=nullptr;};f.Put();assert(!transfers && !messages);}
 {Fixture f; weightCallback=[&]{f.menu.leftItems.rows.clear();};f.Put();assert(!transfers && !messages);}
 {Fixture f; weightCallback=[&]{f.vehicle.deleted=true;};f.Put();assert(!transfers);}
 {Fixture f; weightCallback=[&]{TransferHook(&f.menu,nullptr,&f.tile,&f.entry,1);};f.Put();assert(transfers==1 && reads==1);}
 {Fixture f; transferCallback=[&]{TransferHook(&f.menu,nullptr,&f.tile,&f.entry,1);activeMenu=nullptr;};f.Put();assert(transfers==1 && reads==1);}
 {Fixture f; TESObjectWEAP weapon;weapon.typeID=kFormType_TESObjectWEAP;weapon.weight=20;
  auto entry=new ContChangesEntry;entry->weapon=&weapon;f.menu.leftItems.rows={{entry,&f.tile}};
  perkCallback=[&]{f.menu.leftItems.rows.clear();delete entry;};
  TransferHook(&f.menu,nullptr,&f.tile,entry,1);assert(!transfers && !s_transferring);}
 //store-all calls transfer directly for rows which are not the selected item
 {Fixture f; TESForm other;other.weight=20;ContChangesEntry second;second.type=&other;Tile row;
  f.menu.leftItems.rows.push_back({&second,&row});f.vehicle.cargo=370;
  TransferHook(&f.menu,nullptr,&row,&second,1);f.Put();
  TransferHook(&f.menu,nullptr,&row,&second,1);assert(transfers==2 && f.vehicle.cargo==400 && messages==1);}
 assert(!s_transferring);
 std::puts("cargo native transfer contracts passed");
}
'''

path = WORK / 'cargo_harness.cpp'
path.write_text(prefix + source + suffix)
exe = WORK / 'cargo_harness'
subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-fsanitize=address,undefined',
                '-fno-omit-frame-pointer', '-I', str(ROOT), str(path), '-o', str(exe)], check=True)
subprocess.run([str(exe)], check=True)
