"""Exercise production source filters and the shared horse-pool adapter."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
source = (root / "drivables/TravellerSources.cpp").read_text()
source = "\n".join(line for line in source.splitlines() if not line.startswith("#include"))
fixture = r'''
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include <set>
#include <map>
#include <strings.h>
#define _stricmp strcasecmp
using UInt32 = unsigned;
enum { kFormType_TESFaction = 8 };
struct TESForm { UInt32 refID = 0, typeID = 0; };
struct TESFaction : TESForm { TESFaction() { typeID = kFormType_TESFaction; } };
struct Actor : TESForm { bool actor = true; std::set<UInt32> factions; bool IsActor() { return actor; } };
std::map<UInt32, TESForm*> forms;
TESForm* LookupForm(UInt32 id) { auto found = forms.find(id); return found == forms.end() ? nullptr : found->second; }
struct DataHandler {
    std::vector<std::string> mods;
    static DataHandler* current;
    static DataHandler* GetSingleton() { return current; }
    UInt32 GetActiveModCount() { return static_cast<UInt32>(mods.size()); }
    const char* GetNthModName(UInt32 i) { return mods[i].c_str(); }
};
DataHandler* DataHandler::current = nullptr;
template <class... Args> void Log(const char*, Args...) {}
namespace Drivables {
    namespace TravellerSettings {
        std::vector<std::string> plugins, factions;
        const auto& Plugins() { return plugins; }
        const auto& Factions() { return factions; }
    }
    namespace TravellerPage {
        bool tld = false, available = false;
        void SetStatus(bool detected, bool ready) { tld = detected; available = ready; }
    }
    namespace TravellerEligibility {
        bool InFaction(Actor* actor, TESFaction* faction) { return actor->factions.count(faction->refID) != 0; }
    }
    namespace VehicleProfiles {
        struct Config { bool livingMount = false; char trafficGroup[32] = ""; };
        struct Entry { UInt32 formID = 0; Config cfg; };
        std::vector<Entry> entries;
        const auto& Entries() { return entries; }
    }
    namespace RideShares {
        bool enabled = true;
        std::vector<UInt32> lastPool;
        unsigned picks = 0;
        bool GroupEnabled(const char* group) { assert(!std::strcmp(group, "Horse")); return enabled; }
        std::string Trim(const std::string& text) {
            auto first = text.find_first_not_of(" \t");
            return first == std::string::npos ? "" : text.substr(first, text.find_last_not_of(" \t") - first + 1);
        }
        UInt32 PickRide(const std::vector<UInt32>& pool, const char* source) {
            assert(!std::strcmp(source, "travellers")); lastPool = pool; ++picks; return pool.front();
        }
    }
}
#include "drivables/TravellerSources.h"
'''
tests = r'''
using namespace Drivables;
int main() {
    DataHandler data; DataHandler::current = &data;
    data.mods = {"FalloutNV.esm", "TLD_Travelers.esm", "Other.esp"};
    TravellerSettings::plugins = {"tld_travelers.ESM"};
    VehicleProfiles::entries = {
        {0x02000001, {true, "Horse"}}, {0x02000002, {true, "horse"}},
        {0x02000003, {false, "Horse"}}, {0x02000004, {true, "Bicycle"}},
        {0x02000001, {true, "Horse"}}
    };
    Actor tld, vanilla, other, created;
    tld.refID = 0x01001000; vanilla.refID = 0x1000; other.refID = 0x02001000; created.refID = 0xFF001000;
    TravellerSources::InitOrReload();
    assert(TravellerPage::tld && TravellerPage::available && TravellerSources::Ready());
    assert(TravellerSources::Allows(&tld) && !TravellerSources::Allows(&vanilla) && !TravellerSources::Allows(&other));
    assert(!TravellerSources::Allows(&created) && !TravellerSources::Allows(nullptr));
    assert(TravellerSources::HorseAllowed(0x02000001) && TravellerSources::HorseAllowed(0x02000002));
    assert(!TravellerSources::HorseAllowed(0x02000003) && !TravellerSources::HorseAllowed(0x02000004));
    assert(TravellerSources::PickHorse() == 0x02000001 && RideShares::lastPool.size() == 2);
    RideShares::enabled = false;
    assert(!TravellerSources::Ready() && !TravellerSources::HorseAllowed(0x02000001));
    assert(TravellerSources::PickHorse() == 0 && RideShares::picks == 1);
    RideShares::enabled = true;
    TESFaction faction, second; faction.refID = 0xA46E7; second.refID = 0x02000800;
    forms[faction.refID] = &faction; forms[second.refID] = &second;
    tld.factions.insert(faction.refID); vanilla.factions.insert(faction.refID);
    other.factions.insert(second.refID);
    TravellerSettings::factions = {"FalloutNV.esm|0x000A46E7", " 02000800 "};
    TravellerSources::InitOrReload();
    assert(TravellerSources::Allows(&tld) && !TravellerSources::Allows(&vanilla));
    tld.factions.clear(); assert(!TravellerSources::Allows(&tld));
    tld.factions.insert(second.refID); assert(TravellerSources::Allows(&tld));
    TravellerSettings::plugins.clear(); TravellerSources::InitOrReload();
    assert(TravellerSources::Allows(&vanilla) && TravellerSources::Allows(&other));
    assert(!TravellerSources::Allows(&created));
    TravellerSettings::factions.clear(); TravellerSources::InitOrReload();
    assert(!TravellerSources::Ready() && !TravellerSources::Allows(&tld) && !TravellerPage::available);
    for (const char* spec : {"-1", "100000000", "0x", "0", "FalloutNV.esm|010A46E7", "FalloutNV.esm|A46E7junk",
                             "Missing.esm|A46E7", "FalloutNV.esm|A46E7|800", "00000007"}) {
        TravellerSettings::factions = {spec}; TravellerSources::InitOrReload();
        assert(!TravellerSources::Ready() && !TravellerSources::Allows(&vanilla));
    }
    TravellerSettings::factions.clear(); TravellerSettings::plugins = {"FalloutNV.esm"};
    TravellerSources::InitOrReload(); assert(TravellerSources::Allows(&vanilla));
    data.mods = {"FalloutNV.esm", "Other.esp", "TLD_Travelers.esm"};
    TravellerSettings::plugins = {"TLD_Travelers.esm"}; TravellerSources::InitOrReload();
    assert(!TravellerSources::Allows(&tld) && TravellerSources::Allows(&other));
    data.mods = {"FalloutNV.esm"}; TravellerSources::InitOrReload();
    assert(!TravellerPage::tld && !TravellerSources::Ready());
    DataHandler::current = nullptr; TravellerSources::InitOrReload();
    assert(!TravellerSources::Ready());
    DataHandler::current = &data; TravellerSettings::plugins = {"FalloutNV.esm"};
    VehicleProfiles::entries.clear(); TravellerSources::InitOrReload();
    assert(TravellerPage::available && !TravellerSources::Ready() && !TravellerSources::PickHorse());
    puts("traveller sources: plugin identity, faction filters, horse pool and reloads passed");
}
'''
with TemporaryDirectory() as tmp:
    path = Path(tmp)
    (path / "test.cpp").write_text(fixture + source + tests)
    subprocess.run(["g++", "-std=c++17", "-Wall", "-Wextra", "-Werror", "-I", str(root),
                    str(path / "test.cpp"), "-o", str(path / "test")], check=True)
    subprocess.run([str(path / "test")], check=True)
