"""Exercise the production component-restoration transaction at engine boundaries."""
import os
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / 'drivables/VehicleServiceTransactions.cpp').read_text()
start = source.index('\tbool RestoreVehiclePart(UInt32 vehRefID)')
end = source.index('\n\tbool RefuelVehicle(', start)
function = source[start:end]
stubs = r'''
#include <cassert>
#include <cstring>
#include <string>
#include "drivables/WorldDistributionPolicy.h"
using UInt32 = unsigned;
constexpr unsigned kFormType_TESObjectMISC = 31, kAVCode_Repair = 34;
constexpr int _TRUNCATE = -1;
template<size_t N> void strncpy_s(char (&dst)[N], const char* src, int) {
    std::strncpy(dst, src ? src : "", N - 1);
}
struct TESForm { unsigned refID=0; unsigned typeID = kFormType_TESObjectMISC; bool GetIsReference() { return true; } };
struct TESObjectREFR : TESForm {
    struct Pos { float x=0,y=0,z=0; } position;
    bool deleted=false, disabled=false, loaded=true;
    bool IsDeleted(){return deleted;} bool GetDisabled(){return disabled;}
    void* GetRefNiNode(){return loaded ? this : nullptr;}
};
static int inventory;
struct PlayerCharacter : TESObjectREFR {
    struct AV { float repair=100; float GetActorValue(unsigned){return repair;} } avOwner;
    static PlayerCharacter* GetSingleton();
    void AddItem(TESForm*,void*,int count);
};
static PlayerCharacter player;
static TESObjectREFR vehicle;
static TESForm sensor;
static unsigned recipePart = 0x22109, recipeRepair = 100, recipeCount=1, world=1;
static unsigned mutation, partialRemove, refunds;
static bool nanSkill;
static bool busy, locked, blocked, changeFault, removeFails, missing;
static std::string fault;
static unsigned claims, removed, recursion;
static bool recurse, recoveryBlocked, recoveryFails, occupyOnRemove;
static unsigned recoveryMoves;
PlayerCharacter* PlayerCharacter::GetSingleton(){return &player;}
TESForm* LookupForm(unsigned id){return id==recipePart ? (missing ? nullptr : &sensor) : id==1 ? &vehicle : id==20 ? &player : nullptr;}
namespace Drivables {
unsigned SpawnedActorWorld(){return world;}
namespace VehicleServiceQuery {
struct Token{TESObjectREFR* ref;};
Token Capture(TESObjectREFR* ref){return {ref};}
bool Current(Token t){return t.ref==&vehicle && !vehicle.deleted && !vehicle.disabled;}
}
namespace Racing { bool ServiceBlocked(unsigned){return blocked;} }
namespace WorldDistribution {
unsigned RepairRequirement(unsigned){return 0;}
unsigned RestorationCount(unsigned,unsigned){return recipeCount;}
bool RecoverRestored(unsigned, bool commit){if(recoveryBlocked || (commit && recoveryFails)) return false; if(commit) ++recoveryMoves; return true;}
void Claim(unsigned id){assert(id==1);++claims;}
}
namespace VehicleAccess {
unsigned RestorationPart(unsigned, unsigned& repair){repair=recipeRepair;return fault.empty()?0:recipePart;}
const char* Fault(unsigned){return fault.empty()?nullptr:fault.c_str();}
bool SetFault(unsigned,const char* text){fault=text;return true;}
}
bool VehicleBusy(unsigned){return busy;}
bool IsVehicleLocked(unsigned){return locked;}
void CornerMessage(const char*){}
void Log(const char*,...){}
int RefItemCount(PlayerCharacter*,TESForm*){return inventory;}
bool RestoreVehiclePart(unsigned);
void RefRemoveItem(PlayerCharacter*,TESForm*,int count){
    removed++;
    if(!removeFails) inventory-=partialRemove ? partialRemove : count;
    if(mutation==1) ++world;
    if(mutation==2) recipeCount=1;
    if(mutation==3) vehicle.deleted=true;
    if(mutation==4) player.position.x=1000;
    if(mutation==5) missing=true;
    if(changeFault) fault="another repair";
    if(occupyOnRemove) busy=true;
    if(recurse){++recursion;assert(!RestoreVehiclePart(1));}
}
'''
checks = r'''
}
void PlayerCharacter::AddItem(TESForm*,void*,int count){++refunds;assert(!Drivables::RestoreVehiclePart(1));inventory+=count;}

void reset(){recipePart=0x22109;recipeRepair=100;recipeCount=1;world=1;mutation=partialRemove=refunds=0;inventory=1;claims=removed=recursion=0;fault="flight controls damaged";
player=PlayerCharacter();vehicle=TESObjectREFR();sensor=TESForm();player.refID=20;vehicle.refID=1;sensor.refID=recipePart;
busy=locked=blocked=changeFault=removeFails=missing=recurse=recoveryBlocked=recoveryFails=occupyOnRemove=false;recoveryMoves=0;}
int main(){
using Drivables::RestoreVehiclePart;
reset();recipePart=0x07000CA0;recipeRepair=75;player.avOwner.repair=74;
assert(!RestoreVehiclePart(1)&&inventory==1&&removed==0&&claims==0);
player.avOwner.repair=75;inventory=0;assert(!RestoreVehiclePart(1)&&removed==0&&claims==0);
inventory=1;assert(RestoreVehiclePart(1)&&inventory==0&&fault.empty()&&removed==1&&claims==1);
assert(!RestoreVehiclePart(1)&&removed==1&&claims==1);
reset();recipePart=0x07000CA0;recipeRepair=50;player.avOwner.repair=49;
assert(!RestoreVehiclePart(1)&&inventory==1&&removed==0&&claims==0);
player.avOwner.repair=50;assert(RestoreVehiclePart(1)&&inventory==0&&removed==1&&claims==1&&fault.empty());
assert(!RestoreVehiclePart(1)&&removed==1&&claims==1);
reset();player.avOwner.repair=99;assert(!RestoreVehiclePart(1)&&inventory==1&&claims==0);
reset();inventory=0;assert(!RestoreVehiclePart(1)&&claims==0);
reset();assert(RestoreVehiclePart(1)&&inventory==0&&fault.empty()&&claims==1&&removed==1);
assert(!RestoreVehiclePart(1)&&claims==1&&removed==1);
reset();recurse=true;assert(RestoreVehiclePart(1)&&recursion==1&&claims==1&&removed==1);
reset();changeFault=true;assert(!RestoreVehiclePart(1)&&inventory==1&&claims==0);
reset();removeFails=true;assert(!RestoreVehiclePart(1)&&inventory==1&&claims==0);
reset();player.position.x=601;assert(!RestoreVehiclePart(1)&&removed==0&&claims==0);
reset();locked=true;assert(!RestoreVehiclePart(1)&&removed==0);
reset();busy=true;assert(!RestoreVehiclePart(1)&&removed==0);
reset();missing=true;assert(!RestoreVehiclePart(1)&&removed==0);
reset();vehicle.loaded=false;assert(!RestoreVehiclePart(1)&&removed==0);
reset();blocked=true;assert(!RestoreVehiclePart(1)&&removed==0);
reset();occupyOnRemove=true;assert(!RestoreVehiclePart(1)&&inventory==1&&claims==0&&fault=="flight controls damaged"&&recoveryMoves==0);
reset();recoveryBlocked=true;assert(!RestoreVehiclePart(1)&&inventory==1&&removed==0&&recoveryMoves==0);
reset();recoveryFails=true;assert(!RestoreVehiclePart(1)&&inventory==1&&claims==0&&fault=="flight controls damaged");
reset();assert(RestoreVehiclePart(1)&&recoveryMoves==1&&inventory==0);
assert(!RestoreVehiclePart(1)&&recoveryMoves==1);
reset();recipePart=0x07000CA0;recipeCount=2;inventory=1;
assert(!RestoreVehiclePart(1)&&removed==0&&inventory==1);
inventory=2;player.avOwner.repair=99;assert(!RestoreVehiclePart(1)&&removed==0&&inventory==2);
player.avOwner.repair=100;assert(RestoreVehiclePart(1)&&inventory==0&&removed==1&&claims==1&&recoveryMoves==1);
assert(!RestoreVehiclePart(1)&&removed==1);
for(unsigned m=1;m<=5;++m){reset();recipeCount=2;inventory=2;mutation=m;
assert(!RestoreVehiclePart(1)&&claims==0&&recoveryMoves==0);
assert(inventory==((m==1||m==5)?0:2));}
reset();recipeCount=2;inventory=2;recoveryFails=true;assert(!RestoreVehiclePart(1)&&inventory==2&&refunds==1&&!fault.empty());
reset();recipeCount=2;inventory=2;partialRemove=1;assert(!RestoreVehiclePart(1)&&inventory==2&&refunds==1&&!fault.empty());
reset();recipeCount=2;inventory=2;recurse=true;assert(RestoreVehiclePart(1)&&inventory==0&&recursion==1);
reset();vehicle.disabled=true;assert(!RestoreVehiclePart(1)&&removed==0);
puts("component restoration: repair threshold, payment, claim, replay, reentry and rollback passed");
}
'''


def main():
    with tempfile.TemporaryDirectory(prefix='drivables-restoration-') as directory:
        cpp = Path(directory) / 'restoration.cpp'
        cpp.write_text(stubs + function + checks)
        for flags in (['-O2'], ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie']):
            binary = Path(directory) / 'restoration'
            subprocess.run([os.environ.get('CXX', 'g++'), '-std=c++17', *flags,
                            '-I', str(ROOT), str(cpp), '-o', str(binary)], check=True)
            subprocess.run([str(binary)], check=True)


if __name__ == '__main__':
    main()
