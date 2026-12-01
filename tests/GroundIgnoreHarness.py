"""Null exclusions must never exclude ownerless Havok terrain."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / "drivables/SceneQueries.cpp").read_text()
start = source.index("static GroundHitSelection::Rejection ClassifyGroundHit(")
end = source.index("\n\tstatic GroundHitSelection::Rejection ClassifyShadowSupport", start)
havok = (ROOT / "internal/havok.h").read_text()
layer = havok.index("enum CollisionLayerTypes")
fixture = r'''
#include <cassert>
#include <cstdint>
#include <cstdio>
#include "dynamics/GroundHitSelection.h"
using UInt8=unsigned char;using UInt32=unsigned;
struct hkCdBody {};
struct TESObjectREFR {bool actor=false;bool IsActor()const{return actor;}};
struct Context {UInt8* driveBody=nullptr;bool (*looseBody)(UInt8*,TESObjectREFR*)=nullptr;};
'''
tests = r'''
int main(){
 alignas(16) UInt8 body[128]={};
 auto* cd=reinterpret_cast<hkCdBody*>(body+0x10);
 auto& layer=*reinterpret_cast<UInt32*>(body+0x2c);
 TESObjectREFR horse,player,object,actor;actor.actor=true;
 using namespace GroundHitSelection;
 for(unsigned kind:{unsigned(LAYER_TERRAIN),unsigned(LAYER_STATIC)}){
  layer=kind;
  for(auto* a:{static_cast<TESObjectREFR*>(nullptr),&horse})
   for(auto* b:{static_cast<TESObjectREFR*>(nullptr),&player}){
    assert(ClassifyGroundHit({},cd,nullptr,a,b)==kAccept);
    assert(ClassifyGroundHit({},cd,&object,a,b)==kAccept);
    assert(ClassifyGroundHit({},cd,&actor,a,b)==kRejectActor);
    assert(ClassifyGroundHit({body},cd,nullptr,a,b)==kRejectSelf);
   }
  assert(ClassifyGroundHit({},cd,&horse,&horse,nullptr)==kRejectSelf);
  assert(ClassifyGroundHit({},cd,&player,nullptr,&player)==kRejectSelf);
  assert(ClassifyGroundHit({nullptr,[](UInt8* b,TESObjectREFR*){return b!=nullptr;}},cd,nullptr,nullptr,nullptr)==kRejectDynamic);
 }
 for(unsigned kind:{unsigned(LAYER_BIPED),unsigned(LAYER_DEADBIP),unsigned(LAYER_CHARCONTROLLER)}){
  layer=kind;
  assert(ClassifyGroundHit({},cd,nullptr,nullptr,nullptr)==kRejectActor);
 }
 puts("PASS production ground classifier: ownerless terrain, optional exclusions, self and actor rejection");
}
'''
with TemporaryDirectory() as temp:
    cpp = Path(temp) / "ground.cpp"
    cpp.write_text("#include <initializer_list>\n" + fixture + havok[layer:havok.index("};", layer)+2]
                   + source[start:end] + tests)
    for flags in (["-O2"], ["-O1", "-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer"]):
        binary = Path(temp) / "test"
        subprocess.run(["g++", "-std=c++17", *flags, "-I", str(ROOT), str(cpp), "-o", str(binary)], check=True)
        subprocess.run([str(binary)], check=True)
