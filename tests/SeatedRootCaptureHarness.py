#!/usr/bin/env python3
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / "drivables/RiderAnim.cpp").read_text()
start = source.index("\t\tif (nonAccum && s_seatedRiderRootRefValid)")
end = source.index("\t\tUpdateSceneObject", start)
body = source[start:end]
pose_source = (ROOT / "drivables/SeatedRootPose.cpp").read_text()
pose = pose_source[pose_source.index("namespace Drivables::SeatedRootPose"): ]
fixture = r'''
#include <cassert>
#include <cstdio>
#include <cstring>
#include <limits>
#include "dynamics/RiderAlignment.h"
using UInt32 = unsigned;
constexpr UInt32 kVtbl_NiTransformInterpolator = 0x1097314;
struct Vec { float x=0,y=0,z=0; };
struct Quat { float w=1,x=0,y=0,z=0; };
struct NiMatrix33 {
    float cr[3][3];
    NiMatrix33(const Quat& q=Quat{}) {
        cr[0][0]=1-2*(q.y*q.y+q.z*q.z); cr[0][1]=2*(q.x*q.y-q.w*q.z); cr[0][2]=2*(q.x*q.z+q.w*q.y);
        cr[1][0]=2*(q.x*q.y+q.w*q.z); cr[1][1]=1-2*(q.x*q.x+q.z*q.z); cr[1][2]=2*(q.y*q.z-q.w*q.x);
        cr[2][0]=2*(q.x*q.z-q.w*q.y); cr[2][1]=2*(q.y*q.z+q.w*q.x); cr[2][2]=1-2*(q.x*q.x+q.y*q.y);
    }
};
struct Transform { Vec translate; NiMatrix33 rotate; };
struct NiAVObject { Transform m_transformLocal; };
using Node = NiAVObject;
using NiVector3 = Vec;
struct NiTransformInterpolator { UInt32 vtbl=kVtbl_NiTransformInterpolator; struct { Vec translate; Quat rotate; } transformValue; };
struct Item { void* interpolator; float normalizedWeight; };
struct Blend { Item* interpArray; unsigned arraySize,interpCount; void* singleInterp; };
struct Block { void* interpolator; Blend* blendInterpolator; unsigned blendIdx; };
struct Tag { struct { const char* name; const char* Get() const { return name; } } m_kAVObjectName; };
struct TESIdleForm { unsigned refID; };
struct NiControllerSequence {
    enum { kState_Animating=1, kState_EaseIn=2 };
    int state=kState_Animating;
    unsigned numControlledBlocks=1;
    Block* controlledBlocks=nullptr;
    Tag* idTags=nullptr;
};
using BSAnimGroupSequence = NiControllerSequence;
POSE
namespace SeatedRootPose = Drivables::SeatedRootPose;
struct AnimIdle { TESIdleForm* idleForm; BSAnimGroupSequence* agSequence; };
struct AnimData { AnimIdle* idleAnim; };
struct Process { AnimData* data; AnimData* GetAnimData() { return data; } };
struct Actor { Process* baseProcess; unsigned refID=0x14; };
namespace CarAnim {
struct Rider { bool active=true, transition=true; TESIdleForm* current=nullptr; };
bool Active(const Rider& r) { return r.active; }
bool TransitionActive(const Rider& r) { return r.active && r.transition; }
}
CarAnim::Rider s_carAnim;
bool s_seatedRiderRootRefValid=false, s_seatedRiderIdleActive=true;
constexpr unsigned kFormID_PogoBaseLow = 0xB2A;
unsigned s_seatedRiderIdleFormID=10, s_seatedRiderBaseLow=0xAF3;
Vec s_seatedRiderRootRef;
NiMatrix33 s_seatedRiderRootRefRotation;
void Log(const char*, ...) {}
Actor* s_playerActor=nullptr;
Node s_pivot;
Node* s_seatedRiderVisualPivot=&s_pivot;
unsigned s_neutralized=0;
bool IsPlayerRider(Actor* actor) { return actor && actor==s_playerActor; }
//the stand-in pivot has no overlay nodes below it, so the real walk would touch nothing
namespace RiderOverlayNodes { UInt32 Neutralize(Node* pivot) { assert(pivot==s_seatedRiderVisualPivot); ++s_neutralized; return 0; } }
void Apply(Actor* pc, Node* nonAccum) { unsigned before=s_neutralized; BODY assert(s_neutralized==before+(IsPlayerRider(pc)?1:0)); }
int main() {
    TESIdleForm entry{1}, drive{2}, foreign{3}, generic{10};
    NiTransformInterpolator interpolator;
    interpolator.transformValue.translate.z=36.85f;
    interpolator.transformValue.rotate={0.70710678f,0,0,0.70710678f};
    Item items[]={{&interpolator,1},{nullptr,0}};
    Blend blend{items,2,2,nullptr};
    Block block{&interpolator,&blend,0}; Tag tag{{"Bip01 NonAccum"}};
    BSAnimGroupSequence sequence; sequence.controlledBlocks=&block; sequence.idTags=&tag;
    AnimIdle idle{&entry,&sequence}; AnimData data{&idle}; Process process{&data}; Actor actor{&process}; s_playerActor=&actor;
    Node root; root.m_transformLocal.translate.z=19.4f; root.m_transformLocal.rotate=NiMatrix33(interpolator.transformValue.rotate);
    s_carAnim.current=&entry;
    Apply(&actor,&root);
    assert(!s_seatedRiderRootRefValid);
    s_carAnim.transition=false; s_carAnim.current=nullptr;
    Apply(&actor,&root);
    assert(!s_seatedRiderRootRefValid);
    s_carAnim.current=&drive;
    Apply(&actor,&root);
    assert(!s_seatedRiderRootRefValid);
    idle.idleForm=&foreign; Apply(&actor,&root);
    assert(!s_seatedRiderRootRefValid);
    idle.idleForm=&drive; sequence.state=NiControllerSequence::kState_EaseIn;
    Apply(&actor,&root); assert(!s_seatedRiderRootRefValid);
    sequence.state=NiControllerSequence::kState_Animating;
    root.m_transformLocal.translate.z=34.2f;
    Apply(&actor,&root); assert(!s_seatedRiderRootRefValid);
    root.m_transformLocal.translate.z=36.85f; items[0].normalizedWeight=.928f;
    Apply(&actor,&root); assert(!s_seatedRiderRootRefValid);
    items[0].normalizedWeight=1;
    root.m_transformLocal.rotate=NiMatrix33();
    Apply(&actor,&root); assert(!s_seatedRiderRootRefValid);
    root.m_transformLocal.rotate=NiMatrix33(interpolator.transformValue.rotate);
    items[0].interpolator=nullptr; Apply(&actor,&root); assert(!s_seatedRiderRootRefValid);
    items[0].interpolator=&interpolator;
    block.blendIdx=255; Apply(&actor,&root); assert(!s_seatedRiderRootRefValid); block.blendIdx=0;
    interpolator.vtbl=0; Apply(&actor,&root); assert(!s_seatedRiderRootRefValid);
    interpolator.vtbl=kVtbl_NiTransformInterpolator;
    sequence.numControlledBlocks=257; Apply(&actor,&root); assert(!s_seatedRiderRootRefValid);
    sequence.numControlledBlocks=1;
    tag.m_kAVObjectName.name="Bip01 Pelvis"; Apply(&actor,&root); assert(!s_seatedRiderRootRefValid);
    tag.m_kAVObjectName.name="Bip01 NonAccum";
    sequence.idTags=nullptr; Apply(&actor,&root); assert(!s_seatedRiderRootRefValid); sequence.idTags=&tag;
    sequence.controlledBlocks=nullptr; Apply(&actor,&root); assert(!s_seatedRiderRootRefValid); sequence.controlledBlocks=&block;
    interpolator.transformValue.translate.z=-std::numeric_limits<float>::max();
    Apply(&actor,&root); assert(!s_seatedRiderRootRefValid);
    interpolator.transformValue.translate.z=std::numeric_limits<float>::quiet_NaN();
    Apply(&actor,&root); assert(!s_seatedRiderRootRefValid);
    interpolator.transformValue.translate.z=36.85f;
    interpolator.transformValue.rotate.w=std::numeric_limits<float>::quiet_NaN();
    Apply(&actor,&root); assert(!s_seatedRiderRootRefValid);
    interpolator.transformValue.rotate.w=.70710678f;
    blend.interpCount=1; blend.singleInterp=&interpolator; items[0].normalizedWeight=0;
    Apply(&actor,&root);
    assert(s_seatedRiderRootRefValid && s_seatedRiderRootRef.z==36.85f);
    idle.idleForm=&foreign; root.m_transformLocal.translate.z=60; root.m_transformLocal.rotate=NiMatrix33();
    Apply(&actor,&root);
    assert(root.m_transformLocal.translate.z==36.85f && root.m_transformLocal.rotate.cr[1][0]>.999f);
    s_seatedRiderRootRefValid=false; s_carAnim.active=false;
    Apply(&actor,&root); assert(!s_seatedRiderRootRefValid);
    idle.idleForm=&generic;
    blend.interpCount=2; blend.singleInterp=nullptr; items[0].normalizedWeight=.72f;
    root.m_transformLocal.translate.z=26.7f;
    Apply(&actor,&root); assert(!s_seatedRiderRootRefValid);
    items[0].normalizedWeight=1;
    Apply(&actor,&root);
    assert(s_seatedRiderRootRefValid && s_seatedRiderRootRef.z==36.85f && root.m_transformLocal.translate.z==36.85f);
    s_seatedRiderRootRefValid=false; items[0].normalizedWeight=0;
    root.m_transformLocal.translate.z=66.3f;
    Apply(&actor,&root); assert(s_seatedRiderRootRefValid && s_seatedRiderRootRef.z==66.3f);
    s_seatedRiderRootRefValid=false; s_seatedRiderBaseLow=kFormID_PogoBaseLow;
    interpolator.transformValue.translate.z=50.332f;
    Apply(&actor,&root); assert(!s_seatedRiderRootRefValid);
    items[0].normalizedWeight=.72f;
    Apply(&actor,&root); assert(!s_seatedRiderRootRefValid);
    items[0].normalizedWeight=1;
    Apply(&actor,&root);
    assert(s_seatedRiderRootRefValid && root.m_transformLocal.translate.z==50.332f);
    items[0].normalizedWeight=0; root.m_transformLocal.translate.z=66.3f;
    Apply(&actor,&root); assert(root.m_transformLocal.translate.z==50.332f);
    s_seatedRiderRootRefValid=false; data.idleAnim=nullptr;
    Apply(&actor,&root); assert(!s_seatedRiderRootRefValid);
    process.data=nullptr; Apply(&actor,&root); assert(!s_seatedRiderRootRefValid);
    actor.baseProcess=nullptr; Apply(&actor,&root); Apply(&actor,nullptr);
    assert(!s_seatedRiderRootRefValid);
    assert(s_neutralized>0);
    std::puts("PASS captured 34.2-unit blended root is rejected; only the owned, fully contributing, evaluated driving pose latches; a generic seat waits for its clip's share of the root to finish and then holds the clip's own root over a displaced bone, a clip out of the root's blend latches the standing root; held poses remain supported");
}
'''
with tempfile.TemporaryDirectory(prefix="seated-root-") as directory:
    cpp = Path(directory) / "capture.cpp"
    exe = Path(directory) / "capture"
    cpp.write_text(fixture.replace("BODY", body).replace("POSE", pose))
    subprocess.run(["g++", "-std=c++17", "-fsanitize=address,undefined", "-g", "-I", str(ROOT), str(cpp), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
