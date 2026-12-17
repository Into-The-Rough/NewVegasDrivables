"""Run the boot transaction against a simulated engine, including synchronous forget callbacks."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
boot = (root / "drivables/BootAccess.cpp").read_text()
identity = (root / "drivables/VehicleReference.h").read_text()
fixture = r"""
#include <atomic>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <vector>
using UInt32 = unsigned;
using UInt8 = unsigned char;
struct NiVector3 { float x=0,y=0,z=0; };
struct Cell { bool attached=true; bool IsAttached() { return attached; } void* worldSpace=nullptr; } cell, otherCell;
using TESObjectCELL=Cell;
constexpr unsigned kXData_ExtraPersistentCell=12;
struct ExtraPersistentCell {Cell* persistentCell=&cell;};
struct ExtraList {
    ExtraPersistentCell extra;
    ExtraPersistentCell* GetByType(unsigned type) {assert(type==kXData_ExtraPersistentCell);return &extra;}
};
struct TESForm {
    UInt32 refID, typeID;
    bool IsActor() { return typeID==2; }
    bool GetIsReference() { return true; }
};
enum {kFormType_TESObjectREFR=1, kFormType_Character};
struct TESObjectREFR : TESForm {
    TESForm* baseForm;
    NiVector3 position;
    ExtraList extraDataList;
    Cell* parentCell = &cell;
    bool deleted=false, disabled=false, persistent=false;
    bool IsPersistent() {return persistent;}
    bool GetDisabled() {return disabled;}
    bool IsDeleted() {return deleted;}
    void UpdateDeleted(bool set) { assert(disabled); deleted=set; }
};
struct Actor : TESObjectREFR {
    bool dead=false;
    bool GetDead() {return dead;}
    static Actor* GetSingleton();
};
using PlayerCharacter=Actor;
struct NVSESerializationInterface {
    std::vector<unsigned> data;
    unsigned cursor=0;
    unsigned version=0;
    bool OpenRecord(unsigned type, unsigned v) {version=v;return type=='DRBB' && (v==2 || v==3);}
    void WriteRecord32(unsigned id) {data.push_back(id);}
    unsigned ReadRecord32() {return data.at(cursor++);}
    bool ResolveRefID(unsigned id, unsigned* dest) {*dest=id; return true;}
};
namespace Drivables {
TESForm base{9,0};
Actor actor, replacement, player;
TESObjectREFR car;
unsigned world=1, captive=0, retired=0, moved=0;
float snap=0;
unsigned forgotten=0;
bool displace=false;
bool loading=false, failed=false, replace=false, blocked=false, missing=false;
unsigned SpawnedActorWorld() {return world;}
bool SaveLoadWindowOpen() {return loading;}
TESForm* LookupForm(unsigned id) {
    if (id==car.refID) return &car;
    if (id==player.refID) return &player;
    if (id==actor.refID && !missing) return replace ? &replacement : &actor;
    return nullptr;
}
namespace BootAccess { bool PrepareScrap(TESObjectREFR*, TESObjectREFR* = nullptr); void Unpin(Actor*); void Forget(unsigned); bool Scrapping(unsigned); }
namespace CaptiveIdentity {
    bool Matches(Actor* actor,unsigned base) {return actor && actor->baseForm && actor->baseForm->refID==base;}
    unsigned Base(Actor* actor) {return actor && actor->baseForm ? actor->baseForm->refID : 0;}
    bool Resolve(NVSESerializationInterface*,unsigned saved,unsigned b,unsigned& id,unsigned& base) {id=saved;base=b;return id && b;}
}
namespace CowboyLasso {
    bool pinned=false, stored=false;
    bool BootPersistence(unsigned) {return pinned;}
    bool InBoot(unsigned id) {return captive && captive==id;}
    bool BootStored(unsigned) {return stored;}
    void Stored(unsigned, unsigned, bool hidden, bool pin) {stored=hidden;pinned=pin;}
    bool protect=false;
    bool ProtectedActor(Actor* a) {return a && protect;}
    unsigned BootCaptive(unsigned vehicle) {return vehicle==car.refID ? captive : 0;}
    Actor* BootActor(unsigned vehicle, bool) {return BootCaptive(vehicle) && !missing && !actor.deleted ? &actor : nullptr;}
    void Forget(unsigned id) {
        if (id==car.refID && !BootAccess::Scrapping(id)) captive=0;
        if (id==captive) {
            captive=0;
            if (pinned && !missing) BootAccess::Unpin(&actor);
            pinned=stored=false;
        }
    }
}
namespace BootBed {
    bool loaded=true;
    struct Frame {NiVector3 bed;};
    constexpr float kTail=110;
    NiVector3 Offset(const Frame& f,float fore,float,float) {return {f.bed.x,f.bed.y+fore,f.bed.z};}
    bool Find(TESObjectREFR* ref, Frame& frame) {frame.bed=ref->position; frame.bed.y-=80; return loaded;}
}
namespace OneBody {bool IsHull(unsigned) {return true;} unsigned MigratedHullFor(unsigned) {return 0;}}
namespace VehicleGarage {bool IsStored(unsigned) {return true;}}
namespace SeatedCorpse {void Release(unsigned, const char*) {}}
void Log(const char*, ...) {}
constexpr unsigned kAddr_RefrDisable=0x574400;
template<typename T> void ThisCall(unsigned addr,TESObjectREFR* ref,bool value) {
    assert(addr==0x565480 && (ref==&actor || ref==&car));
    if (!value && ref->IsActor()) assert(ref->parentCell && ref->parentCell->IsAttached());
    if (!value && !ref->IsActor()) assert(ref==&car && ref->disabled && (ref->refID>>24)==0xff);
    ref->persistent=value;
}
template<typename T> void ThisCall(unsigned addr,TESObjectREFR* ref) {
    assert(!loading && (addr==kAddr_RefrDisable || addr==0x573F40));
    if (addr==kAddr_RefrDisable || !blocked) ref->disabled=addr==kAddr_RefrDisable;
    if (displace && addr==0x573F40) ref->position.x+=500;
}
void MoveToRefRaw(TESObjectREFR* ref,TESObjectREFR* target,float x,float y,float z) {
    assert(ref->disabled && !loading && (target==&car || target==&player));
    assert(target->parentCell && target->parentCell->IsAttached());
    if (blocked) return;
    ++moved;
    ref->position={target->position.x+x,target->position.y+y,target->position.z+z+snap};
}
void DeleteTemporaryReference(TESObjectREFR* ref) {
    assert(ref==&car && ref->disabled && !ref->persistent);
    if (!failed) ref->deleted=true;
}
void ForgetVehicleRef(unsigned id) {
    assert(!failed);
    ++forgotten;
    BootAccess::Forget(id);
    CowboyLasso::Forget(id);
}
bool SafeDeleteSpawnedRef(TESObjectREFR* ref) {
    assert((ref->refID>>24)==0xff && ref->disabled);
    if (ref==&actor) {++retired;return true;}
    BootAccess::Forget(ref->refID);
    CowboyLasso::Forget(ref->refID);
    if (failed) return false;
    ref->deleted=true;
    return true;
}
}
""" + identity[identity.index("namespace Drivables"):] + "\n"
fixture += boot[boot.index("namespace Drivables::BootAccess"):boot.index("static bool Pelvis(")]
fixture += boot[boot.index("static float Distance(", boot.index("static bool Pelvis(")):].split("\n\t}",1)[0] + "\n\t}\n"
fixture += "void Reset();\n" + boot[boot.index("void Forget(UInt32 refID)"):]
fixture += r"""
using namespace Drivables;
using namespace Drivables::BootAccess;
Actor* Actor::GetSingleton() {return &player;}
int main() {
    for (bool noCell : {true,false}) {
        car={};
        car.refID=0xff000010;
        car.typeID=kFormType_TESObjectREFR;
        car.baseForm=&base;
        car.disabled=car.persistent=true;
        car.parentCell=noCell ? nullptr : &cell;
        cell.attached=false;
        forgotten=0;
        failed=true;
        assert(!Scrap(&car) && car.persistent && !car.deleted && !forgotten);
        failed=false;
        assert(Scrap(&car) && car.deleted && !car.persistent && forgotten==1);
        cell.attached=true;
    }
    for (bool dead : {true,false}) for (unsigned id : {7u,0xff000007u}) {
        Reset();
        actor={};actor.refID=id;actor.baseForm=&base;actor.typeID=kFormType_Character;actor.dead=dead;
        car={};car.refID=0xff000010;car.baseForm=&base;car.typeID=kFormType_TESObjectREFR;
        captive=dead ? 0 : id;
        if (dead) s_bodies[0]={car.refID,id,0,0,false,base.refID};
        retired=moved=0;
        loading=true;
        assert(!Store(car.refID) && !actor.disabled);
        loading=false;
        assert(Store(car.refID) && actor.disabled);
        CancelStore(car.refID);
        assert(!actor.disabled && !moved);
        assert(Store(car.refID) && actor.disabled);
        if (dead) {
            NVSESerializationInterface stream;
            Save(&stream); Reset(); Load(&stream,2,stream.data.size()*4);
        }
        assert(Occupied(car.refID));
        car.position={1000,40,0};
        assert(actor.persistent);
        BootBed::loaded=false;
        assert(Restore(car.refID) && Pending(car.refID) && actor.disabled && !moved);
        BootBed::loaded=true;
        blocked=true;
        assert(!Restore(car.refID) && actor.disabled);
        blocked=false;
        snap=72;
        assert(Restore(car.refID) && !actor.disabled && actor.persistent);
        assert(actor.position.z==snap);
        snap=0;
        assert(actor.position.x==1000 && actor.position.y==-40 && moved==1);
        assert(Store(car.refID));
        if (!dead) {
            blocked=true;
            assert(!Escape(car.refID,id) && actor.disabled);
            blocked=false;
            assert(Escape(car.refID,id) && !actor.disabled);
            assert(Store(car.refID));
        }
        car.disabled=true;
        failed=true;
        forgotten=0;
        car.persistent=true;
        assert(!Scrap(&car) && Occupied(car.refID) && !actor.deleted && !retired);
        assert(car.persistent && !forgotten);
        CancelScrap(&car);
        assert(!actor.disabled && !car.disabled && actor.persistent);
        assert(Store(car.refID));
        car.disabled=true;
        failed=false;
        assert(Scrap(&car) && !Occupied(car.refID) && actor.disabled);
        assert(id==7 ? (actor.deleted && !retired) : (!actor.deleted && retired==1));
    }
    for (bool dead : {false,true}) for (bool crusher : {true,false}) for (bool placed : {false,true}) for (bool protectedActor : {false,true}) {
        Reset();
        actor={};actor.dead=dead;actor.refID=7;actor.typeID=kFormType_Character;actor.baseForm=&base;
        player.refID=20;player.baseForm=&base;player.position={700,0,0};
        car={};car.refID=placed?22:0xff000016;car.baseForm=&base;
        captive=dead ? 0 : actor.refID;
        if (dead) s_bodies[0]={car.refID,actor.refID,0,0,false,base.refID};
        CowboyLasso::protect=protectedActor;
        if (protectedActor) {
            blocked=true;
            assert(!PrepareScrap(&car) && Occupied(car.refID) && !actor.deleted);
            blocked=false;
            assert(Store(car.refID));
            car.disabled=true;
            assert(!Scrap(&car) && Occupied(car.refID) && !car.deleted);
        }
        assert(PrepareScrap(&car,crusher?&player:nullptr));
        if (protectedActor) {
            assert(!Occupied(car.refID) && !actor.disabled && !actor.persistent);
            assert(actor.position.x==(crusher?player.position.x+72:car.position.x));
            assert(actor.position.y==(crusher?player.position.y:-190));
        }
        assert(Store(car.refID));
        car.disabled=true;
        assert(Scrap(&car) && !Occupied(car.refID));
        assert(actor.deleted!=protectedActor && car.deleted!=placed);
    }
    Reset();
    CowboyLasso::protect=true;
    actor={};actor.refID=7;actor.typeID=kFormType_Character;actor.baseForm=&base;
    car={};car.refID=0xff000016;car.baseForm=&base;
    captive=7;
    assert(Store(car.refID));
    car.disabled=true;
    actor.parentCell=car.parentCell=nullptr;
    actor.extraDataList.extra.persistentCell=&otherCell;
    assert(!PrepareScrap(&car) && actor.disabled && Occupied(car.refID));
    actor.extraDataList.extra.persistentCell=&cell;
    unsigned before=moved;
    assert(PrepareScrap(&car) && !actor.disabled && !Occupied(car.refID) && moved==before);
    assert(actor.persistent);
    NVSESerializationInterface delayed;
    Save(&delayed);
    assert(delayed.version==3);
    Reset();
    Load(&delayed,3,delayed.data.size()*4);
    actor.parentCell=&cell;
    cell.attached=false;
    RetryDeferred();
    assert(actor.persistent);
    cell.attached=true;
    RetryDeferred();
    assert(!actor.persistent);
    for (bool noCell : {false,true}) {
        Reset();
        car.disabled=false;
        car.parentCell=actor.parentCell=noCell ? nullptr : &cell;
        actor.disabled=false;
        cell.attached=false;
        captive=7;
        assert(Pin(&actor));
        CowboyLasso::pinned=true;
        assert(PrepareScrap(&car) && !actor.disabled && !Occupied(car.refID) && moved==before);
        assert(actor.persistent);
        BeginLoad(); Reset(); OnPostLoad(false);
        car.parentCell=actor.parentCell=&cell;
        cell.attached=true;
        RetryDeferred();
        assert(!actor.persistent);
    }
    Reset();
    captive=7;
    car.disabled=true;
    assert(Store(car.refID));
    displace=true;
    assert(!PrepareScrap(&car));
    assert(CowboyLasso::stored && actor.disabled && Occupied(car.refID) && actor.persistent);
    displace=false;
    for (bool dead : {true,false}) for (int action=0;action<3;++action) {
        Reset();
        actor={};actor.dead=dead;actor.refID=7;actor.typeID=kFormType_Character;actor.baseForm=&base;
        car={};car.refID=0xff000016;car.baseForm=&base;
        captive=dead?0:actor.refID;
        if (dead) s_bodies[0]={car.refID,actor.refID,0,0,false,base.refID};
        assert(Store(car.refID) && actor.disabled && actor.persistent);
        missing=true;
        assert(!Occupied(car.refID));
        if (action==0) assert(Restore(car.refID));
        if (action==1) assert(Store(car.refID));
        if (action==2) {
            car.disabled=true;
            assert(PrepareScrap(&car) && Scrap(&car));
        }
        assert(!BodyOf(7) && !captive && !Pending(car.refID));
        NVSESerializationInterface stream;
        Save(&stream);
        assert(dead ? stream.version==3 : stream.data.empty());
        missing=false;
        if (dead) {
            Reset();
            Load(&stream,3,stream.data.size()*4);
            RetryDeferred();
            assert(!actor.disabled && !actor.persistent && !actor.deleted);
        }
    }
    for (unsigned mode : {0u,1u,2u,3u,4u}) {
        Reset();
        actor={};actor.dead=true;actor.refID=7;actor.typeID=kFormType_Character;actor.baseForm=&base;
        car={};car.refID=0xff000016;car.baseForm=&base;
        assert(Pin(&actor));
        s_bodies[0]={car.refID,actor.refID,0,0,false,base.refID,false,true};
        if (mode==0) {
            actor.dead=false;
            assert(Store(car.refID));
        } else if(mode==1) {
            assert(Store(car.refID));
            actor.dead=false;
            assert(Restore(car.refID));
        } else {
            if(mode==2) s_bodies[0].out=.5f;
            NVSESerializationInterface stream;
            Save(&stream);
            assert(stream.data.size()==5);
            if(mode==3) stream.data[1]=0;
            if(mode==4) stream.data[4]|=8;
            Reset(); Load(&stream,2,stream.data.size()*4);
            assert(BodyOf(7) && !BodyOf(7)->vehicle && !BodyOf(7)->stored);
            Clear(*BodyOf(7),"released on load");
        }
        assert(!BodyOf(7) && !actor.disabled && !actor.deleted && !actor.persistent);
    }
}
"""
with tempfile.TemporaryDirectory() as tmp:
    exe = Path(tmp) / "test"
    subprocess.run(["g++", "-x", "c++", "-std=c++17", "-Wno-multichar", "-O1",
                    "-fsanitize=address,undefined", "-no-pie", "-", "-o", str(exe)],
                   input=fixture, text=True, check=True)
    subprocess.run([str(exe)], check=True)
print("PASS living and dead cargo, save restoration, delivery rollback, escape and scrap")
