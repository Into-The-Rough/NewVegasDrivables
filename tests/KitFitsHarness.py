"""Exercise the garage save, visual pool and horn-only menu against fake native objects."""
from configparser import ConfigParser
from pathlib import Path
import re
import subprocess
from tempfile import TemporaryDirectory


root = Path(__file__).resolve().parents[1]
kits = (root / "drivables/HungParts.cpp").read_text()
page = (root / "drivables/KitPage.cpp").read_text()
fits = (root / "drivables/KitFits.cpp").read_text()
config = ConfigParser()
config.read(root / "mod/config/NewVegasDrivablesKits.ini")
assert config.sections()
assert config.defaults()["fpricemultiplier"] == "1.0" and not config.getboolean("DEFAULT", "bFreeCustomisation")
models = set()
for section in config.sections():
    row = config[section]
    group = row["sKit"]
    names = row["sParts"].split(",")
    assert len(names) == len(set(names))
    for name in names:
        model = root / "mod/meshes/drivables/kits" / group / (name + ".nif")
        assert model.is_file(), model
        models.add(model)
    for key in ("sSpikesFront", "sSpikesSide", "sSpikesRear", "sGrinder", "sOnBoost", "sShared"):
        assert set(re.split("[,/]", row.get(key, ""))) - {""} <= set(names), (group, key)


def function(code, name):
    head = re.search(r"^\t[\w *]+\b" + name + r"\(.*?\)\s*\{", code, re.M)
    assert head, name
    start = head.start()
    end = code.index("}", head.end())
    while code[start:end + 1].count("{") != code[start:end + 1].count("}"):
        end = code.index("}", end + 1)
    return code[start:end + 1] + "\n"


assert "RestoreWear(kit)" in function(kits, "Build")
fixture = r"""
#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <vector>
using UInt32 = unsigned;
using UInt16 = unsigned short;
using UInt8 = unsigned char;
using SInt8 = signed char;
#define _TRUNCATE 0
#define _countof(x) (sizeof(x) / sizeof(x[0]))
#include "drivables/KitFits.h"
#include "drivables/HungParts.h"
template<size_t N> void strncpy_s(char (&out)[N], const char* text, int)
{
    snprintf(out, N, "%s", text);
}
void strcat_s(char* out, size_t n, const char* text)
{
    assert(strlen(out) + strlen(text) < n);
    strcat(out, text);
}
void Log(const char*, ...) {}
struct NVSESerializationInterface {
    std::vector<UInt8> bytes;
    unsigned pos = 0, version = 0;
    bool OpenRecord(UInt32 type, unsigned v)
    {
        assert(type == 'DRKF');
        version = v;
        return true;
    }
    void WriteRecordData(const void* data, unsigned size)
    {
        auto* first = static_cast<const UInt8*>(data);
        bytes.insert(bytes.end(), first, first + size);
    }
    void WriteRecord32(UInt32 x) { WriteRecordData(&x, sizeof(x)); }
    void WriteRecord8(UInt8 x) { bytes.push_back(x); }
    void ReadRecordData(void* out, unsigned n)
    {
        assert(pos + n <= bytes.size());
        memcpy(out, bytes.data() + pos, n);
        pos += n;
    }
    UInt32 ReadRecord32()
    {
        UInt32 x;
        ReadRecordData(&x, sizeof(x));
        return x;
    }
    UInt8 ReadRecord8() { return bytes.at(pos++); }
    bool ResolveRefID(UInt32 id, UInt32* out) { *out = id; return true; }
};
struct TESForm {
    UInt32 refID = 0;
    bool GetIsReference() { return true; }
};
struct Cell {
    bool attached = true;
    bool IsAttached() { return attached; }
};
Cell cell;
TESForm base{1001};
struct NiNode {};
struct NiAVObject {
    NiNode* m_parent;
    bool hidden = true;
    void SetHidden(bool value) { hidden = value; }
};
static int repair;
struct TESObjectREFR : TESForm {
    struct { float GetActorValue(unsigned) { return repair; } } avOwner;
    NiNode node;
    TESForm* baseForm = &base;
    Cell* parentCell = &cell;
    bool live = true;
    bool disabled = false;
    void AddItem(TESForm*, void*, unsigned);
    bool IsDeleted() { return false; }
    bool GetDisabled() { return disabled; }
    NiNode* GetRefNiNode() { return live ? &node : nullptr; }
};
using namespace Drivables;
struct PlayerCharacter : TESObjectREFR { static PlayerCharacter* GetSingleton(); };
PlayerCharacter cars[KitFits::kCars + 1];
PlayerCharacter* PlayerCharacter::GetSingleton() { return &cars[14]; }
TESForm metal{0x31944};
TESForm* LookupForm(UInt32 id) {
    if (id == metal.refID) return &metal;
    return id && id <= KitFits::kCars ? &cars[id] : nullptr;
}
namespace Drivables::OneBody {
    UInt32 MigratedHullFor(UInt32 id) { return id; }
    float Health(UInt32 id) { return id ? 1 : 0; }
}
"""
fixture += re.sub(r'^#include ".*"', '', fits, flags=re.M)
shop = (root / "drivables/KitShop.cpp").read_text()
crusher = (root / "drivables/ScrapyardCrusher.cpp").read_text()
finish = function(crusher, "Finish")
reference = (root / "drivables/VehicleReference.h").read_text()
menu = (root / "drivables/KitPage.h").read_text()
fixture += r"""
#include "drivables/KitShop.h"
static int caps, scrap;
static unsigned world, driven = 1;
static void (*onPayment)() = nullptr;
static bool shortMetal;
static int& stack(TESForm* item) { return item == &metal ? scrap : caps; }
void TESObjectREFR::AddItem(TESForm* form, void*, unsigned n) { stack(form) += n; }
int RefItemCount(TESObjectREFR*, TESForm* item) { return stack(item); }
void RefRemoveItem(TESObjectREFR*, TESForm* item, int n) {
    assert(n > 0 && stack(item) >= n);
    stack(item) -= n - (item == &metal && shortMetal);
    if (onPayment) onPayment();
}
void strncpy_s(char* out, size_t n, const char* text, int) { snprintf(out, n, "%s", text); }
unsigned SpawnedActorWorld() { return world; }
unsigned GetPlayerVehicle() { return driven; }
bool VehicleWrecked(unsigned) { return false; }
bool sameSpace = true, ownedCar = true, busyCar = false;
float carDistance = 100;
bool HorseWhistleSameSpace(TESObjectREFR*, TESObjectREFR* ref) { return sameSpace && ref->parentCell; }
float HorseWhistleDistance(TESObjectREFR*, TESObjectREFR*) { return carDistance; }
bool stolenCar;
namespace Drivables::VehicleAccess {
    bool IsRetained(unsigned) { return ownedCar; }
    unsigned StolenFrom(unsigned) { return stolenCar ? 8 : 0; }
}
constexpr unsigned kAVCode_Repair = 1;
template<size_t N> void strcpy_s(char (&out)[N], const char* text) { assert(strlen(text) < N); memcpy(out, text, strlen(text) + 1); }
template<size_t N> void strcat_s(char (&out)[N], const char* text) { strcat_s(out, N, text); }
#define strtok_s strtok_r
"""
fixture += reference[reference.index('namespace Drivables'):]
payment = (root / "drivables/InventoryPayment.h").read_text()
fixture += payment[payment.index('namespace Drivables'):]
fixture += shop[shop.index('namespace Drivables'):]
garage = (root / "drivables/GarageManage.cpp").read_text()
garage_caps = re.search(r"constexpr\s+UInt32\s+kCaps\s*=[^;]+;", garage)[0]
garage_fees = re.search(r"static\s+float\s+s_feeScale\s*=[^;]+;\s*static\s+bool\s+s_freeDelivery\s*=[^;]+;", garage)[0]
mounts = (root / "drivables/HorseOwnership.cpp").read_text()
fixture += r'''
namespace Drivables {
    static bool parked, success, eligible = true;
    static unsigned delivered, claimed;
    struct Profile { float mass = 500; } profile;
    static Profile* ProfileForForm(unsigned) { return &profile; }
    namespace VehicleGarage {
        bool Parked(unsigned) { return parked; }
        const char* SendRefusal(unsigned) { return busyCar ? "Busy" : nullptr; }
        const char* Refusal(unsigned) { return nullptr; }
    }
    namespace GarageAccess {
        unsigned Deliver(unsigned, unsigned ref, const char**) {
            ++delivered;
            return !ref ? 42 : success ? ref : 0;
        }
    }
    namespace GarageManage {
''' + garage_caps + '\n' + garage_fees + '\n' + function(garage, "Configure") + function(garage, "ScaleFee") + function(garage, "DeliveryFee") + function(garage, "Deliver") + r'''
    }
    namespace HorseOwnership {
        using Actor = TESObjectREFR;
        struct { unsigned Size() { return 0; } } s_state;
        constexpr unsigned kMaxSavedHorses=4096, kStableAdded=1;
        enum class FirstRide { Ready, OfferPurchase };
        FirstRide Access(TESObjectREFR*) { return eligible ? FirstRide::OfferPurchase : FirstRide::Ready; }
        unsigned StableCandidate(Actor*) { return kStableAdded; }
        namespace HorseExperiencePolicy { unsigned Generate(unsigned id) { return id; } }
        void CornerMessage(const char*) {}
        struct { unsigned refID=42; } seller;
        auto NativeOwner(TESObjectREFR* ref) { return ref ? &seller : nullptr; }
        bool ClaimMount(unsigned id, unsigned traits, const char*, unsigned sellerID) {
            assert(sellerID==42);
            assert(id == 2 && traits == id);
            ++claimed;
            return success;
        }
''' + mounts[mounts.index('constexpr int kBrahminPrice'):mounts.index('static FirstRide Access')] + function(mounts, "PurchaseBrahmin") + r'''
    }
}
static void ExercisePayments()
{
    using namespace GarageManage;
    const char* failure = nullptr;
    assert(DeliveryFee(1001) == 250);
    profile.mass = 2001;
    assert(DeliveryFee(1001) == 1000);
    profile.mass = 1500;
    assert(DeliveryFee(1001) == 500);
    caps = 499;
    assert(!Deliver(1001,1,500,&failure) && caps==499 && !delivered);
    caps = 3000;
    assert(!Deliver(1001,1,250,&failure) && caps==3000 && !delivered);
    assert(!Deliver(1002,1,500,&failure) && caps==3000 && !delivered);
    assert(!Deliver(1001,1,500,&failure) && caps==3000 && delivered==1);
    success = true;
    onPayment = []{ parked=true; };
    assert(!Deliver(1001,1,500,&failure) && caps==3000 && delivered==1);
    onPayment = nullptr;
    parked = false;
    assert(Deliver(1001,1,500,&failure)==1 && caps==2500 && delivered==2);
    Configure(0.5f, false);
    assert(DeliveryFee(1001) == 250);
    assert(Deliver(1001,1,250,&failure)==1 && caps==2250 && delivered==3);
    Configure(1.0f, true);
    assert(DeliveryFee(1001) == 0);
    assert(Deliver(1001,1,0,&failure)==1 && caps==2250 && delivered==4);
    Configure(1.0f, false);
    caps = 2500;
    assert(Deliver(1001,0,0,&failure)==42 && caps==2500);
    using HorseOwnership::PurchaseBrahmin;
    success = false;
    PurchaseBrahmin(&cars[2],42);
    assert(caps==2500 && claimed==1);
    onPayment = []{ HorseOwnership::seller.refID=43; };
    PurchaseBrahmin(&cars[2],42);
    assert(caps==2500 && claimed==1);
    HorseOwnership::seller.refID=42;
    onPayment = []{ eligible=false; };
    success = true;
    PurchaseBrahmin(&cars[2],42);
    assert(caps==2500 && claimed==1);
    onPayment = nullptr;
    eligible = true;
    PurchaseBrahmin(&cars[2],42);
    assert(caps==1000 && claimed==2);
    PurchaseBrahmin(&cars[2],42);
    assert(caps==1000 && claimed==2);
    caps = 0;
}
'''

fixture += """
namespace Doors {
    struct NiAVObject { int refs=0; bool attached=true; };
    struct NiNode { NiAVObject* door; };
    struct Rider { NiAVObject* node; const char* on; NiAVObject* target; };
    struct Kit { unsigned riderCount; Rider riders[1]; unsigned partCount=0; NiAVObject* parts[1]; unsigned vehicle=0; };
    unsigned s_generation=0, searches=0;
    bool visible;
    void NiReplaceObject(NiAVObject** held, NiAVObject* next) {
        if (*held) --(*held)->refs;
        *held=next;
        if (next) ++next->refs;
    }
    NiAVObject* Named(NiNode* body, const char*) { ++searches; return body->door; }
    void Lay(NiAVObject*, NiAVObject* target, NiNode*) { visible=target && target->attached; }
    void Unletter(Kit&) {}
    void Detach(NiAVObject*) {}
    void NiReleaseObject(NiAVObject*) {}
""" + function(kits, "Ride") + function(kits, "Release") + """
    void Test() {
        Kit kit{};
        kit.riderCount=1;
        NiAVObject first, second;
        NiNode body{&first};
        Ride(kit, &body, true);
        for (int i=0; i<120; ++i) Ride(kit, &body, false);
        assert(visible && searches==1 && first.refs==1);
        first.attached=false;
        Ride(kit, &body, false);
        assert(!visible);
        body.door=&second;
        Ride(kit, &body, true);
        assert(visible && searches==2 && first.refs==0 && second.refs==1);
        Release(kit);
        assert(!second.refs);
    }
}
namespace Drivables::HungParts {
""" + re.search(r"constexpr unsigned kCars\s*=\s*\d+;", kits)[0] + r"""
    struct Kit {
        UInt32 vehicle = 0, base = 0, partCount = 0;
        NiAVObject* parts[1] = {};
        unsigned trophyCount = 3, trophiesShown = 0, bloodCount = 2;
        UInt8 bloodied = 0, spikes = kFront | kSide, ends[2] = {kFront, kSide}, bloodPart[2] = {0, 1};
        NiAVObject* trophies[3] = {};
        NiAVObject* blood[2] = {};
    };
    NiAVObject parts[KitFits::kCars + 1], shapes[KitFits::kCars + 1][5];
""" + function(kits, "RestoreWear") + r"""
    UInt32 s_generation = 1, ride = 0;
    UInt32 GetPlayerVehicle() { return ride; }
    struct Catalogue {
        char shared[32] = "gun/cannon";
        struct Entry { char name[24]; bool ready = true; };
        Entry parts[4] = {{"gun"}, {"cannon"}, {"stacks"}, {"plate"}};
        unsigned count = 4;
    } catalogue;
    using Entry = Catalogue::Entry;
    Catalogue* CatalogueOf(UInt32) { return &catalogue; }
    constexpr unsigned kParts = 16;
    Kit s_kits[kCars];
    UInt32 fail = 0, builds = 0, revision = 0;
    unsigned s_nextFit = 0;
    UInt32 CatalogueRevision() { return revision; }
    Catalogue* CatalogueFor(TESObjectREFR*) { return &catalogue; }
    bool Build(Kit& kit, const Catalogue&, const char* worn, TESObjectREFR* ref)
    {
        assert(ref->live && !ref->disabled && worn[0] && cell.attached);
        ++builds;
        kit.vehicle = ref->refID;
        kit.base = ref->baseForm->refID;
        kit.partCount = 1;
        kit.parts[0] = &parts[kit.vehicle];
        kit.parts[0]->m_parent = ref->GetRefNiNode();
        auto& nodes = shapes[kit.vehicle];
        for(auto& node : nodes) node.hidden = true;
        for(unsigned i = 0; i < 3; ++i) kit.trophies[i] = &nodes[i];
        for(unsigned i = 0; i < 2; ++i) kit.blood[i] = &nodes[3+i];
        RestoreWear(kit);
        return kit.vehicle != fail;
    }
    void Release(Kit& kit) { kit = {}; }
"""
fixture += ''.join(function(kits, name) for name in ("Find", "Worn", "Fit", "LiveHull", "Current"))
fixture += r"""
    void Dress(TESObjectREFR* ref, bool driven)
    {
        if (!Find(ref->refID)) Fit(ref, driven);
    }
""" + function(kits, "Scan") + r"""
""" + ''.join(function(kits, name) for name in ("Shares", "Select", "CanFit")) + r"""
    unsigned Options(UInt32 id, Option* out, unsigned n) {
        if (id != 1) return 0;
        for (unsigned i = 0; i < n && i < catalogue.count; ++i) {
            auto& option = out[i];
            strcpy_s(option.name, catalogue.parts[i].name);
            option.kind = i < 2 ? Fitting::Weapon : i == 2 ? Fitting::Body : Fitting::Plate;
            option.fitted = strstr(Worn(id), option.name);
            option.onBoost = KitFits::OnBoost(id, option.name) == 1;
        }
        return catalogue.count;
    }
    unsigned refits;
    void Registration(UInt32 id, char* text, UInt32 size) {
        const char* own = KitFits::Plate(id);
        snprintf(text, size, "%s", own ? own : "NV 123");
    }
    void PrepareOptions(UInt32) {}
    const char* ConfigPath() { return ""; }
    void Refit(UInt32) { ++refits; }
    void Preview(NiAVObject*, UInt32, const char*, const char*) {}
}
namespace Drivables::KitHorn {
    bool Offered(TESObjectREFR* ref) { return ref == &cars[1] || ref == &cars[3]; }
    unsigned Slot(UInt32 id) { return KitFits::Horn(id) ? 1 : 0; }
    unsigned Voices() { return 2; }
    const char* Key(unsigned slot) { return slot ? "bell" : nullptr; }
    void Preview(UInt32, unsigned) {}
}
namespace Showroom { NiAVObject* Model(unsigned) { return nullptr; } }
namespace Drivables::KitPage {
    using HungParts::Option;
    using HungParts::Fitting;
    enum class Sound { Ok, Cancel, Focus };
    void Play(Sound) {}
""" + menu[menu.index("struct Keys"):menu.index("struct View")] + menu[menu.index("enum class Action"):menu.index("bool Available")] + """
""" + page[page.index("constexpr float kListX"):page.index("static const struct")].replace("static float s_lastX", "[[maybe_unused]] static float s_lastX") + """
""" + page[page.index("static const char* const kKinds"):page.index("static void Label")] + """
""" + page[page.index("static const Option* Focused"):page.index("static void Steer")] + r"""
}
#include "drivables/ScrapyardCrusherPolicy.h"
namespace Drivables::ScrapyardCrusher {
    namespace Policy = ScrapyardCrusherPolicy;
    struct Load { unsigned id, bonus; Policy::Quote quote; bool wreck=false; float length=420; } s_loads[3];
    unsigned s_generation, s_loadCount;
    Policy::Quote payout;
    unsigned refusals;
    const char* NameOf(unsigned id) { assert(id > 0 && id <= 3); return "Test Car"; }
    void CornerMessage(const char* text) {
        assert(strstr(text, "Test Car") && strstr(text, "could not be crushed"));
        ++refusals;
    }
    unsigned occupied = 0;
    bool Occupied(unsigned id) { return id == occupied; }
    void StopRideByVehicle(unsigned, bool) {}
    namespace SeatOccupancy { void ReleaseVehicle(unsigned, bool, const char*) {} }
    void Squash(Load&, float) {}
    void Release(bool) {}
    bool SameVehicle(const Load&) { return true; }
    bool Remove(unsigned id, const char*&) { return id != 2; }
    void Estimate(unsigned i, unsigned id) {
        struct Profile { float mass; } value{1200}, *profile = &value;
        auto& load = s_loads[i];
        load.id = id;
""" + crusher[crusher.index("load.quote = Policy::Price"):crusher.index("load.node = nullptr;", crusher.index("load.quote = Policy::Price"))] + r"""
    }
    void Crush() {
        unsigned generation = s_generation;
""" + finish[finish.index("Policy::Quote paid"):finish.index("s_loadCount = 0")] + r"""
        payout = paid;
    }
}
#include "tests/KitShopCases.inl"
int main()
{
    using namespace KitFits;
    for (UInt32 i = 1; i <= kCars; ++i) cars[i].refID = i;
    assert(KitPage::Available(1) && !KitPage::Available(2) && !KitPage::Available(0));
    Doors::Test();
    ExercisePayments();
    ExerciseShop();
    Reset();
    SetParts(1, "plate");
    SetCondition(1, {base.refID, 2, 3});
    NVSESerializationInterface old;
    Save(&old);
    old.bytes.back() = 255;
    Load(&old, 4, old.bytes.size());
    assert(Parts(1) && !Condition(1, base.refID).trophies);
    old.pos = 0;
    old.bytes.resize(old.bytes.size()-6);
    Load(&old, 3, old.bytes.size());
    assert(!strcmp(Parts(1), "plate") && !Condition(1, base.refID).blood);
    Reset();
    SetHorn(7, "bell");
    SetParts(3, "tint,plate");
    SetPlate(3, "MOJAVE");
    SetOnBoost(3, "part", 1);
    NVSESerializationInterface save;
    Save(&save);
    BeginLoad();
    Reset();
    OnPostLoad(false);
    assert(!strcmp(Horn(7), "bell") && !strcmp(Parts(3), "tint,plate"));
    BeginLoad();
    Reset();
    SetHorn(1, "clown");
    OnPostLoad(false);
    assert(!Horn(1) && !strcmp(Plate(3), "MOJAVE") && OnBoost(3, "part") == 1);
    BeginLoad();
    Reset();
    OnPostLoad(true);
    assert(!Parts(3) && !Plate(3) && !Horn(7));
    BeginLoad();
    Reset();
    Load(&save, save.version, save.bytes.size());
    OnPostLoad(true);
    assert(!strcmp(Horn(7), "bell") && !strcmp(Parts(3), "tint,plate"));
    UInt32 ids[kCars];
    assert(CopyFitted(ids, kCars) == 1 && ids[0] == 3);
    Reset();
    namespace visuals = HungParts;
    const UInt32 extra = visuals::kCars + 1;
    for (UInt32 i = extra; i; --i) SetParts(i, "plate");
    cars[extra].live = false;
    SetCondition(1, {base.refID, 2, 3});
    NVSESerializationInterface worn;
    Save(&worn);
    assert(worn.version == 4);
    Reset();
    Load(&worn, worn.version, worn.bytes.size());
    assert(worn.pos == worn.bytes.size());
    for (unsigned i = 1; i <= visuals::kCars; ++i) {
        visuals::Scan(0);
        assert(visuals::builds == i);
    }
    assert(visuals::builds == visuals::kCars);
    cars[extra].live = true;
    visuals::Scan(0);
    assert(!visuals::Find(extra));
    cars[1].live = false;
    visuals::Scan(0);
    assert(visuals::Find(extra) && !visuals::Find(1));
    assert(Condition(1, base.refID).trophies == 2 && Condition(1, base.refID).blood == 3);
    assert(!Condition(1, base.refID+1).blood);
    cars[1].live = true;
    visuals::fail = 1;
    visuals::Scan(1);
    assert(!visuals::Find(1) && !visuals::Find(0));
    visuals::fail = 0;
    visuals::Scan(1);
    assert(visuals::Find(1) && !visuals::Find(0));
    assert(CopyFitted(ids, kCars) == extra);
    visuals::ride = 1;
    auto* current = visuals::Find(1);
    assert(current->trophiesShown == 2 && current->bloodied == visuals::kFront);
    assert(!current->trophies[0]->hidden && !current->trophies[1]->hidden && current->trophies[2]->hidden);
    assert(!current->blood[0]->hidden && current->blood[1]->hidden);
    auto* body = cars[1].GetRefNiNode();
    assert(visuals::Current(*current, &cars[1], body, visuals::s_generation));
    assert(!visuals::Current(*current, &cars[1], body, visuals::s_generation + 1));
    assert(!visuals::Current(*current, &cars[2], body, visuals::s_generation));
    assert(!visuals::Current(*current, &cars[1], cars[2].GetRefNiNode(), visuals::s_generation));
    TESForm other{2002};
    cars[1].baseForm = &other;
    assert(!visuals::Current(*current, &cars[1], body, visuals::s_generation));
    cars[1].baseForm = &base;
    cars[1].disabled = true;
    assert(!visuals::Current(*current, &cars[1], body, visuals::s_generation));
    visuals::Scan(1);
    assert(!visuals::Find(1) && !visuals::Find(0));
    cell.attached = false;
    visuals::Scan(0);
    for (auto& kit : visuals::s_kits) assert(!kit.vehicle);
    Reset();
    for (UInt32 i = kCars; i; --i) SetParts(i, "tint");
    assert(CopyFitted(ids, kCars) == kCars);
    Forget(kCars / 2);
    assert(CopyFitted(ids, kCars) == kCars - 1 && !Parts(kCars / 2));
}
"""
with TemporaryDirectory(prefix="kit-fits-") as tmp:
    exe = Path(tmp) / "test"
    subprocess.run(["g++", "-std=c++17", "-Wall", "-Wextra", "-Wno-multichar", "-O1",
                    "-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-no-pie",
                    "-I", str(root), "-x", "c++", "-", "-o", str(exe)], input=fixture, text=True, check=True)
    subprocess.run([exe], check=True)
print(f"PASS checkout, rollback, salvage, kit recovery, visual slots, horn eligibility and {len(models)} models")
