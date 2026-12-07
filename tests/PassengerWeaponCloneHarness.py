"""Exercise production clone creation against native object-map ownership rules."""
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory

root = Path(__file__).resolve().parents[1]
path = Path(sys.argv[1]) if len(sys.argv) > 1 else root / 'drivables/SeatClone.cpp'
source = path.read_text()
def function(signature):
    start = source.index(signature)
    end = source.index('{',start) + 1
    depth = 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]

body = function('static NiAVObject* ClonePassengerTree(')
body += '\n' + function('static float SeatScale(')
body += '\n' + function('bool Attach(Visual&')
build = function('bool Build(Visual&')
for assignment in ('source->m_transformWorld.scale','SeatScale(worldScale, frame, fitShort && humanoid)',
                   'seat->m_transformLocal.scale = seatScale','visual.worldScale = worldScale'):
    assert assignment in build
fixture = r'''
#include <cassert>
#include <cstdio>
#include <cmath>
#include <map>
#include <initializer_list>
#define __thiscall
using UInt32=unsigned;using LONG=long;
struct NiObject {};
bool mapAlive=false,haveMap=true,cloneSucceeds=true;
unsigned destructors=0,processCalls=0,lookups=0;
struct Map {
    std::map<NiObject*,NiObject*> entries;
    NiObject* Lookup(NiObject* key){assert(mapAlive);++lookups;auto i=entries.find(key);return i==entries.end()?nullptr:i->second;}
} objectMap;
struct NiObjectCopyInfo {
    Map* map00;
    NiObjectCopyInfo(UInt32 count):map00(haveMap?&objectMap:nullptr){assert(count==0x97);mapAlive=true;}
};
struct NiMatrix33 {};
struct NiVector3 {float x=0,y=0,z=0;};
struct NiAVObject:NiObject {
    enum {kNiFlag_Culled=0x40000000};
    LONG m_uiRefCount=0;
    UInt32 m_flags=kNiFlag_Culled;
    bool hidden=false;unsigned hideWrites=0;
    struct {NiMatrix33 rotate;NiVector3 translate;float scale=1;} m_transformLocal,m_transformWorld;
    NiAVObject* result=nullptr;
    NiObject* Clone(NiObjectCopyInfo*){return cloneSucceeds?result:nullptr;}
    void ProcessClone(NiObjectCopyInfo*){assert(mapAlive);++processCalls;}
    void SetHidden(bool value){assert(mapAlive||!value);hidden=value;++hideWrites;}
};
using UInt8=unsigned char;
struct NiNode:NiAVObject {
    NiNode* m_parent=nullptr;
    void RemoveObject(NiNode* child){assert(child->m_parent==this);child->m_parent=nullptr;}
    void AddObject(NiNode* child,bool){assert(!child->m_parent);child->m_parent=this;}
};
void NiReleaseObject(NiNode*){}
void NiReplaceObject(NiNode**,NiNode*){}
#include "drivables/DriverSeatScale.h"
using Drivables::FitShortWorldScale;
struct Visual {NiNode* seatRoot=nullptr;float worldScale=1;bool humanoid=false;};
void UpdateSceneObject(UInt8*){}
LONG InterlockedIncrement(LONG* value){return ++*value;}
template<class T> void ThisCall(UInt32 address,NiObjectCopyInfo*){assert(address==0x4AD1D0&&mapAlive);mapAlive=false;++destructors;}
void Rotate(NiMatrix33*,float value){assert(value==0);}
auto kAddr_MakeZRotation=&Rotate;
template<class... T>void Log(const char*,T...){}
'''
tests = r'''
int main(){
    NiAVObject source,clone,liveWeapon,copyWeapon,outfit;
    NiNode seat,first,second;
    first.m_transformWorld.scale=.5f;second.m_transformWorld.scale=1.5f;
    for(float actorScale:{.8f,1.f,1.2f}){
        Visual visual{&seat,actorScale,true};
        for(auto* parent:{&first,&second,&second}){
            parent->m_transformWorld.scale*=1.1f;
            assert(Attach(visual,parent,42,false) && seat.m_parent==parent);
            assert(std::fabs(seat.m_transformLocal.scale*parent->m_transformWorld.scale-actorScale)<1e-6f);
            assert(Attach(visual,parent,42,true) && seat.m_parent==parent);
            float expected = actorScale < 1.f ? 1.f : actorScale;
            assert(std::fabs(seat.m_transformLocal.scale*parent->m_transformWorld.scale-expected)<1e-6f);
        }
    }
    Visual creature{&seat,.8f,false};
    assert(Attach(creature,&first,42,true) && std::fabs(seat.m_transformLocal.scale*first.m_transformWorld.scale-.8f)<1e-6f);
    for(float invalid:{0.f,-1.f,NAN,INFINITY}){
        first.m_transformWorld.scale=invalid;assert(!SeatScale(.8f,&first,false));assert(!SeatScale(.8f,&first,true));
        first.m_transformWorld.scale=1;assert(!SeatScale(invalid,&first,false));assert(!SeatScale(invalid,&first,true));
    }
    source.result=&clone;
    //the equipped skinned object is mapped directly; it need not live under a node named Weapon
    objectMap.entries[&liveWeapon]=&copyWeapon;
    NiAVObject* result=ClonePassengerTree(&source,&liveWeapon);
    assert(result==&clone&&copyWeapon.hidden&&!liveWeapon.hidden&&!source.hidden&&!outfit.hidden);
    assert(!clone.hidden&&clone.m_uiRefCount==1&&!(clone.m_flags&NiAVObject::kNiFlag_Culled));
    assert(processCalls==1&&destructors==1&&lookups==1&&!mapAlive);
    for(auto mapped:{(NiObject*)nullptr,(NiObject*)&liveWeapon,(NiObject*)&clone}){
        objectMap.entries[&liveWeapon]=mapped;liveWeapon.hideWrites=0;
        ClonePassengerTree(&source,&liveWeapon);
        assert(!liveWeapon.hidden&&!liveWeapon.hideWrites&&!clone.hidden);
    }
    unsigned before=lookups;haveMap=false;ClonePassengerTree(&source,&liveWeapon);assert(lookups==before);
    haveMap=true;ClonePassengerTree(&source,nullptr);assert(lookups==before);
    before=destructors;assert(!ClonePassengerTree(nullptr,&liveWeapon)&&destructors==before);
    before=processCalls;cloneSucceeds=false;
    assert(!ClonePassengerTree(&source,&liveWeapon)&&processCalls==before&&!mapAlive);
    puts("PASS: only the mapped equipped-model clone is hidden; live equipment/outfit/root preserved, map lifetime, absent/shared mappings and failed clones");
}
'''
with TemporaryDirectory(prefix='passenger-weapon-clone-') as tmp:
    cpp, exe = Path(tmp) / 'clone.cpp', Path(tmp) / 'clone'
    cpp.write_text(fixture + body + tests)
    subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-fsanitize=address,undefined',
        '-I', str(root), str(cpp), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
