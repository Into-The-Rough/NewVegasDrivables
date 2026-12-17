"""Exercise saved affinity snapshots with present and unavailable horse references."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / 'drivables/HorseOwnership.cpp').read_text()


def function(marker):
    start = source.index(marker)
    end = source.index('{', start) + 1
    depth = 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


fixture = r'''
#include <cassert>
#include <cstdio>
#include <map>
#include <vector>
#include <string>
using UInt32 = unsigned;
using UInt8 = unsigned char;
#include "drivables/HorseOwnership.h"
#include "drivables/HorseOwnershipPolicy.h"
#include "drivables/MountNoun.h"
template<size_t N> void strcpy_s(char (&dest)[N], const char* src) {
 assert(std::strlen(src) < N); std::strcpy(dest, src);
}
struct TESForm {
 UInt32 refID = 0;
 bool reference = false;
 const char* name = "Horse";
 bool GetIsReference() const { return reference; }
 const char* GetName() const { return name; }
};
class TESObjectREFR : public TESForm {
public:
 TESForm* baseForm = nullptr;
 bool isHorse = true;
 void* root=this;void* GetRefNiNode(){return root;}
 TESForm* GetOwner() { return nullptr; }
};
unsigned actorReads = 0;
struct Actor : TESObjectREFR {
 bool GetDead() { ++actorReads; return false; }
 bool IsInCombat(bool) { ++actorReads; return false; }
 Actor* GetCombatTarget() { ++actorReads; return nullptr; }
};
struct PlayerCharacter : Actor {
 static PlayerCharacter* GetSingleton() { return nullptr; }
};
std::map<UInt32, TESForm*> forms;
UInt32 ridden = 0, companionMount = 0;
TESForm* LookupForm(UInt32 id) { auto row = forms.find(id); return row == forms.end() ? nullptr : row->second; }
bool IsHorse(TESObjectREFR* horse) { return horse->isHorse; }
UInt32 GetPlayerVehicle() { return ridden; }
UInt32 RideDriverForVehicle(UInt32 id) { return id == companionMount ? 42 : 0; }
bool PlayerOwns(TESObjectREFR*, TESForm*, PlayerCharacter*) { return false; }
namespace Drivables { const char* MountNounOf(TESObjectREFR*) { return "horse"; } }
namespace Drivables::HorseCoat {
 View Inspect(unsigned id,TESObjectREFR*) {return {true,true,id==1?.8f:0.f,id==1?1.f:0.f,id==1?.8f:0.f};}
}
namespace Drivables::WildHorses {
 bool Untamed(unsigned) { return false; }
 bool Traits(unsigned, HorseExperiencePolicy::State&) { return false; }
 const char* Name(unsigned) { return nullptr; }
}
namespace Drivables::HorseOwnership {
static HorseOwnershipPolicy::State s_state;
'''

production = '\n'.join(function(marker) for marker in (
    'static TESObjectREFR* ResolveHorse(', 'static TESForm* NativeOwner(',
    'static void FillNameInfo(', 'HorseExperiencePolicy::State Experience(',
    'HorseAffinity::View AffinityView(', 'bool GetHorseInfo(',
    'UInt32 GetStableHorses('))

tests = r'''
}
using namespace Drivables;
using namespace Drivables::HorseOwnership;
unsigned checks = 0;
void Check(bool value) { ++checks; assert(value); }
struct Wire {
 std::vector<std::uint8_t> bytes;
 size_t cursor = 0;
 void Write8(std::uint8_t v) { bytes.push_back(v); }
 void Write32(std::uint32_t v) { for (unsigned n = 0; n < 4; ++n) Write8(v >> (n * 8)); }
 std::uint8_t Read8() { return bytes.at(cursor++); }
 std::uint32_t Read32() { std::uint32_t v = 0; for (unsigned n = 0; n < 4; ++n) v |= std::uint32_t(Read8()) << (n * 8); return v; }
 bool ResolveRefID(std::uint32_t id, std::uint32_t& result) { result = id + 10; return true; }
};
Wire Save() { Wire wire; HorseOwnershipPolicy::WriteRecordBody(wire, s_state); return wire; }
int main() {
 TESForm base; base.refID = 100; base.name = "Chestnut";
 Actor horse; horse.refID = 1; horse.reference = true; horse.baseForm = &base;
 forms[1] = &horse;
 for (unsigned id = 1; id <= 3; ++id) {
  s_state.RegisterStable(id, 0, HorseOwnershipPolicy::kOwned);
  auto experience = HorseExperiencePolicy::Generate(id);
  experience.bond = id == 1 ? 6321 : id == 2 ? 4900 : 10000;
  s_state.SetExperience(id, experience);
 }
 s_state.SetCustomName(2, "Willow");
 auto entry = *s_state.Find(2);
 entry.affinity.stage = entry.affinity.announced = HorseAffinityPolicy::Trusted;
 Check(s_state.SetAffinity(2, entry.experience, entry.affinity));
 const auto before = Save().bytes;
 StableHorseInfo rows[3];
 Check(GetStableHorses(rows, 3) == 3);
 Check(rows[0].name.refID == 1 && rows[0].available);
 Check(std::strcmp(rows[0].affinity.text, "Affinity: Trusted - 63%") == 0);
 Check(rows[1].name.refID == 2 && !rows[1].available);
 Check(std::strcmp(rows[1].name.displayName, "Willow") == 0);
 Check(std::strcmp(rows[1].affinity.text, "Affinity: Trusted - 49%") == 0);
 Check(rows[2].name.refID == 3 && !rows[2].available);
 Check(std::strcmp(rows[2].affinity.text, "Affinity: Close - 100%") == 0);
 Check(Save().bytes == before);
 Check(std::strstr(rows[0].companion.condition,"Dusty | Wet | Sweaty")!=nullptr);
 Check(std::strstr(rows[1].companion.condition,"Stored coat:")!=nullptr);
 auto savedPersonality=std::string(rows[1].companion.personality);
 const auto loadedReads = actorReads;
 for (unsigned i = 0; i < 100; ++i) {
  StableHorseInfo info;
  Check(GetHorseInfo(2, info) && !info.available);
  Check(std::strcmp(info.affinity.text, rows[1].affinity.text) == 0);
 }
 Check(actorReads == loadedReads && Save().bytes == before);
 s_state.SetActiveHorse(2);
 Check(GetStableHorses(rows, 3) == 3 && rows[1].active && !rows[0].active);
 Check(std::strcmp(rows[0].affinity.text, "Affinity: Trusted - 63%") == 0);
 Check(std::strcmp(rows[1].affinity.text, "Affinity: Trusted - 49%") == 0);
 forms.clear();
 actorReads = 0;
 Check(GetStableHorses(rows, 3) == 3 && !rows[0].available && actorReads == 0);
 Check(std::strcmp(rows[0].affinity.text, "Affinity: Trusted - 63%") == 0);
 forms[1] = &horse;
 Check(GetHorseInfo(1, rows[0]) && rows[0].available);
 Check(std::strcmp(rows[0].affinity.text, "Affinity: Trusted - 63%") == 0);
 Check(GetStableHorses(rows, 1) == 1 && GetStableHorses(nullptr, 3) == 0);
 StableHorseInfo unknown;
 Check(!GetHorseInfo(99, unknown) && !unknown.name.refID);
 Check(std::strcmp(HorseAffinity::Describe(AffinityView(99)).text, "Affinity: Unavailable") == 0);
 horse.refID = 99; forms[99] = &horse;
 Check(GetHorseInfo(99, unknown) && unknown.available && !unknown.stabled);
 Check(std::strcmp(unknown.affinity.text, "Affinity: Unavailable") == 0);
 Check(!s_state.Find(99));
 Wire wire = Save();
 forms.clear(); s_state.Clear();
 HorseOwnershipPolicy::LoadState load; load.CallbackStarted();
 auto loaded = HorseOwnershipPolicy::ReadRecordBody(wire, load, s_state,
  HorseAffinitySave::kVersion, wire.bytes.size(), 4096);
 Check(loaded.status == HorseOwnershipPolicy::kRecordLoaded && loaded.loaded == 3);
 Check(GetStableHorses(rows, 3) == 3 && rows[1].active);
 Check(rows[0].name.refID == 11 && std::strcmp(rows[0].affinity.text, "Affinity: Trusted - 63%") == 0);
 Check(rows[1].name.refID == 12 && std::strcmp(rows[1].affinity.text, "Affinity: Trusted - 49%") == 0);
 Check(std::string(rows[1].companion.personality)==savedPersonality);
 Check(rows[2].name.refID == 13 && std::strcmp(rows[2].affinity.text, "Affinity: Close - 100%") == 0);
 HorseAffinity::View view; view.known = true;
 for (unsigned bond : {0u, 999u, 1000u, 4999u, 5000u, 7999u, 8000u, 10000u}) {
  view.bond = bond;
  auto experience = HorseExperiencePolicy::Generate(99); experience.bond = bond;
  view.stage = HorseAffinityPolicy::Migrate(experience, 0, 99).stage;
  auto display = HorseAffinity::Describe(view);
  Check(std::strlen(display.text) < sizeof(display.text));
  Check(std::strstr(display.text, HorseAffinityPolicy::Label(view.stage)) != nullptr);
 }
 std::printf("Horse affinity display: %u checks passed\n", checks);
}
'''

with TemporaryDirectory(prefix='horse-affinity-display-') as temp:
    path = Path(temp)
    (path / 'test.cpp').write_text(fixture + production + tests)
    subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-fsanitize=address,undefined',
                    '-I', str(ROOT), '-include', str(ROOT / 'tests/msvc_compat.h'),
                    str(path / 'test.cpp'), '-o', str(path / 'test')], check=True)
    subprocess.run([str(path / 'test')], check=True)
