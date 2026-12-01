"""Exercise native contact draining before bump activation and across callbacks."""
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

root = Path(__file__).resolve().parents[1]
source = (root / 'drivables/HavokPhysics.cpp').read_text()
a = source.index('\tbool HkDrainBumpCandidate(')
b, depth = source.index('{', a) + 1, 1
while depth:
    depth += (source[b] == '{') - (source[b] == '}')
    b += 1
fixture = r'''
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <map>
#include <vector>
using UInt32=unsigned;using UInt8=unsigned char;using LONG=std::intptr_t;
#define _countof(x) (sizeof(x)/sizeof((x)[0]))
constexpr unsigned kContactListenerSlotCount=2,kFormType_TESObjectREFR=1;
struct NiAVObject {};
struct TESObjectREFR {unsigned refID=1,typeID=1;void* parentCell=(void*)1;UInt8* body=nullptr;};
struct Config {bool parkedBump=true;};
struct Slot {UInt8* body=nullptr;unsigned proxyRefID=0;volatile LONG bumpCandidate=0;} s_hkListenerSlots[2];
struct Session {unsigned slot=0,proxy=1,vehicle=1;};
Session first,second;Session* s_cur=&first;
#define s_hkContactSlot (s_cur->slot)
#define s_hkProxyID (s_cur->proxy)
#define s_vehRefID (s_cur->vehicle)
std::map<unsigned,TESObjectREFR> refs;
UInt8 sourceBody=0,targetBody=0,otherBody=0;
std::vector<unsigned> events;
bool crushed=false,claiming=false,claimed=true,continuation=true,bumped=false,occupied=false;
std::function<void()> callback;
LONG InterlockedExchange(volatile LONG* p,LONG v){return __atomic_exchange_n(p,v,__ATOMIC_SEQ_CST);}
TESObjectREFR* LookupForm(unsigned id){auto it=refs.find(id);return it==refs.end()?nullptr:&it->second;}
UInt8* HkCurrentProxyBody(){return &sourceBody;}
UInt8* HkResolveBody(TESObjectREFR* ref,UInt8**,NiAVObject**){return ref->body;}
bool AnySessionDriving(unsigned){return occupied;}
namespace OneBody {
 unsigned batches=0;
 unsigned CopyHullRefsAfter(unsigned after,unsigned* out,unsigned cap,bool all){
  assert(all);++batches;unsigned n=0;
  for(auto it=refs.upper_bound(after);it!=refs.end()&&n<cap;++it)out[n++]=it->first;
  return n;
 }
 bool IsBumped(unsigned){return bumped;}
 void Bump(unsigned id,float){assert(id==100);events.push_back(2);}
}
namespace CarCrush {
 bool IsCrushed(unsigned){return crushed;}
 bool IsClaiming(unsigned){return claiming;}
}
namespace CarCrushClimb {
 struct Input {};
 bool Contact(TESObjectREFR*,unsigned id,const Config&,const Input&){
  assert(id==100);events.push_back(1);if(callback)callback();if(claimed)crushed=true;return continuation;
 }
}
void Clean(){
 refs.clear();for(unsigned id=2;id<=100;++id)refs[id]={id,1,(void*)1,id==100?&targetBody:&otherBody};
 first={};second={1,2,2};s_cur=&first;
 s_hkListenerSlots[0]={&sourceBody,1,(LONG)&targetBody};
 s_hkListenerSlots[1]={&otherBody,2,(LONG)&otherBody};
 events.clear();crushed=claiming=bumped=occupied=false;claimed=continuation=true;callback={};OneBody::batches=0;
}
'''
checks = r'''
int main(){
 TESObjectREFR tank;Config config;CarCrushClimb::Input input;
 auto drain=[&]{return HkDrainBumpCandidate(&tank,config,input,0);};
 Clean();assert(drain());assert((events==std::vector<unsigned>{1}) && OneBody::batches==2);
 assert(!s_hkListenerSlots[0].bumpCandidate && s_hkListenerSlots[1].bumpCandidate==(LONG)&otherBody);
 Clean();claimed=false;assert(drain());assert((events==std::vector<unsigned>{1,2}));
 Clean();claimed=false;config.parkedBump=false;assert(drain());assert((events==std::vector<unsigned>{1}));config.parkedBump=true;
 Clean();continuation=false;assert(!drain());assert((events==std::vector<unsigned>{1}));
 Clean();callback=[]{s_cur=&second;};assert(!drain());assert((events==std::vector<unsigned>{1}));
 Clean();callback=[]{first.proxy=2;};assert(!drain());assert((events==std::vector<unsigned>{1}));
 Clean();callback=[]{refs.clear();};assert(drain());assert((events==std::vector<unsigned>{1}));
 for(unsigned invalid=0;invalid<7;++invalid){
  Clean();
  if(invalid==0)s_hkListenerSlots[0].body=&otherBody;
  if(invalid==1)s_hkListenerSlots[0].proxyRefID=2;
  if(invalid==2)refs[100].parentCell=nullptr;
  if(invalid==3)refs[100].body=&otherBody;
  if(invalid==4)occupied=true;
  if(invalid==5)crushed=true;
  if(invalid==6)claiming=true;
  assert(drain());assert(events.empty());
 }
 std::puts("PASS: native contact priority, ordinary bump fallback, per-vehicle queue, callback session/registry changes, paged registry, stale bodies");
}
'''
with TemporaryDirectory() as tmp:
    cpp = Path(tmp) / 'handoff.cpp'
    cpp.write_text(fixture + source[a:b] + checks)
    exe = Path(tmp) / 'handoff'
    subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-fsanitize=address,undefined', str(cpp), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
