from pathlib import Path
import os
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]

fixture = r'''
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>
#include "src/RouteAccess.h"
#include "drivables/RideShares.h"
using DWORD = unsigned long;
constexpr unsigned kFormType_BGSListForm = 85;
struct TESForm { unsigned refID = 0, typeID = 0; };
struct List {
    std::vector<TESForm*> entries;
    struct Iterator {
        const List* list; size_t at;
        explicit operator bool() const { return at < list->entries.size(); }
        void operator++() { ++at; }
        TESForm* Get() const { return list->entries[at]; }
    };
    Iterator Begin() const { return {this, 0}; }
};
struct BGSListForm : TESForm { List list; };
std::map<unsigned, TESForm*> forms;
TESForm* LookupForm(unsigned id) { auto i = forms.find(id); return i == forms.end() ? nullptr : i->second; }
std::map<std::string, std::vector<std::string>> ini;
DWORD GetPrivateProfileSectionA(const char* key, char* out, DWORD size, const char*) {
    std::string data;
    for (const auto& field : ini[key]) { data += field; data += '\0'; }
    if (data.size() >= size - 2) return size - 2;
    std::memcpy(out, data.data(), data.size()); out[data.size()] = 0; return data.size();
}
DWORD GetPrivateProfileStringA(const char*, const char*, const char* fallback, char* out, DWORD size, const char*) {
    std::snprintf(out, size, "%s", fallback); return std::strlen(out);
}
namespace Drivables {
    struct Config { unsigned routeClass = 0; char trafficGroup[32] = {}; };
    std::map<unsigned, Config> profiles;
    Config* ProfileForForm(unsigned id) { auto i = profiles.find(id); return i == profiles.end() ? nullptr : &i->second; }
    template<class... Args> void Log(const char*, Args...) {}
    namespace RideShares {
        Table table;
        std::vector<UInt32> lastPool;
        bool GroupEnabled(const char* group) { return ShareOf(table, group) > 0; }
        UInt32 PickRide(const std::vector<UInt32>& pool, const char*) {
            lastPool = pool;
            std::vector<Member> members;
            for (auto id : pool) members.push_back({uint32_t(id), profiles[unsigned(id)].trafficGroup});
            Pick pick;
            bool ok = Choose(table, members, .5, .5, pick);
            return ok ? pick.formID : 0;
        }
    }
}
'''

tests = r'''
int main() {
    using namespace Drivables;
    using namespace Drivables::RouteAccess;
    const auto truck = ClassOf("truck"), car = ClassOf("car"), horse = ClassOf("horse");
    assert(truck && car && horse && truck != car);
    assert(ClassOf(" TRUCK\t") == truck && !ClassOf("truk"));
    uint32_t mask = 0;
    assert(ParseClasses("car, horse,truck", mask) && mask == (car|horse|truck));
    for (const char* text : {"", "truck,", ",truck", "truck,,car", "truck,typo", "*"})
        assert(!ParseClasses(text, mask));
    assert(RoadKey("FalloutNV_ESM-0DA726\\Sloan-Primm.TXT") == "falloutnv_esm-0da726/sloan-primm");
    Policy free = Read("world/free.txt");
    assert(free.Allows(kUnclassified) && free.Allows(truck));
    ini["world/ditch"] = {"sExcludedClasses=truck", "sReason=ditch"};
    Policy ditch = Read("world\\ditch.txt");
    assert(!ditch.Allows(truck) && ditch.Allows(car) && !ditch.Allows(kUnclassified));
    assert(ditch.Allows(car|truck) && !ditch.AllowsAll(car|truck));
    assert(Compatible(ditch, car|truck, horse) && !Compatible(ditch, car, truck));
    ini["world/horse"] = {"sAllowedClasses=horse,truck", "sExcludedClasses=truck"};
    auto riding = Read("world/horse.txt");
    assert(riding.Allows(horse) && !riding.Allows(truck) && !riding.Allows(car));
    for (const auto& bad : std::vector<std::vector<std::string>>{
            {"sExcludedClasses=truk"}, {"sExcludedClasses="}, {"sAllowClasses=car"},
            {"sAllowedClasses=car", "sAllowedClasses=truck"}, {"malformed"}, {std::string(4096, 'x')}}) {
        ini["world/bad"] = bad;
        auto policy = Read("world/bad.txt");
        assert(!policy.valid && !policy.Allows(car) && !policy.Allows(kUnclassified));
    }
    TESForm a{1, 0}, b{2, 0}, c{3, 0}, unknown{4, 0};
    forms = {{1,&a}, {2,&b}, {3,&c}, {4,&unknown}};
    profiles[1].routeClass = truck; profiles[2].routeClass = car; profiles[3].routeClass = horse;
    BGSListForm leaders; leaders.refID = 100; leaders.typeID = kFormType_BGSListForm;
    leaders.list.entries = {&a, &a, &b, &b, &c, nullptr, &unknown}; forms[100] = &leaders;
    Pool pool = Capture(100, false);
    assert(pool.forms.size() == 6 && pool.classes == (truck|car|horse|kUnclassified));
    unsigned cars = 0, horses = 0;
    std::srand(1);
    for (unsigned i=0; i<12000; ++i) {
        auto id = Pick(pool, ditch);
        assert(id == 2 || id == 3);
        cars += id == 2; horses += id == 3;
    }
    assert(cars > horses*1.8 && cars < horses*2.2);
    Group group;
    assert(Plan(pool, Capture(3, false), ditch, 4, group));
    assert(ditch.AllowsAll(group.classes) && group.forms[1] == 3 && group.forms[3] == 3);
    assert(!Plan(pool, Capture(1, false), ditch, 2, group) && !group.classes && !group.forms[0]);
    assert(!Plan(pool, pool, ditch, 5, group));
    assert(!Plan(pool, pool, ditch, 0, group));
    assert(Capture(999, false).forms.empty());
    assert(!ditch.Allows(Capture(4, false).classes));
    std::strcpy(profiles[3].trafficGroup, "Disabled");
    RideShares::table.groups.push_back({"Disabled",0});
    Pool shared = Capture(100, true);
    assert(!(shared.classes & horse));
    assert(Pick(shared, ditch) == 2);
    assert(RideShares::lastPool == std::vector<UInt32>({2,2}));
    forms.erase(2);
    assert(!Pick(shared, ditch));
    leaders.list.entries.assign(kMaxPool+1, &a);
    assert(Capture(100, false).forms.empty());
    leaders.list.entries.assign(kMaxPool, &a);
    assert(Capture(100, false).forms.size() == kMaxPool);
    std::puts("route access: parsing, group eligibility, weighted pools, unknown profiles and bounded planning passed");
}
'''


def main():
    source = (ROOT / 'src/RouteAccess.cpp').read_text()
    source = '\n'.join(line for line in source.splitlines() if not line.startswith('#include'))
    with tempfile.TemporaryDirectory(prefix='route-access-') as tmp:
        path = Path(tmp) / 'test.cpp'
        path.write_text(fixture + source + tests)
        for name, flags in [('release', ['-O2']), ('sanitized', ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer'])]:
            exe = Path(tmp) / name
            subprocess.run([os.environ.get('CXX', 'g++'), '-std=c++17', '-Wall', '-Wextra', '-Werror',
                            '-I', str(ROOT), *flags, str(path), '-o', str(exe)], check=True)
            subprocess.run([str(exe)], check=True)


if __name__ == '__main__':
    main()
