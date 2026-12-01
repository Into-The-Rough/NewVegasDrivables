#!/usr/bin/env python3
"""Compare the complete vehicle-node owner against frozen production bodies.

Native x86 runs retain raw offsets and verify lookup/virtual-call ABI adapters.
Host runs translate only the two raw reference/render pointers to typed reads;
their pointer width differs from the engine. Native scene traversal, splicing,
profile lookup and mudguard publication are recorded boundaries, not emulated
engine internals. No arbitrary script callbacks are invented at these calls.
"""
from pathlib import Path
import argparse
import re
import subprocess

from HookIntegrityHarness import block, compile_run

ROOT = Path(__file__).resolve().parents[1]
BASE = "7f7e8536"
MARKERS = (
    "void UpdateSceneObject(", "NiVector3 WorldDeltaToLocal(",
    "UInt8* GetVehicleNode(", "static void Mat3Mul(",
    "void ApplyChassisLeanImpl(", "void AddWorldUpOffset(",
    "void SetNodeAxisRot(", "void SetNodeScale(",
    "static NiAVObject* FindNodeExact(", "UInt8* FindWheelNode(",
    "UInt8* NodeLean(",
)


def source(native):
    baseline = subprocess.check_output(
        ["git", "show", BASE + ":Drivables.cpp"], cwd=ROOT, text=True
    )
    before = "static NiUpdateData s_niUpdateData;\n"
    before += "\n".join(block(baseline, marker) for marker in MARKERS)
    if not native:
        replacements = {
            "*(UInt8**)((UInt8*)veh + 0x64)": "(UInt8*)veh->renderState",
            "*(UInt8**)(hrs + 0x14)": "(UInt8*)((RenderState*)hrs)->rootNode",
            "*(UInt8**)(rs + 0x14)": "(UInt8*)((RenderState*)rs)->rootNode",
        }
        for old, new in replacements.items():
            assert old in before
            before = before.replace(old, new)
    candidate = (ROOT / "drivables/VehicleNodes.cpp").read_text()
    assert "CoreState" not in candidate
    assert candidate.count("GetRefNiNode()") == 2
    assert "s_niUpdateData" in candidate
    assert "static void Mat3Mul(" in candidate
    for name in ("UpdateSceneObject", "WorldDeltaToLocal", "GetVehicleNode",
                 "ApplyChassisLeanImpl", "AddWorldUpOffset", "SetNodeAxisRot",
                 "SetNodeScale", "FindNodeExact", "FindWheelNode", "NodeLean"):
        assert re.search(r"\b" + name + r"\s*\(", candidate), name
    candidate = "\n".join(line for line in candidate.splitlines()
                          if not line.startswith("#include"))
    candidate, count = re.subn(
        r"namespace Drivables\s*\{",
        "namespace After {\nusing namespace Fixture;", candidate, count=1)
    assert count == 1
    return "namespace Before {\nusing namespace Fixture;\n" + before + "\n}\n" + candidate


PREFIX = r'''
#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <vector>
#include <xmmintrin.h>
#ifdef _MSC_VER
using UInt32 = unsigned long;
static_assert(sizeof(UInt32) == 4);
#else
using UInt32 = std::uint32_t;
#define __cdecl
#define __thiscall
#endif
using UInt8 = std::uint8_t;
using UInt16 = std::uint16_t;
struct NiVector3 {
    float x = 0, y = 0, z = 0;
    NiVector3() = default;
    NiVector3(float a, float b, float c) : x(a), y(b), z(c) {}
};
struct NiMatrix33 { float cr[3][3]{}; };
struct NiTransform { NiMatrix33 rotate; NiVector3 translate; float scale = 1; };
struct NiUpdateData {
    float timePassed;
    bool updateControllers, isMultiThreaded;
    UInt8 byte06;
    bool updateGeomorphs, updateShadowScene;
    UInt8 pad09[3];
    NiUpdateData() { std::memset(this, 0, sizeof(*this)); }
};
static_assert(sizeof(NiUpdateData) == 0xC);
static_assert(offsetof(NiUpdateData, updateControllers) == 4);
struct NiAVObject;
struct NiNode;
namespace Fixture {
NiNode* GetNode(NiAVObject*);
const char* GetName(NiAVObject*);
void Publish(NiAVObject*, const NiUpdateData&, UInt32);
}
#pragma pack(push, 4)
struct NiAVObject {
    VIRTUAL_SLOTS
    UInt8 beforeParent[0x18 - sizeof(void*)]{};
    NiNode* m_parent = nullptr;
    UInt8 beforeLocal[0x34 - 0x18 - sizeof(void*)]{};
    NiTransform m_transformLocal;
    NiTransform m_transformWorld;
    const char* GetName() { return Fixture::GetName(this); }
};
struct Children {
    std::uint32_t vtable = 0;
    NiAVObject** data = nullptr;
    UInt16 capacity = 0, firstFreeEntry = 0, numObjs = 0, growSize = 0;
};
struct alignas(16) NiNode : NiAVObject { Children m_children; };
struct RenderState {
#ifdef _MSC_VER
    UInt8 prefix[0x14]{};
#endif
    NiNode* rootNode = nullptr;
};
struct TESForm {
    UInt8 prefix[4]{};
    UInt8 typeID = 0;
    UInt8 pad[7]{};
    UInt32 refID = 0;
};
struct TESObjectREFR : TESForm {
#ifdef _MSC_VER
    UInt8 beforeBase[0x20 - sizeof(TESForm)]{};
#endif
    TESForm* baseForm = nullptr;
#ifdef _MSC_VER
    UInt8 beforeRender[0x64 - 0x20 - sizeof(void*)]{};
#endif
    RenderState* renderState = nullptr;
    NiNode* GetRefNiNode() const { return renderState ? renderState->rootNode : nullptr; }
};
#pragma pack(pop)
static_assert(offsetof(NiAVObject, m_parent) == 0x18);
static_assert(offsetof(NiAVObject, m_transformLocal) == 0x34);
static_assert(offsetof(NiAVObject, m_transformWorld) == 0x68);
static_assert(offsetof(NiTransform, translate) == 0x24);
static_assert(offsetof(NiTransform, scale) == 0x30);
static_assert(offsetof(NiNode, m_children) + offsetof(Children, data) == 0xA0);
#ifdef _MSC_VER
static_assert(offsetof(NiNode, m_children) + offsetof(Children, firstFreeEntry) == 0xA6);
static_assert(offsetof(TESObjectREFR, renderState) == 0x64);
static_assert(offsetof(RenderState, rootNode) == 0x14);
static_assert(offsetof(TESForm, refID) == 0xC);
#endif
namespace Fixture {
constexpr UInt8 kFormType_TESObjectREFR = 0x3A;
struct Config { bool oneBody = false; };
NiNode objects[12];
NiAVObject* children[12][8]{};
bool isNode[12]{};
const char* names[12]{};
TESObjectREFR refs[4];
RenderState renders[4];
TESForm forms[4];
Config configs[4];
bool profilePresent[4]{}, hull[4]{}, lookupPresent[4]{};
UInt32 hullID[4]{};
std::vector<std::uint32_t> trace;
int paletteResult = -2, spliceResult = 5, rotResult = 1, baseResult = 2;
unsigned updates = 0, syncs = 0, logs = 0;
std::uint32_t Bits(float value)
{
    std::uint32_t result;
    std::memcpy(&result, &value, sizeof(result));
    return result;
}
unsigned ID(const NiAVObject* object)
{
    if (!object) return 0;
    for (unsigned i = 0; i < 12; ++i) if (object == &objects[i]) return i + 1;
    assert(false); return 0;
}
NiNode* GetNode(NiAVObject* object)
{
    unsigned id = ID(object);
    trace.insert(trace.end(), {20, id});
    return id && isNode[id - 1] ? static_cast<NiNode*>(object) : nullptr;
}
const char* GetName(NiAVObject* object)
{
    unsigned id = ID(object);
    trace.insert(trace.end(), {21, id});
    return id ? names[id - 1] : nullptr;
}
void TransformTrace(const NiTransform& transform)
{
    for (const auto& row : transform.rotate.cr) for (float value : row) trace.push_back(Bits(value));
    trace.insert(trace.end(), {Bits(transform.translate.x), Bits(transform.translate.y),
                              Bits(transform.translate.z), Bits(transform.scale)});
}
void Publish(NiAVObject* object, const NiUpdateData& update, UInt32 flags)
{
    const UInt8* bytes = reinterpret_cast<const UInt8*>(&update);
    for (unsigned i = 0; i < sizeof(update); ++i) assert(bytes[i] == 0);
    assert(flags == 0 && trace.size() >= 2);
    assert(trace[trace.size() - 2] == 1 && trace.back() == ID(object));
    trace.insert(trace.end(), {2, ID(object)});
    TransformTrace(object->m_transformLocal);
    ++updates;
}
namespace MotorcycleMudguard {
void Sync(NiAVObject* object)
{
    ++syncs;
    trace.insert(trace.end(), {1, ID(object)});
}
}
int RefIndex(UInt32 id) { return id >= 100 && id < 104 ? int(id - 100) : -1; }
namespace OneBody {
bool IsHull(UInt32 id)
{
    trace.insert(trace.end(), {30, std::uint32_t(id)});
    int index = RefIndex(id); return index >= 0 && hull[index];
}
UInt32 HullFor(UInt32 id)
{
    trace.insert(trace.end(), {31, std::uint32_t(id)});
    int index = RefIndex(id); return index >= 0 ? hullID[index] : 0;
}
}
Config* ProfileForForm(UInt32 id)
{
    trace.insert(trace.end(), {32, std::uint32_t(id)});
    int index = id >= 200 && id < 204 ? int(id - 200) : -1;
    return index >= 0 && profilePresent[index] ? &configs[index] : nullptr;
}
TESForm* __cdecl LookupForm(UInt32 id)
{
    trace.insert(trace.end(), {33, std::uint32_t(id)});
    int index = RefIndex(id); return index >= 0 && lookupPresent[index] ? &refs[index] : nullptr;
}
NiAVObject* LookupRecursive(NiAVObject* root, const char* name)
{
    if (!root || !name) return nullptr;
    unsigned index = ID(root) - 1;
    if (names[index] && !std::strcmp(names[index], name)) return root;
    if (isNode[index])
        for (UInt16 i = 0; i < objects[index].m_children.firstFreeEntry; ++i)
            if (NiAVObject* found = LookupRecursive(objects[index].m_children.data[i], name)) return found;
    return nullptr;
}
UInt8* __cdecl EngineLookup(UInt8* root, const char* name)
{
    unsigned code = !name ? 0 : !std::strcmp(name, "RotControl") ? 1
        : !std::strcmp(name, "Base") ? 2 : !std::strcmp(name, "WheelFL") ? 3 : 4;
    trace.insert(trace.end(), {3, ID(reinterpret_cast<NiAVObject*>(root)), code});
    if (!root || !name) return nullptr;
    int result = code == 1 ? rotResult : code == 2 ? baseResult : paletteResult;
    if (result == -2) return reinterpret_cast<UInt8*>(LookupRecursive(reinterpret_cast<NiAVObject*>(root), name));
    return result < 0 ? nullptr : reinterpret_cast<UInt8*>(&objects[result]);
}
const std::uintptr_t kAddr_GetObjectByName = reinterpret_cast<std::uintptr_t>(&EngineLookup);
UInt8* SpliceNode(UInt8* root, const char* boneName, const char* ownName)
{
    assert(root && !std::strcmp(boneName, "Bip01") && !std::strcmp(ownName, "##DrvLean"));
    trace.insert(trace.end(), {4, ID(reinterpret_cast<NiAVObject*>(root))});
    return spliceResult < 0 ? nullptr : reinterpret_cast<UInt8*>(&objects[spliceResult]);
}
void Log(const char* format, const char* name)
{
    assert(!std::strcmp(format, "tyre: %s only found by node walk"));
    assert(!std::strcmp(name, "WheelFL"));
    ++logs; trace.push_back(5);
}
void Identity(NiMatrix33& matrix)
{
    for (unsigned row = 0; row < 3; ++row)
        for (unsigned col = 0; col < 3; ++col) matrix.cr[row][col] = row == col ? 1.0f : 0.0f;
}
void Reset()
{
    trace.clear(); updates = syncs = logs = 0;
    paletteResult = -2; spliceResult = 5; rotResult = 1; baseResult = 2;
    for (unsigned i = 0; i < 12; ++i) {
        objects[i].m_parent = nullptr;
        objects[i].m_transformLocal = {}; objects[i].m_transformWorld = {};
        Identity(objects[i].m_transformLocal.rotate); Identity(objects[i].m_transformWorld.rotate);
        objects[i].m_transformLocal.translate = {float(i + 1), -float(i + 2), float(i + 3)};
        objects[i].m_children = {};
        objects[i].m_children.data = children[i];
        for (auto& child : children[i]) child = nullptr;
        names[i] = nullptr; isNode[i] = true;
    }
    names[0] = "Root"; names[1] = "RotControl"; names[2] = "Base";
    names[3] = "WheelFL"; names[4] = "WheelFL"; names[5] = "##DrvLean"; names[6] = "Bip01";
    isNode[3] = false;
    objects[0].m_children.firstFreeEntry = 5;
    children[0][0] = &objects[1]; children[0][1] = nullptr; children[0][2] = &objects[3];
    children[0][3] = &objects[4]; children[0][4] = &objects[2];
    objects[5].m_children.firstFreeEntry = 1; children[5][0] = &objects[6];
    for (unsigned i = 1; i <= 4; ++i) objects[i].m_parent = &objects[0];
    for (unsigned i = 0; i < 4; ++i) {
        refs[i] = {}; renders[i] = {}; forms[i] = {}; configs[i] = {};
        refs[i].typeID = kFormType_TESObjectREFR; refs[i].refID = 100 + i;
        forms[i].refID = 200 + i; refs[i].baseForm = &forms[i];
        renders[i].rootNode = &objects[i ? 7 + i : 0]; refs[i].renderState = &renders[i];
        profilePresent[i] = true; hull[i] = false; lookupPresent[i] = true; hullID[i] = 0;
    }
}
std::vector<std::uint32_t> Snapshot(UInt8* result = nullptr)
{
    std::vector<std::uint32_t> saved = trace;
    trace.clear();
    trace.insert(trace.end(), {ID(reinterpret_cast<NiAVObject*>(result)), updates, syncs, logs});
    for (auto& object : objects) {
        TransformTrace(object.m_transformLocal); TransformTrace(object.m_transformWorld);
        trace.push_back(ID(object.m_parent));
    }
    trace.insert(trace.end(), saved.begin(), saved.end());
    return trace;
}
}
'''

CASES = r'''
struct Owner {
    void (*update)(UInt8*);
    NiVector3 (*world)(NiAVObject*, const NiVector3&);
    UInt8* (*root)(TESObjectREFR*);
    void (*multiply)(const float*, const float*, float*);
    void (*chassis)(TESObjectREFR*, float, float, float);
    void (*up)(UInt8*, float);
    void (*axis)(UInt8*, const char*, int, float);
    void (*scale)(UInt8*, const char*, float);
    UInt8* (*wheel)(UInt8*, const char*);
    UInt8* (*lean)(UInt8*, float, float, float, float, float);
};
#define OWNER(space) Owner{space::UpdateSceneObject, space::WorldDeltaToLocal, space::GetVehicleNode, \
    space::Mat3Mul, space::ApplyChassisLeanImpl, space::AddWorldUpOffset, space::SetNodeAxisRot, \
    space::SetNodeScale, space::FindWheelNode, space::NodeLean}
const Owner before = OWNER(Before), after = OWNER(After);
using namespace Fixture;
UInt8* Bytes(unsigned index) { return reinterpret_cast<UInt8*>(&objects[index]); }
float Value(unsigned index)
{
    const float values[] = {0, -0.0f, 1, -1, .000999f, -.000999f, .001f, -.001f,
        2.25f, -3.25f, 1e-20f, -1e-20f,
        std::numeric_limits<float>::infinity(), -std::numeric_limits<float>::infinity(),
        std::numeric_limits<float>::quiet_NaN()};
    return values[index % 15];
}
std::vector<std::uint32_t> Run(const Owner& owner, unsigned operation, unsigned variant)
{
    Reset();
    UInt8* result = nullptr;
    if (operation == 0) {
        owner.update(variant == 0 ? nullptr : Bytes(variant == 1 ? 0 : 3));
        assert(syncs == 1 && updates == unsigned(variant != 0));
    } else if (operation == 1) {
        auto& transform = objects[0].m_transformWorld;
        transform.scale = Value(variant);
        for (unsigned r = 0; r < 3; ++r)
            for (unsigned c = 0; c < 3; ++c) transform.rotate.cr[r][c] = float(int((variant + r * 7 + c * 13) % 19) - 9) / 3;
        NiVector3 value = owner.world(&objects[0], {2.5f, -3.75f, .125f});
        trace.insert(trace.end(), {Bits(value.x), Bits(value.y), Bits(value.z)});
        assert(!syncs && !updates);
    } else if (operation == 2) {
        TESObjectREFR* vehicle = &refs[0];
        if (variant == 0) vehicle = nullptr;
        if (variant >= 1 && variant <= 3) hull[0] = true;
        if (variant == 2 || variant == 5) refs[0].renderState = nullptr;
        if (variant == 3 || variant == 6) renders[0].rootNode = nullptr;
        if (variant == 4) refs[0].baseForm = nullptr;
        if (variant == 7) profilePresent[0] = false;
        if (variant >= 8) configs[0].oneBody = true;
        if (variant >= 9) hullID[0] = 101;
        if (variant == 9) lookupPresent[1] = false;
        if (variant == 10) refs[1].typeID = 0x3B;
        if (variant >= 11) hull[1] = true;
        if (variant == 12) refs[1].renderState = nullptr;
        if (variant == 13) renders[1].rootNode = nullptr;
        if (variant == 14) {
            hull[1] = false; configs[1].oneBody = true; hullID[1] = 102; hull[2] = true;
        }
        result = owner.root(vehicle);
        unsigned expected = variant == 0 || variant == 2 || variant == 3 || variant == 5 || variant == 6 ? 0
            : variant == 11 ? 9 : variant == 14 ? 10 : 1;
        assert(ID(reinterpret_cast<NiAVObject*>(result)) == expected && !syncs);
    } else if (operation == 3) {
        unsigned gate = variant % 7, value = variant / 7;
        TESObjectREFR* vehicle = &refs[0];
        if (gate == 0) vehicle = nullptr;
        if (gate == 1) refs[0].renderState = nullptr;
        if (gate == 2) spliceResult = -1;
        if (gate == 3) objects[5].m_children.data = nullptr;
        if (gate == 4 || gate == 5) children[5][0] = nullptr;
        if (gate == 5) { children[5][1] = &objects[6]; objects[5].m_children.firstFreeEntry = 2; }
        owner.chassis(vehicle, Value(value), Value(value + 3), Value(value + 6));
        assert(updates == unsigned(gate == 6));
    } else if (operation == 4) {
        unsigned gate = variant % 3, value = variant / 3;
        if (gate == 1) objects[1].m_parent = nullptr;
        objects[0].m_transformWorld.scale = Value(value);
        objects[0].m_transformWorld.rotate.cr[0][2] = .3f;
        objects[0].m_transformWorld.rotate.cr[1][2] = -.4f;
        owner.up(gate == 0 ? nullptr : Bytes(1), Value(value + 1));
        assert(updates == unsigned(gate == 2));
    } else if (operation == 5) {
        const int axes[] = {-100, 0, 1, 2, 7, 0x7FFFFFFF};
        unsigned gate = variant % 3, axis = (variant / 3) % 6, value = variant / 18;
        if (gate == 1) paletteResult = -1;
        else paletteResult = 4;
        owner.axis(gate == 0 ? nullptr : Bytes(0), "WheelFL", axes[axis], Value(value));
        assert(updates == unsigned(gate == 2));
    } else if (operation == 6) {
        unsigned gate = variant % 3, value = variant / 3;
        paletteResult = gate == 1 ? -1 : 4;
        owner.scale(gate == 0 ? nullptr : Bytes(0), "WheelFL", Value(value));
        assert(updates == unsigned(gate == 2));
        if (gate == 2) assert(Bits(objects[4].m_transformLocal.scale) == Bits(Value(value)));
    } else if (operation == 7) {
        UInt8* root = Bytes(0);
        unsigned expected = 5, expectedLogs = 0;
        if (variant == 0) { root = nullptr; expected = 0; }
        if (variant == 1) { paletteResult = 8; expected = 9; }
        if (variant == 2) paletteResult = 3;
        if (variant == 3) { paletteResult = -1; expectedLogs = 1; }
        if (variant == 4) { names[4] = "wheelfl"; expected = 4; }
        if (variant == 5) { names[4] = "wheelfl"; paletteResult = -1; expected = 0; }
        if (variant == 6) { objects[0].m_children.firstFreeEntry = 3; expected = 4; }
        if (variant == 7) {
            names[4] = nullptr; paletteResult = -1; expected = 0;
            children[3][0] = &objects[8]; objects[3].m_children.firstFreeEntry = 1; names[8] = "WheelFL";
        }
        if (variant == 8) {
            paletteResult = -1; children[0][3] = nullptr; children[0][5] = &objects[4];
            objects[0].m_children.firstFreeEntry = 6; expectedLogs = 1;
        }
        if (variant == 9) { names[0] = "WheelFL"; expected = 1; }
        result = owner.wheel(root, "WheelFL");
        assert(ID(reinterpret_cast<NiAVObject*>(result)) == expected && logs == expectedLogs);
    } else if (operation == 8) {
        unsigned gate = variant % 5, value = variant / 5;
        if (gate == 1 || gate == 3) rotResult = -1;
        if (gate == 2 || gate == 3) baseResult = -1;
        result = owner.lean(gate == 4 ? nullptr : Bytes(0),
            Value(value), Value(value + 1), Value(value + 2), Value(value + 3), Value(value + 4));
        assert(ID(reinterpret_cast<NiAVObject*>(result)) == (gate == 0 || gate == 2 ? 2u : 0u));
        assert(updates == (gate == 0 ? 2u : gate == 1 || gate == 2 ? 1u : 0u));
        if (gate == 0 || gate == 1) {
            assert(Bits(objects[2].m_transformLocal.translate.x) == Bits(Value(value + 3)));
            assert(Bits(objects[2].m_transformLocal.translate.y) == Bits(Value(value + 4)));
            assert(Bits(objects[2].m_transformLocal.translate.z) == Bits(Value(value + 2)));
        }
    } else if (operation == 9) {
        float a[9], b[9], out[9];
        for (unsigned i = 0; i < 9; ++i) {
            a[i] = Value(variant + i * 3);
            b[i] = Value(variant * 7 + i * 2);
        }
        owner.multiply(a, b, out);
        for (float value : out) trace.push_back(Bits(value));
    } else assert(false);
    return Snapshot(result);
}
int main()
{
    const unsigned counts[] = {3, 180, 15, 105, 45, 270, 45, 10, 75, 240};
    unsigned cases = 0;
    unsigned savedCSR = _mm_getcsr();
    for (unsigned flush : {0u, 0x8040u}) {
        _mm_setcsr((savedCSR & ~0x8040u) | flush);
        for (unsigned operation = 0; operation < 10; ++operation) {
            for (unsigned variant = 0; variant < counts[operation]; ++variant) {
                const auto expected = Run(before, operation, variant);
                const auto actual = Run(after, operation, variant);
                if (expected != actual) {
                    std::fprintf(stderr, "scene mismatch operation %u variant %u ftz %u\n", operation, variant, flush);
                    return 1;
                }
                ++cases;
            }
        }
    }
    _mm_setcsr(savedCSR);
    std::printf("vehicle nodes: %u complete-owner differential cases; exact transform bits, lookup choice, publication order and zero update flags PASS\n", cases);
    std::puts("native layouts/ABI adapters checked; engine graph traversal, splicing and mudguard internals remain external boundaries");
}
'''


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--native", action="store_true")
    args = parser.parse_args()
    slots = []
    for slot in range(42):
        if slot == 3:
            slots.append("virtual NiNode* __thiscall GetNiNode() { return Fixture::GetNode(this); }")
        elif slot == 41:
            slots.append("virtual void __thiscall UpdateDownwardPass(const NiUpdateData& update, UInt32 flags) { Fixture::Publish(this, update, flags); }")
        else:
            slots.append(f"virtual void __thiscall Slot{slot}() {{}}")
    code = PREFIX.replace("VIRTUAL_SLOTS", "\n".join(slots)) + source(args.native) + CASES
    for mode, output in compile_run(
            code, ROOT / "build/vehicle_nodes_tests", "vehicle_nodes", args.native).items():
        print(mode + ":\n" + output.decode().strip())


if __name__ == "__main__":
    main()
