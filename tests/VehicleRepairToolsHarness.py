#!/usr/bin/env python3
"""Exercise the production repair transaction at native inventory callback boundaries."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / 'drivables/VehicleRepairTools.cpp').read_text()
body = source[source.index('namespace Drivables::VehicleRepairTools'):]
prefix = r'''
#include <cassert>
#include <cstdio>
#include <functional>
#include <cmath>
#include <climits>
#include "drivables/VehicleRepairTools.h"
using UInt32 = unsigned;
using SInt32 = int;
constexpr unsigned kFormType_TESObjectMISC = 1;
struct TESForm { unsigned refID = 0, typeID = kFormType_TESObjectMISC; };
struct TESObjectREFR : TESForm {
 int tools = 0;
 bool alive = true;
 void AddItem(TESForm*, void*, int);
};
struct PlayerCharacter : TESObjectREFR { static PlayerCharacter* GetSingleton(); };
static TESObjectREFR vehicle;
static PlayerCharacter player, replacement;
static PlayerCharacter* activePlayer = &player;
PlayerCharacter* PlayerCharacter::GetSingleton() { return activePlayer; }
namespace Drivables {
struct Config { bool storage = true; } config;
static TESForm item;
static bool itemPresent, racing, context, key, applyOK, removalOK;
static unsigned generation, profileGeneration, removals, refunds, repairs, snapshots;
static std::function<void()> onRemove, onSnapshot, onRefund;
static float lastRestore;
static VehicleServicePolicy::ServiceSnapshot damage;
namespace VehicleServiceQuery {
 struct Token { unsigned refID, generation, profiles; };
 Token Capture(TESObjectREFR* v) { return {v->refID, generation, profileGeneration}; }
 bool Current(Token t) {
  return t.generation == generation && t.profiles == profileGeneration && vehicle.alive;
 }
}
unsigned SharedVehicleForm(unsigned id) { return id | 0x07000000; }
TESForm* LookupForm(unsigned id) {
 if (id == item.refID) return itemPresent ? &item : nullptr;
 if (id == vehicle.refID) return vehicle.alive ? &vehicle : nullptr;
 if (id == player.refID) return activePlayer;
 return nullptr;
}
bool HasVehicleStorage(const Config& c) { return c.storage; }
int RefItemCount(TESObjectREFR* ref, TESForm* f) {
 if (!ref || !f) return 0;
 assert(ref->alive && f == &item);
 return ref->tools;
}
void RefRemoveItem(TESObjectREFR* ref, TESForm* f, int n) {
 assert(f == &item && n > 0 && ref->tools >= n);
 ++removals;
 if (removalOK) ref->tools -= n;
 auto callback = onRemove;
 if (callback) callback();
}
TESObjectREFR* ResolveVehicleServiceRef(unsigned id, Config*& c) {
 c = &config;
 return vehicle.alive && id == vehicle.refID ? &vehicle : nullptr;
}
bool InteractionKeyPresent(TESObjectREFR*, const Config&, PlayerCharacter*, bool) { return key; }
bool ServiceContextMatches(TESObjectREFR*) { return context; }
bool BuildVehicleServiceSnapshot(TESObjectREFR*, const Config&, VehicleServicePolicy::ServiceSnapshot& s) {
 auto token = VehicleServiceQuery::Capture(&vehicle);
 ++snapshots;
 auto callback = onSnapshot;
 if (callback) callback();
 if (!VehicleServiceQuery::Current(token)) return false;
 s = damage;
 VehicleRepairTools::Count(&vehicle, config, s.cargoTools, s.playerTools);
 return true;
}
namespace Racing { bool Active() { return racing; } }
bool RepairVehicleDamage(unsigned id, float restore) {
 assert(id == vehicle.refID && vehicle.alive);
 ++repairs;
 lastRestore = restore;
 if (applyOK) {
  assert(restore >= 0 && restore <= damage.missingHealth);
  damage.missingHealth -= restore;
  damage.flatTyres = damage.missingDoors = damage.deadLamps = damage.hoodState = damage.bootState = 0;
  damage.glassShattered = false;
 }
 return applyOK;
}
void Log(const char*, ...) {}
}
void TESObjectREFR::AddItem(TESForm* f, void*, int n) {
 using namespace Drivables;
 assert(f == &item && n > 0 && alive);
 tools += n; ++refunds;
 auto callback = onRefund; onRefund = {};
 if (callback) callback();
}
'''
tests = r'''
using namespace Drivables;
using namespace Drivables::VehicleRepairTools;
void Reset() {
 vehicle = {}; vehicle.refID = 17;
 player = {}; player.refID = 20;
 replacement = {}; replacement.refID = 20;
 activePlayer = &player;
 item = {}; item.refID = SharedVehicleForm(VehicleServicePolicy::kCarRepairToolsLocal);
 config = {}; damage = {}; damage.maxHealth = 100; damage.missingHealth = 95;
 itemPresent = context = key = applyOK = removalOK = true;
 racing = false; generation = profileGeneration = removals = refunds = repairs = snapshots = 0;
 onRemove = onSnapshot = onRefund = {};
 lastRestore = -1;
}
auto Quote() {
 auto s = damage;
 Count(&vehicle, config, s.cargoTools, s.playerTools);
 return VehicleServicePolicy::BuildRepairQuote(s);
}
bool Fix() { return vehicle.alive && Repair(&vehicle, config, Quote()); }
int main() {
 for (int cargo = 0; cargo <= 5; ++cargo) for (int carried = 0; carried <= 5; ++carried)
 for (bool storage : {false, true}) for (int skill : {0, 50, 100}) {
  Reset(); vehicle.tools = cargo; player.tools = carried; config.storage = storage;
  damage.repairSkill = float(skill); damage.flatTyres = 15; damage.missingDoors = 3;
  int required = skill == 0 ? 4 : skill == 50 ? 3 : 2;
  int fromCargo = storage ? std::min(required, cargo) : 0;
  int fromPlayer = std::min(required - fromCargo, carried);
  int used = fromCargo + fromPlayer;
  auto quote = Quote();
  assert(quote.toolsRequired == required && quote.toolsUsed == used);
  bool ok = Repair(&vehicle, config, quote); assert(ok == (used > 0));
  assert(vehicle.tools == cargo - fromCargo && player.tools == carried - fromPlayer);
  assert(removals == unsigned((fromCargo > 0) + (fromPlayer > 0)) && repairs == unsigned(ok) && !refunds);
  if (ok) {
   float expected = std::min(95.0f, (30.0f + 0.3f * skill) * used);
   assert(std::fabs(lastRestore - expected) < .001f);
   assert(std::fabs(damage.missingHealth - (95 - expected)) < .001f);
   assert(!damage.flatTyres && !damage.missingDoors);
   assert(!Fix());
  }
 }
 Reset(); player.tools = INT_MAX; vehicle.tools = INT_MAX;
 assert(Fix() && vehicle.tools == INT_MAX - 4 && player.tools == INT_MAX);
 for (int reason = 0; reason < 5; ++reason) {
  Reset(); player.tools = 2;
  if (reason == 0) itemPresent = false;
  if (reason == 1) item.typeID = 8;
  if (reason == 2) racing = true;
  if (reason == 3) damage = {};
  if (reason == 4) context = false;
  assert(!Fix() && !removals && !repairs && player.tools == 2);
 }
 Reset(); player.tools = 2; removalOK = false;
 assert(!Fix() && removals == 1 && !repairs && !refunds && player.tools == 2);
 for (int boundary : {1, 2}) for (int reason = 0; reason < 8; ++reason) {
  Reset(); vehicle.tools = 1; player.tools = 3;
  onRemove = [=] {
   if (removals != unsigned(boundary)) return;
   if (reason == 0) applyOK = false;
   if (reason == 1) damage.missingHealth = 70;
   if (reason == 2) racing = true;
   if (reason == 3) context = false;
   if (reason == 4) key = false;
   if (reason == 5) damage.repairSkill = 50;
   if (reason == 6) config.storage = false;
   if (reason == 7) damage.flatTyres = 3;
  };
  assert(!Fix());
  assert(vehicle.tools == 1 && player.tools == 3);
  assert(refunds == removals && repairs == unsigned(reason == 0));
 }
 for (bool snapshot : {false, true}) for (unsigned boundary : {1, 2})
 for (int reason = 0; reason < 5; ++reason) {
  Reset(); vehicle.tools = 1; player.tools = 3;
  auto callback = [=] {
   if ((snapshot ? snapshots : removals) != boundary) return;
   if (reason == 0) ++generation;
   if (reason == 1) ++profileGeneration;
   if (reason == 2) vehicle.alive = false;
   if (reason == 3) activePlayer = &replacement;
   if (reason == 4) itemPresent = false;
  };
  (snapshot ? onSnapshot : onRemove) = callback;
  assert(!Fix() && !repairs && !refunds);
  assert(removals == (snapshot ? boundary - 1 : boundary));
 }
 Reset(); vehicle.tools = 1; player.tools = 3;
 onRemove = [] { assert(!Fix()); };
 onSnapshot = [] { assert(!Fix()); };
 assert(Fix() && removals == 2 && repairs == 1 && !player.tools && !vehicle.tools);
 Reset(); vehicle.tools = 1; player.tools = 3;
 onRemove = [] { if (removals == 1) removalOK = false; };
 assert(!Fix() && removals == 2 && refunds == 1 && vehicle.tools == 1 && player.tools == 3);
 Reset(); player.tools = 4;
 onRemove = [] { ++player.tools; };
 assert(!Fix() && removals == 1 && refunds == 1 && player.tools == 4 && !repairs);
 Reset(); vehicle.tools = 1; player.tools = 3;
 onRemove = [] { if (removals == 1) --player.tools; };
 assert(!Fix() && removals == 1 && refunds == 1 && vehicle.tools == 1 && player.tools == 2 && !repairs);
 Reset(); vehicle.tools = 1; player.tools = 3; applyOK = false;
 onRefund = [] { ++generation; vehicle.alive = false; assert(!Fix()); };
 assert(!Fix() && refunds == 1 && removals == 2 && vehicle.tools == 1 && player.tools == 0);
 Reset(); vehicle.tools = 1; player.tools = 3; applyOK = false;
 onRefund = [] { assert(!Fix()); };
 assert(!Fix() && refunds == 2 && vehicle.tools == 1 && player.tools == 3);
 Reset(); player.tools = 4;
 auto quote = Quote(); damage.repairSkill = 100;
 assert(!Repair(&vehicle, config, quote) && !removals);
 Reset(); player.tools = 4; damage.missingHealth = 0; damage.glassShattered = true;
 assert(Fix() && player.tools == 3 && lastRestore == 0 && !damage.glassShattered);
 Reset(); player.tools = 1; damage.missingHealth = 10;
 assert(Fix() && player.tools == 0 && lastRestore == 10 && !damage.missingHealth);
 puts("repair tools: bulk, mixed sources, partial repairs, skill scaling, stale quotes, refunds and callback boundaries passed");
}
'''
with tempfile.TemporaryDirectory(prefix='drivables-repair-tools-') as temp:
    work = Path(temp)
    cpp = work / 'repair.cpp'
    cpp.write_text(prefix + body + tests)
    for mode, flags in [('optimized', ['-O2']), ('sanitized', ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie'])]:
        exe = work / mode
        subprocess.run(['g++', '-std=c++17', *flags, '-I', str(ROOT), str(cpp), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
