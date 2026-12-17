#!/usr/bin/env python3
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory
root = Path(__file__).resolve().parents[1]
with TemporaryDirectory(prefix='scrapyard-crusher-') as tmp:
    exe = Path(tmp) / 'harness'
    subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-I', str(root), str(root / 'tests/ScrapyardCrusherPolicyHarness.cpp'), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)

source = (root / 'drivables/ScrapyardCrusher.cpp').read_text()
assert all(token not in source for token in ('0x5B4A70', '0x118C684', '0x11CAC64'))
fixture = r"""
#include <cassert>
#include <algorithm>
#include <vector>
#include "drivables/ScrapyardCrusherPolicy.h"
using UInt32 = unsigned;
namespace Policy = Drivables::ScrapyardCrusherPolicy;
constexpr unsigned kMaxPeople=16, kPassengerCapacity=3;
struct Press {float bed=0;};
struct Car {unsigned id=0; float x[4]={},y[4]={},roof=100;};
struct TESObjectREFR {struct {float z=0;} position;} actor;
struct Load {unsigned id, cargo;float roof; bool contacted=false,reached=false; unsigned released=0;} s_loads[180]={{1,17,120}};
unsigned s_generation=1, s_loadCount=1, nearby=7, victims=0;
float s_peopleWait=0;
bool interrupt=false;
void Nearby(const Press&,std::vector<unsigned>& ids) {
    for(unsigned i=0;i<nearby;++i) ids.push_back(i+1);
    ids.push_back(1);
}
bool Measure(const Press&,unsigned id,Car& c){c.id=id;return true;}
void Log(const char*,...) {}
unsigned PeopleOnBed(const Press&,unsigned* ids){ids[0]=17;ids[1]=2;return 2;}
TESObjectREFR* Reference(unsigned){return &actor;}
std::vector<unsigned> s_skipped;
namespace CowboyLasso {unsigned cargo=0;bool InBoot(unsigned id){return id==cargo;}}
unsigned ride=0;
unsigned ActorVehicle(unsigned id){return id==2?ride:0;}
bool SameVehicle(const Load&){return true;}
unsigned VehicleDriver(unsigned){return 3;}
namespace SeatOccupancy {
    unsigned At(unsigned,unsigned seat) {
        assert(seat && seat<=kPassengerCapacity);
        return seat==3 ? 4 : 0;
    }
}
void Flatten(unsigned id,const char*) {
    assert(id!=17);
    victims|=1u<<id;
    if(interrupt) ++s_generation;
}
""" + source[source.index("static void CarsOnBed"):source.index("static const char* NameOf")] + source[source.index("static void CrushPeople"):source.index("static bool Remove(")] + r"""
namespace ScrapyardCrusherFx {
    unsigned effects=0;
    void Reach(int, TESObjectREFR*) {
        ++effects;
        if (interrupt) ++s_generation;
    }
}
void Effects() {
    unsigned cycle=s_generation;
    int site=0;
""" + source[source.rindex("for (unsigned i = 0; i < s_loadCount;", 0, source.index("ScrapyardCrusherFx::Reach")):source.index("s_crunch -= step;")] + r"""
}
int main() {
    Press press;
    for(unsigned n:{7u,32u,33u,128u,180u}) {
        std::vector<Car> cars;
        nearby=n;
        CarsOnBed(press,cars);
        assert(cars.size()==n && cars.back().id==n);
    }
    CrushPeople(press,50,1);
    assert(victims==((1u<<2)|(1u<<3)|(1u<<4)));
    victims=0;
    s_loads[0].released=2;
    CrushPeople(press,50,1);
    assert(victims==((1u<<3)|(1u<<4)));
    s_loads[0].released=0;
    victims=0;
    s_skipped.push_back(91);
    ride=91;
    CrushPeople(press,50,1);
    assert(!(victims&(1u<<2)));
    ride=92;
    CrushPeople(press,50,1);
    assert(victims&(1u<<2));
    ride=0;
    victims=0;
    CowboyLasso::cargo=2;
    CrushPeople(press,50,1);
    assert(!(victims&(1u<<2)));
    CowboyLasso::cargo=0;
    victims=0;
    interrupt=true;
    CrushPeople(press,50,1);
    assert(victims==(1u<<2));
    s_loadCount=180;
    for(unsigned i=0;i<s_loadCount;++i) s_loads[i]={i+1,0,120,true,false};
    Effects();
    assert(ScrapyardCrusherFx::effects==1);
    interrupt=false;
    Effects();
    Effects();
    assert(ScrapyardCrusherFx::effects==180);
}
"""
with TemporaryDirectory(prefix='crusher-load-') as tmp:
    exe = Path(tmp) / 'load'
    subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-I', str(root),
                    '-fsanitize=address,undefined', '-no-pie', '-x', 'c++', '-', '-o', str(exe)],
                   check=True, input=fixture, text=True)
    subprocess.run([str(exe)], check=True)
print('PASS crusher batch capacity, overflow, sparse seats, boot exclusion and reset')

fx = (root / 'drivables/ScrapyardCrusherFx.cpp').read_text()
batch = r"""
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>
#include "drivables/ScrapyardCrusherPolicy.h"
#include "drivables/VehicleRemoval.h"
using UInt32=unsigned;
using Drivables::VehicleRemoval;
namespace Policy=Drivables::ScrapyardCrusherPolicy;
using UInt8=unsigned char;
using UInt16=unsigned short;
struct NiVector3 {float x=0,y=0,z=0;};
struct NiMatrix33 {float cr[3][3]={};};
struct NiTransform {NiMatrix33 rotate; NiVector3 translate;};
struct NiAVObject {NiTransform m_transformLocal;};
struct NiNode : NiAVObject {
    struct {NiAVObject* data[2]={}; unsigned Size(){return 2;}} m_children;
};
struct Sound {};
constexpr unsigned kPending=255,kMaxChildren=2,kHead=7;
""" + source[source.index("enum Phase {"):source.index("static Phase s_phase;")] + r"""
Phase s_phase=Idle;
unsigned s_generation=0,s_world=0,s_button=kPending,s_loadCount=0,s_hintVehicle=0;
float s_elapsed=0,s_crunch=0,s_unseen=0,s_headRest=0;
bool s_updating=false;
NiAVObject* s_headNode=nullptr;
Sound s_press,s_hit;
std::vector<Load> s_loads;
std::vector<unsigned> s_skipped;
char s_name[64];
struct Config {float mass=1200; bool livingMount=false; const char* sndGlass="glass"; const char* sndHeadlamp="lamp"; unsigned hulkLow=17; bool qualifiedForms=false;};
struct TESObjectREFR {
    struct {float x=600,y=0;} position;
    TESObjectREFR* baseForm=this;
    unsigned refID,typeID=1;
    Config cfg;
    bool IsDeleted() const{return false;}
    NiNode* root=nullptr;
    NiNode* GetRefNiNode(){return root;}
    bool disabled=false;
    bool GetDisabled() const{return disabled;}
} refs[8];
struct PlayerCharacter : TESObjectREFR {static PlayerCharacter* GetSingleton();} player;
PlayerCharacter* PlayerCharacter::GetSingleton(){return &player;}
TESObjectREFR* Reference(unsigned id){return &refs[id];}
constexpr unsigned kFormType_TESObjectREFR=1;
namespace VehicleProfiles {
    struct Entry {Config cfg;unsigned formID=27;};
    const std::vector<Entry>& Entries(){static std::vector<Entry> list(1);return list;}
}
unsigned wrecked=0;
unsigned kFrame=5, stopped=0, timeouts=0;
unsigned Own(unsigned id){return id;}
void CornerMessage(const char*){++timeouts;}
namespace ScrapyardCrusherFx {void Stop(TESObjectREFR* r){if(r){assert(r==Reference(kFrame));++stopped;}}}
namespace Trailer {
    unsigned hitched=0, detached=0;
    bool stuck=false;
    bool IsHitched(unsigned id){return id==hitched;}
    bool UncouplePair(unsigned id,const char*){assert(IsHitched(id));if(stuck)return false;++detached;hitched=0;return true;}
}
bool VehicleWrecked(unsigned id){return wrecked==id;}
Config* ProfileForVehicle(TESObjectREFR* r){return r->baseForm->refID==17?nullptr:&r->cfg;}
void ToPress(const Press&,float x,float y,float& a,float& b){a=x;b=y;}
unsigned skipped, refused=2, release=3, held=3, refusedBoot=0;
unsigned world=1;
unsigned SpawnedActorWorld(){return world;}
void Stop(Sound&){}
void Reset();
NiNode* GetVehicleNode(TESObjectREFR* ref){return ref->root;}
unsigned sceneUpdates=0;
bool interruptScene=false;
void UpdateSceneObject(UInt8*){
    ++sceneUpdates;
    if(interruptScene){
        interruptScene=false;
        assert(s_updating);
        ++world;
        Reset();
    }
}
const char* NameOf(unsigned id){return id==1?"Bike":id==2?"Loan":"Boat";}
void Skip(unsigned id,const char*){skipped|=1u<<id;}
bool SameVehicle(const Load& load){return load.identity==(uintptr_t)Reference(load.id);}
bool Standing(const Press&,const Load& load,Car&){return SameVehicle(load);}
namespace VehicleGarage {
    const char* CrushRefusal(unsigned id){return id==refused?"unsafe":nullptr;}
}
namespace KitFits {unsigned Salvage(unsigned id){return id*100;}}
namespace BootAccess {
    unsigned attempts=0;
    unsigned Contents(unsigned id){return id==held?42:0;}
    bool Occupied(unsigned id){return Contents(id)!=0;}
    bool PrepareScrap(TESObjectREFR* ref, TESObjectREFR* outside){
        assert(outside==&player && VehicleRemoval::Active(ref->refID));
        assert(!Trailer::IsHitched(ref->refID));
        ++attempts;
        if(ref->refID==refusedBoot) return false;
        if(ref->refID==release) held=0;
        return true;
    }
}
""" + source[source.index("static const Config* BedProfile"):source.index("static void Nearby")] + source[source.index("static const char* CheckLoad"):source.index("static void Arrange")] + r"""
struct VehicleReference {
    TESObjectREFR* ref;
    unsigned id;
    VehicleReference(TESObjectREFR* r):ref(r),id(r->refID){}
    TESObjectREFR* Get() const{return ref;}
    bool CurrentWorld() const{return true;}
};
struct GlassPane {unsigned bit;};
namespace VehicleGlass {constexpr unsigned kPanelCapacity=16;}
unsigned GlassPanes(TESObjectREFR*,GlassPane* panes,unsigned){panes[0].bit=1;return 1;}
unsigned glassMask=2,lampMask=1,visibleGlass=2,visibleLamp=1;
unsigned VehicleGlassState(unsigned){return glassMask;}
unsigned LampMaskFor(unsigned){return lampMask;}
void ApplyGlassState(TESObjectREFR*,unsigned state){visibleGlass=state;}
void ApplyLampState(TESObjectREFR*,unsigned state){visibleLamp=state;}
bool HasHeadlights(const Config&){return true;}
unsigned Headlamps(const Config&){return 2;}
unsigned sounds=0;
void PlayVehicleSound(const char*,float){++sounds;}
void Log(const char*,...){}
struct Site {};
bool s_running=true;
unsigned s_pops=0,kTyres=4;
void Scatter(Site,int,int,int,float){}
void Shake(Site,float){}
""" + fx[fx.index("void Reach("):fx.index("void Crunch(")] + source[source.index("static NiAVObject* HeadNode"):source.index("static bool Collides")] + source[source.index("static bool Gripped("):source.index("static void __cdecl Callback")] + r"""
bool Occupied(unsigned){return false;}
namespace WorldDistribution {unsigned scrapped=0; void Scrap(unsigned id){scrapped=id;}}
namespace OneBody {unsigned forgotten=0; void ForgetHull(unsigned id){forgotten=id;}}
namespace BootAccess {
    bool fail=true,hidden=false;
    bool Store(unsigned){hidden=true;return true;}
    bool Scrap(TESObjectREFR* ref){assert(ref->disabled && hidden);return !fail;}
    void CancelScrap(TESObjectREFR* ref){ref->disabled=false;hidden=false;}
}
constexpr unsigned kAddr_RefrDisable=1;
template<typename T> void ThisCall(unsigned addr,TESObjectREFR* ref){
    assert(addr==kAddr_RefrDisable);ref->disabled=true;
}
""" + source[source.index("static bool Remove("):source.index("static void Pay(")] + source[source.index("static void Drop("):source.index("static unsigned PeopleOnBed")] + r"""
bool Contact(const Press& press){
    for(auto& load:s_loads) load.roof=140;
    float head=130,s_peopleWait=0,step=.02f;
    unsigned cycle=s_generation;
    bool active=false;
    auto stepPress=[&](){
""" + source[source.index("bool any = false;",source.index("float head = Policy::Lowered")):source.index("if (!any) {",source.index("float head = Policy::Lowered"))] + r"""
        active=any;
    };
    stepPress();
    return active;
}
bool Quote(){
    std::vector<Car> cars{{1},{2},{3},{4}};
    unsigned count=cars.size();
""" + source[source.index("s_loadCount = 0;",source.index("bool Activate(")):source.index("char parts[64]")] + r"""
    if (wrecked || refs[1].baseForm->refID==17) {
        assert(count==2 && fitted==300 && total.caps==390 && total.scrap==6 && s_loads[0].wreck);
        assert(!s_loads[0].bonus && s_loads[0].quote.caps==30 && s_loads[0].quote.scrap==2);
    } else assert(count==2 && fitted==400 && total.caps==520 && total.scrap==8);
    assert(!strcmp(s_name,"Bike, Boat"));
    return false;
}
unsigned arranged=0;
struct MessageMenu {static inline bool open=false; static bool Get(){return open;}};
void Arrange(const Press&) {++arranged;}
void Update(float dt) {
    Press press;
""" + source[source.index("if (s_phase == Prompt) {",source.index("void Update(")):source.index("InterfaceManager* ui",source.index("void Update("))] + r"""
}
int main(){
    s_phase=Prompt;
    s_world=world;
    for(unsigned i=1;i<=4;++i) refs[i].refID=i;
    refs[4].cfg.livingMount=true;
    wrecked=1;
    assert(!Quote());
    wrecked=0;
    refs[6].refID=17;
    refs[1].baseForm=&refs[6];
    assert(!Quote());
    refs[1].baseForm=&refs[1];
    Trailer::hitched=1;
    assert(!Quote() && Trailer::IsHitched(1));
    s_button=1;
    Update(.01f);
    assert(!s_loadCount && Trailer::IsHitched(1) && !Trailer::detached);
    s_phase=Prompt;
    s_button=kPending;
    assert(!Quote() && skipped==((1u<<2)|(1u<<4)));
    assert(s_loads[0].id==1 && s_loads[1].id==3);
    Press press;
    assert(Ready(press,true) && held==3 && !BootAccess::attempts);
    assert(!Trailer::IsHitched(1) && Trailer::detached==1);
    refused=1;
    assert(Ready(press,false) && !s_loads[0].id && s_loads[1].id==3);
    assert(s_loads[1].released==42 && s_loads[1].cargo==0 && BootAccess::attempts==1);
    refused=3;
    s_phase=Settle;
    unsigned priorStops=stopped;
    assert(!Ready(press,false) && !s_loadCount && stopped==priorStops+1);
    refused=2;
    held=Trailer::hitched=3;
    Trailer::stuck=true;
    assert(!Quote() && Ready(press,true) && Ready(press,false));
    assert(s_loads[0].id==1 && !s_loads[1].id && held==3 && BootAccess::attempts==1);
    Trailer::stuck=false;
    assert(!Quote() && Ready(press,true));
    assert(!Trailer::hitched && held==3);
    refused=3;
    assert(Ready(press,false) && !s_loads[1].id && held==3 && BootAccess::attempts==1);
    refused=2;
    assert(!Quote() && Ready(press,true));
    Trailer::hitched=3;
    assert(Ready(press,false) && !s_loads[1].id && held==3 && BootAccess::attempts==1);
    refusedBoot=3;
    assert(!Quote() && Ready(press,true) && Ready(press,false));
    assert(s_loads[0].id==1 && !s_loads[1].id && held==3);
    s_phase=Prompt;
    MessageMenu::open=true;
    Update(1);
    MessageMenu::open=false;
    Update(.1f);
    assert(s_loadCount && !arranged);
    Update(3.0f);
    assert(s_loadCount && !arranged && !timeouts);
    for(int i=0;i<3;++i) Update(.1f);
    assert(!s_loadCount && !arranged && timeouts==1);
    assert(!Quote());
    s_phase=Prompt;
    s_button=0;
    Update(.1f);
    assert(arranged==1);
    assert(Ready(press,true));
    Load& load=s_loads[0];
    assert(Contact(press) && load.contacted);
    load.reached=true;
    Reach({},Reference(load.id));
    assert(visibleGlass==255 && visibleLamp==3 && glassMask==2 && lampMask==1 && sounds==2);
    glassMask=6;
    const char* reason=nullptr;
    assert(!Remove(load.id,reason) && reason);
    assert(!refs[1].disabled && !BootAccess::hidden && !WorldDistribution::scrapped && !OneBody::forgotten);
    assert(visibleGlass==6 && visibleLamp==1);
    held=0;
    assert(!Quote() && Ready(press,true) && Ready(press,false));
    assert(Contact(press));
    load.reached=true;
    Reach({},Reference(load.id));
    refused=1;
    assert(Contact(press) && !load.id && s_loads[1].id==3);
    assert(visibleGlass==6 && visibleLamp==1);
    BootAccess::fail=false;
    assert(Remove(3,reason) && !reason && WorldDistribution::scrapped==3 && OneBody::forgotten==3);

    NiNode head,root;
    NiAVObject panel,detached;
    refs[kHead].root=&head;
    refs[1].root=&root;
    head.m_transformLocal.translate.z=450;
    root.m_children.data[1]=&panel;
    auto lower=[&](){
        s_phase=Lower;
        s_world=world;
        s_loadCount=1;
        load.id=1;
        load.identity=(uintptr_t)Reference(1);
        load.node=&root;
        load.childCount=2;
        load.children[0]={&panel,0,{}, {0,0,80}};
        load.children[0].rotate.cr[2][2]=1;
        load.children[1]={&detached,1,{}, {0,0,90}};
        Squash(load,.25f);
        PlaceHead(Policy::kHeadRest-75);
        assert(head.m_transformLocal.translate.z==375 && panel.m_transformLocal.translate.z==20);
    };
    lower();
    Reset();
    assert(!s_updating && s_phase==Idle && !s_loadCount && !s_headNode && !load.node);
    assert(head.m_transformLocal.translate.z==450 && panel.m_transformLocal.translate.z==80);
    assert(panel.m_transformLocal.rotate.cr[2][2]==1 && detached.m_transformLocal.translate.z==0);
    for(Phase phase:{Hold,Raise}){
        PlaceHead(Policy::kHeadRest-25);
        s_phase=phase;
        Reset();
        assert(head.m_transformLocal.translate.z==450);
    }
    lower();
    interruptScene=true;
    unsigned priorUpdates=sceneUpdates;
    Reset();
    assert(sceneUpdates==priorUpdates+1 && !s_updating && !s_loadCount && !s_headNode);
    assert(head.m_transformLocal.translate.z==375);
    head.m_transformLocal.translate.z=450;
    lower();
    ++world;
    priorUpdates=sceneUpdates;
    Reset();
    assert(sceneUpdates==priorUpdates && !s_loadCount && !s_headNode);
}
"""
with TemporaryDirectory(prefix='crusher-mixed-') as tmp:
    exe = Path(tmp) / 'batch'
    subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-I', str(root),
                    '-fsanitize=address,undefined', '-no-pie', '-x', 'c++', '-', '-o', str(exe)],
                   check=True, input=batch, text=True)
    subprocess.run([str(exe)], check=True)
print('PASS mixed quotes, changed loads, off-bed release, interrupted prompts, damage rollback, hitch failures and scene resets')
