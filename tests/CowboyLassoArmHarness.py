"""Run the lasso pose and rider arm solver against animated third-person shoulder positions."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
visuals = (root / "drivables/CowboyLassoVisuals.cpp").read_text()
rider = (root / "drivables/RiderAnim.cpp").read_text()
scene = (root / "tests/BoardingHarness.cpp").read_text().split("constexpr unsigned kFormType_TESObjectREFR")[0]


def section(source, first, last):
    start = source.index(first)
    return source[start:source.index(last, start)]


code = scene.replace("NiMatrix33() = default;", "NiMatrix33() = default; operator const float*() const { return &cr[0][0]; }")
code += r"""
#include "drivables/CowboyLassoPolicy.h"
#include "dynamics/RiderIK.h"
#include "drivables/RiderArmIK.h"
#define __thiscall
struct NiNode : NiAVObject {};
struct PlayerCharacter {
    NiNode root;
    NiVector3 rotation;
    NiNode* node1stPerson = nullptr;
    bool IsThirdPerson() const { return true; }
    NiNode* GetRefNiNode() { return &root; }
};
namespace Drivables {
void ClaimRiderBone(BicycleRider&, NiAVObject*) { assert(false); }
void CommitRiderBone(BicycleRider&, NiAVObject*) { assert(false); }
void UpdateSceneObject(UInt8* raw)
{
    auto* node = (NiAVObject*)raw;
    if (node->m_parent)
        ThisCall<NiTransform*>(0x62C250, &node->m_parent->m_transformWorld, &node->m_transformWorld, &node->m_transformLocal);
    else
        node->m_transformWorld = node->m_transformLocal;
    for (auto* child : node->children) UpdateSceneObject((UInt8*)child);
}
void NativeMultiply(NiMatrix33* a, NiMatrix33* out, NiMatrix33* b)
{
    NiMatrix33 product = *a;
    product.MultiplyMatrices(*b);
    *out = product;
}
const auto kAddr_MatrixMultiply = &NativeMultiply;
"""
code += section(rider, "static NiVector3 VectorSub(", "static bool BicycleRiderNodesReady(")
code += section(rider, "static RiderIK::Vec3 ToIK(", "//elbows on upright bars")
code += r"""
namespace CowboyLassoVisuals {
NiAVObject* LookupChild(NiAVObject* root, const char* name)
{
    auto key = NiFixedString::Intern(name);
    return root->GetObjectByName(&key);
}
"""
code += section(visuals, "static float s_armBlend", "static NiAVObject* LookupChild")
code += section(visuals, "static bool FiniteVec(", "static void RefreshSubtreeBounds(")
code += section(visuals, "struct Trunk {", "void ApplyPlayerActionPose(")
code += section(visuals, "using LocalVec =", "static bool SoundFilePresent")
code += r"""
}
}
using namespace Drivables;
using namespace Drivables::CowboyLassoVisuals;
using Phase = CowboyLassoPolicy::Phase;

struct Pose {
    NiVector3 right, left, neck, hips;
};

int main()
{
    //vanilla standing dimensions and frame zero of sneakmtfastforward and sneakmtfastright
    Pose poses[] = {
        {{13.75f,0,100}, {-13.75f,0,100}, {0,0,104}, {0,0,65}},
        {{19.62f,15.27f,95.71f}, {-6.02f,25.12f,94.53f}, {8.38f,24.44f,96.22f}, {0,.66f,67.77f}},
        {{22.14f,10.84f,96.55f}, {1.05f,26.19f,89.79f}, {14.91f,22.97f,93.08f}, {0,.66f,67.77f}}
    };
    unsigned frames = 0, behind = 0, locked = 0, crossed = 0, elbows = 0;
    float worst = 100, longest = 0;
    for (auto pose : poses) for (int hz : {30, 60, 144}) for (bool mounted : {false, true}) {
        PlayerCharacter pc;
        NiAVObject pelvis, neck, spine1, spine2, r, l, re, le, rh, lh;
        auto add = [](NiAVObject& parent, NiAVObject& node, const char* name, NiVector3 pos) {
            parent.children.push_back(&node);
            node.m_parent = &parent;
            node.name = name;
            node.LocalTranslate() = pos;
        };
        add(pc.root, pelvis, "Bip01 Pelvis", pose.hips);
        add(pelvis, spine1, "Bip01 Spine1", {0,0,10});
        add(spine1, spine2, "Bip01 Spine2", {0,0,10});
        auto local = [&](NiVector3 p) { return VectorSub(VectorSub(p, pose.hips), {0,0,20}); };
        add(spine2, neck, "Bip01 Neck", local(pose.neck));
        add(spine2, r, "Bip01 R UpperArm", local(pose.right));
        add(spine2, l, "Bip01 L UpperArm", local(pose.left));
        add(r, re, "Bip01 R Forearm", {0,0,-17.37f});
        add(l, le, "Bip01 L Forearm", {0,0,-17.37f});
        add(re, rh, "Bip01 R Hand", {0,18.13f,0});
        add(le, lh, "Bip01 L Hand", {0,18.13f,0});
        float dt = 1.f / hz;
        NiVector3 previous;
        float maxCatchStep = 0;
        for (int i = -hz; i < 25 * hz; ++i) {
            for (auto* bone : {&spine1, &spine2, &r, &l, &re, &le}) bone->LocalRotate() = {};
            UpdateSceneObject((UInt8*)&pc.root);
            float t = i * dt;
            NiVector3 target = {300 * sinf(2*t), 300 * cosf(2*t), 90 + 240 * sinf(3*t)};
            bool hauling = (i / hz) % 2 == 1;
            Phase phase = t < -.8f ? Phase::Charging : t < -.4f ? Phase::Flying : t < 24 ? Phase::CaughtRagdoll
                : t < 24.4f ? Phase::Retracting : Phase::Idle;
            bool riding = t < -.2f ? !mounted : mounted;
            ApplyArmIK(&pc, phase, 0, 0, -1, hauling, hauling && i % (hz/2) == 0, target, riding, dt, false, {}, {}, {}, {});
            if (riding) {
                for (auto* bone : {&l, &le, &lh}) {
                    NiMatrix33 identity;
                    assert(!memcmp(&bone->LocalRotate(), &identity, sizeof(identity)));
                }
            }
            if (t >= -.4f && t < -.25f) {
                float change = VectorLength(VectorSub(rh.WorldTranslate(), previous));
                if (change > maxCatchStep) maxCatchStep = change;
            }
            previous = rh.WorldTranslate();
            if (i < 0 || i >= 24*hz) continue;
            NiVector3 side, front;
            assert(NormalizeVec(VectorSub(r.WorldTranslate(), l.WorldTranslate()), side));
            assert(NormalizeVec(CrossVec(VectorSub(neck.WorldTranslate(), pelvis.WorldTranslate()), side), front));
            NiVector3 mid = VectorAddScaled(l.WorldTranslate(), VectorSub(r.WorldTranslate(), l.WorldTranslate()), .5f);
            auto check = [&](NiAVObject& upper, NiAVObject& fore, NiAVObject& hand, float sign) {
                auto delta = VectorSub(hand.WorldTranslate(), upper.WorldTranslate());
                float forward = DotVec(delta, front), length = VectorLength(delta);
                assert(FiniteVec(delta) && FiniteVec(fore.WorldTranslate()));
                if (forward < 0) ++behind;
                if (length > 34) ++locked;
                if (DotVec(VectorSub(fore.WorldTranslate(), mid), side) * sign < 8) ++elbows;
                if (forward < worst) worst = forward;
                if (length > longest) longest = length;
            };
            check(r, re, rh, 1);
            if (!mounted) {
                check(l, le, lh, -1);
                if (DotVec(VectorSub(rh.WorldTranslate(), lh.WorldTranslate()), side) < 3) ++crossed;
            }
            ++frames;
        }
        assert(!s_leftHand.x.live && !s_rightHand.x.live);
        assert(maxCatchStep < 600.f / hz);
    }
    printf("%u frames, behind %u, near lockout %u, crowded wrists %u, elbows inside %u, min forward %.2f, max reach %.2f\n",
        frames, behind, locked, crossed, elbows, worst, longest);
    return behind || locked || crossed || elbows || worst < 8;
}
"""
with TemporaryDirectory() as tmp:
    binary = Path(tmp) / "arms"
    subprocess.run(["g++", "-std=c++20", "-O2", "-I", str(root), "-I", str(root / "tests"),
                    "-x", "c++", "-", "-o", str(binary)], input=code, text=True, check=True)
    subprocess.run([binary], check=True)
