"""exercise player-horse eligibility and native combat-group selection offline."""
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

root = Path(__file__).resolve().parents[1]
ownership = (root / "drivables/HorseOwnership.cpp").read_text()
source = (root / "drivables/HorseFriendlyFire.cpp").read_text()


def block(text, name):
    start = text.index(name)
    brace = text.index("{", start)
    end, depth = brace + 1, 1
    while depth:
        depth += (text[end] == "{") - (text[end] == "}")
        end += 1
    return text[start:end]


fixture = r'''
#include "drivables/HorseOwnershipPolicy.h"
#include <cassert>
#include <cstdio>
#define __fastcall
using UInt32 = unsigned;
struct TESForm { UInt32 refID = 0; };
struct TESObjectREFR : TESForm {
 bool horse = true, deleted = false;
 TESForm* owner = nullptr;
};
struct Actor : TESObjectREFR {
 bool combat = false;
 bool IsInCombat(bool) { return combat; }
};
struct CombatActors { unsigned count = 0; Actor* target = nullptr; } group;
struct PlayerCharacter : Actor {
 TESForm* baseForm = nullptr;
 bool pcInCombat = false;
 CombatActors* group = nullptr;
 CombatActors* GetCombatGroup() { return group; }
 static PlayerCharacter* GetSingleton();
} player;
PlayerCharacter* PlayerCharacter::GetSingleton() { return &player; }
unsigned nativeCalls = 0;
template<class R> R ThisCall(UInt32 address, CombatActors* group) {
 assert(address == 0x5A4320); ++nativeCalls; return group->count;
}
template<class R> R ThisCall(UInt32 address, CombatActors* group, Actor* horse) {
 assert(address == 0x9865B0); ++nativeCalls; return group->target == horse;
}
void Log(const char*, ...) {}
namespace HorseOwnership {
 HorseOwnershipPolicy::State s_state;
 bool IsHorse(TESObjectREFR* ref) { return ref && ref->horse && !ref->deleted; }
 TESForm* NativeOwner(TESObjectREFR* ref) { return ref->owner; }
 bool PlayerIsNativeOwner(TESForm* owner, PlayerCharacter* pc) {
  return owner == pc || owner == pc->baseForm;
 }
 OWNERSHIP
 BELONGS
 UInt32 ridden = 0;
 UInt32 CurrentRiddenHorseRefID() { return ridden; }
 HorseExperiencePolicy::State Experience(UInt32 id) {
  const auto* entry = s_state.Find(id);
  return entry ? entry->experience : HorseExperiencePolicy::Generate(id);
 }
}
struct AttackFrame { Actor* victim; int allowance; UInt32 relation; };
constexpr UInt32 kEnemyRelation = 1;
bool s_installed = true;
unsigned s_mainThread = 1, currentThread = 1;
unsigned GetCurrentThreadId() { return currentThread; }
'''.replace("OWNERSHIP", block(ownership, "bool IsOwned(TESObjectREFR* horse)")).replace(
    "BELONGS", block(ownership, "bool Belongs(TESObjectREFR* horse)"))

production = "\n".join(block(source, name) for name in (
    "static bool ExternalCombat(", "static bool Tolerated(", "static bool __fastcall ApplyAllowance(",
    "bool PreserveWait("))

checks = r'''
int main() {
 TESForm playerBase, stranger, faction;
 player.baseForm = &playerBase;
 Actor horse, other;
 horse.refID = 42; other.refID = 43;
 assert(!HorseOwnership::IsOwned(nullptr));
 assert(!HorseOwnership::IsOwned(&horse));
 horse.owner = &playerBase;
 assert(HorseOwnership::IsOwned(&horse)); //owned without stable registration
 horse.owner = &player;
 assert(HorseOwnership::IsOwned(&horse));
 horse.owner = &stranger;
 assert(!HorseOwnership::IsOwned(&horse));
 HorseOwnership::s_state.RegisterStable(42, 99, HorseOwnershipPolicy::kStolen);
 assert(!HorseOwnership::IsOwned(&horse)); //stolen stable horse
 horse.owner = nullptr;
 assert(!HorseOwnership::IsOwned(&horse)); //stolen history is not ownership
 HorseOwnership::s_state.RecordOwned(42);
 assert(HorseOwnership::IsOwned(&horse)); //saved ownership with missing native extra
 HorseOwnership::s_state.RemoveStable(42);
 assert(HorseOwnership::IsOwned(&horse));
 horse.owner = &faction;
 assert(!HorseOwnership::IsOwned(&horse)); //faction permission is insufficient
 horse.owner = &playerBase; horse.deleted = true;
 assert(!HorseOwnership::IsOwned(&horse));
 horse.deleted = false; horse.horse = false;
 assert(!HorseOwnership::IsOwned(&horse));
 horse.horse = true;

 {
  HorseOwnershipPolicy::State saved = HorseOwnership::s_state;
  HorseOwnership::s_state = {};
  Actor mare; mare.refID = 77;
  assert(!HorseOwnership::Belongs(nullptr) && !HorseOwnership::Belongs(&mare));
  mare.owner = &stranger;
  HorseOwnership::s_state.RecordMount(77, 99, HorseOwnershipPolicy::kStolen);
  assert(!HorseOwnership::Belongs(&mare)); //an unregistered stolen ride
  HorseOwnership::s_state.RegisterStable(77, 99, HorseOwnershipPolicy::kStolen);
  assert(HorseOwnership::Belongs(&mare)); //registration decides
  HorseOwnership::s_state.RemoveStable(77);
  assert(!HorseOwnership::Belongs(&mare)); //removed from the stable
  mare.owner = &playerBase;
  assert(HorseOwnership::Belongs(&mare)); //natively owned without registration
  mare.owner = nullptr;
  HorseOwnership::s_state.RecordOwned(77);
  assert(HorseOwnership::Belongs(&mare)); //saved ownership with no native owner
  mare.owner = &stranger;
  assert(!HorseOwnership::Belongs(&mare)); //a foreign owner outranks stale saved ownership
  HorseOwnership::s_state.RegisterStable(77, 0, HorseOwnershipPolicy::kOwned);
  assert(HorseOwnership::Belongs(&mare));
  mare.horse = false;
  assert(!HorseOwnership::Belongs(&mare));
  HorseOwnership::s_state = saved;
 }

 AttackFrame frame{&horse, -1, 0};
 assert(ApplyAllowance(&frame) && frame.allowance == 2 && nativeCalls == 0);
 for (unsigned relation : {2u, 3u}) {
  frame.relation = relation; frame.allowance = -1;
  assert(ApplyAllowance(&frame) && frame.allowance == 2); //ITR ally/friend modes
 }
 frame.relation = 1; frame.allowance = -1;
 assert(!ApplyAllowance(&frame) && frame.allowance == -1); //enemy branch is preserved
 frame.relation = 0;
 horse.owner = &stranger;
 assert(!ApplyAllowance(&frame) && frame.allowance == -1);
 HorseOwnership::ridden = horse.refID;
 assert(ApplyAllowance(&frame) && frame.allowance == 2); //the horse the player rides, whoever owns it
 assert(PreserveWait(&horse, &player));
 HorseOwnership::ridden = 0; frame.allowance = -1;
 HorseOwnership::s_state.RegisterStable(42, 99, HorseOwnershipPolicy::kStolen);
 assert(ApplyAllowance(&frame) && frame.allowance == 2); //registered while a stranger still owns it, as a stolen stable horse is
 assert(PreserveWait(&horse, &player));
 HorseOwnership::s_state.RemoveStable(42); frame.allowance = -1;
 assert(!ApplyAllowance(&frame) && frame.allowance == -1); //removed from the stable
 assert(!PreserveWait(&horse, &player));
 horse.owner = &playerBase;
 player.pcInCombat = true;
 assert(ApplyAllowance(&frame) && frame.allowance == 2); //no combat group
 player.group = &group;
 assert(ApplyAllowance(&frame) && frame.allowance == 2); //empty group
 group.count = 1; group.target = &horse;
 assert(ApplyAllowance(&frame) && frame.allowance == 2); //horse alone is not external combat
 group.target = &other;
 assert(ApplyAllowance(&frame) && frame.allowance == 3); //waiting horse, player fights another
 group.count = 2; group.target = &horse;
 assert(ApplyAllowance(&frame) && frame.allowance == 3); //another target besides horse
 player.pcInCombat = false;
 assert(ApplyAllowance(&frame) && frame.allowance == 2); //stale group after combat

 assert(PreserveWait(&horse, &player));
 assert(!PreserveWait(&horse, &other));
 assert(!PreserveWait(&horse, nullptr));
 horse.combat = true;
 assert(!PreserveWait(&horse, &player));
 horse.combat = false; horse.owner = &stranger;
 assert(!PreserveWait(&horse, &player));
 horse.owner = &playerBase; s_installed = false;
 assert(!PreserveWait(&horse, &player)); //failed hook must preserve old wait behavior
 s_installed = true; currentThread = 2; frame.allowance = -1;
 assert(!ApplyAllowance(&frame) && frame.allowance == -1);
 assert(!PreserveWait(&horse, &player)); //no saved-state access from a worker
 std::puts("horse friendly-fire contracts passed");
}
'''

with TemporaryDirectory(prefix="horse-friendly-fire-") as folder:
    cpp = Path(folder) / "harness.cpp"
    binary = Path(folder) / "harness"
    cpp.write_text(fixture + production + checks)
    subprocess.run(["g++", "-std=c++17", "-O1", "-g", "-fsanitize=address,undefined",
                    "-fno-omit-frame-pointer", "-I", str(root), str(cpp),
                    "-o", str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
