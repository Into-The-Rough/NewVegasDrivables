"""run production PlayerSide::Holds over every side source and check the ram wiring."""
from pathlib import Path
import re
import subprocess
from tempfile import TemporaryDirectory

root = Path(__file__).resolve().parents[1]
source = (root / "drivables/PlayerSide.cpp").read_text()
source = re.sub(r'^#include "[^"]+"\n', "", source, flags=re.M)
combat = (root / "drivables/VehicleCombat.cpp").read_text()
havok = (root / "drivables/HavokPhysics.cpp").read_text()


def block(text, name):
    start = text.index(name)
    brace = text.index("{", start)
    end, depth = brace + 1, 1
    while depth:
        depth += (text[end] == "{") - (text[end] == "}")
        end += 1
    return text[start:end]


def flat(text):
    return re.sub(r"\s+", " ", text)


provoke = flat(block(combat, "void ProvokeRider("))
first = provoke[provoke.index("{") + 1:].strip()
assert first.startswith("if (!s_aiDriving && PlayerSide::Holds(ResolveActor(refID))) return;"), \
    "a player-driven ram on the player's side never queues a provocation"
retry = flat(block(combat, "static bool TryProvokeRider("))
assert "PlayerSide::Holds(actor)" in retry, "the retry rechecks the side each attempt"
for name, text in (("VehicleCombat.cpp", combat), ("HavokPhysics.cpp", havok)):
    for call in re.finditer(r"ProvokeRider\(", text):
        line_start = text.rindex("\n", 0, call.start())
        context = text[text.rindex("\n", 0, line_start - 1):call.start()]
        assert "isTeammate" not in context, f"{name} keeps an inline teammate check before ProvokeRider"
assert "isTeammate" not in retry, "the retry uses the side check, not a teammate subset"
run_over = flat(block(combat, "void UpdateRunOver("))
assert "DamageHealthAndFatigue(dmg" in run_over and "RunOverPush::Hit(" in run_over, \
    "rams keep their damage and shove"

fixture = r'''
#include <cassert>
#include <cstdio>
#include <set>
using UInt32 = unsigned;
struct TESForm { UInt32 refID = 0; };
struct Actor : TESForm {
 bool isTeammate = false;
 TESForm* owner = nullptr;
 bool ownedByPlayer = false;
 TESForm* GetOwner() { return owner; }
 bool IsOwnedByActor(Actor*, bool includeFaction) { assert(includeFaction); return !owner || ownedByPlayer; }
};
struct PlayerCharacter : Actor { static PlayerCharacter* GetSingleton(); } player;
PlayerCharacter* PlayerCharacter::GetSingleton() { return &player; }
namespace Drivables {
 constexpr UInt32 kPassengerCapacity = 3;
 std::set<UInt32> passengers, seated, companionHorses, playerHorses, tethered;
 bool IsCompanionPassenger(UInt32 id) { return passengers.count(id) != 0; }
 UInt32 SeatedCompanions(UInt32* refs, UInt32 capacity) {
  UInt32 count = 0;
  for (UInt32 id : seated) if (count < capacity) refs[count++] = id;
  return count;
 }
 namespace CompanionMounts { bool OwnsHorse(unsigned id) { return companionHorses.count(id) != 0; } }
 namespace HorseOwnership { bool Belongs(TESForm* horse) { return horse && playerHorses.count(horse->refID) != 0; } }
 namespace HorseTethers { bool Contains(UInt32 id) { return tethered.count(id) != 0; } }
}
'''

checks = r'''
using namespace Drivables;
int main() {
 Actor stranger; stranger.refID = 0x10;
 assert(!PlayerSide::Holds(nullptr));
 assert(!PlayerSide::Holds(&stranger)); //no owner reads as owned by everyone, never the player's side
 assert(PlayerSide::Holds(&player));
 TESForm foreign;
 stranger.owner = &foreign;
 assert(!PlayerSide::Holds(&stranger));
 stranger.ownedByPlayer = true;
 assert(PlayerSide::Holds(&stranger)); //natively owned by the player or the player's faction
 stranger.owner = nullptr; stranger.ownedByPlayer = false;
 struct Row { const char* name; std::set<UInt32>* table; };
 Row rows[] = {{"companion passenger", &passengers}, {"seated companion", &seated},
  {"companion's horse", &companionHorses}, {"player's horse", &playerHorses}, {"tethered horse", &tethered}};
 for (Row& row : rows) {
  row.table->insert(stranger.refID);
  if (!PlayerSide::Holds(&stranger)) { std::printf("FAIL %s\n", row.name); return 1; }
  row.table->clear();
  assert(!PlayerSide::Holds(&stranger));
 }
 stranger.isTeammate = true;
 assert(PlayerSide::Holds(&stranger));
 std::puts("PASS player side table: teammates, passengers, seated companions, companion horses, player horses, tethers, native ownership");
}
'''

with TemporaryDirectory(prefix="player-side-") as folder:
    cpp = Path(folder) / "harness.cpp"
    binary = Path(folder) / "harness"
    cpp.write_text(fixture + source + checks)
    subprocess.run(["g++", "-std=c++17", "-O1", "-g", "-fsanitize=address,undefined",
                    str(cpp), "-o", str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
print("PASS player side ram wiring: early return, retry recheck, no inline teammate checks, damage and shove kept")
