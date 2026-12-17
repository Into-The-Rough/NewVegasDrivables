#!/usr/bin/env python3
"""Exercise the captive pool against streamed cells, controller swaps and failed loads."""
from pathlib import Path
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / "drivables/CowboyLasso.cpp").read_text()
whistle = (ROOT / "drivables/HorseWhistle.cpp").read_text()
lead = (ROOT / "drivables/HorseLead.cpp").read_text()
visuals = (ROOT / "drivables/CowboyLassoVisuals.cpp").read_text()
visual_header = (ROOT / "drivables/CowboyLassoVisuals.h").read_text()
disarm = (ROOT / "drivables/LassoDisarm.h").read_text()
dumpster = (ROOT / "drivables/DumpsterHide.h").read_text()


def function(text, name):
    match = re.search(r"(?m)^\s*(?:(?:static|inline)\s+)?\w+\*?\s+" + name + r"\s*\([^)]*\)\s*\{", text)
    assert match, name
    depth = 1
    for i in range(match.end(), len(text)):
        depth += (text[i] == "{") - (text[i] == "}")
        if not depth:
            return text[match.start():i + 1] + "\n"
    raise AssertionError(name)


def between(start, end):
    first = source.index(start)
    return source[first:source.index(end, first)]


special = between("bool ok = (bestSpecial == 1)", "best = ResolveActor(targetID);")
assert special.count("RobbedRider::Answer") == 1 and "kAddr_AttackedBy" not in special
assert re.search(r"if\s*\(bestSpecial == 1 && gen == s_generation\)\s*RobbedRider::Answer", special)

assert "Child(actor)" in function(source, "EligibleTarget")
assert "Child(target)" in function(source, "AttachTarget")
assert "Child(npc)" in function(source, "TryActivateNpc")
assert "Child(corpse)" in function(source, "StowGrabbedCorpseInDumpster")
assert "Child(npc)" in function(source, "PickUpHogtie")
assert "BeforeSave(" not in source
assert source.count("EligibleTarget(a, pc,") == 2
assert "processLevel <= 1" in function(source, "WakeActor")
assert "->FinishKnockdown(actor)" in function(source, "WakeActor")
assert "SeatedCorpse::Holding" in function(source,"EligibleTarget")
assert "BootAccess::Holding" in function(source,"EligibleTarget")
assert "Provoke(freed, pc)" in function(source,"UpdateHogtiePool")
assert function(source,"AttachTarget").count("Provoke(target, pc)")==2
assert "s_footPrevFire = false" not in function(source,"InjectInput")
assert "s_posePending = false;" in function(source,"ApplyPoseAndVisuals")
assert "s_posePending = dt > 0;" in function(source, "Update")
assert "CloneAsset(kRopeModel" not in function(visuals,"UpdateActive")
assert "CloneAsset(kRopeModel" in function(visuals,"PrepareRope")
for control in ("AimBlock", "Attack", "Crouch"):
    assert f"ControlRawDown(input, eCtrlID_{control})" in function(source, "InjectInput")
assert "GetNiNode()" in function(visuals, "UpdateSaddleCoil")
assert "WornStack(info)" in function(disarm, "DisarmAndYank")
assert "WornStack(entry)" in function(disarm, "FindWornExtraForItem")
assert "StowCarriedOnHorse(" in function(source, "TryActivateHorse")
assert "WildHorses::Untamed(" in function(source, "TryActivateHorse")
assert "AvailableMount(actor)" in function(source, "UpdateCrosshairPrompt")
assert "Biped(" not in source
assert "CanHogtieKind(s_state.targetKind)" in function(source, "TryActivateNpc")
assert "Child(npc)" in function(source, "PickUpHogtie")

fixture = r"""
#include <cassert>
#include <cstdint>
#include <vector>
#include <atomic>
#include "drivables/CowboyLassoPolicy.h"
using UInt32 = std::uint32_t;
using UInt16 = std::uint16_t;
using UInt8 = std::uint8_t;
using namespace CowboyLassoPolicy;
using NiVector3 = Vec3;
int retained = 0;
template<class T> void NiReplaceObject(T** slot, T* item) {
    retained += (item!=nullptr) - (*slot!=nullptr);
    *slot=item;
}
template<class T> void NiReplaceObject(T** slot, std::nullptr_t) { NiReplaceObject(slot, (T*)nullptr); }
struct hkpWorldObject {
    enum {kFilterFlag_NoCollision = 0x40};
    bool pWorld = true;
    UInt8 filterFlags = 0;
};
struct bhkWorldObject {
    hkpWorldObject* refObject;
    int updates = 0;
    void UpdateCollisionFilter() { ++updates; }
};
struct bhkCharacterController {
    Vec3 velocity;
    float gravityMult = 0.42f;
    bhkWorldObject* chrPhantom = nullptr;
};
struct NiNode;
using NiFixedString=unsigned;
struct NiAVObject {
    enum : UInt32 { kNiFlag_Hidden = 1, kNiFlag_AlwaysDraw = 0x800,
        kNiFlag_IgnoreFade = 0x8000, kNiFlag_Culled = 0x100000 };
    UInt32 m_flags = 0;
    NiFixedString m_blockName=0;
    NiNode* m_parent=nullptr;
    struct {float scale=1;} m_transformLocal;
    void SetHidden(bool hidden) { if (hidden) m_flags|=kNiFlag_Hidden; else m_flags &= ~kNiFlag_Hidden; }
    virtual NiNode* GetNiNode() { return nullptr; }
};
struct Collision { bhkWorldObject* worldObj; };
struct NiNode : NiAVObject {
    struct Children : std::vector<NiAVObject*> {
        using std::vector<NiAVObject*>::operator=;
        UInt16 Size() { return size(); }
    } m_children;
    Collision* m_collisionObject = nullptr;
    unsigned lookups=0;
    NiAVObject* GetObjectByName(NiFixedString* name) {
        ++lookups;
        for(auto* obj:m_children) {
            if(!obj) continue;
            if(obj->m_blockName==*name) return obj;
            if(auto* child=obj->GetNiNode()) if(auto* found=child->GetObjectByName(name)) return found;
        }
        return nullptr;
    }
    NiNode* GetNiNode() override { return this; }
    void RemoveObject(NiAVObject* child) { assert(child->m_parent==this); child->m_parent=nullptr; }
    void AddObject(NiAVObject* child,bool) { assert(!child->m_parent); child->m_parent=this; }
};
struct Cell {
    int worldSpace = 0;
    bool attached = true;
    bool IsInterior() { return !worldSpace; }
    bool IsAttached() { return attached; }
};
struct TESObjectREFR {
    Cell* parentCell;
    NiNode* root;
    bool disabled = false;
    bool IsDeleted() { return false; }
    bool GetDisabled() { return disabled; }
    NiNode* GetRefNiNode() { return root; }
};
struct Base { UInt32 refID = 0; } base;
enum {kFormType_Character=1,kXData_ExtraLeveledCreature};
struct ExtraLeveledCreature { Base* baseForm; Base* actorBase; };
struct Actor : TESObjectREFR {
    struct {float strength = 5; float GetActorValue(unsigned){return strength;}} avOwner;
    bool IsActor() const { return true; }
    Base* baseForm = &base;
    struct {ExtraLeveledCreature* value=nullptr;
        ExtraLeveledCreature* GetByType(unsigned type){assert(type==kXData_ExtraLeveledCreature);return value;}
    } extraDataList;
    bhkCharacterController* cc;
    bool quest = false, essential = false;
    bool BaseIsQuestItem() { return quest; }
    bool dead = false;
    bool GetDead() { return dead; }
    float scale = 1;
    Vec3 position;
    bool knocked = false;
    enum { kLifeState_Alive = 0, kLifeState_Restrained = 5 };
    unsigned lifeState = kLifeState_Restrained;
    unsigned typeID=kFormType_Character;
    bool child=false,horse=false,isTeammate=false;
    UInt32 refID=0;
    Vec3 rotation{};
    bool GetIsChildSize(bool skipHeight) {assert(skipHeight);return child;}
    static inline Actor* current=nullptr;
    static Actor* GetSingleton() { return current; }
};
bool IsKnockedDown(Actor* actor) { return actor->knocked; }
using PlayerCharacter = Actor;
UInt8* GetCharCtrl(Actor* a) { return (UInt8*)a->cc; }
void ResetFallTime(Actor*, UInt8*) {}
namespace CowboyLassoVisuals {
    enum class HogtiePosture { Ground };
    struct HogtieBones {
        NiNode* stale = nullptr;
        bool bipPelvis=true,lUpper=true,lFore=true,lHand=true,rUpper=true,rFore=true,rHand=true;
        bool lThigh=true,lCalf=true,lFoot=true,rThigh=true,rCalf=true,rFoot=true;
    };
    bool BindHogtieBones(Actor* a, HogtieBones& bones) {bones.rFoot=!a->horse;return true;}
}
#include "drivables/CowboyLassoCarry.h"
using namespace Drivables::CowboyLasso;
"""

fixture += r"""
#include <cstring>
#include <random>
namespace OneBody {
    UInt32 MigratedHullFor(UInt32 id) { return id == 3001 ? 4001 : 0; }
}
struct NVSESerializationInterface {
    std::vector<UInt8> data;
    unsigned pos = 0, version = 0, type = 0;
    bool OpenRecord(UInt32 tag, unsigned v) {
        assert(tag=='DLOR' || tag=='DLHT' || tag=='DLRC' || tag=='DLHD');
        type=tag;
        version = v;
        return true;
    }
    void WriteRecordData(const void* src, unsigned size) {
        auto* bytes = static_cast<const UInt8*>(src);
        data.insert(data.end(), bytes, bytes + size);
    }
    void WriteRecord32(UInt32 x) { WriteRecordData(&x, sizeof(x)); }
    unsigned ReadRecordData(void* dst, unsigned size) {
        assert(pos + size <= data.size());
        memcpy(dst, data.data() + pos, size);
        pos += size;
        return size;
    }
    UInt32 ReadRecord32() {
        UInt32 x;
        ReadRecordData(&x, sizeof(x));
        return x;
    }
    bool ResolveRefID(UInt32 id, UInt32* out) {
        if (id == 2 || id == 2002) return false;
        *out = id >> 24 == 0xff ? id : id + 1000;
        return true;
    }
};
"""
fixture += '#include "src/CowboyLassoSave.h"\n'
fixture += "namespace CaptiveIdentity = Drivables::CaptiveIdentity;\n"
fixture += function(whistle, "HorseWhistleSameSpace")
for name in ("Local", "ValidVec", "PointSegmentDistSq", "InRange"):
    fixture += function(source, name)
fixture += between("constexpr UInt32 kMaxHogties", ";") + ";\n"
fixture += between("struct HogtieEntry", "struct LassoState")
fixture += between("static HogtieEntry s_hogties", "static CarryState")

fixture += r"""
struct { UInt32 targetRefID; PlayerActionKind kind=PlayerActionKind::None; } s_action;
struct {
    Phase phase=Phase::Idle;
    TargetKind targetKind=TargetKind::None;
    UInt32 targetRefID=0,targetBaseID=0;
    float ropeLength=260,wildCalm=0,horseHeading=0;
    bool wildRestrained=false;
    CatchHandoff handoff;
    float restoreWait=0,mountedActiveTimer=0;
    std::uintptr_t targetRoot=0;
} s_state;
std::atomic<unsigned> s_ropedHorse{0},s_caughtActive{0};
bool occupied = false;
bool AnySessionDriving(unsigned) {return occupied;}
bool HorseWaitOwnsRestraint(unsigned) {return false;}
namespace HorseTethers {bool tied=false; bool Contains(unsigned) {return tied;}}
namespace VehicleGarage {bool IsStored(unsigned) {return false;} bool TracksCargo(unsigned) {return false;}}
namespace BootAccess {
    bool Pending(unsigned) {return false;}
    bool enable = true;
    unsigned unpins=0;
    void Unpin(Actor*) { ++unpins; }
    bool RestoreOrphan(Actor* actor,bool pin) {
        if (!enable) return false;
        if (pin) Unpin(actor);
        actor->disabled=false;
        return true;
    }
}
namespace CowboyLasso {bool OwnsHorseMovement(unsigned) {return false;}}
namespace HorseLead {bool Active(unsigned) {return false;}}
bool CowboyLassoIsHorse(Actor* actor) {return actor->horse;}
bool CowboyLassoIsNonHorseVehicle(Actor*) {return false;}
bool IsCombatSurrogate(UInt32) {return false;}
unsigned s_generation, deaths;
Actor* resolved;
Actor* swapDuringRelease;
enum { kAddr_SetLifeState, kAddr_ActorKill };
void OnVehicleDestroyed(UInt32, bool);
namespace HorseOwnership {bool IsStabled(unsigned) {return true;} bool mine=false; bool IsOwned(Actor*) {return mine;}}
namespace SeatOccupancy {unsigned seats=0; unsigned Count(unsigned) {return seats;}}
struct ExtraDataList {bool worn; bool HasType(unsigned){return worn;}};
enum {kXData_ExtraWorn};
struct Stack {ExtraDataList* data; Stack* next; Stack* Head(){return this;}};
struct ContChangesEntry {Stack* extendData; Base* type=nullptr;};
void UpdateSceneObject(UInt8*) {}
""" + function(source,"CanHogtieKind") + function(disarm,"WornStack") + function(visuals,"HideAndDetach") + function(visuals,"AttachToParent") + visuals[visuals.index("struct HiddenSlot {"):visuals.index("void SetHeldWeaponHidden(")] + r"""
""" + visual_header[visual_header.index("struct BonePath {"):visual_header.index("struct HogtieBones {")] + function(visuals,"BoundBone") + r"""
struct Bin {Vec3 position;};
""" + function(dumpster,"ExitPos").replace("TESObjectREFR*", "Bin*") + r"""
void TestActions() {
    Bin bin{{0,50,0}};
    Actor player{};
    auto exit=ExitPos(&bin,&player);
    assert(exit.y<0 && exit.x==0);
    bin.position={-68,0,0};
    exit=ExitPos(&bin,&player);
    assert(exit.x>0 && exit.y==0);
    BonePath path;
    NiNode root,branch;
    NiAVObject oldNode,newNode;
    NiFixedString key=32;
    root.m_children={&branch};
    branch.m_parent=&root;
    branch.m_children={&oldNode};
    oldNode.m_parent=&branch;
    oldNode.m_blockName=key;
    assert(BoundBone(&root,key,path)==&oldNode && root.lookups==1);
    for (int i=0;i<250;i++) assert(BoundBone(&root,key,path)==&oldNode);
    assert(root.lookups==1);
    newNode.m_parent=&branch;
    newNode.m_blockName=key;
    branch.m_children={nullptr,&newNode};
    assert(BoundBone(&root,key,path)==&newNode && root.lookups==2);
    branch.m_children.clear();
    assert(!BoundBone(&root,key,path) && !path.depth);
    assert(CanHogtieKind(TargetKind::Creature));
    assert(!CanHogtieKind(TargetKind::WildHorse));
    ExtraDataList spare{false}, equipped{true};
    Stack end{&equipped,nullptr}, middle{nullptr,&end}, first{&spare,&middle};
    ContChangesEntry info{&first};
    assert(WornStack(&info)==&equipped);
    equipped.worn=false;
    assert(!WornStack(&info));
    HiddenSlot slot;
    NiAVObject a,b;
    NiNode parent,other;
    a.m_transformLocal.scale=2.75f;
    b.SetHidden(true);
    slot.Set(&a,true);
    assert(a.m_flags && a.m_transformLocal.scale < .001f);
    slot.Set(&b,true);
    assert(!a.m_flags && a.m_transformLocal.scale==2.75f);
    slot.Set(nullptr,true);
    assert(b.m_flags && b.m_transformLocal.scale==1 && !retained);
    AttachToParent(&a,&parent);
    AttachToParent(&a,&other);
    HideAndDetach(&a);
    assert(!a.m_parent && a.m_flags);
}
template <typename R, typename... Args> R ThisCall(int address, Actor* actor, Args... args)
{
    if constexpr (std::is_same_v<R, bool>) { assert(address == 0x87F3D0); return actor->essential; }
    if (address == kAddr_SetLifeState) {
        if constexpr (sizeof...(args) == 1) actor->lifeState = (args, ...);
        if (swapDuringRelease) resolved = swapDuringRelease;
    } else {
        ++deaths;
        OnVehicleDestroyed(3, true);
    }
}
namespace BootBed {
    struct Frame {};
    bool Find(TESObjectREFR*, Frame&) { return false; }
    Vec3 Offset(Frame&, float, float, float) { return {}; }
}
namespace MountProxyPair { void Unbind(UInt32) {} }
void ClearPlayerAction() {}
unsigned drops, moves;
bool interruptMove;
void DropHogtieToFloor(Actor*, unsigned i, bool, bool) {
    ++drops;
    s_hogties[i].mode=HogtieMode::Ground;
}
void MoveToRef(Actor* npc, Actor* pc, int, int, int) {
    ++moves;
    npc->parentCell=pc->parentCell;
    if (interruptMove) ++s_generation;
}
void WakeActor(Actor*) {}
void ReleaseActive(const char*, bool) { ++s_generation; }
void SyncActorPos(Actor* actor, Vec3 pos) {actor->position=pos;}
void Log(const char*, ...) {}
using TESForm = Actor;
Actor savedActor{};
bool missing = false;
TESForm* LookupForm(UInt32) { return missing ? nullptr : resolved ? resolved : &savedActor; }
TESObjectREFR* ResolveBoot(UInt32) { return nullptr; }
static CarryState s_carry[kMaxHogties];
"""
fixture += function(source, "Child") + function(source, "ResolveActor")
fixture += function(source, "CaptiveActor") + function(source, "ResolveCaptive")
fixture += function(source, "ProtectedActor") + function(source, "FindHogtieIndex")
fixture += function(source,"OweHorse") + function(source,"Claimed") + function(source,"RetryRelease")
fixture += "namespace CowboyLasso {using ::OweHorse;}\n"
fixture += function(source, "CaptureCatch") + function(source, "RestoreCatch")
fixture += function(source, "BeginLoad") + function(source, "OnPostLoad")
fixture += function(source, "FindCarriedHogtieIndex")
fixture += function(source, "FindHorseHogtieIndex") + function(source, "AvailableMount")
fixture += r"""
namespace WildHorses {
    bool wild=false;
    bool Untamed(unsigned) {return wild;}
    bool CanTame(unsigned) {return false;}
    void Activate(Actor*) {assert(false);}
    void FinishTaming(unsigned,bool) {assert(false);}
}
unsigned mountedID=0, s_weaponRefID=15;
unsigned CowboyLassoPlayerHorseRefID() {return mountedID;}
struct Process {
    ContChangesEntry info{};
    ContChangesEntry* GetWeaponInfo() {return &info;}
    bool wants=false, drawn=false;
    bool IsWeaponOut() {return drawn;}
    bool GetWantsWeaponOut() {return wants;}
};
struct Rider {Process* baseProcess;};
""" + (function(source,"LassoDrawn") + function(source,"EquippedAndDrawn")).replace("PlayerCharacter*","Rider*") + r"""
unsigned stows=0, refusals=0;
void MountMessage(Actor*,const char* text) {assert(text && *text); ++refusals;}
bool StowCarriedOnHorse(Actor*,unsigned,Actor*) {++stows; return true;}
""" + function(source, "TryActivateHorse") + r"""
void TestStow()
{
    Cell cell{1};
    NiNode node;
    Actor player{},mount{};
    player.parentCell=mount.parentCell=&cell;
    mount.root=&node;
    mount.refID=12;
    Actor::current=&player;
    s_hogties[0].refID=7;
    s_hogties[0].mode=HogtieMode::Carried;
    for (bool owned : {false,true}) {
        HorseOwnership::mine=owned;
        stows=refusals=0;
        WildHorses::wild=true;
        assert(!TryActivateHorse(&mount) && !stows && !refusals);
        WildHorses::wild=false;
        occupied=true;
        assert(TryActivateHorse(&mount) && !stows && refusals==1);
        occupied=false;
        SeatOccupancy::seats=1;
        assert(TryActivateHorse(&mount) && !stows && refusals==2);
        SeatOccupancy::seats=0;
        assert(TryActivateHorse(&mount) && stows==1 && refusals==2);
    }
    Actor::current=nullptr;
    s_hogties[0]={};
}
"""
fixture += function(source, "ClearHogtieSlot")
fixture += function(source, "OnVehicleDestroyed")
fixture += r"""
struct { float lassoBreakFreeSeconds = 80, lassoQuestBreakFreeSeconds=75; } s_cfgGlobal;
enum {kAddr_AttackedBy = 2, kAVCode_Strength};
unsigned escapes;
void UntieIndex(unsigned i, bool) { ++escapes; s_hogties[i] = {}; }
bool CowboyLassoHostileOrCombat(Actor*) { return false; }
void Provoke(Actor*,Actor*) {}
void CornerMessage(const char*) {}
namespace CowboyLassoVisuals {
    enum class AudioCue { Creak, Snap };
    void PlayCue(Vec3, AudioCue, float) {}
}
namespace BootAccess {
    bool allow = false;
    bool Escape(unsigned car, unsigned captive) { assert(car==42 && captive==7); return allow; }
}
void TickFollow(Actor* pc,Actor* npc,float dt)
{
    bool local=Local(pc,npc);
    unsigned gen=s_generation, ids[]={s_hogties[0].refID};
    for (unsigned i=0;i<1;++i) {
""" + between("if (!local) {\n\t\t\t\ts_carry[i].Release(npc);", "if (!allowDead) {") + r"""
    }
}
void TestFollow()
{
    Cell from{1}, to{1}, other{2};
    Actor pc{},npc{};
    pc.parentCell=&to;
    npc.parentCell=&from;
    resolved=&npc;
    auto& e=s_hogties[0];
    e={};
    e.refID=7;
    e.mode=HogtieMode::Carried;
    TickFollow(&pc,&npc,.1f);
    assert(moves==1 && !drops && npc.parentCell==&to);
    TickFollow(&pc,&npc,1.3f);
    assert(moves==1 && !drops);
    TickFollow(&pc,&npc,.2f);
    assert(moves==1 && drops==1 && e.mode==HogtieMode::Ground);
    e.followWait=0;
    e.mode=HogtieMode::Carried;
    npc.parentCell=&other;
    TickFollow(&pc,&npc,.1f);
    assert(moves==1 && drops==2);
    e.mode=HogtieMode::Carried;
    npc.parentCell=&from;
    interruptMove=true;
    TickFollow(&pc,&npc,2.f);
    assert(moves==2 && drops==2);
    interruptMove=false;
    e={};
    resolved=nullptr;
}
void TickEscape(float dt, float strength=5, bool local=true, bool stored=false, int protect=0)
{
    Actor victim{}, player{};
    victim.quest = protect==1;
    victim.essential = protect==2;
    victim.avOwner.strength = strength;
    Actor* npc=&victim;
    Actor* pc=&player;
    unsigned gen=s_generation;
    for (unsigned i=0; i<1; ++i) {
        bool allowDead=s_hogties[i].isCorpse;
""" + between("float baseBreak = s_cfgGlobal.lassoBreakFreeSeconds;", "if (!local) {") + r"""
    }
}
unsigned GetTickCount() {return 500;}
""" + function(source, "TakeHogtieSlot") + r"""
void TestCapacity()
{
    for(unsigned i=0; i<kMaxHogties; ++i) {
        s_hogties[i].refID=i+1;
        s_hogties[i].mode=HogtieMode::InBoot;
    }
    assert(TakeHogtieSlot()==kMaxHogties);
    s_hogties[2].mode=HogtieMode::InDumpster;
    s_hogties[2].isCorpse=true;
    s_hogties[2].haveExit=true;
    s_hogties[2].exitPos={85,2,12};
    savedActor.dead=true;
    assert(TakeHogtieSlot()==2 && !s_hogties[2].refID);
    assert(savedActor.position.x==85);
    savedActor.dead=false;
    s_hogties[2].refID=3;
    s_hogties[2].mode=HogtieMode::InBoot;
    s_hogties[1].mode=HogtieMode::Ground;
    assert(TakeHogtieSlot()==1 && !s_hogties[1].refID);
    for(auto& e:s_hogties) e={};
}
void TestEscape()
{
    auto& e=s_hogties[0];
    for (auto mode : {HogtieMode::Carried,HogtieMode::OnHorse,HogtieMode::InBoot,HogtieMode::InDumpster}) {
        escapes=0;
        e={};
        e.priorLife=kLifeRestrained;
        TickEscape(40);
        e.mode=mode;
        TickEscape(500);
        TickEscape(500,5,false,mode==HogtieMode::InBoot);
        assert(!escapes && e.struggleTime==40 && !e.warnedBreakFree);
        e.mode=HogtieMode::Ground;
        TickEscape(32);
        assert(!escapes && e.struggleTime==72 && e.warnedBreakFree);
        TickEscape(8);
        assert(escapes==1);
    }
    escapes=0;
    e.mode=HogtieMode::InDumpster;
    e.isCorpse=true;
    TickEscape(500);
    assert(!escapes && !e.struggleTime);
    e.isCorpse=false;
    e.priorLife=kLifeRestrained;
    s_cfgGlobal.lassoBreakFreeSeconds=0;
    TickEscape(500);
    assert(!escapes && !e.struggleTime);
    s_cfgGlobal.lassoQuestBreakFreeSeconds=87;
    for (int flag : {1,2}) {
        for (auto mode : {HogtieMode::Ground,HogtieMode::Carried,HogtieMode::OnHorse,HogtieMode::InBoot,HogtieMode::InDumpster}) {
            escapes=0;
            e={};
            e.mode=mode;
            e.refID=7;
            e.bootRefID=42;
            bool stored=mode==HogtieMode::InBoot;
            BootAccess::allow=false;
            TickEscape(80,5,false,stored,flag);
            if (mode==HogtieMode::Carried) {
                TickEscape(500,5,true,false,flag);
                assert(!escapes && e.struggleTime==0);
                continue;
            }
            assert(e.struggleTime==80);
            assert(!escapes && !e.warnedBreakFree);
            TickEscape(7,5,false,stored,flag);
            if (stored) {
                assert(!escapes && e.refID==7);
                BootAccess::allow=true;
                TickEscape(1,5,false,stored,flag);
            }
            assert(escapes==1 && !e.refID);
        }
    }
    e.priorLife=kLifeRestrained;
    escapes=0;
    s_cfgGlobal.lassoBreakFreeSeconds=80;
    e.mode=HogtieMode::InBoot;
    TickEscape(79,5,true,false,1);
    assert(!escapes && e.struggleTime==79);
    TickEscape(1,5,true,false,1);
    assert(escapes==1);
    escapes=0;
    TickEscape(120,10);
    assert(escapes==1);
}
"""
fixture += function(source, "LoadReleases") + function(source, "LoadCatch")
fixture += function(source, "Save") + function(source, "Load")
fixture += r"""
namespace HorseLead {
struct LeadState {
    unsigned horseRefID=0,baseID=0;
    struct { float heading=0; } motion;
    bool restrained=false;
} s_lead;
unsigned s_generation;
std::atomic<unsigned> s_activeHorse{0};
Actor* ResolveLeadHorse(unsigned id) {return resolved && resolved->horse && id==resolved->refID ? resolved : nullptr;}
""" + lead[lead.index("static bool SameExteriorSpace("):lead.index("static const char* EligibleReason(")] + lead[lead.index("struct SavedLead {"):lead.index("void OnWorldReset()")] + r"""
void TestLead()
{
    Actor mount{}, player{};
    Cell outside{1};
    mount.parentCell=player.parentCell=&outside;
    Actor::current=&player;
    mount.horse=true;
    mount.refID=24;
    mount.rotation.z=2;
    base.refID=412;
    resolved=&mount;
    s_lead.horseRefID=24;
    s_lead.restrained=true;
    s_activeHorse=24;
    NVSESerializationInterface stream;
    HorseLead::Save(&stream);
    assert(stream.type=='DLHD' && s_activeHorse==24 && s_lead.restrained);
    for (bool success : {false,true}) {
        BeginLoad();
        s_lead={};
        s_activeHorse=0;
        stream.pos=0;
        HorseLead::Load(&stream,1,stream.data.size()-1);
        assert(!s_loaded.id);
        HorseLead::Load(&stream,1,stream.data.size());
        if (success) {mount.refID+=1000; base.refID+=1000;}
        mount.lifeState=success ? Actor::kLifeState_Restrained : Actor::kLifeState_Alive;
        OnPostLoad(success);
        if (success) {
            assert(!s_activeHorse && !s_lead.horseRefID && mount.lifeState==Actor::kLifeState_Alive);
            continue;
        }
        assert(mount.lifeState==Actor::kLifeState_Restrained);
        assert(s_activeHorse==mount.refID && s_lead.horseRefID==mount.refID);
        assert(s_lead.motion.heading==2 && s_lead.restrained);
    }
    BeginLoad();
    s_lead={};
    s_activeHorse=0;
    stream.pos=0;
    HorseLead::Load(&stream,1,stream.data.size());
    outside.attached=false;
    OnPostLoad(true);
    assert(!s_activeHorse && !s_lead.horseRefID && mount.lifeState==Actor::kLifeState_Alive);
    mount.lifeState=Actor::kLifeState_Restrained;
    BeginLoad();
    stream.pos=0;
    HorseLead::Load(&stream,1,stream.data.size());
    ++base.refID;
    OnPostLoad(true);
    assert(!s_activeHorse && !s_lead.horseRefID && mount.lifeState==Actor::kLifeState_Alive);
    --base.refID;
    mount.lifeState=Actor::kLifeState_Restrained;
    HorseTethers::tied=true;
    BeginLoad();
    stream.pos=0;
    HorseLead::Load(&stream,1,stream.data.size());
    OnPostLoad(true);
    assert(!s_activeHorse && mount.lifeState==Actor::kLifeState_Restrained);
    HorseTethers::tied=false;
    resolved=nullptr;
    missing=true;
    BeginLoad();
    stream.pos=0;
    HorseLead::Load(&stream,1,stream.data.size());
    OnPostLoad(true);
    assert(!s_activeHorse && s_owed.count==1);
    resolved=&mount;
    missing=false;
    RetryRelease();
    assert(!s_owed.count && mount.lifeState==Actor::kLifeState_Alive);
    Actor::current=nullptr;
    resolved=nullptr;
}
}
void TestCatch()
{
    Cell cell;
    NiNode root;
    Actor victim{};
    victim.parentCell=&cell;
    victim.root=&root;
    resolved=&victim;
    victim.child=true;
    assert(Child(&victim));
    victim.child=false;
    victim.scale=0.4f;
    assert(!Child(&victim));
    for(auto kind : {TargetKind::WildHorse, TargetKind::Humanoid, TargetKind::Creature}) {
        victim.horse=kind==TargetKind::WildHorse;
        victim.typeID=kind==TargetKind::Humanoid ? kFormType_Character : 0;
        Phase phase=victim.horse ? Phase::CaughtHorse : Phase::CaughtRagdoll;
        s_state={};
        s_state.phase=phase;
        s_state.targetKind=kind;
        s_state.targetRefID=17;
        s_state.targetBaseID=51;
        s_state.ropeLength=180;
        s_state.wildCalm=.25f;
        s_state.wildRestrained=victim.horse;
        base.refID=51;
        NVSESerializationInterface stream;
        Save(&stream);
        assert(stream.type=='DLRC' && s_state.phase==phase && s_state.targetRefID==17);
        for (bool success : {false,true}) {
            BeginLoad();
            s_state={};
            s_caughtActive=0;
            s_ropedHorse=0;
            stream.pos=0;
            LoadCatch(&stream,1,stream.data.size()-1);
            assert(!s_loadedCatch.id);
            LoadCatch(&stream,1,stream.data.size());
            base.refID=success?1051:51;
            OnPostLoad(success);
            assert(s_state.phase==phase && s_state.targetKind==kind && s_state.ropeLength==180);
            Base lasso{s_weaponRefID};
            Process process;
            Rider rider{&process};
            mountedID=42;
            assert(!EquippedAndDrawn(&rider));
            process.info.type=&lasso;
            assert(EquippedAndDrawn(&rider));
            auto step=[&](bool dismounting=false) {
                bool mounted=mountedID!=0, caught=true;
                auto* pc=&rider;
                """ + source[source.index("s_state.handoff.Step("):source.index(";", source.index("s_state.handoff.Step("))+1] + r"""
                return dismounting || EquippedAndDrawn(pc);
            };
            s_state.restoreWait=0;
            assert(step());
            process.wants=true;
            assert(step());
            process.wants=false;
            assert(!step());
            s_state.handoff={};
            s_state.mountedActiveTimer=.25f;
            assert(step());
            s_state.mountedActiveTimer=0;
            assert(!step());
            process.wants=true;
            assert(step());
            mountedID=0;
            process.wants=false;
            assert(step(true));
            for(int i=0;i<600;++i) assert(step());
            process.drawn=true;
            assert(step());
            process.drawn=false;
            assert(!step());
            assert(s_state.targetRefID==(success ? 1017u : 17u));
            assert(s_state.targetBaseID==base.refID && s_state.targetRoot==(std::uintptr_t)&root);
            assert(s_caughtActive==1 && s_ropedHorse==(victim.horse ? s_state.targetRefID : 0));
        }
        BeginLoad();
        s_state={};
        stream.pos=0;
        LoadCatch(&stream,1,stream.data.size());
        base.refID=9999;
        OnPostLoad(true);
        assert(s_state.phase==Phase::Idle);
        base.refID=1051;
        if(victim.horse) {
            assert(victim.lifeState==Actor::kLifeState_Restrained);
            occupied=true;
            BeginLoad(); stream.pos=0;
            LoadCatch(&stream,1,stream.data.size());
            OnPostLoad(true);
            assert(s_state.phase==Phase::Idle && victim.lifeState==Actor::kLifeState_Alive);
            occupied=false;
        }
        if(victim.horse) {
            victim.disabled=true;
            victim.lifeState=Actor::kLifeState_Restrained;
            BeginLoad(); stream.pos=0;
            LoadCatch(&stream,1,stream.data.size());
            OnPostLoad(true);
            assert(s_state.phase==Phase::Idle && victim.lifeState==Actor::kLifeState_Alive);
            victim.disabled=false;
        }
        if(kind==TargetKind::Humanoid) {
            victim.child=true;
            BeginLoad(); stream.pos=0;
            LoadCatch(&stream,1,stream.data.size());
            OnPostLoad(true);
            assert(s_state.phase==Phase::Idle);
            victim.child=false;
        }
    }
    resolved=nullptr;
}
void TestReleases()
{
    for(auto& e : s_hogties) e={};
    s_state={};
    resolved=nullptr;
    base.refID=411;
    s_hogties[0].refID=17;
    s_hogties[0].baseID=411;
    missing=true;
    ClearHogtieSlot(0,true);
    assert(!s_hogties[0].refID && s_owed.count==1);
    RetryRelease();
    assert(s_owed.count==1);
    NVSESerializationInterface ser;
    Save(&ser);
    assert(ser.type=='DLOR');
    BeginLoad();
    s_owed={};
    LoadReleases(&ser,1,ser.data.size()-1);
    assert(!s_owed.count);
    ser.pos=0;
    LoadReleases(&ser,ser.version,ser.data.size());
    OnPostLoad(true);
    assert(s_owed.count==1 && s_owed.entries[0].id==1017);
    missing=false;
    savedActor.lifeState=Actor::kLifeState_Restrained;
    base.refID=1411;
    RetryRelease();
    assert(!s_owed.count && savedActor.lifeState==Actor::kLifeState_Alive);
    savedActor.lifeState=Actor::kLifeState_Restrained;
    assert(s_owed.Add(17,412,false));
    RetryRelease();
    assert(!s_owed.count && savedActor.lifeState==Actor::kLifeState_Restrained);
    assert(!s_owed.Add(0xff001234,0,false));
    s_hogties[0].refID=17;
    s_hogties[0].priorLife=kLifeRestrained;
    missing=true;
    ClearHogtieSlot(0,true);
    missing=false;
    assert(!s_owed.count);
    for (unsigned i=1;i<=Releases::kLimit+1;++i) assert(s_owed.Add(i,100,false));
    assert(s_owed.count==Releases::kLimit && s_owed.entries[0].id==2);
    s_owed={};
    missing=true;
    auto& e=s_hogties[0];
    e.refID=17;
    e.baseID=1411;
    e.mode=HogtieMode::InBoot;
    e.stored=e.addedPersistence=true;
    ClearHogtieSlot(0,true);
    assert(!e.refID && s_owed.count==1);
    missing=false;
    savedActor.disabled=true;
    BootAccess::enable=false;
    RetryRelease();
    assert(s_owed.count==1 && savedActor.disabled);
    BootAccess::enable=true;
    RetryRelease();
    assert(!s_owed.count && !savedActor.disabled && BootAccess::unpins==1 && !savedActor.lifeState);
    savedActor.disabled=true;
    assert(s_owed.Add(17,1411,OwedRelease::Enable | OwedRelease::Unpin));
    RetryRelease();
    assert(savedActor.disabled && BootAccess::unpins==1 && !s_owed.count);
    for (bool keep : {true,false}) {
        savedActor.disabled=true;
        savedActor.lifeState=Actor::kLifeState_Restrained;
        unsigned before=BootAccess::unpins;
        s_owed.Reject(17,keep?kLifeRestrained:kLifeAlive,true,false);
        assert(s_owed.Add(17,0,OwedRelease::Unpin));
        NVSESerializationInterface debt;
        Save(&debt);
        BeginLoad(); s_owed={};
        LoadReleases(&debt,debt.version,debt.data.size());
        OnPostLoad(true);
        assert(s_owed.count==1);
        RetryRelease();
        assert(!savedActor.disabled && BootAccess::unpins==before+1);
        assert(savedActor.lifeState==(keep?kLifeRestrained:kLifeAlive));
    }
}
void RoundTrips()
{
    resolved = nullptr;
    for (auto& e : s_hogties) e = {};
    auto restore = [](UInt32 ref, UInt32 saved, UInt32 live) {
        s_hogties[0].refID = ref;
        s_hogties[0].baseID = saved;
        NVSESerializationInterface stream;
        Save(&stream);
        BeginLoad();
        s_hogties[0] = {};
        Load(&stream, stream.version, stream.data.size());
        base.refID = live;
        OnPostLoad(true);
        return s_hogties[0].refID != 0;
    };
    SavedHogtieRecord legacy{};
    legacy.refID=0xff000001;
    legacy.baseID=0xff000004;
    NVSESerializationInterface oldSave;
    oldSave.WriteRecord32(1);
    oldSave.WriteRecordData(&legacy,sizeof(legacy));
    savedActor.disabled=true;
    savedActor.lifeState=Actor::kLifeState_Restrained;
    BeginLoad();
    Load(&oldSave,1,oldSave.data.size());
    OnPostLoad(true);
    RetryRelease();
    assert(!s_owed.count && !savedActor.disabled && savedActor.lifeState==Actor::kLifeState_Alive);
    for(auto id : {301u,2002u,0xff000004u}) {
        savedActor.disabled=true;
        savedActor.lifeState=Actor::kLifeState_Restrained;
        assert(!restore(0xff000001, id, id==301?1302:id==2002?3002:0xff000017));
        RetryRelease();
        assert(!s_owed.count && !savedActor.disabled && savedActor.lifeState==Actor::kLifeState_Alive);
    }
    assert(restore(0xff000001, 301, 1301));
    Base origin{1301};
    ExtraLeveledCreature level{&origin, nullptr};
    savedActor.refID=0xff000001;
    savedActor.extraDataList.value=&level;
    assert(restore(0xff000001, 301, 0xff000017));
    assert(CaptiveIdentity::Base(&savedActor)==1301);
    Actor replacement=savedActor;
    resolved=&replacement;
    assert(!CaptiveActor(s_hogties[0]) && !ResolveCaptive(s_hogties[0]));
    replacement.lifeState=Actor::kLifeState_Restrained;
    assert(ResolveCaptive(s_hogties[0])==&replacement);
    resolved=nullptr;
    savedActor.lifeState=Actor::kLifeState_Restrained;
    assert(ResolveCaptive(s_hogties[0])==&savedActor);
    base.refID=0xff000023;
    assert(!CaptiveActor(s_hogties[0]));
    base.refID=0xff000017;
    assert(CaptiveActor(s_hogties[0])==&savedActor);
    ++origin.refID;
    assert(!CaptiveActor(s_hogties[0]));
    savedActor.refID=0;
    savedActor.extraDataList.value=nullptr;
    assert(restore(11, 0xff000004, 0xff000017));
    assert(!s_hogties[0].baseID);
    Captive garage;
    garage.refID=11;
    garage.mode=HogtieMode::InBoot;
    garage.bootRefID=2002;
    garage.stored=garage.addedPersistence=garage.haveExit=true;
    garage.exitPos={34,56,78};
    NVSESerializationInterface stream;
    auto orphan=Unpack(&stream, Pack(garage));
    assert(orphan.stored && orphan.lostHost && orphan.addedPersistence && orphan.haveExit && orphan.exitPos.x==34);
    garage.stored=false;
    orphan=Unpack(&stream,Pack(garage));
    assert(!orphan.stored && orphan.lostHost && orphan.addedPersistence);
    garage.bootRefID=2001;
    auto world=Unpack(&stream,Pack(garage));
    assert(world.addedPersistence && !world.stored && world.pendingIdentity);
    world.Remember(&savedActor);
    assert(!world.pendingIdentity);
    for(auto vehicle : {2001u,2002u}) {
        garage.bootRefID=vehicle;
        auto old=Encode(garage);
        NVSESerializationInterface v1;
        v1.WriteRecord32(1);
        v1.WriteRecordData(&old,sizeof(old));
        BeginLoad();
        s_hogties[0]={};
        savedActor.disabled=true;
        Load(&v1,1,v1.data.size());
        OnPostLoad(true);
        assert(s_hogties[0].lostHost);
        savedActor.disabled=false;
    }
    std::mt19937 rng(20261212);
    for (unsigned trial = 0; trial < 10000; ++trial) {
        Captive old[kMaxHogties];
        for (unsigned i = 0; i < kMaxHogties; ++i) {
            auto& e = s_hogties[i];
            e = {};
            if (rng() % 4) {
                e.refID = i + 1;
                e.mode = HogtieMode(rng() % 5);
                e.priorLife = rng() % 2 ? kLifeAlive : kLifeRestrained;
                e.yaw = float(i);
                e.floorZ = 500.f + i;
                e.struggleTime = 2.f;
                e.escapeWhileStowed = rng() % 2;
                e.isCorpse = e.mode == HogtieMode::InDumpster;
                UInt32 container = 2001 + rng() % 3;
                if (e.mode == HogtieMode::OnHorse) e.horseRefID = container;
                if (e.mode == HogtieMode::InBoot || e.isCorpse) e.bootRefID = container;
            }
            old[i] = e;
        }
        NVSESerializationInterface stream;
        Save(&stream);
        BeginLoad();
        for (auto& e : s_hogties) e = {};
        bool success = rng() % 2;
        if (!stream.data.empty()) {
            Load(&stream, stream.version, stream.data.size() - 1);
            for (auto& e : s_hogties) assert(!e.refID);
            stream.pos = 0;
            Load(&stream, stream.version, stream.data.size());
            assert(stream.pos == stream.data.size());
        }
        OnPostLoad(success);
        int expected = 0, actual = 0;
        bool carried = false;
        for (auto& e : s_hogties) if (e.refID) ++actual;
        for (auto& e : old) {
            if (!e.refID || (success && e.refID == 2)) continue;
            if (success && e.mode == HogtieMode::Carried) {
                if (carried) e.mode = HogtieMode::Ground;
                carried=true;
            }
            ++expected;
            int slot = FindHogtieIndex(e.refID + (success ? 1000 : 0));
            assert(slot >= 0);
            auto& found = s_hogties[slot];
            assert(found.priorLife == e.priorLife && found.yaw == e.yaw && found.floorZ == e.floorZ);
            if (success) {
                if (e.bootRefID == 2002 || e.horseRefID == 2002) {
                    e.mode = HogtieMode::Ground;
                    e.horseRefID = e.bootRefID = 0;
                    e.isCorpse = false;
                }
                if (e.horseRefID) e.horseRefID += 1000;
                if (e.bootRefID) e.bootRefID += (e.mode == HogtieMode::InBoot && e.bootRefID == 2001) ? 2000 : 1000;
            }
            assert(found.struggleTime == e.struggleTime);
            assert(found.escapeWhileStowed == e.escapeWhileStowed);
            assert(found.mode == e.mode && found.isCorpse == e.isCorpse);
            assert(found.bootRefID == e.bootRefID && found.horseRefID == e.horseRefID);
        }
        assert(actual == expected);
    }
}
int main()
{
    TestStow();
    TestActions();
    HorseLead::TestLead();
    TestCatch();
    TestFollow();
    TestCapacity();
    TestEscape();
    Cell roomA, roomB, exteriorA{1}, exteriorB{1}, otherWorld{2};
    NiNode root, child;
    root.m_children.push_back(&child);
    hkpWorldObject rigid, phantom, preexisting;
    preexisting.filterFlags = hkpWorldObject::kFilterFlag_NoCollision;
    bhkWorldObject shell{&rigid}, proxy{&phantom}, filtered{&preexisting};
    Collision first{&shell}, second{&filtered};
    root.m_collisionObject = &first;
    child.m_collisionObject = &second;
    root.m_flags = NiAVObject::kNiFlag_IgnoreFade;
    child.m_flags = NiAVObject::kNiFlag_AlwaysDraw | NiAVObject::kNiFlag_Culled;
    bhkCharacterController cc;
    cc.chrPhantom = &proxy;
    Actor npc{}, pc{};
    npc.cc = &cc;
    npc.root = &root;
    pc.parentCell = &roomA;
    npc.parentCell = &roomB;
    assert(!Local(&pc, &npc));
    npc.parentCell = &roomA;
    assert(Local(&pc, &npc));
    npc.parentCell = &exteriorA;
    assert(!Local(&pc, &npc));
    pc.parentCell = &exteriorB;
    assert(Local(&pc, &npc));
    exteriorA.attached = false;
    assert(!Local(&pc, &npc));
    exteriorA.attached = true;
    pc.parentCell = &otherWorld;
    assert(!Local(&pc, &npc));
    pc.parentCell = &exteriorA;
    npc.root = nullptr;
    assert(!Local(&pc, &npc));
    npc.root = &root;
    npc.position = {5000, 0, 0};
    assert(!InRange(&npc, {}, {0, 100, 0}));
    npc.knocked = true;
    assert(!InRange(&npc, {}, {0, 100, 0}));
    npc.position.x = 420;
    assert(InRange(&npc, {}, {0, 100, 0}));
    npc.knocked = false;
    npc.position = {12, 600, 10};
    assert(InRange(&npc, {}, {0, 1000, 0}));

    CarryState state;
    state.Release(&npc);
    assert(cc.gravityMult == 0.42f && root.m_flags == NiAVObject::kNiFlag_IgnoreFade);
    state.Hold(&npc, false);
    assert(retained >= 4);
    assert(cc.gravityMult == 0 && rigid.filterFlags && phantom.filterFlags);
    state.Hold(&npc, false);
    assert(shell.updates == 1 && filtered.updates == 0 && proxy.updates == 1);
    state.Hold(&npc, true);
    assert(root.m_flags & NiAVObject::kNiFlag_Hidden);
    npc.disabled = true;
    state.Release(&npc);
    assert(cc.gravityMult == 0.42f && !rigid.filterFlags && !phantom.filterFlags);
    assert(root.m_flags == NiAVObject::kNiFlag_IgnoreFade);
    assert(child.m_flags == (NiAVObject::kNiFlag_AlwaysDraw | NiAVObject::kNiFlag_Culled));
    assert(preexisting.filterFlags && !filtered.updates);
    npc.disabled = false;
    root.m_flags |= NiAVObject::kNiFlag_Hidden;
    phantom.filterFlags = hkpWorldObject::kFilterFlag_NoCollision;
    state.Hold(&npc, true);
    cc.gravityMult = 0.7f;
    state.Release(&npc);
    assert(cc.gravityMult == 0.7f && phantom.filterFlags && (root.m_flags & NiAVObject::kNiFlag_Hidden));
    state.Hold(&npc, false);
    NiNode replacement;
    replacement.m_flags = NiAVObject::kNiFlag_AlwaysDraw;
    bhkCharacterController newCC;
    newCC.gravityMult = 0;
    npc.cc = &newCC;
    npc.root = &replacement;
    state.Release(&npc);
    assert(replacement.m_flags == NiAVObject::kNiFlag_AlwaysDraw && newCC.gravityMult == 0);
    assert(retained==0);

    s_hogties[1].refID = 1;
    s_hogties[1].mode = HogtieMode::Carried;
    s_hogties[1].bones.stale = &root;
    s_hogties[2].refID = 2;
    s_hogties[2].bootRefID = 3;
    s_hogties[2].mode = HogtieMode::InBoot;
    s_hogties[2].priorLife = kLifeRestrained;
    BeginLoad();
    s_hogties[1] = {};
    s_hogties[2] = {};
    BeginLoad();
    s_hogties[2].refID = 99;
    OnPostLoad(false);
    assert(s_hogties[1].refID == 1 && s_hogties[1].mode == HogtieMode::Carried && !s_hogties[1].bones.stale);
    assert(s_hogties[2].refID == 2 && s_hogties[2].bootRefID == 3 && s_hogties[2].priorLife == kLifeRestrained);
    BeginLoad();
    s_hogties[1] = {};
    s_hogties[2] = {};
    OnPostLoad(true);
    OnPostLoad(false);
    assert(!s_hogties[1].refID && !s_hogties[2].refID);

    auto stow = [&] {
        resolved = &npc;
        npc.lifeState = Actor::kLifeState_Restrained;
        s_hogties[2].refID = 2;
        s_hogties[2].mode = HogtieMode::InBoot;
        s_hogties[2].bootRefID = 3;
    };
    Actor other{};
    stow();
    swapDuringRelease = &other;
    OnVehicleDestroyed(3, true);
    assert(!deaths && other.lifeState == Actor::kLifeState_Restrained);
    swapDuringRelease = nullptr;
    stow();
    npc.essential = true;
    OnVehicleDestroyed(3, true);
    assert(!deaths && !s_hogties[2].refID && npc.lifeState == Actor::kLifeState_Alive);
    npc.essential = false;
    npc.quest=true;
    stow();
    OnVehicleDestroyed(3,true);
    assert(!deaths && !s_hogties[2].refID && npc.lifeState == Actor::kLifeState_Alive);
    npc.quest=false;
    stow();
    OnVehicleDestroyed(3, true);
    assert(!deaths && !s_hogties[2].refID && npc.lifeState == Actor::kLifeState_Alive);
    TestReleases();
    RoundTrips();
}
"""

with tempfile.TemporaryDirectory() as folder:
    path = Path(folder)
    (path / "fixture.cpp").write_text(fixture)
    for flags in (["-O2"], ["-O1", "-fsanitize=address,undefined", "-no-pie"]):
        subprocess.run(["g++", "-std=c++17", "-Wno-multichar", *flags, "-I", str(ROOT), str(path / "fixture.cpp"),
                        "-o", str(path / "test")], check=True)
        subprocess.run([str(path / "test")], check=True)
print("PASS lasso child filter, lead and catch reload, protected escape, cell identity, carry ownership, range, 10000 save/rollback trials and death reentry")
