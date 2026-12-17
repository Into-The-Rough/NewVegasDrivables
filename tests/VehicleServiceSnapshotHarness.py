#!/usr/bin/env python3
"""Exercise BuildVehicleServiceSnapshot part and vehicle name resolution."""
from pathlib import Path
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / 'drivables/VehicleServiceSnapshot.cpp').read_text()

def extract(text, signature):
    start = text.index(signature)
    brace = text.index('{', start) + 1
    depth = 1
    while depth:
        depth += (text[brace] == '{') - (text[brace] == '}')
        brace += 1
    return text[start:brace]

fn_body = extract(source, 'bool BuildVehicleServiceSnapshot(')
prefix = r'''
#include <cassert>
#include <cmath>
#include <cfloat>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <strings.h>
#define _stricmp strcasecmp
#define _TRUNCATE ((size_t)-1)
template<size_t N>
void strcpy_s(char (&dst)[N], const char* src) {
    std::strncpy(dst, src, N - 1);
    dst[N - 1] = '\0';
}
template<size_t N>
void strncpy_s(char (&dst)[N], const char* src, size_t) {
    std::strncpy(dst, src, N - 1);
    dst[N - 1] = '\0';
}
using UInt8 = std::uint8_t;
using UInt32 = std::uint32_t;
using SInt32 = std::int32_t;
constexpr UInt8 kFormType_TESObjectMISC = 31;
constexpr UInt32 kAVCode_Repair = 37;
struct TESForm {
    UInt32 refID = 0;
    UInt8 typeID = 0;
    const char* getNameResult = "";
    const char* fullNameResult = nullptr;
    const char* GetName() const { return getNameResult; }
};
struct TESObjectREFR : TESForm {
    TESForm* baseForm = nullptr;
};
struct PlayerCharacter : TESObjectREFR {
    struct AVOwner {
        float repair = 50.0f;
        float GetActorValue(UInt32) const { return repair; }
    } avOwner;
    static PlayerCharacter* GetSingleton();
};
static PlayerCharacter g_player;
PlayerCharacter* PlayerCharacter::GetSingleton() { return &g_player; }
#include "drivables/VehicleServicePolicy.h"
namespace Drivables {
struct Config {
    char promptText[64] = {};
    char hudStyle[32] = {};
    float cargoLimit = 0;
    int tyrePop = 0, bicycle = 0, motorcycle = 0;
    UInt32 weaponLow = 0, missileLow = 0;
    UInt8 weaponTier = 0;
};
struct VehPersist { UInt8 tier = 0; };
static VehPersist g_persist;
static TESForm g_part;
static TESForm g_base;
static TESObjectREFR g_vehicle;
static const char* g_fault = nullptr;
static bool g_locked = false;
static UInt32 g_partID = 0, g_requiredRepair = 0, g_requiredCount = 1, g_skillOnly = 0;
static SInt32 g_heldCount = 0;
namespace VehicleServiceQuery {
    struct Token { UInt32 id; };
    Token Capture(TESObjectREFR* v) { return {v ? v->refID : 0}; }
    bool Current(Token) { return true; }
}
namespace VehicleAccess {
    const char* Fault(UInt32) { return g_fault; }
    UInt32 RestorationPart(UInt32, UInt32& r) { r = g_requiredRepair; return g_partID; }
}
namespace WorldDistribution {
    UInt32 RestorationCount(UInt32, UInt32) { return g_requiredCount; }
    UInt32 RepairRequirement(UInt32) { return g_skillOnly; }
}
namespace WorldDistributionPolicy {
    bool CanRepair(UInt32 req, float skill) { return skill >= req; }
}
namespace VehicleRepairTools {
    void Count(TESObjectREFR*, const Config&, SInt32& cargo, SInt32& player) { cargo = 0; player = 0; }
}
static bool g_lid = false, g_storage = false;
namespace Boots {
    UInt8 DamageState(UInt32) { return 0; }
    enum class Lid : unsigned char { None, Shut, Open, Hanging, Gone };
    Lid LidState(TESObjectREFR*) { return g_lid ? Lid::Shut : Lid::None; }
}
const char* FormFullName(TESForm* f) { return f ? f->fullNameResult : nullptr; }
TESForm* LookupForm(UInt32 id) { return id && id == g_part.refID ? &g_part : nullptr; }
bool IsVehicleLocked(UInt32) { return g_locked; }
SInt32 RefItemCount(TESObjectREFR*, TESForm*) { return g_heldCount; }
VehicleServicePolicy::VehicleClass VehicleClassFor(const Config&) { return VehicleServicePolicy::kRoadVehicle; }
bool HasVehicleStorage(const Config&) { return g_storage; }
struct ExtraContainerChanges {
    struct Data {
        float totalWgCurrent = -1, actual = 0;
        unsigned queries = 0;
        double GetInventoryWeight() { ++queries; return totalWgCurrent = actual; }
    };
};
static ExtraContainerChanges::Data cargo;
static auto kAddr_GetInvChanges(TESObjectREFR* ref) { return ref ? &cargo : nullptr; }
#define __cdecl
float VehicleBaseHealth(TESObjectREFR*) { return 100.0f; }
float VehicleCurrentHealth(TESObjectREFR*) { return 100.0f; }
VehicleServicePolicy::RefuelQuote BuildVehicleRefuelQuote(TESObjectREFR*, const Config&) { return {}; }
bool UsesTyreContact(const Config&) { return false; }
UInt8 VehicleTyreMask(UInt32) { return 0; }
UInt8 MissingDoorMask(UInt32) { return 0; }
UInt8 VehicleGlassState(UInt32) { return 0; }
UInt8 LampMaskFor(UInt32) { return 0; }
UInt8 VehicleHoodState(UInt32) { return 0; }
VehPersist& Persist(UInt32, const Config&) { return g_persist; }
'''

footer = r'''
}
int main() {
    using namespace Drivables;
    float weight = 0;
    cargo.actual = 1400;
    assert(!SaddlebagWeight(nullptr, weight));
    assert(SaddlebagWeight(&g_vehicle, weight) && weight == 1400);
    for (int i=0; i<1000; ++i) assert(SaddlebagWeight(&g_vehicle, weight) && weight == 1400);
    assert(cargo.queries == 1);
    cargo.actual = 2800;
    cargo.totalWgCurrent = -1;
    assert(SaddlebagWeight(&g_vehicle, weight) && weight == 2800 && cargo.queries == 2);
    cargo.actual = 0;
    assert(VehicleCargoWeight(&g_vehicle, weight) && weight == 0 && cargo.queries == 3);
    g_base.refID = 0x100;
    g_base.getNameResult = "";
    g_base.fullNameResult = "Flatbed Truck";
    g_vehicle.refID = 0x200;
    g_vehicle.baseForm = &g_base;
    g_vehicle.getNameResult = "Ref Flatbed";
    g_part.refID = 0x01000CA0;
    g_part.typeID = kFormType_TESObjectMISC;
    // Matches TESObjectMISC::GetName (sub_401280) returning empty non-null string.
    g_part.getNameResult = "";
    g_part.fullNameResult = "Car Repair Tools";
    g_fault = "Engine damaged. Repair 50 and Car Repair Tools required.";
    g_partID = g_part.refID;
    g_requiredRepair = 50;
    g_requiredCount = 1;
    g_heldCount = 0;
    g_player.avOwner.repair = 50.0f;

    Config cfg{};
    VehicleServicePolicy::ServiceSnapshot snap{};
    assert(BuildVehicleServiceSnapshot(&g_vehicle, cfg, snap));
    assert(std::strcmp(snap.name, "Flatbed Truck") == 0);
    assert(!snap.canRestore);
    assert(std::strcmp(snap.restoration, "Car Repair Tools: 0/1 (consumed) (missing)\nRepair 50: met") == 0);

    g_heldCount = 1;
    assert(BuildVehicleServiceSnapshot(&g_vehicle, cfg, snap));
    assert(snap.canRestore);
    assert(std::strcmp(snap.restoration, "Car Repair Tools: 1/1 (consumed)\nRepair 50: met") == 0);

    g_heldCount = 0;
    g_requiredCount = 2;
    g_requiredRepair = 100;
    g_player.avOwner.repair = 75.0f;
    assert(BuildVehicleServiceSnapshot(&g_vehicle, cfg, snap));
    assert(!snap.canRestore);
    assert(std::strcmp(snap.restoration, "Car Repair Tools: 0/2 (consumed) (missing)\nRepair 100: too low") == 0);

    // Unnamed MISC item falls back cleanly to "Component", never empty string.
    g_part.fullNameResult = nullptr;
    g_requiredCount = 1;
    g_requiredRepair = 50;
    g_player.avOwner.repair = 50.0f;
    assert(BuildVehicleServiceSnapshot(&g_vehicle, cfg, snap));
    assert(std::strcmp(snap.restoration, "Component: 0/1 (consumed) (missing)\nRepair 50: met") == 0);

    g_part.fullNameResult = "";
    assert(BuildVehicleServiceSnapshot(&g_vehicle, cfg, snap));
    assert(std::strcmp(snap.restoration, "Component: 0/1 (consumed) (missing)\nRepair 50: met") == 0);

    // A car with a boot lid is loaded at the lid, the menu offers storage only where there is none.
    assert(!snap.storageAvailable);
    g_storage = true;
    assert(BuildVehicleServiceSnapshot(&g_vehicle, cfg, snap) && snap.storageAvailable);
    g_lid = true;
    assert(BuildVehicleServiceSnapshot(&g_vehicle, cfg, snap) && !snap.storageAvailable);
    g_lid = g_storage = false;

    // Base form without FULL name falls through to ref GetName, then "Vehicle".
    g_base.fullNameResult = nullptr;
    assert(BuildVehicleServiceSnapshot(&g_vehicle, cfg, snap));
    assert(std::strcmp(snap.name, "Ref Flatbed") == 0);

    g_vehicle.getNameResult = "";
    assert(BuildVehicleServiceSnapshot(&g_vehicle, cfg, snap));
    assert(std::strcmp(snap.name, "Vehicle") == 0);

    std::puts("VehicleServiceSnapshot: restoration part FULL name and vehicle name fallbacks passed");
    return 0;
}
'''

with tempfile.TemporaryDirectory(prefix='veh-snapshot-') as tmp:
    cpp = Path(tmp) / 'harness.cpp'
    weights = source[source.index('static bool CargoWeight('):source.index('VehicleServicePolicy::RefuelQuote BuildVehicleRefuelQuote(')]
    cpp.write_text(prefix + weights + fn_body + footer)
    for flags in (['-O2'], ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie']):
        exe = Path(tmp) / 'harness'
        subprocess.run(['g++', '-std=c++17', *flags, '-Wall', '-Wextra', '-Werror',
                        '-I', str(ROOT), str(cpp), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
