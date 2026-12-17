"""An npc ride past the nearest few shows lit lamps without casting light, and casts once it is near."""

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
#include <cstdio>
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
    enum { kNiFlag_Hidden=1 };
    unsigned m_flags=0;
    std::map<std::string,NiAVObject*> children;
    NiAVObject* GetObjectByName(NiFixedString* name) {
        auto it=children.find(name->value);return it==children.end()?nullptr:it->second;
    }
    NiAVObject* GetNiNode(){return this;}
    void SetHidden(bool hide){m_flags=hide?m_flags|1:m_flags&~1;}
    NiVector3& WorldTranslate(){return m_transformWorld.translate;}
    NiVector3& LocalTranslate(){return m_transformWorld.translate;}
    NiMatrix33& WorldRotate(){return m_transformWorld.rotate;}
};
struct NiPointLight:NiAVObject { bool switchState=false; };
enum { kFormType_TESObjectLIGH=30 };
struct TESForm { bool reference=true; UInt8 typeID=0; bool GetIsReference(){return reference;} };
struct TESObjectLIGH:TESForm {};
struct TESObjectREFR:TESForm { NiAVObject* root=nullptr; };
struct TempNiRefObject { explicit TempNiRefObject(NiAVObject*) {} };
template<class R, class... A> R ThisCall(UInt32, A...) { return R(); }
#include "drivables/HeadlightRuntime.h"
using namespace Drivables;
namespace Drivables {
struct Config { float dynamicsFrontDistance=3,dynamicsCGHeight=4; UInt32 lamps=1; };
inline UInt32 Headlamps(const Config& c){return c.lamps;}
inline bool HasHeadlights(const Config& c){return c.lamps>0;}
namespace ScrapyardCrusher {bool active=false;bool Pressing(TESObjectREFR*){return active;}}
namespace HeadlightPolicy {
float MountForward(float x){return x;} float MountHeight(float x){return x;}
constexpr float kSourceRadius=130, kBeamRadius=400, kBeamFadeScale=1.25f;
inline bool AllBroken(unsigned dead,bool single){unsigned lamps=single?1u:3u;return (dead&lamps)==lamps;}
}
TESObjectREFR* liveVehicle=nullptr;
TESObjectLIGH lightForm;
unsigned created=0, queued=0;
TESForm* LookupForm(UInt32 id){return id==1?(TESForm*)liveVehicle:id==0xADD?(TESForm*)&lightForm:nullptr;}
UInt32 SharedVehicleForm(UInt32 id){return id;}
UInt8* GetVehicleNode(TESObjectREFR* veh){return veh?(UInt8*)veh->root:nullptr;}
void UpdateSceneObject(UInt8*){}
UInt8 LampMaskFor(UInt32){return 0;}
NiPointLight* CreateStandaloneHeadlight(TESObjectLIGH*,float,float){++created;return new NiPointLight;}
static bool QueueStandaloneHeadlight(NiPointLight*){++queued;return true;}
void Log(const char*,...){}
'''

tests = r'''
int main()
{
    lightForm.typeID=kFormType_TESObjectLIGH;lightForm.reference=false;
    TESObjectREFR vehicle;liveVehicle=&vehicle;
    NiAVObject root, anchor, cone, glow;vehicle.root=&root;
    root.children["HeadlightL"]=&anchor;
    root.children["HeadlightConeL"]=&cone;
    root.children["HeadlampGlowL"]=&glow;
    cone.m_flags=glow.m_flags=1;
    Config config;HeadlightState bank;

    assert(SetHeadlights(bank,config,1,&vehicle,true,false));
    assert(bank.lightsOn&&!bank.casting&&created==0&&queued==0);
    assert(!(cone.m_flags&1)&&!(glow.m_flags&1));

    assert(SetHeadlights(bank,config,1,&vehicle,true,true));
    assert(bank.casting&&created==2&&queued==2&&bank.mountedRefID==1);
    for(NiPointLight* p:bank.headlightPoints)assert(p&&p->switchState&&!(p->m_flags&1));

    assert(SetHeadlights(bank,config,1,&vehicle,true,false));
    assert(bank.lightsOn&&!bank.casting&&queued==2);
    for(NiPointLight* p:bank.headlightPoints)assert(!p->switchState&&(p->m_flags&1));
    assert(!(glow.m_flags&1));

    assert(SetHeadlights(bank,config,1,&vehicle,true,true));
    assert(bank.casting&&created==2&&queued==2);
    for(NiPointLight* p:bank.headlightPoints)assert(p->switchState);

    ScrapyardCrusher::active=true;
    assert(SetHeadlights(bank,config,1,&vehicle,true,true));
    assert(bank.lightsOn && bank.casting && (glow.m_flags&1) && (cone.m_flags&1));
    for(NiPointLight* p:bank.headlightPoints)assert(!p->switchState);
    ScrapyardCrusher::active=false;
    assert(SetHeadlights(bank,config,1,&vehicle,true,true));
    assert(!(cone.m_flags&1)&&!(glow.m_flags&1));
    for(NiPointLight* p:bank.headlightPoints)assert(p->switchState);
    assert(SetHeadlights(bank,config,1,nullptr,false));
    assert(!bank.lightsOn&&!bank.casting&&(glow.m_flags&1)&&(cone.m_flags&1));
    for(NiPointLight* p:bank.headlightPoints)assert(!p->switchState);

    config.lamps=0;
    assert(!SetHeadlights(bank,config,1,&vehicle,true,false));
    for(NiPointLight* p:bank.headlightPoints)delete p;
    puts("ok");
}
'''

with tempfile.TemporaryDirectory(prefix="headlight-cast-") as directory:
    cpp = Path(directory) / "test.cpp"
    cpp.write_text(stub + function("struct HeadlightMount") + ";\n" + "\n".join(function(name) for name in
        ("HeadlightVehicle(", "ResolveHeadlightMount(", "SetHeadlightSideVisible(", "HasHeadlightMount(", "HeadlightWorldPosition(", "bool SetHeadlights(")) + "\n}\n" + tests)
    binary = Path(directory) / "test"
    for flags in (["-O2"], ["-O1", "-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer"]):
        subprocess.run(["g++", "-std=c++17", "-I", str(ROOT), "-no-pie", *flags, str(cpp), "-o", str(binary)], check=True)
        subprocess.run([str(binary)], check=True)
print("headlight cast: glow-only lamps light no ground, casting mounts once, switching back and off keeps the lights owned")
