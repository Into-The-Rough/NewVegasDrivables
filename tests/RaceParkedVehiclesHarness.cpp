#define RACE_PARKED_VEHICLES_TEST
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <vector>
#include "drivables/RaceParkedVehicles.h"
using UInt32=std::uint32_t;
using UInt8=unsigned char;
constexpr unsigned kFormType_TESObjectREFR=1,kState_None=0,kAddr_RefrDisable=0x574400;
struct TESForm {unsigned typeID=1,refID=0;};
struct TESObjectREFR:TESForm {
 TESForm* baseForm=nullptr;bool disabled=false,deleted=false;
 bool GetDisabled(){return disabled;}bool IsDeleted(){return deleted;}
};
TESForm base{2,500};TESObjectREFR refs[80];
unsigned occupied=0,pending=0,passenger=0,coast=0,bumped=0,hitched=0,disables=0,enables=0;
std::function<void()> callback;
TESForm* LookupForm(unsigned id){return id&&id<80?&refs[id]:nullptr;}
bool RideVehicleRidden(unsigned id){return id==occupied;}
unsigned RideStateForVehicle(unsigned id){return id==pending?1:0;}
namespace SeatOccupancy {unsigned Count(unsigned id){return id==passenger?1:0;}}
bool IsUnoccupiedCoasting(unsigned id){return id==coast;}
namespace OneBody {bool IsHull(unsigned id){return id>0&&id<80;}bool IsBumped(unsigned id){return id==bumped;}}
namespace Trailer {bool IsHitched(unsigned id){return id==hitched;}}
template<class R> R ThisCall(unsigned address,TESObjectREFR* ref){
 if(address==kAddr_RefrDisable){ref->disabled=true;++disables;}else{assert(address==0x573F40);ref->disabled=false;++enables;}
 auto work=callback;callback=nullptr;if(work)work();
 return R();
}
template<class...T>void Log(const char*,T...){}
struct NVSESerializationInterface {
 std::vector<unsigned char> bytes;unsigned offset=0,missing=0,record=0,version=0;
 bool OpenRecord(unsigned r,unsigned v){record=r;version=v;bytes.clear();return true;}
 bool WriteRecordData(const void* p,unsigned n){const auto* b=(const unsigned char*)p;bytes.insert(bytes.end(),b,b+n);return true;}
 bool WriteRecord32(unsigned n){return WriteRecordData(&n,4);}
 unsigned ReadRecordData(void* p,unsigned n){if(offset+n>bytes.size())return 0;memcpy(p,bytes.data()+offset,n);offset+=n;return n;}
 unsigned ReadRecord32(){unsigned n=0;ReadRecordData(&n,4);return n;}
 bool ResolveRefID(unsigned id,unsigned* out){*out=id;return id!=missing;}
};
#include "drivables/RaceParkedVehicles.cpp"
namespace Parking=Drivables::RaceParkedVehicles;
void reset(){Parking::Reset();callback=nullptr;occupied=pending=passenger=coast=bumped=hitched=disables=enables=0;
 for(unsigned i=0;i<80;++i){refs[i]={};refs[i].refID=i;refs[i].baseForm=&base;}}
int main(){
 reset();assert(Parking::Clear(1)&&refs[1].disabled&&disables==1);
 assert(Parking::Clear(1)&&disables==1);Parking::Restore();assert(!refs[1].disabled&&enables==1);
 Parking::Restore();assert(enables==1);
 for(auto* busy:{&occupied,&pending,&passenger,&coast,&bumped,&hitched}){reset();*busy=1;assert(!Parking::Clear(1)&&!disables);}
 reset();refs[1].disabled=true;assert(!Parking::Clear(1));Parking::Restore();assert(refs[1].disabled&&!enables);
 reset();refs[1].deleted=true;assert(!Parking::Clear(1));refs[1].deleted=false;refs[1].typeID=2;assert(!Parking::Clear(1));
 reset();assert(Parking::Clear(1));refs[1].baseForm=nullptr;Parking::Restore();assert(!enables);
 reset();for(unsigned i=1;i<=64;++i)assert(Parking::Clear(i));assert(!Parking::Clear(65));Parking::Restore();assert(enables==64);
 reset();callback=[]{assert(!Parking::Clear(2));Parking::Restore();};assert(!Parking::Clear(1));assert(!refs[1].disabled&&enables==1);
 reset();callback=[]{Parking::Reset();};assert(!Parking::Clear(1));Parking::Restore();assert(!enables);
 reset();assert(Parking::Clear(1)&&Parking::Clear(2));callback=[]{Parking::Reset();};Parking::Restore();assert(enables==1);
 reset();assert(Parking::Clear(1));NVSESerializationInterface ser;Parking::Save(&ser);assert(ser.record=='DRPV'&&ser.version==1);
 Parking::Reset();Parking::Load(&ser,1,ser.bytes.size());assert(refs[1].disabled&&!enables);
 Parking::Update();assert(!refs[1].disabled&&enables==1);Parking::Update();assert(enables==1);
 reset();ser.offset=0;refs[1].disabled=true;ser.missing=1;Parking::Load(&ser,1,ser.bytes.size());Parking::Update();assert(!enables);
 reset();ser.offset=0;ser.missing=0;Parking::Load(&ser,2,ser.bytes.size());Parking::Update();assert(!enables);
 reset();ser.offset=0;Parking::Load(&ser,1,ser.bytes.size()-1);Parking::Update();assert(!enables);
 puts("PASS parked clearing/restoration, occupied and moving exclusions, capacity, native-call reentry, reset and save/load");
}
