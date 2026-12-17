#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <cstdarg>

#include "drivables/Config.h"

using SInt8 = std::int8_t;
using UInt16 = std::uint16_t;
using Drivables::Config;
static Config road;
constexpr UInt32 kVtbl_hkNormalTriangleShape = 0x10C74EC;
constexpr UInt32 kVtbl_hkpTriangleShape = 0x10C749C;
constexpr UInt32 kVtbl_hkpTriSampledHeightFieldBvTreeShape = 0x10CE404;
constexpr UInt32 kVtbl_hkPackedNiTriStripsShape = 0x10C755C;
constexpr UInt32 kVtbl_hkPackedNiTriStripsData = 0x10C740C;
constexpr UInt32 kVtbl_hkpMoppBvTreeShape = 0x10D0DAC;
constexpr UInt32 kVtbl_hkScaledMoppBvTreeShape = 0x10CA330;

struct hkpShape {
    UInt32 vtable;
    UInt32 Unk_04() {
        return reinterpret_cast<UInt32(__thiscall*)(hkpShape*)>(reinterpret_cast<UInt32*>(vtable)[4])(this);
    }
};
class hkpWorldObject;
struct hkCdBody {
    hkpShape* shape;
    UInt32 shapeKey;
    void* motion;
    hkCdBody* parent;
    const hkCdBody* GetRoot() const {
        auto* root = this;
        while (root->parent) root = root->parent;
        return root;
    }
    hkpWorldObject* GetWorldObj() const {
        return reinterpret_cast<hkpWorldObject*>(reinterpret_cast<std::uintptr_t>(this) - 0x10);
    }
};
struct hkpCollidableHeader : hkCdBody {
    SInt8 ownerOffset;
    UInt8 pad11[7], collisionType, pad19[3];
    UInt32 filterInfo;
};
class hkpWorldObject {
public:
    UInt8 prefix[0x10];
    hkpCollidableHeader cdBody;
};
struct hkpMotion {
    enum {kMotionType_FixedRigid = 5};
    UInt8 prefix[8], type, tail[0x137];
};
class hkpRigidBody : public hkpWorldObject {
public:
    UInt8 gap[0xB0];
    hkpMotion motion;
    UInt8 tail[0x20];
};
static_assert(sizeof(void*) == 4 && sizeof(hkCdBody) == 0x10);
static_assert(offsetof(hkpRigidBody, cdBody) == 0x10);
static_assert(offsetof(hkpCollidableHeader, ownerOffset) == 0x10);
static_assert(offsetof(hkpCollidableHeader, collisionType) == 0x18);
static_assert(offsetof(hkpRigidBody, motion) == 0xE0);
static_assert(offsetof(hkpMotion, type) == 8 && sizeof(hkpRigidBody) == 0x240);

static constexpr UInt32 harnessSites[] = {0xD41654, 0xD41EB6, 0xDACD33};
static int failAfter = -1;
static unsigned logs = 0, ticks = 0;
static DWORD clockValue = 0;
static DWORD HarnessTick() { ++ticks; return clockValue; }
void Log(const char*, ...) { ++logs; }
void __stdcall WriteRelCall(UInt32 address, UInt32 target) {
    *reinterpret_cast<UInt8*>(address) = 0xE8;
    *reinterpret_cast<UInt32*>(address + 1) = target - address - 5;
    if (failAfter >= 0 && address == harnessSites[failAfter])
        *reinterpret_cast<UInt8*>(harnessSites[failAfter + 1]) = 0x90;
}
template<class R, class... Args> R CdeclCall(UInt32 address, Args... args) {
    return reinterpret_cast<R(__cdecl*)(Args...)>(address)(args...);
}
#include "nvse/nvse/SafeWrite.h"
#define GetTickCount HarnessTick
#define SUPPORT_MESH_WELDING_TEST
#include "drivables/SupportMeshWelding.cpp"
#undef GetTickCount

using namespace Drivables::SupportMeshWelding;
using namespace Drivables::SupportMeshWelding::Layout;
static UInt32 target(unsigned site) { return harnessSites[site] + 5 + *reinterpret_cast<SInt32*>(harnessSites[site] + 1); }
static const Process hooks[] = {Hook<0>, Hook<1>, Hook<2>};
static unsigned calls[3] = {}, cases = 0, getters = 0;
static bool expected = false, nested = false, resetting = false, changedBody = false;
static UInt16 expectedWord = 0;
static unsigned currentSite = 0;
static const Input* expectedInput;
static Triangle* expectedTriangle;
static UInt8 triangleBefore[0x60];
static void* expectedArgs[6];
static Container* expectedContainer;
static hkpRigidBody* replacement;
static unsigned terrainCalls = 0;
static UInt32 terrainResult = 0, terrainKey = 0;
static hkpShape* terrainParent = nullptr;

static UInt32 __cdecl TerrainWelding(UInt32 key, hkpShape* tree, int winding, UInt16* word) {
    assert(key == terrainKey && tree == terrainParent && winding == 0 && word);
    ++terrainCalls;
    *word = expectedWord;
    return terrainResult;
}

static UInt32 __fastcall ContainerGetter(hkpShape*, void*) {
    ++getters;
    return reinterpret_cast<UInt32>(expectedContainer);
}

template<unsigned Site>
static std::uintptr_t __cdecl Original(const Input* input, void* entry, Agent* agent,
    void* cache, void* manifold, void* separatingNormal, void* output)
{
    ++calls[Site];
    assert(Site == currentSite && input == expectedInput);
    const void* args[] = {entry, agent, cache, manifold, separatingNormal, output};
    for (unsigned i = 0; i < 6; ++i) assert(args[i] == expectedArgs[i]);
    UInt8 wanted[sizeof(triangleBefore)];
    std::memcpy(wanted, triangleBefore, sizeof(wanted));
    if (expected) {
        *reinterpret_cast<UInt16*>(wanted + 0x14) = expectedWord;
        wanted[0x16] = 5;
    }
    assert(!std::memcmp(wanted, expectedTriangle, sizeof(wanted)));
    if (nested) {
        nested = false;
        UInt8 saved[sizeof(triangleBefore)];
        std::memcpy(saved, triangleBefore, sizeof(saved));
        std::memcpy(triangleBefore, expectedTriangle, sizeof(saved));
        currentSite = (Site + 1) % 3;
        const auto result = hooks[currentSite](input, entry, agent, cache, manifold, separatingNormal, output);
        assert(result == 0xABC00000u + currentSite);
        assert(!std::memcmp(triangleBefore, expectedTriangle, sizeof(saved)));
        currentSite = Site;
        std::memcpy(triangleBefore, saved, sizeof(saved));
    }
    if (resetting) Reset();
	if (changedBody) Bind(replacement, road, true);
	//the native solver owns this flag; the wrapper must preserve its write
	agent->flags = expected ? kNativeWelded : 0;
	return 0xABC00000u + Site;
}
static const Process originals[] = {Original<0>, Original<1>, Original<2>};

struct Fixture {
    hkpRigidBody car{}, ground{}, other{};
    alignas(16) UInt8 triangle[0x60];
    UInt8 packed[0xA0]{};
    hkpShape mopp{kVtbl_hkpMoppBvTreeShape};
    Record records[2]{{{0, 1, 2}, 0x3DEF}, {{2, 3, 4}, 0x1234}};
    Data data{kVtbl_hkPackedNiTriStripsData, 7, 2, 5, {}, records};
    hkCdBody parent{}, leaf{}, carChild{};
    struct FullInput { Input head; UInt8 untouched[0x78]; } input{};
    Agent agent{};
    UInt8 entry[24]{}, cache[64]{}, manifold[128]{}, normal[16]{}, output[128]{};
    Fixture(bool reverse, UInt32 parentVtable) {
        for (auto* body : {&car, &ground, &other}) {
            body->cdBody.ownerOffset = -0x10;
            body->cdBody.collisionType = 1;
            *reinterpret_cast<UInt16*>(reinterpret_cast<UInt8*>(body) + 0xAA) = 65535;
        }
        car.motion.type = other.motion.type = 2;
        ground.motion.type = 5;
        std::memset(triangle, 0xA5, sizeof(triangle));
        *reinterpret_cast<UInt32*>(triangle) = kVtbl_hkNormalTriangleShape;
        *reinterpret_cast<UInt16*>(triangle + 0x14) = 0xBEEF;
        triangle[0x16] = 6;
        *reinterpret_cast<UInt32*>(packed) = kVtbl_hkPackedNiTriStripsShape;
        auto* container = reinterpret_cast<Container*>(packed + 0x10);
        container->vtable = kPackedContainerVtbl;
        container->data = &data;
        expectedContainer = container;
        mopp.vtable = parentVtable;
        parent = {parentVtable == kVtbl_hkPackedNiTriStripsShape ? reinterpret_cast<hkpShape*>(packed) : &mopp,
            0, nullptr, &ground.cdBody};
        leaf = {reinterpret_cast<hkpShape*>(triangle), 0xAB000000, nullptr, &parent};
        carChild = {nullptr, 0, nullptr, &car.cdBody};
        input.head = reverse ? Input{{&leaf, &carChild}} : Input{{&carChild, &leaf}};
		Bind(&car, road, true);
	}
	void Run(unsigned site, bool supply, bool recurse = false)
	{
		expected = supply;
        expectedWord = *reinterpret_cast<UInt32*>(triangle) == kVtbl_hkpTriangleShape
            ? 0x3DEF : records[leaf.shapeKey & kTriangleKeyMask].welding;
        expectedInput = &input.head;
        expectedTriangle = reinterpret_cast<Triangle*>(triangle);
        std::memcpy(triangleBefore, triangle, sizeof(triangle));
        expectedArgs[0] = entry; expectedArgs[1] = &agent; expectedArgs[2] = cache;
        expectedArgs[3] = manifold; expectedArgs[4] = normal; expectedArgs[5] = output;
        const auto before = *this;
        const unsigned beforeLogs = logs, beforeTicks = ticks;
        const auto beforeSupplied = s_supplied.load(), beforeWelded = s_welded.load();
        unsigned beforeCalls[3]; std::memcpy(beforeCalls, calls, sizeof(calls));
        currentSite = site;
        nested = recurse;
        const auto result = reinterpret_cast<Process>(target(site))(&input.head, entry, &agent, cache, manifold, normal, output);
        assert(result == 0xABC00000u + site && !nested);
        assert(calls[site] == beforeCalls[site] + 1);
        for (unsigned i = 0; i < 3; ++i)
            assert(calls[i] == beforeCalls[i] + (i == site || (recurse && i == (site + 1) % 3) ? 1 : 0));
        assert(logs == beforeLogs && ticks == beforeTicks);
        assert(agent.flags == (supply ? kNativeWelded : 0));
        const unsigned corrections = supply ? (recurse ? 2 : 1) : 0;
        assert(s_supplied == beforeSupplied + corrections && s_welded == beforeWelded + corrections);
        agent.flags = before.agent.flags;
        assert(!std::memcmp(this, &before, sizeof(before)));
        ++cases;
	}
};

static void PrepareInstall() {
    failAfter = -1; s_attempted = false; s_ready = false; Reset();
    for (unsigned i = 0; i < 3; ++i) WriteRelCall(harnessSites[i], reinterpret_cast<UInt32>(originals[i]));
}

int main() {
	road.havokDrive = 1;
	road.supportRide = 1;
	auto legacy = road;
	legacy.supportRide = 0;
	auto native = legacy;
	native.nativeTyreCollision = true;
	auto motorcycle = road;
	motorcycle.bicycle = 1;
	motorcycle.motorcycle = 1;
	auto pedal = legacy;
	pedal.bicycle = 1;
	pedal.humanPowered = 1;
	auto tracked = legacy;
	tracked.differentialSteering = 1;
	assert(VirtualAlloc(reinterpret_cast<void*>(0xD40000), 0x70000, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE));
	assert(VirtualAlloc(reinterpret_cast<void*>(0x10C0000), 0x20000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
	assert(VirtualAlloc(reinterpret_cast<void*>(0xDD0000), 0x10000, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE));
    *reinterpret_cast<UInt8*>(0xDDE880) = 0xE9;
    *reinterpret_cast<UInt32*>(0xDDE881) = reinterpret_cast<UInt32>(TerrainWelding) - 0xDDE885;
    for (auto vtable : {kVtbl_hkPackedNiTriStripsShape, kVtbl_hkpMoppBvTreeShape, kVtbl_hkScaledMoppBvTreeShape})
        reinterpret_cast<UInt32*>(vtable)[4] = reinterpret_cast<UInt32>(ContainerGetter);
    for (unsigned bad = 0; bad < 3; ++bad) {
        PrepareInstall(); *reinterpret_cast<UInt8*>(harnessSites[bad]) = 0x90;
        assert(!InitHooks() && !s_ready);
        for (unsigned i = 0; i < 3; ++i) if (i != bad) assert(target(i) == reinterpret_cast<UInt32>(originals[i]));
    }
    for (int bad = 0; bad < 2; ++bad) {
        PrepareInstall(); failAfter = bad;
        assert(!InitHooks() && !s_ready);
        for (int i = 0; i <= bad; ++i) assert(target(i) == reinterpret_cast<UInt32>(originals[i]));
    }
    PrepareInstall(); assert(InitHooks() && InitHooks());
    for (unsigned site = 0; site < 3; ++site)
    for (bool reverse : {false, true})
    for (auto mopp : {kVtbl_hkPackedNiTriStripsShape, kVtbl_hkpMoppBvTreeShape, kVtbl_hkScaledMoppBvTreeShape}) {
        for (UInt16 word : {UInt16(0), UInt16(0x3DEF), UInt16(0xFFFF)}) {
            Fixture f(reverse, mopp); f.records[0].welding = word;
            f.Run(site, true); f.Run(site, true, true);
        }
        for (unsigned bad = 0; bad < 14; ++bad) {
            Fixture f(reverse, mopp);
            switch (bad) {
                case 0: Reset(); break;
				case 1: Bind(&f.other, road, true); break;
				case 2: f.ground.motion.type = 4; break;
				case 3: f.ground.cdBody.collisionType = 2; break;
				case 4: f.ground.cdBody.ownerOffset = -8; break;
                case 5: f.leaf.shape = nullptr; break;
                case 6: *reinterpret_cast<UInt32*>(f.triangle) = 0; break;
                case 7: f.parent.shape = nullptr; break;
                case 8: expectedContainer = nullptr; break;
                case 9: expectedContainer->vtable = 0; break;
                case 10: expectedContainer->data = nullptr; break;
                case 11: f.data.vtable = 0; break;
                case 12: f.data.triangles = nullptr; break;
                case 13: f.data.count = 0; break;
            }
            f.Run(site, false);
        }
        Fixture f(reverse, mopp);
        f.leaf.shapeKey = 0xCD000001; f.Run(site, true);
        resetting = true; f.Run(site, true); resetting = false; f.Run(site, false);
		Bind(&f.car, road, true);
		replacement = &f.other;
		changedBody = true;
		f.Run(site, true);
		changedBody = false;
		f.Run(site, false);
	}
	for (unsigned site = 0; site < 3; ++site)
    for (bool reverse : {false, true}) {
        for (unsigned bad = 0; bad < 8; ++bad) {
            Fixture f(reverse, kVtbl_hkpTriSampledHeightFieldBvTreeShape);
            *reinterpret_cast<UInt32*>(f.triangle) = kVtbl_hkpTriangleShape;
            //terrain keys use all 32 bits; the packed mesh mask must never apply
            f.leaf.shapeKey = terrainKey = 0x013E0041;
            terrainParent = &f.mopp;
			Bind(&f.car, native, false);
			terrainResult = 0;
			switch (bad) {
				case 1: Bind(nullptr, native, false); break;
				case 2: Bind(&f.other, native, false); break;
				case 3: f.ground.motion.type = 4; break;
				case 4: f.mopp.vtable = kVtbl_hkpMoppBvTreeShape; break;
				case 5: f.leaf.parent = nullptr; break;
                case 6: terrainResult = 1; break;
                case 7: Reset(); break;
			}
			const auto beforeTerrain = terrainCalls;
            f.Run(site, bad == 0, bad == 0);
            assert(terrainCalls - beforeTerrain == (bad == 0 ? 2u : bad == 6 ? 1u : 0u));
            if (!bad) {
                resetting = true; f.Run(site, true); resetting = false; f.Run(site, false);
				Bind(&f.car, native, false);
				replacement = &f.other;
				changedBody = true;
				f.Run(site, true);
				changedBody = false;
				f.Run(site, false);
			}
		}
    }
    assert(s_terrainSupplied == 24 && s_terrainWelded == 24);
	for (unsigned site = 0; site < 3; ++site)
		for (bool reverse : {false, true}) {
			Fixture f(reverse, kVtbl_hkpTriSampledHeightFieldBvTreeShape);
			*reinterpret_cast<UInt32*>(f.triangle) = kVtbl_hkpTriangleShape;
			f.leaf.shapeKey = terrainKey = 0x013E0041;
			terrainParent = &f.mopp;
			for (const auto* profile : {&road, &motorcycle, &pedal, &tracked, &legacy}) {
				const auto& cfg = *profile;
				Bind(&f.car, cfg, cfg.supportRide != 0);
				const auto beforeTerrain = terrainCalls;
				terrainResult = 0;
				f.Run(site, true, true);
				terrainResult = 1;
				f.Run(site, false);
				terrainResult = 0;
				f.ground.motion.type = 2;
				f.Run(site, false);
				f.ground.motion.type = 5;
				Bind(&f.other, cfg, cfg.supportRide != 0);
				f.Run(site, false);
				assert(terrainCalls == beforeTerrain + 3);
			}
			for (auto flag : {&Config::boat, &Config::fixedWing, &Config::hoverBike, &Config::hopper, &Config::livingMount}) {
				auto cfg = road;
				cfg.*flag = 1;
				Bind(&f.car, road, true);
				Bind(&f.car, cfg, true);
				f.Run(site, false);
			}
			auto cfg = road;
			cfg.trailer = true;
			Bind(&f.car, cfg, false);
			f.Run(site, false);
			cfg = road;
			cfg.havokDrive = 0;
			Bind(&f.car, cfg, true);
			f.Run(site, false);
			Fixture mesh(reverse, kVtbl_hkpMoppBvTreeShape);
			Bind(&mesh.car, native, false);
			mesh.Run(site, true);
			Bind(&mesh.car, legacy, false);
			mesh.Run(site, false);
			Bind(&mesh.car, road, true);
			mesh.Run(site, true);
		}
	assert(s_terrainSupplied == 84 && s_terrainWelded == 84);
	const auto beforeLogs = logs;
	assert(s_pairs == s_supplied + s_noTriangle + s_noContainer + s_noData);
    clockValue = 1000; Update(); assert(logs == beforeLogs + 1);
    assert(!s_pairs && !s_supplied && !s_welded);
    assert(!s_noTriangle && !s_noContainer && !s_noData);
    assert(!s_terrainSupplied && !s_terrainWelded);
    clockValue = 2000; Update(); assert(logs == beforeLogs + 1);
    std::printf("support mesh welding: %u production wrapper cases passed\n", cases);
}
