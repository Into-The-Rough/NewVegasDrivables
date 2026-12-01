"""Exercise origin capture, nested arena return, cleanup callbacks and cosave compatibility."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root=Path(__file__).resolve().parents[1]
full=(root/'drivables/RaceTravel.cpp').read_text()
source=full[full.index('\tstatic bool MarkOrigin('):full.index('\n\tbool Begin(')]
source+=full[full.index('\tstatic void Home()'):full.index('\n\tbool Return()')]
source+=full[full.index('\tvoid Reset()'):full.rindex('\n}')]
fixture=r'''
#include <cassert>
#include <cstdio>
#include <cstring>
#include <type_traits>
#include <tuple>
#include <map>
#include <vector>
#include <functional>
#include <algorithm>
using UInt32=unsigned;
struct NiVector3 {float x=0,y=0,z=0;};
struct TESForm {unsigned refID=0;};
struct TESObjectCELL:TESForm {} cell;
struct TESWorldSpace:TESForm {} world;
struct TESObjectREFR:TESForm {};
struct PlayerCharacter {NiVector3 position,rotation;TESObjectCELL* parentCell=nullptr;} player;
struct DataHandler {static DataHandler* GetSingleton(){static DataHandler d;return &d;}};
struct ExtraDataList {};
struct Origin {UInt32 marker=0,hull=0,world=0,cell=0;float x=0,y=0,z=0,heading=0;}s_origin;
struct Plain {UInt32 world=0,home=0;}s_plain;
struct ReturnTrip {Origin origin;Plain plain;};
enum class OriginMode {KeepHome,Departure};
constexpr unsigned kMaxReturnTrips=8;
ReturnTrip s_returns[kMaxReturnTrips];
unsigned s_returnCount=0,s_epoch=0,s_hull=0,s_destination=0,s_homeWorld=0,s_homeCell=0;
enum {Idle};unsigned s_phase=Idle;float s_timer=0;bool s_restart=false,s_marking=false;
constexpr unsigned kGetRefWorldspace=1,kPlaceObject=2,kSetRefPersists=3,kXMarker=4;
bool plain=false,course=false,exterior=true,canPlace=true;unsigned placed=0,nextID=100;
std::map<unsigned,TESObjectREFR> refs;
std::vector<unsigned> deleted;
std::function<void()> onDelete,onPlace;
TESObjectREFR* Ref(unsigned id){auto found=refs.find(id);return found==refs.end()?nullptr:&found->second;}
TESForm* LookupForm(unsigned){return nullptr;}
bool InPlainWorld(){return plain;}
namespace Racing {bool LoadedCourse(){return course;}}
void CornerMessage(const char*){}void Log(const char*,...){}
void SafeDeleteSpawnedRef(TESObjectREFR* ref){unsigned id=ref->refID;assert(!deleted.empty()||id);deleted.push_back(id);refs.erase(id);if(onDelete){auto callback=onDelete;callback();}}
template<class T,class... A> T ThisCall(unsigned addr,A...args){
 if constexpr(std::is_same_v<T,TESWorldSpace*>){assert(addr==kGetRefWorldspace);return exterior?&world:nullptr;}
 else if constexpr(std::is_same_v<T,TESObjectREFR*>){
  assert(addr==kPlaceObject);auto values=std::make_tuple(args...);
  assert(std::get<4>(values)==(exterior?nullptr:player.parentCell));
  assert(std::get<5>(values)==(exterior?&world:nullptr));
  ++placed;if(onPlace){auto callback=onPlace;callback();}if(!canPlace)return nullptr;
  unsigned id=++nextID;refs[id].refID=id;return &refs[id];
 } else {assert(addr==kSetRefPersists);}
}
struct NVSESerializationInterface {
 std::vector<unsigned char> bytes;unsigned cursor=0,version=0;bool remap=false;
 bool OpenRecord(unsigned,unsigned v){version=v;bytes.clear();return true;}
 void WriteRecordData(const void* p,unsigned size){auto b=(const unsigned char*)p;bytes.insert(bytes.end(),b,b+size);}
 unsigned ReadRecordData(void* p,unsigned size){unsigned n=std::min(size,(unsigned)bytes.size()-cursor);std::memcpy(p,bytes.data()+cursor,n);cursor+=n;return n;}
 bool ResolveRefID(unsigned id,unsigned* out){*out=id+(remap?1000:0);return id!=999;}
};
namespace CompanionHold {
 std::vector<unsigned> released,present;std::function<void()> onRelease;
 void Release(unsigned marker,const char*){released.push_back(marker);if(Ref(marker))present.push_back(marker);if(onRelease){auto callback=onRelease;onRelease={};callback();}}
}
void Reset();
'''
tests=r'''
void Fresh(){Reset();refs.clear();deleted.clear();onDelete=onPlace={};plain=course=false;exterior=canPlace=true;placed=0;nextID=100;world.refID=10;cell.refID=20;player={{1000,2000,300},{0,0,2},&cell};refs[100].refID=100;s_origin={100,55,10,19,1,2,3,1};}
int main(){
 Fresh();course=true;assert(MarkOrigin(&player)&&placed==1&&deleted==std::vector<unsigned>{100});
 assert(s_origin.marker==101&&s_origin.world==10&&s_origin.cell==20&&s_origin.x==1000&&s_origin.y==2000&&s_origin.heading==2);
 Fresh();world.refID=30;plain=true;s_plain={30,99};
 assert(MarkOrigin(&player)&&placed==0&&s_origin.marker==100&&s_origin.hull==55);
 plain=false;course=true;assert(MarkOrigin(&player)&&placed==0);
 course=false;assert(MarkOrigin(&player)&&placed==1&&s_origin.world==30);
 Fresh();exterior=false;course=true;s_origin.world=0;assert(MarkOrigin(&player)&&s_origin.world==0&&s_origin.cell==20);
 //Goodsprings -> Thunderdome -> Horde, then home twice. The first marker must survive the challenge.
 Fresh();world.refID=30;plain=true;s_plain={30,99};
 assert(MarkOrigin(&player,OriginMode::Departure)&&placed==1&&deleted.empty());
 assert(s_origin.marker==101&&s_origin.world==30&&s_origin.x==1000&&s_origin.heading==2);
 assert(s_returnCount==1&&s_returns[0].origin.marker==100&&s_returns[0].origin.hull==55&&s_returns[0].plain.world==30);
 s_plain={40,98};Home();assert(s_origin.marker==100&&s_origin.hull==55&&s_plain.world==30&&s_plain.home==99&&s_returnCount==0);
 assert(Ref(100)&&!Ref(101));Home();assert(!s_origin.marker&&!s_plain.world&&!Ref(100));
 //stacked detours survive saves with every form ID remapped, and pop in reverse order.
 Fresh();world.refID=30;plain=true;s_plain={30,99};assert(MarkOrigin(&player,OriginMode::Departure));
 world.refID=40;s_plain={40,98};assert(MarkOrigin(&player,OriginMode::Departure));
 NVSESerializationInterface ser;Save(&ser);assert(ser.version==3&&ser.bytes.size()==44+2*40);
 Reset();ser.remap=true;Load(&ser,3,(unsigned)ser.bytes.size());
 assert(s_origin.marker==1102&&s_origin.world==1040&&s_returnCount==2&&s_returns[0].origin.marker==1100&&s_returns[0].plain.world==1030);
 Home();assert(s_origin.marker==1101&&s_plain.world==1040&&s_returnCount==1);Home();assert(s_origin.marker==1100&&s_plain.world==1030&&!s_returnCount);
 //v1/v2 compatibility and malformed v3 records must not publish partial state.
 Fresh();Origin old=s_origin;Plain trip{30,99};ser={};ser.WriteRecordData(&old,sizeof old);Reset();Load(&ser,1,32);assert(s_origin.marker==100&&!s_returnCount&&!s_plain.world);
 ser={};ser.WriteRecordData(&old,sizeof old);ser.WriteRecordData(&trip,sizeof trip);Reset();Load(&ser,2,40);assert(s_origin.marker==100&&s_plain.world==30&&!s_returnCount);
 ser={};unsigned bad=9;ser.WriteRecordData(&old,sizeof old);ser.WriteRecordData(&trip,sizeof trip);ser.WriteRecordData(&bad,sizeof bad);Reset();Load(&ser,3,44);assert(!s_origin.marker&&!s_returnCount);
 Fresh();Save(&ser);ser.bytes.pop_back();ser.cursor=0;Reset();Load(&ser,3,(unsigned)ser.bytes.size());assert(!s_origin.marker);
 //failure keeps the old trip; callback resets never get overwritten by stale ownership.
 Fresh();canPlace=false;assert(!MarkOrigin(&player,OriginMode::Departure)&&s_origin.marker==100&&deleted.empty()&&!s_marking);
 Fresh();onDelete=[](){assert(!MarkOrigin(&player,OriginMode::Departure));Reset();};assert(!MarkOrigin(&player)&&!s_origin.marker&&!s_marking);
 Fresh();onPlace=[](){Reset();};assert(!MarkOrigin(&player)&&!s_origin.marker&&!s_marking);
 Fresh();world.refID=30;plain=true;s_plain={30,99};assert(MarkOrigin(&player,OriginMode::Departure));onDelete=[](){assert(!MarkOrigin(&player));Reset();};Home();assert(!s_origin.marker&&!s_returnCount&&!s_marking);
 Fresh();world.refID=30;plain=true;s_returnCount=kMaxReturnTrips;assert(!MarkOrigin(&player,OriginMode::Departure)&&placed==0&&s_origin.marker==100);
 //companions held at a marker are let go while it still exists, on retirement and on the way home
 using CompanionHold::released;using CompanionHold::present;
 Fresh();released.clear();present.clear();course=true;assert(MarkOrigin(&player)&&released==std::vector<unsigned>{100}&&present==released&&!Ref(100));
 Fresh();world.refID=30;plain=true;s_plain={30,99};released.clear();present.clear();
 assert(MarkOrigin(&player,OriginMode::Departure)&&released.empty());
 Home();assert(released==std::vector<unsigned>{101}&&present==released&&!Ref(101)&&Ref(100));
 Home();assert((released==std::vector<unsigned>{101,100})&&present==released&&!Ref(100));
 Fresh();course=true;CompanionHold::onRelease=[](){Reset();};assert(!MarkOrigin(&player)&&Ref(100)&&deleted.empty()&&!s_marking);
 Fresh();world.refID=30;plain=true;s_plain={30,99};assert(MarkOrigin(&player,OriginMode::Departure));
 CompanionHold::onRelease=[](){Reset();};Home();assert(Ref(101)&&!s_marking);
 puts("horde origin: companion holds released before their marker is retired, a reset from the release keeps the marker");
 puts("horde origin: departure world/position, nested homes, LIFO return, cosave v1/v2/v3, invalid lengths, failed placement and callback reset/reentry passed");
}
'''
with TemporaryDirectory(prefix='horde-origin-') as tmp:
    path=Path(tmp)/'origin.cpp';path.write_text(fixture+source+tests);exe=Path(tmp)/'origin'
    subprocess.run(['g++','-std=c++17','-Wall','-Wextra','-Werror','-Wno-multichar','-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie',str(path),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
