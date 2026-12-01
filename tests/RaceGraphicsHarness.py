"""exercise production checkpoint transitions with the native enable/disable boundary stubbed."""
from pathlib import Path
import re
import subprocess
from tempfile import TemporaryDirectory

root = Path(__file__).resolve().parents[1]
source = (root/'drivables/Racing.cpp').read_text()


def function(name, result):
    match = re.search(r'\b'+name+r'\([^;{}]*\)\s*\{', source)
    assert match, name
    depth = 1
    for end in range(match.end(), len(source)):
        if source[end] == '{': depth += 1
        if source[end] == '}': depth -= 1
        if not depth: return result+' '+source[match.start():end+1]
    raise AssertionError(name)


fixture = r'''
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
using UInt32=uint32_t;
struct Owned { UInt32 id=0,base=0; };
struct TESForm { UInt32 refID=0; };
struct TESObjectREFR {
    TESForm* baseForm=nullptr; bool disabled=true;
    bool GetDisabled(){return disabled;}
};
TESForm bases[3]={{101},{102},{103}};
TESObjectREFR refs[128];
Owned s_graphics[64][2],s_gate,s_flash;
unsigned s_graphicCount=64,s_gateIndex=~0u;
float s_flashTime=0;
struct Point {float x=0,y=0,z=0;};
float Distance(Point a,Point b){return std::hypot(a.x-b.x,a.y-b.y);}
struct {struct {Point p;} gates[64];} s_track;
struct {struct {bool finished=false,dnf=false;unsigned next=0;} progress;struct {Point p;} car;} s_racers[1];
bool active=true;
bool Active(){return active;}
TESObjectREFR* Ref(UInt32 id){return id>=1000&&id<1128?&refs[id-1000]:nullptr;}
template<class... A> void Log(const char*,A...){}
constexpr UInt32 kAddr_RefrDisable=0x574400;
constexpr UInt32 kRefrEnable=0x573F40;
int enabled=0,disabled=0;
Owned* clearing=nullptr;
template<class R> R ThisCall(UInt32 address,TESObjectREFR* ref){
    assert(ref);
    if(address==0x573F40){assert(ref->disabled);ref->disabled=false;++enabled;}
    else {
        assert(address==kAddr_RefrDisable && !ref->disabled);
        if(clearing) assert(!clearing->id);
        ref->disabled=true;++disabled;
    }
}
'''

tests = r'''
int main(){
    for(unsigned i=0;i<64;++i)for(unsigned j=0;j<2;++j){
        unsigned base=j?1:i?0:2;
        refs[i*2+j].baseForm=&bases[base];
        s_graphics[i][j]={1000+i*2+j,bases[base].refID};
    }
    for(unsigned lap=0;lap<3;++lap)for(unsigned i=0;i<64;++i){
        s_racers[0].progress.next=i;
        Gates(.01f);
        assert(s_gate.id==s_graphics[i][0].id && !Ref(s_gate.id)->disabled);
        int count=enabled;
        Gates(.01f);assert(enabled==count);
        HideGraphic(s_flash);
        s_flash=GateGraphic(i,1);s_flashTime=.65f;
        Gates(.6f);assert(s_flash.id);
        clearing=&s_flash;Gates(.1f);clearing=nullptr;
        assert(!s_flash.id && refs[i*2+1].disabled);
        for(unsigned n=0;n<128;++n)
            assert(refs[n].disabled==(n!=i*2));
    }
    s_racers[0].car.p.x=9000;Gates(.01f);assert(!s_gate.id);
    s_racers[0].car.p.x=0;Gates(.01f);assert(s_gate.id);
    clearing=&s_gate;HideGraphic(s_gate);clearing=nullptr;
    for(auto& ref:refs)assert(ref.disabled);
    Owned stale=s_graphics[0][0];stale.base=999;
    int calls=enabled+disabled;HideGraphic(stale);assert(!stale.id && calls==enabled+disabled);
    refs[0].baseForm=&bases[0];assert(!GateGraphic(0,2).id);
    assert(!GateGraphic(64,0).id);
    active=false;Gates(.01f);assert(!s_gate.id);
    active=true;s_racers[0].progress.dnf=true;Gates(.01f);assert(!s_gate.id);
    s_racers[0].progress.dnf=false;s_racers[0].progress.finished=true;Gates(.01f);assert(!s_gate.id);
    assert(enabled==disabled);
    s_racers[0].progress.finished=false;
    s_graphics[0][0]=s_graphics[0][1]={};
    refs[0].disabled=false;
    calls=enabled+disabled;
    s_racers[0].progress.next=0;
    for(unsigned i=0;i<100;++i)Gates(.01f);
    assert(!s_gate.id && !GateGraphic(0,1).id && enabled+disabled==calls && !refs[0].disabled);
    s_racers[0].progress.next=1;Gates(.01f);assert(s_gate.id);
    active=false;Gates(.01f);assert(!s_gate.id && !refs[0].disabled);
    for(unsigned i=0;i<s_graphicCount;++i)for(auto graphic:s_graphics[i])HideGraphic(graphic);
    assert(!refs[0].disabled);
    puts("PASS scenery finish stays visible through approach, crossing, next gate, race end and graphics cleanup; no finish flash");
    puts("PASS 192 gate crossings: stable references, two visible graphics maximum, green timeout, distance hide/re-show, identity checks and state cleared before native disable");
}
'''

with TemporaryDirectory() as directory:
    path = Path(directory)
    cpp = path/'graphics.cpp'
    cpp.write_text(fixture+'\n'.join(function(n,t) for n,t in
        [('HideGraphic','void'),('GateGraphic','Owned'),('Gates','void')])+tests)
    binary = path/'graphics'
    subprocess.run(['g++','-std=c++20','-fsanitize=address,undefined','-fno-omit-frame-pointer',
                    '-g',str(cpp),'-o',str(binary)],check=True)
    subprocess.run([str(binary)],check=True)
