"""Exercise the production refuel commit across bulk removal callbacks, without the game."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / 'drivables/VehicleServiceRuntime.cpp').read_text()


def block(text, marker):
    start = text.index(marker)
    end = text.index('{', start) + 1
    depth = 1
    while depth:
        depth += (text[end] == '{') - (text[end] == '}')
        end += 1
    return text[start:end]


action = block(source, 'static void HandleVehicleServiceAction(')
guard = action[action.index('{') + 1:action.index('if (action == VehicleServicePolicy::kServiceClose)')]
commit = block(action, 'if (action == VehicleServicePolicy::kServiceConfirmRefuel)')
fixture = r'''
#include "drivables/VehicleServicePolicy.h"
#include "audio/ContextActionAudio.h"
#include <cassert>
#include <cstdio>
#include <cstdarg>
#include <initializer_list>
using UInt32=unsigned;
using namespace Drivables;
using namespace VehicleFuelPolicy;
template<std::size_t N,class... Args>void sprintf_s(char(&out)[N],const char* f,Args... args){std::snprintf(out,N,f,args...);}
namespace Drivables {struct Config{};} Config configValue;
struct TESForm{UInt32 refID;};
struct TESObjectREFR:TESForm{} vehicleValue,playerValue;
TESForm coolantCan{kReactorCoolantLocal},can{kJerryCanLocal},energy{kEnergyCell},mfc{kMicrofusionCell};
struct {RefuelQuote refuelQuote;}s_vehicleService;
struct {float fuel;}persist;
unsigned cues=0; ContextActionAudio::Cue lastCue;
namespace Drivables::ContextActionAudio {void Play(std::uint32_t,Cue cue){++cues;lastCue=cue;}}
int cargo=0,inventory=0,removed=0,removedCount=0,sets=0,claims=0,closed=0;
unsigned lifetime=0,mutation=0;
bool racing=false;
float cap=260;
bool cells=false,coolant=false;
void Confirm();
namespace Racing{bool Active(){return racing;}}
namespace VehicleServiceQuery{
 struct Token{unsigned lifetime;};
 Token Capture(TESObjectREFR*){return {::lifetime};}
 bool Current(Token t){return t.lifetime==::lifetime;}
 bool SameSession(Token t){return Current(t);}
}
RefuelQuote BuildVehicleRefuelQuote(TESObjectREFR*,const Config&){
 auto q=cells?BuildChargeQuote(persist.fuel,cap,0,0,0,inventory):BuildRefuelQuote(persist.fuel,cap,cargo,inventory,coolant);
 if(!cells)q.item=coolant?kReactorCoolantLocal:kJerryCanLocal;
 return q;
}
TESForm* LookupForm(UInt32 id){return id==kReactorCoolantLocal?&coolantCan:id==kJerryCanLocal?&can:id==kEnergyCell?&energy:id==kMicrofusionCell?&mfc:nullptr;}
int RefItemCount(TESObjectREFR* from,TESForm*){return from==&vehicleValue?cargo:inventory;}
void RefRemoveItem(TESObjectREFR* from,TESForm* item,int count){
 assert(item==(cells?&mfc:coolant?&coolantCan:&can));int& stock=from==&vehicleValue?cargo:inventory;
 assert(count>0&&count<=stock);stock-=count;++removed;removedCount+=count;
 if(mutation==1)Confirm();
 if(mutation==2)++lifetime;
 if(mutation==3)persist.fuel=17;
 if(mutation==4)racing=true;
}
auto& Persist(UInt32,const Config&){return persist;}
void ServiceSetFuel(UInt32,const Config&,float value){persist.fuel=value;++sets;}
namespace WorldDistribution{void Claim(UInt32){++claims;}}
void ClearVehicleServiceSession(const char*){++closed;}
bool VehicleServiceMessage(TESObjectREFR*,const char*){return true;}
void FinishVehicleServiceAction(TESObjectREFR*,const Config&,bool,const char*){}
void Log(const char*,...){}
void Confirm(){
'''+guard+r'''
 auto action=VehicleServicePolicy::kServiceConfirmRefuel;
 auto* vehicle=&vehicleValue;auto* player=&playerValue;auto* config=&configValue;
 UInt32 refID=1;bool directWheelAction=true;
'''+commit+r'''
}
void Seed(float fuel,float capacity,int cargoCount,int playerCount,bool electric=false,bool reactor=false){
 persist.fuel=fuel;cap=capacity;cargo=cargoCount;inventory=playerCount;cells=electric;coolant=reactor;
 cues=0;removed=removedCount=sets=claims=closed=0;mutation=0;racing=false;
 s_vehicleService.refuelQuote=BuildVehicleRefuelQuote(&vehicleValue,configValue);
}
int main(){
 Seed(0,260,20,0);Confirm();assert(removed==1&&removedCount==13&&cargo==7&&persist.fuel==260&&sets==1&&claims==1&&cues==1&&lastCue==ContextActionAudio::Cue::Petrol);
 Seed(0,260,0,4);Confirm();assert(removedCount==4&&inventory==0&&persist.fuel==80);
 Seed(29,30,0,5);Confirm();assert(removedCount==1&&inventory==4&&persist.fuel==30);
 Seed(0,260,1,20);Confirm();assert(removedCount==1&&inventory==20&&persist.fuel==20);
 Seed(0,200,0,120,true);Confirm();assert(removedCount==100&&inventory==20&&persist.fuel==200);
 Seed(0,260,20,0);mutation=1;Confirm();assert(removed==1&&removedCount==13&&sets==1&&persist.fuel==260);
 Seed(0,100,0,8,false,true);Confirm();assert(removed==1&&removedCount==4&&inventory==4&&persist.fuel==100);
 Seed(90,100,0,8,false,true);Confirm();assert(removedCount==1&&inventory==7&&persist.fuel==100);
 Seed(0,100,1,8,false,true);Confirm();assert(removedCount==1&&cargo==0&&inventory==8&&persist.fuel==25);
 Seed(0,100,0,8,false,true);mutation=1;Confirm();assert(removed==1&&sets==1&&persist.fuel==100);
 for(unsigned change:{2u,3u,4u}){
  Seed(0,100,0,8,false,true);mutation=change;Confirm();assert(removed==1&&sets==0&&claims==0&&cues==0);
  assert(persist.fuel==(change==3?17:0));
 }
 for(unsigned change:{2u,3u,4u}){
  Seed(0,260,20,0);mutation=change;Confirm();assert(removed==1&&sets==0&&claims==0&&cues==0);
  assert(persist.fuel==(change==3?17:0));
 }
 Seed(0,260,20,0);cargo=4;Confirm();assert(removed==0&&sets==0);
 Seed(0,260,20,0);persist.fuel=20;Confirm();assert(removed==0&&sets==0);
 Seed(260,260,20,0);Confirm();assert(removed==0&&sets==0);
 std::puts("bulk transaction passed: exact native counts, partial stacks, final-can waste, source priority, MFCs, recursive confirmation, stale quote and callback invalidation");
}
'''
with tempfile.TemporaryDirectory(prefix='drivables-bulk-') as folder:
    cpp = Path(folder) / 'bulk.cpp'
    cpp.write_text(fixture)
    for mode, flags in [('optimized', ['-O2']), ('sanitized', ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie'])]:
        exe = Path(folder) / mode
        subprocess.run(['g++', '-std=c++17', *flags, '-I', str(ROOT), str(cpp), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
