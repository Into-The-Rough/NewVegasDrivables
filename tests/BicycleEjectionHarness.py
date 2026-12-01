"""Exercise native filter publication, marker lifetime and bicycle shove routing."""
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

root = Path(__file__).resolve().parents[1]
def function(path, signature):
    text = (root / path).read_text()
    start = text.index(signature)
    brace = text.index('{', start)
    depth = 1
    end = brace + 1
    while depth:
        depth += (text[end] == '{') - (text[end] == '}')
        end += 1
    return text[start:end]

filter_code = function('drivables/HavokPhysics.cpp', 'bool HkReleaseDriverFilter()')
marker = (root / 'drivables/CrashMarker.cpp').read_text()
marker = marker[marker.index('namespace Drivables::CrashMarker'):]
throw = function('Drivables.cpp', 'static void ThrowFrom(')
fixture = r'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
using UInt8=unsigned char;using UInt16=unsigned short;using UInt32=unsigned;
#include "drivables/CrashMarker.h"
struct NiVector3 {float x=0,y=0,z=0;};
struct Cell {bool interior=false;void* worldSpace=nullptr;bool IsInterior(){return interior;}} cell;
constexpr int kFormType_TESObjectREFR=58;
struct TESForm {UInt32 refID=0;int typeID=kFormType_TESObjectREFR;bool IsActor(){return false;}};
struct TESObjectREFR:TESForm {TESForm* baseForm=nullptr;bool deleted=false;Cell* parentCell=&cell;NiVector3 position;bool disabled=false;bool IsDeleted(){return deleted;}bool GetDisabled(){return disabled;}} ride;
struct PlayerCharacter:TESObjectREFR {bool knocked=false;bool GetHasKnockedState(){return knocked;}
 static PlayerCharacter* GetSingleton();} player;
PlayerCharacter* PlayerCharacter::GetSingleton(){return &player;}
TESForm* LookupForm(UInt32 id){return id==7?&ride:nullptr;}
template<size_t N,class... A>void sprintf_s(char (&out)[N],const char* fmt,A... args){snprintf(out,N,fmt,args...);}
template<size_t N>void strcpy_s(char (&out)[N],const char* text){snprintf(out,N,"%s",text);}
namespace Drivables {
struct Config {bool livingMount=false,trailer=false,balloon=false,fixedWing=false,boat=false,tracked=false,hopper=false,motorcycle=false,hoverBike=false,bicycle=false,deckPropulsion=false;};
Config* ProfileForForm(UInt32){return nullptr;}
bool UsesRotorcraftPresentation(const Config&){return false;}
namespace OneBody {UInt32 ProfileFormForRef(TESObjectREFR*){return 0;}}
struct {bool crashMarker=true,crashMarkerEdge=true;float deliveryMarkerSeconds=60,crashMarkerRange=0;} s_cfgGlobal;
bool coasting=false,mounted=false;
UInt32 riding=7;
bool IsUnoccupiedCoasting(UInt32){return coasting;}
UInt32 GetPlayerVehicle(){return mounted?riding:0;}
UInt8 tile;
UInt8* HudRootTile(){return &tile;}
UInt8* HudTileChild(UInt8*,const char*){return &tile;}
void TileString(UInt8*,const char*,const char*){}
void TileFloat(UInt8*,const char*,float){}
void Log(const char*,...){}
namespace ThermalView {bool WorldToView(const NiVector3&,float* x,float* y,bool* ahead){*x=*y=.5f;*ahead=true;return true;}}
namespace PostFx {bool ScreenSize(unsigned* w,unsigned* h){*w=1920;*h=1080;return true;}}
}
using Drivables::Log;
struct hkpWorldObject {enum {kFilterFlag_Linked=128,kFilterFlag_NoCollision=64};};
struct hkpRigidBody {unsigned layerType=35,group=721,filterFlags=255;} body;
struct bhkWorldObject {unsigned calls=0,published=0;void UpdateCollisionFilter(){++calls;published=body.group;}} wrapper;
void* s_hkBody=&body;void* s_hkWorldObj=&wrapper;
bool live=true;bool HkActive(){return live;}
constexpr unsigned LAYER_CAMERAPICK=35;
struct {UInt16 departingRiderGroup=721;} bank,*s_cur=&bank;
namespace VehicleBailout {enum {kSafe,kRagdoll,kFreefall};float PushForce(float){return 6;}}
struct BailoutSnapshot {bool bicycleFall=false,retainVehicleMotion=false;struct {int kind=VehicleBailout::kSafe;float damage=0;} outcome;};
struct {bool bicycle=true,motorcycle=false,deckPropulsion=false;} s_cfg;
BailoutSnapshot captured,applied;
int applications=0,stops=0;
BailoutSnapshot CaptureBailout(TESObjectREFR*){return captured;}
TESObjectREFR* ResolveVehicleRef(){return &ride;}
void ApplyMovingBailout(BailoutSnapshot s){applied=s;++applications;}
void StopDriving(bool,bool,bool,bool,void*){++stops;}
using namespace Drivables;
unsigned s_pushGeneration=0,s_thrownVehID=0,s_vehRefID=7,s_pushNpcID=0,s_hkProxyID=7;
NiVector3 s_pushOrigin;float s_pushForce=0,s_pushDamage=0,s_pushDelay=0;
bool s_pushArmed=true;constexpr float kDamage=8;
'''
tests = r'''
int main(){
 assert(HkReleaseDriverFilter());assert(wrapper.published==721 && body.group==721);
 assert(body.filterFlags==63 && body.layerType==35);
 bank.departingRiderGroup=0;assert(HkReleaseDriverFilter());assert(wrapper.published==0);
 live=false;unsigned calls=wrapper.calls;assert(!HkReleaseDriverFilter());assert(wrapper.calls==calls);live=true;
 s_hkWorldObj=nullptr;assert(!HkReleaseDriverFilter());s_hkWorldObj=&wrapper;
 using namespace Drivables::CrashMarker;
 Place(7);player.knocked=true;Update(.016f);assert(s_target==7 && s_shown);
 player.knocked=false;coasting=true;Update(.016f);assert(s_target==7);
 player.position.x=300;coasting=false;Update(.016f);assert(s_target==7);
 player.position.x=0;Update(.016f);assert(!s_target);
 Place(7);Update(.016f);assert(s_target==7 && !s_departed);
 player.position.x=79;Update(.016f);assert(s_target==7);
 player.position.x=80;Update(.016f);assert(s_target==7 && s_departed);
 player.position.x=0;Update(.016f);assert(!s_target && !s_departed);
 Place(7);coasting=true;mounted=true;Update(.016f);assert(!s_target);mounted=false;
 Place(7);Update(601);assert(!s_target);
 Place(7);ride.deleted=true;Update(.016f);assert(!s_target);ride.deleted=false;coasting=false;
 //a located vehicle keeps its marker through a walk up to it and a ride on another, past the crash range and with crash markers off
 assert(Place(7,kLocate));player.position.x=300;Update(.016f);assert(s_target==7 && s_shown);
 player.position.x=0;Update(.016f);assert(s_target==7);
 riding=9;mounted=true;Update(.016f);assert(s_target==7);
 riding=7;Update(.016f);assert(!s_target);mounted=false;
 assert(Place(7,kLocate));ride.disabled=true;Update(.016f);assert(!s_target);ride.disabled=false;
 s_cfgGlobal.crashMarkerRange=100;player.position.x=5000;
 assert(Place(7));Update(.016f);assert(s_target==7 && !s_shown);
 assert(Place(7,kLocate));Update(.016f);assert(s_target==7 && s_shown);
 s_cfgGlobal.crashMarkerRange=0;player.position.x=0;
 s_cfgGlobal.crashMarker=false;assert(!Place(7) && s_target==7 && Place(7,kLocate));s_cfgGlobal.crashMarker=true;
 Update(601);assert(!s_target);
 captured.outcome.kind=VehicleBailout::kSafe;
 ThrowFrom(NiVector3(),42,147,8);
 assert(applications==1 && stops==0 && !s_pushArmed);
 assert(applied.bicycleFall && applied.retainVehicleMotion && applied.outcome.kind==VehicleBailout::kRagdoll && applied.outcome.damage==8);
 captured.outcome.kind=VehicleBailout::kFreefall;ThrowFrom(NiVector3(),42,0,0);
 assert(applications==2 && applied.outcome.kind==VehicleBailout::kRagdoll && applied.outcome.damage==0);
 for(bool* flag:{&s_cfg.motorcycle,&s_cfg.deckPropulsion}){
  *flag=true;ThrowFrom(NiVector3(),42,147);assert(s_pushArmed);*flag=false;
 }
 assert(applications==2 && stops==2);
 s_cfg.bicycle=false;ThrowFrom(NiVector3(),42,147);assert(applications==2 && stops==3);
 puts("PASS departing filter publication, crash marker lifetime and shared bicycle shove handoff");
}
'''
with TemporaryDirectory() as temp:
    source = Path(temp) / 'ejection.cpp'
    source.write_text('#include <initializer_list>\n' + fixture + filter_code + marker + throw + tests)
    binary = Path(temp) / 'ejection'
    subprocess.run(['g++', '-std=c++17', '-O2', '-I', str(root), str(source), '-o', str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
