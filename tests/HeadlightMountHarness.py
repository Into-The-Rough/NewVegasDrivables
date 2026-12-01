"""Check production light placement against native world-transform semantics."""

from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / "drivables/HeadlightRuntime.cpp").read_text()


def function(name):
    start = source.rfind("\n", 0, source.index(name)) + 1
    brace = source.index("{", start)
    depth = 1
    end = brace + 1
    while depth:
        depth += (source[end] == "{") - (source[end] == "}")
        end += 1
    return source[start:end]


stub = r'''
#include <cassert>
#include <cmath>
#include <string>
#include <map>
using UInt8 = unsigned char; using UInt32 = unsigned long;
struct NiVector3 {
    float x,y,z;
    NiVector3(float a=0,float b=0,float c=0):x(a),y(b),z(c){}
};
struct NiMatrix33 { float cr[3][3]={{1,0,0},{0,1,0},{0,0,1}}; };
struct NiFixedString {
    std::string value;
    static NiFixedString Intern(const char* text) { return {text}; }
};
struct NiAVObject {
    struct { NiMatrix33 rotate; NiVector3 translate; float scale=1; } m_transformWorld;
    NiAVObject* m_parent=nullptr;
    enum { kNiFlag_Hidden=1 };
    unsigned m_flags=0;
    std::map<std::string,NiAVObject*> children;
    NiAVObject* GetObjectByName(NiFixedString* name) {
        auto it=children.find(name->value);return it==children.end()?nullptr:it->second;
    }
    NiAVObject* GetNiNode(){return this;}
    void SetHidden(bool hide){m_flags=hide?m_flags|1:m_flags&~1;}

    NiVector3& WorldTranslate(){return m_transformWorld.translate;}
    NiMatrix33& WorldRotate(){return m_transformWorld.rotate;}
};
struct NiPointLight {};
struct TESForm { bool reference=true; bool GetIsReference(){return reference;} };
struct TESObjectREFR:TESForm { NiAVObject* root=nullptr; };
struct TempNiRefObject { explicit TempNiRefObject(NiAVObject*) {} };
#include "drivables/HeadlightRuntime.h"
using namespace Drivables;
namespace Drivables {
struct Config { float dynamicsFrontDistance=3,dynamicsCGHeight=4; };
namespace HeadlightPolicy {
float MountForward(float x){return x;} float MountHeight(float x){return x;}
}
TESObjectREFR* liveVehicle=nullptr;
TESForm* LookupForm(UInt32 id){return id==1?liveVehicle:nullptr;}
UInt8* GetVehicleNode(TESObjectREFR* veh){return veh?(UInt8*)veh->root:nullptr;}
void UpdateSceneObject(UInt8*){}
}

unsigned s_vehRefID=1;
float s_fAlpha=0;
UInt8 dead=0;
namespace Drivables { UInt8 LampMaskFor(UInt32){return dead;} }
void expect(NiVector3 v,float x,float y,float z){
    assert(fabsf(v.x-x)<.0001f && fabsf(v.y-y)<.0001f && fabsf(v.z-z)<.0001f);
}
'''
tests = r'''
int main(){
    HeadlightMount state;
    assert(!HasHeadlightMount(state));
    expect(HeadlightWorldPosition(state, s_vehRefID),0,0,0);
    expect(HeadlightForward(state, s_fAlpha),0,1,0);
    NiAVObject left,right,parent,body;
    left.WorldTranslate()={10,20,30};right.WorldTranslate()={20,40,60};
    left.m_parent=&parent;right.m_parent=&parent;
    left.WorldRotate().cr[0][0]=0;left.WorldRotate().cr[1][0]=1;
    state.headlightAnchors[0]=&left;
    assert(HasHeadlightMount(state));
    expect(HeadlightWorldPosition(state, s_vehRefID),10,20,30);
    expect(HeadlightForward(state, s_fAlpha),0,1,0);
    state.headlightAnchors[0]=nullptr;state.headlightAnchors[1]=&right;
    assert(HasHeadlightMount(state));
    expect(HeadlightWorldPosition(state, s_vehRefID),20,40,60);
    expect(HeadlightForward(state, s_fAlpha),1,0,0);
    state.headlightAnchors[0]=&left;
    expect(HeadlightWorldPosition(state, s_vehRefID),15,30,45);
    dead=1;expect(HeadlightWorldPosition(state, s_vehRefID),20,40,60);
    dead=2;expect(HeadlightWorldPosition(state, s_vehRefID),10,20,30);
    state.headlightAnchors[0]=state.headlightAnchors[1]=nullptr;
    state.headlightMountBody=&body;state.headlightMountLocal={3,4,5};
    body.WorldTranslate()={10,20,30};body.m_transformWorld.scale=2;
    assert(HasHeadlightMount(state));expect(HeadlightWorldPosition(state, s_vehRefID),16,28,40);
    expect(HeadlightForward(state, s_fAlpha),1,0,0);
    NiPointLight point;HeadlightState bank;
    bank.headlightPoints[0]=&point;bank.lightsOn=true;bank.mountedRefID=1;
    ClearMountedHeadlights(bank);
    assert(bank.mountedRefID==0&&bank.headlightPoints[0]==&point&&bank.lightsOn);

    TESObjectREFR vehicle;liveVehicle=&vehicle;
    NiAVObject root;vehicle.root=&root;
    auto* oldLamp=new NiAVObject;
    oldLamp->WorldTranslate()={4,5,6};
    root.children["HeadlightL"]=oldLamp;
    root.children["HeadlightConeL"]=oldLamp;
    Config config;
    expect(HeadlightWorldPosition(ResolveHeadlightMount(&vehicle,config),1),4,5,6);
    SetHeadlightSideVisible(1,0,false);assert(oldLamp->m_flags&1);
    root.children.clear();delete oldLamp;
    //the ref id and root address survive, but the authored children do not
    root.children["HeadlightL"]=&right;
    root.children["HeadlightConeL"]=&right;
    right.m_flags=1;
    expect(HeadlightWorldPosition(ResolveHeadlightMount(&vehicle,config),1),20,40,60);
    SetHeadlightSideVisible(1,0,true);assert(!(right.m_flags&1));
    vehicle.root=nullptr;
    assert(!HasHeadlightMount(ResolveHeadlightMount(&vehicle,config)));
    SetHeadlightSideVisible(1,0,false);assert(!(right.m_flags&1));
    liveVehicle=nullptr;SetHeadlightSideVisible(1,0,false);
    vehicle.reference=false;liveVehicle=&vehicle;
    assert(!HeadlightVehicle(1));

}
'''
with tempfile.TemporaryDirectory(prefix="headlight-mount-") as directory:
    cpp = Path(directory) / "test.cpp"
    cpp.write_text(stub + "namespace Drivables {\n" + function("struct HeadlightMount") + ";\n" + "\n".join(function(name) for name in
        ("HeadlightVehicle(", "ResolveHeadlightMount(", "SetHeadlightSideVisible(", "HasHeadlightMount(", "HeadlightWorldPosition(", "HeadlightForward(", "ClearMountedHeadlights(")) + "\n}\n" + tests)
    binary = Path(directory) / "test"
    for flags in (["-O2"], ["-O1", "-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer"]):
        subprocess.run(["g++", "-std=c++17", "-I", str(ROOT), "-no-pie", *flags, str(cpp), "-o", str(binary)], check=True)
        subprocess.run([str(binary)], check=True)
print("headlight mount: world basis, damage, child replacement under the same root, scene loss and teardown passed")
