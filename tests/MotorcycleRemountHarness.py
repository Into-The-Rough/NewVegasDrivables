"""Replay the logged coast/righting handoffs using production code bodies."""
from pathlib import Path
from SuspensionFixtureSchema import legacy_bank_schema, legacy_bank_macros
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
parked = legacy_bank_schema((ROOT / 'drivables/ParkedVehicles.cpp').read_text())
recovery = legacy_bank_schema((ROOT / 'drivables/VehicleRecovery.cpp').read_text())
physics = legacy_bank_schema((ROOT / 'drivables/HavokPhysics.cpp').read_text())


def function(source, signature):
    start = source.index(signature)
    brace = source.index('{', start)
    end, depth = brace + 1, 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


resume = function(parked, 'bool ResumeUnoccupiedCoast(')
right = function(recovery, 'static void ResetRightedMountPresentation(')
rollover = function(physics, 'void UpdateHkRollover(')
start = rollover.index('if (!s_cur->passiveMotion && HasExposedRider')
gate = rollover[start:rollover.index(';', start) + 1]
finish = function(parked, 'static void FinishUnoccupiedCoastSlot(UnoccupiedCoastSlot& slot,\n\t\tconst char* reason, bool capturePose)\n\t{')
start = finish.index('if (capturePose && form && form->typeID')
cleanup = finish[start:finish.index('HkDespawnProxy();', start)]
right_caller = function(recovery, 'MountRightResult RightVehicleForMount(')
assert right_caller.index('ResetDriveCommonState(veh);') < right_caller.index('ResetRightedMountPresentation(veh);') < right_caller.index('return kMountRightApplied;')

prefix = r'''
#include "dynamics/HavokBody.h"
#include "drivables/VehicleBailout.h"
#include <cassert>
#include <cstring>
#include <cstdio>
using UInt32 = unsigned;
constexpr unsigned kFormType_TESObjectREFR=1;
struct TESObjectREFR { unsigned typeID=kFormType_TESObjectREFR; float lean=0; };
struct Config { float rigDrop=0; bool exposed=true,authority=false; } s_cfg;
bool UsesSuspensionContactAuthority(const Config& c){return c.authority;}
bool HasExposedRider(const Config& c){return c.exposed;}
struct VehicleSessionState {
    bool passiveMotion=false,hkLive=true,impactBailoutPending=false,balanceBailoutPending=false;
    bool restingWheelPose=false;
    VehicleBailout::BalanceLossState riderBalance;
    unsigned hkProxyID=99,departingRiderID=0,departingRiderGroup=0;
    void *hkBody=(void*)1,*hkWorldObj=(void*)2,*hkRoot=(void*)3,*hkRef=(void*)4;
    float speed=.20f, wheelSpeed=.20f;
    int roadSupport=0,springs=0;
};
struct UnoccupiedCoastSlot { VehicleSessionState bank; bool active=false; } coast;
VehicleSessionState occupied,*s_cur=&occupied;
#define s_impactBailoutPending (s_cur->impactBailoutPending)
UnoccupiedCoastSlot* FindUnoccupiedCoast(unsigned id){return id==99 && coast.active ? &coast : nullptr;}
void Log(const char*,...){}
unsigned datumDiscards=0;
namespace RoadSupportRuntime { void DiscardDatum(int&,int&){++datumDiscards;} }
void ResetParkedPoseChannels(TESObjectREFR* ref){assert(ref);ref->lean=0;}
namespace OneBody { bool IsHull(unsigned id){return id==99;} }
bool s_hkMountAlignValid=true,s_hkWheelBaselinePending=true,s_hkMountVisualActive=true,s_hkWheelParkValid=true;
float s_hkMountTime=1,s_hkMountStableTime=1,s_hkMountVisualTime=1;
float s_hkLeanTrim=32.92f,s_hkPresZ=4,s_hkPresVel=2,s_hkPresPrevVz=2,s_hkRigDrop=38.21f,s_rigDropAuto=38.21f;
'''
suffix = r'''
int main(int argc,char** argv){
    assert(argc==2);
    if(!strcmp(argv[1],"rollover")){
        s_cur->passiveMotion=true;Rollover();assert(!s_impactBailoutPending);
        s_cur->passiveMotion=false;Rollover();assert(s_impactBailoutPending);
        s_impactBailoutPending=false;s_cfg.exposed=false;Rollover();assert(!s_impactBailoutPending);
    } else if(!strcmp(argv[1],"remount")){
        assert(!ResumeUnoccupiedCoast(99,occupied));
        coast.active=true;coast.bank.passiveMotion=true;
        coast.bank.impactBailoutPending=coast.bank.balanceBailoutPending=true;
        coast.bank.riderBalance.overloadTime=.9f;
        assert(ResumeUnoccupiedCoast(99,occupied));
        assert(!occupied.impactBailoutPending && !occupied.balanceBailoutPending);
        assert(occupied.riderBalance.overloadTime==0 && !occupied.passiveMotion);
        assert(occupied.speed==.20f && occupied.wheelSpeed==.20f && occupied.hkProxyID==99);
        assert(!occupied.hkLive && !occupied.hkBody && !occupied.hkRoot && !occupied.hkWorldObj && !occupied.hkRef);
        assert(!coast.active && !ResumeUnoccupiedCoast(99,occupied));
    } else if(!strcmp(argv[1],"right")){
        TESObjectREFR bike;bike.lean=28.7f;
        ResetRightedMountPresentation(&bike);
        assert(!s_hkMountAlignValid && !s_hkWheelBaselinePending && !s_hkMountVisualActive);
        assert(!s_hkWheelParkValid && s_hkLeanTrim==0 && bike.lean==0);
        assert(s_hkPresZ==0 && s_hkPresVel==0 && s_hkPresPrevVz==0);
        assert(s_hkRigDrop<0 && s_rigDropAuto==s_cfg.rigDrop && datumDiscards==1);
        s_hkRigDrop=HavokBody::CaptureMountRigDrop(s_hkRigDrop,4.24f,true);
        assert(s_hkRigDrop==4.24f);
        //the settled-wheel owner retains its own datum and authored stance
        s_cur->restingWheelPose=true;s_hkWheelParkValid=true;bike.lean=3;s_hkRigDrop=0;
        ResetRightedMountPresentation(&bike);
        assert(s_hkWheelParkValid && s_hkRigDrop==0 && bike.lean==3 && datumDiscards==2);
    } else if(!strcmp(argv[1],"park")){
        TESObjectREFR bike;
        for(int cycle=0;cycle<3;++cycle){
            bike.lean=35.13f;Park(&bike,99,true,false);assert(bike.lean==0);
            //a later mount sees the authored datum, not accumulated coast lift
            float datum=HavokBody::CaptureMountRigDrop(-1,4.24f+bike.lean,true);
            assert(datum==4.24f);
        }
        bike.lean=3;Park(&bike,99,true,true);assert(bike.lean==3);
        Park(&bike,99,false,false);assert(bike.lean==3);
        Park(&bike,100,true,false);assert(bike.lean==3);
        Park(nullptr,99,true,false);
    }else assert(false);
}
'''


def code(g=gate,r=resume,h=right,p=cleanup):
    return prefix+r+'\n'+h+'\nvoid Rollover(){'+g+'}\n'+'''
void Park(TESObjectREFR* form, UInt32 vehRefID,bool capturePose,bool resting){
    UnoccupiedCoastSlot slot;slot.bank.restingWheelPose=resting;
'''+p+'}\n'+suffix


with tempfile.TemporaryDirectory(prefix='motorcycle-remount-') as directory:
    cpp,binary = Path(directory)/'test.cpp',Path(directory)/'test'
    for flags in (['-O2'],['-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer']):
        cpp.write_text(code())
        subprocess.run(['g++','-std=c++17',*flags,'-I',str(ROOT),str(cpp),'-o',str(binary)],check=True)
        for case in ('rollover','remount','right','park'):
            subprocess.run([str(binary),case],check=True)
    mutants = {
        'rollover': code(g=gate.replace('!s_cur->passiveMotion && ','')),
        'remount': code(r=resume.replace('destination.impactBailoutPending = destination.balanceBailoutPending = false;','')),
        'right': code(h='static void ResetRightedMountPresentation(TESObjectREFR*){}'),
        'park': code(p=''),
    }
    for case,mutant in mutants.items():
        cpp.write_text(mutant)
        subprocess.run(['g++','-std=c++17','-O2','-I',str(ROOT),str(cpp),'-o',str(binary)],check=True)
        result=subprocess.run([str(binary),case],stdout=subprocess.PIPE,stderr=subprocess.PIPE)
        assert result.returncode != 0, f'{case} test failed to detect the old bug'
print('motorcycle remount: 4 production handoffs passed optimized and ASan/UBSan; all 4 old-behavior mutations rejected')
