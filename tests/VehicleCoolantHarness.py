"""Exercise production coolant updates and persistence using the NVSE record contract."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def block(source, marker):
    start = source.index(marker)
    end = source.index('{', start) + 1
    depth = 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


owner = (ROOT / 'drivables/VehiclePersistence.cpp').read_text()
core = (ROOT / 'Drivables.cpp').read_text()
fixture = r'''
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>
using UInt32=std::uint32_t;using UInt8=std::uint8_t;
#include "drivables/VehicleServicePolicy.h"
#include "drivables/VehiclePersistence.h"
struct Record {UInt32 type,version;std::vector<UInt8> bytes;};
std::vector<Record> records;
std::vector<UInt8> input;
unsigned cursor=0;
UInt32 failOpen=0;
bool Open(UInt32 type,UInt32 version){if(type==failOpen)return false;records.push_back({type,version,{}});return true;}
bool Write(const void* p,UInt32 n){auto* b=(const UInt8*)p;records.back().bytes.insert(records.back().bytes.end(),b,b+n);return true;}
void Write32(UInt32 n){Write(&n,4);}void Write8(UInt8 n){Write(&n,1);}
UInt32 Read(void* p,UInt32 n){assert(cursor+n<=input.size());std::memcpy(p,input.data()+cursor,n);cursor+=n;return n;}
UInt32 Read32(){UInt32 n;Read(&n,4);return n;}UInt8 Read8(){UInt8 n;Read(&n,1);return n;}
bool Resolve(UInt32 id,UInt32* out){*out=id;return id!=99;}
struct NVSESerializationInterface {
 bool(*OpenRecord)(UInt32,UInt32)=Open;
 bool(*WriteRecordData)(const void*,UInt32)=Write;
 void(*WriteRecord32)(UInt32)=Write32;void(*WriteRecord8)(UInt8)=Write8;
 UInt32(*ReadRecordData)(void*,UInt32)=Read;
 UInt32(*ReadRecord32)()=Read32;UInt8(*ReadRecord8)()=Read8;
 bool(*ResolveRefID)(UInt32,UInt32*)=Resolve;
};
void Log(const char*,...){}
namespace Drivables {
 struct Config {bool oneBody=false;float fuelCap=100,fuelBase=0;bool reactorCoolant=true,fuelCells=false,fuelOn=true;UInt32 flamerFuel=0;};
 namespace OneBody {UInt32 HullFor(UInt32 id){return id==3?900:0;}UInt32 MigratedHullFor(UInt32 id){return HullFor(id);}}
}
'''
fixture += '\n'.join(line for line in owner.splitlines() if not line.startswith('#include'))
fixture += r'''
using namespace Drivables;
struct TESForm {UInt32 refID;};
struct TESObjectREFR:TESForm {std::map<UInt32,int> items;};
struct PlayerCharacter:TESObjectREFR {static PlayerCharacter* GetSingleton();}player;
PlayerCharacter* PlayerCharacter::GetSingleton(){return &player;}
UInt32 SharedVehicleForm(UInt32 id){return 0x05000000|id;}
TESForm can{0x05000AE2},coolantCan{0x05000C9F},energy{0x00020772},mfc{0x00004485};
TESForm* LookupForm(UInt32 id){for(auto* item:{&can,&coolantCan,&energy,&mfc})if(item->refID==id)return item;return nullptr;}
int RefItemCount(TESObjectREFR* ref,TESForm* item){return ref&&item?ref->items[item->refID]:0;}
'''
fixture += block((ROOT / 'drivables/VehicleServiceSnapshot.cpp').read_text(), 'VehicleServicePolicy::RefuelQuote BuildVehicleRefuelQuote(')
fixture += r'''
Config s_cfg;
bool s_engineOn=true,s_fuelWarned=false,s_aiDriving=false;
UInt32 s_vehRefID=1;
struct {struct {float rpm=3000;}drivetrain;}session;
auto* s_cur=&session;
float health=100;
std::string message;
int cuts=0;
float VehicleHealthPct(void*){return health;}
void EngineCut(const char*){s_engineOn=false;++cuts;}
void CornerMessage(const char* text){message=text;}
void Update(float dt,bool boost){void* veh=nullptr;
'''
fixture += block(core, 'if (s_cfg.fuelOn && s_engineOn)')
fixture += r'''
}
void Load(Record record){NVSESerializationInterface api;input=record.bytes;cursor=0;VehiclePersistence::LoadFuel(&api,input.size(),record.version);}
void Push32(UInt32 n){for(unsigned i=0;i<4;++i)input.push_back(UInt8(n>>(i*8)));}
void Row(UInt32 id,float fuel,UInt8 tier,unsigned version,bool coolant=false){
 Push32(id);UInt32 bits;std::memcpy(&bits,&fuel,4);Push32(bits);input.push_back(tier);if(version>=2)input.push_back(coolant);if(version>=3)input.push_back(255);
}
int main(){
 NVSESerializationInterface api;
 Config liquid;liquid.reactorCoolant=false;liquid.fuelBase=1;
 TESObjectREFR vehicle;vehicle.refID=8;
 Persist(8,s_cfg).fuel=0;vehicle.items[can.refID]=20;player.items[energy.refID]=200;player.items[coolantCan.refID]=2;
 auto quote=BuildVehicleRefuelQuote(&vehicle,s_cfg);
 assert(quote.coolant&&quote.item==coolantCan.refID&&quote.source==VehicleFuelPolicy::kRefuelFromPlayer&&quote.count==2&&quote.resultLitres==50);
 vehicle.items[coolantCan.refID]=1;quote=BuildVehicleRefuelQuote(&vehicle,s_cfg);
 assert(quote.source==VehicleFuelPolicy::kRefuelFromCargo&&quote.count==1&&quote.resultLitres==25);
 player.items[coolantCan.refID]=vehicle.items[coolantCan.refID]=0;assert(!VehicleFuelPolicy::CanRefuel(BuildVehicleRefuelQuote(&vehicle,s_cfg)));
 auto alien=s_cfg;alien.fuelOn=false;assert(!BuildVehicleRefuelQuote(&vehicle,alien).systemAvailable);
 VehiclePersistence::Clear();
 auto& fresh=Persist(1,s_cfg);assert(fresh.fuel==100&&fresh.coolantInitialized&&fresh.tier==1);
 fresh.fuel=0;assert(Persist(1,s_cfg).fuel==0);
 VehiclePersistence::Clear();input.clear();Push32(4);
 Row(1,7.25f,5,1);Row(2,22.5f,3,1);Row(3,12,4,1);Row(99,18,2,1);
 cursor=0;VehiclePersistence::LoadFuel(&api,input.size());assert(cursor==input.size()&&s_persist.size()==3);
 assert(Persist(2,liquid).fuel==22.5f&&Persist(2,liquid).tier==3&&!Persist(2,liquid).coolantInitialized);
 assert(Persist(1,s_cfg).fuel==100&&Persist(1,s_cfg).tier==5&&Persist(1,s_cfg).nuclearRounds==255);
 s_cfg.oneBody=true;assert(&Persist(3,s_cfg)==&Persist(900,s_cfg));assert(Persist(3,s_cfg).tier==4);s_cfg.oneBody=false;
 Persist(1,s_cfg).fuel=0;Persist(1,s_cfg).nuclearRounds=0;Persist(2,liquid).nuclearRounds=5;records.clear();assert(VehiclePersistence::Save(&api));
 auto saved=records.front();assert(saved.version==3&&saved.bytes.size()==4+3*11);
 records.clear();failOpen='DRVP';assert(!VehiclePersistence::Save(&api)&&records.empty());
 failOpen='DRVL';assert(VehiclePersistence::Save(&api)&&records.size()==1&&records.front().version==3);failOpen=0;
 VehiclePersistence::Clear();Load(saved);assert(cursor==input.size());
 assert(Persist(1,s_cfg).fuel==0&&Persist(1,s_cfg).tier==5&&Persist(1,s_cfg).nuclearRounds==0);
 assert(Persist(2,liquid).nuclearRounds==5);
 assert(Persist(2,liquid).fuel==22.5f&&!Persist(2,liquid).coolantInitialized);
 VehiclePersistence::Transfer(1,7);assert(Persist(7,s_cfg).fuel==0&&Persist(7,s_cfg).nuclearRounds==0);VehiclePersistence::Forget(7);assert(Persist(7,s_cfg).fuel==100&&Persist(7,s_cfg).nuclearRounds==255);
 VehiclePersistence::Clear();input.clear();Push32(1);Row(1,0,4,2,true);cursor=0;VehiclePersistence::LoadFuel(&api,input.size(),2);
 assert(Persist(1,s_cfg).fuel==0&&Persist(1,s_cfg).coolantInitialized&&Persist(1,s_cfg).nuclearRounds==255);
 for(unsigned version:{1u,2u,3u})for(unsigned count:{0u,1u,2u,100u,0xFFFFFFFFu})for(unsigned length=0;length<30;++length){
  VehiclePersistence::Clear();input.clear();Push32(count);Row(1,12,3,version);Row(2,24,4,version);input.resize(length,0);cursor=0;
  VehiclePersistence::LoadFuel(&api,length,version);
  if(length<4||count>(length-4)/(version>=3?11:version>=2?10:9))assert(s_persist.empty());
 }
 for(unsigned version:{0u,4u,0xFFFFFFFFu}){VehiclePersistence::Clear();input.assign(40,0);cursor=0;VehiclePersistence::LoadFuel(&api,40,version);assert(cursor==0&&s_persist.empty());}
 VehiclePersistence::Clear();auto& p=Persist(1,s_cfg);cuts=0;health=100;s_engineOn=true;
 Update(60,false);assert(std::fabs(p.fuel-100)<0.001f);
 p.fuel=100;s_cur->drivetrain.rpm=5000;Update(60,true);assert(std::fabs(p.fuel-100)<0.001f);
 p.fuel=100;health=9;Update(60,false);assert(std::fabs(p.fuel-(100-100.0f*.91f/180-10))<0.001f);
 p.fuel=100;health=10;Update(60,false);assert(std::fabs(p.fuel-(100-100.0f*.9f/180))<0.001f);
 s_engineOn=false;p.fuel=50;Update(600,false);assert(p.fuel==50);
 s_engineOn=true;p.fuel=15;message.clear();s_fuelWarned=false;Update(1,false);assert(message=="Reactor coolant is running low.");
 health=9;p.fuel=0.001f;Update(1,false);assert(p.fuel==0&&!s_engineOn&&cuts==1&&message=="Coolant depleted. Reactor shut down.");
 //an ai ride warns nobody, it still runs dry and cuts its engine
 s_aiDriving=true;health=100;s_engineOn=true;p.fuel=15;message.clear();s_fuelWarned=false;Update(1,false);assert(message.empty());
 health=9;p.fuel=0.001f;Update(1,false);assert(p.fuel==0&&!s_engineOn&&cuts==2&&message.empty());s_aiDriving=false;
 records.clear();VehiclePersistence::Save(&api);saved=records.front();VehiclePersistence::Clear();Load(saved);assert(Persist(1,s_cfg).fuel==0);
 std::puts("coolant passed: old-save upgrade, v3 roundtrip, depleted reload, hull mapping, bounded records, rates, boost independence, critical threshold, parked pause, warning and shutdown");
}
'''
with tempfile.TemporaryDirectory(prefix='drivables-coolant-') as folder:
    cpp = Path(folder) / 'coolant.cpp'
    cpp.write_text(fixture)
    for mode, flags in [('optimized', ['-O2']), ('sanitized', ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie'])]:
        exe = Path(folder) / mode
        subprocess.run(['g++', '-std=c++17', '-Wno-multichar', *flags, '-I', str(ROOT), str(cpp), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
