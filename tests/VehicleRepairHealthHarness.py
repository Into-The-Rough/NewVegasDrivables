#!/usr/bin/env python3
"""Run production hull and actor repair code against native health/callback contracts."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def block(source, signature):
    start = source.index(signature)
    end = source.index('{', start) + 1
    depth = 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


hull = (ROOT / 'drivables/OneBody.cpp').read_text()
transactions = (ROOT / 'drivables/VehicleServiceTransactions.cpp').read_text()
prefix = r'''
#include <algorithm>
#include <cassert>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <functional>
#include <map>
using UInt32 = unsigned;
constexpr unsigned kFormType_TESObjectREFR = 1, kAVCode_Health = 16;
static bool claimed = false, blocked = false, profile = true, exists = true;
static unsigned generation = 0, heals = 0, visuals = 0;
static float healed = 0;
static std::function<void()> onHeal;
struct TESForm {
 unsigned typeID = kFormType_TESObjectREFR, refID = 17;
 bool actor = false;
 bool IsActor() { return actor; }
};
struct TESObjectREFR : TESForm {};
struct Actor : TESObjectREFR {
 struct AV {
  float base = 100, health = 20;
  float GetBaseActorValue(unsigned id) { assert(id == kAVCode_Health); return base; }
  float GetActorValue(unsigned id) { assert(id == kAVCode_Health); return health; }
 } avOwner;
 void DamageActorValue(unsigned id, float gain, Actor* attacker) {
  assert(id == kAVCode_Health && gain > 0 && !attacker);
  healed = gain; ++heals;
  avOwner.health = std::min(avOwner.base, avOwner.health + gain);
  auto callback = onHeal;
  if (callback) callback();
 }
} vehicle;
namespace Drivables {
namespace CarCrush { bool IsClaiming(unsigned) { return claimed; } }
namespace Racing { bool ServiceBlocked(unsigned) { return blocked; } }
namespace VehicleServiceQuery {
 struct Token { unsigned generation; };
 Token Capture(TESObjectREFR*) { return {generation}; }
 bool Current(Token t) { return exists && t.generation == generation; }
}
TESForm* LookupForm(unsigned id) { return exists && id == vehicle.refID ? &vehicle : nullptr; }
bool ProfileForVehicle(TESObjectREFR*) { return profile; }
struct Config { float hullHealth = 1600; };
static Config config;
const Config* ProfileForForm(unsigned id) { return id == 1 ? &config : nullptr; }
namespace OneBody {
 constexpr float kMaxHealth = 1600;
 struct Hull { float hp = -1; bool crushed = false, destroyPending = false; unsigned profileForm = 1; };
 std::map<unsigned, Hull> s_hulls;
 unsigned s_destroyPending = 0;
 unsigned ProfileFormForHull(unsigned id) { auto it = s_hulls.find(id); return it == s_hulls.end() ? 0 : it->second.profileForm; }
 bool RepairHull(unsigned, float);
'''
body = block(hull, 'static float ProfileHealth(') + '\n' + block(hull, 'float MaxHealth(') + '\n' + block(hull, 'float Health(') + '\n' + block(hull, 'bool RepairHull(UInt32 hullRefID)') + '\n' + block(hull, 'bool RepairHull(UInt32 hullRefID, float healthToRestore)') + '\n}\n'
body += r'''
void Visual() { assert(exists); ++visuals; }
namespace BodyDeformation { void Repair(unsigned) { Visual(); } }
namespace PlaneDamage { void Repair(unsigned) { Visual(); } }
void CancelDeflateJobs(unsigned) { Visual(); }
namespace VehicleServiceTransactionsAccess {
 void ClearTyreState(unsigned) { Visual(); }
 void ResetRideFeedback(unsigned) { Visual(); }
}
namespace GlassDamage { void Forget(unsigned) { Visual(); } }
void ForgetLampDamage(unsigned) { Visual(); }
namespace HoodDamage { void Forget(unsigned) { Visual(); } }
void ApplyGlassState(TESObjectREFR*, unsigned) { Visual(); }
void ApplyLampState(TESObjectREFR*, unsigned) { Visual(); }
void RestoreDoorDamageState(TESObjectREFR*) { Visual(); }
namespace Bumpers { void Repair(TESObjectREFR*) { Visual(); } }
namespace Boots { void Repair(TESObjectREFR*) { Visual(); } }
namespace RearLights { void Repair(TESObjectREFR*) { Visual(); } }
void ApplyHoodPose(TESObjectREFR*, unsigned, unsigned) { Visual(); }
namespace DamageVisuals { void ClearEngine(TESObjectREFR*) { Visual(); } }
namespace WorldDistribution { void Claim(unsigned) { Visual(); } }
void Log(const char*, ...) {}
bool RepairVehicleDamage(unsigned, float);
'''
body += block(transactions, 'bool RepairVehicle(UInt32 vehRefID)') + '\n' + block(transactions, 'bool RepairVehicleDamage(UInt32 vehRefID, float healthToRestore)') + '\n}\n'
tests = r'''
using namespace Drivables;
void Reset(bool actor) {
 config.hullHealth = 1600; vehicle = {}; vehicle.actor = actor;
 exists = profile = true; blocked = claimed = false;
 generation = heals = visuals = 0; healed = 0; onHeal = {};
 OneBody::s_hulls.clear(); OneBody::s_destroyPending = 0;
 if (!actor) OneBody::s_hulls[17].hp = 160;
}
int main() {
 Reset(false); config.hullHealth = 16000; OneBody::s_hulls[17].hp = -1;
 assert(OneBody::Health(17) == 16000 && OneBody::MaxHealth(17) == 16000);
 OneBody::s_hulls[17].hp = 1000;
 assert(RepairVehicleDamage(17, 5000) && OneBody::Health(17) == 6000);
 assert(RepairVehicle(17) && OneBody::Health(17) == 16000);
 assert(OneBody::RepairHull(17, 100000) && OneBody::Health(17) == 16000);
 for (float invalid : {-1.0f, 0.0f, NAN, INFINITY}) {
  config.hullHealth = invalid; assert(OneBody::MaxHealth(17) == 1600);
 }
 config.hullHealth = 16000; OneBody::s_hulls[17].profileForm = 99;
 assert(OneBody::MaxHealth(17) == 1600 && OneBody::MaxHealth(99) == 1600);
 Reset(false);
 assert(RepairVehicleDamage(17, 720));
 assert(OneBody::s_hulls[17].hp == 880 && visuals == 17 && !heals);
 assert(RepairVehicleDamage(17, 720) && OneBody::s_hulls[17].hp == 1600);
 Reset(false);
 assert(RepairVehicleDamage(17, 0) && OneBody::s_hulls[17].hp == 160 && visuals == 17);
 Reset(false);
 assert(RepairVehicle(17) && OneBody::s_hulls[17].hp == 1600);
 Reset(false);
 OneBody::s_hulls[17].hp = -1;
 assert(OneBody::RepairHull(17, 30) && OneBody::s_hulls[17].hp == 1600);
 OneBody::s_hulls[17] = {0, false, true}; OneBody::s_destroyPending = 1;
 assert(OneBody::RepairHull(17) && OneBody::s_hulls[17].hp == 1600
  && !OneBody::s_hulls[17].destroyPending && !OneBody::s_destroyPending);
 for (int reason : {0, 1, 2}) {
  Reset(false);
  if (reason == 0) claimed = true;
  if (reason == 1) OneBody::s_hulls[17].crushed = true;
  if (reason == 2) OneBody::s_hulls.clear();
  assert(!RepairVehicleDamage(17, 50) && !visuals);
 }
 Reset(true);
 assert(RepairVehicleDamage(17, 45) && vehicle.avOwner.health == 65 && healed == 45 && visuals == 17);
 assert(RepairVehicleDamage(17, 45) && vehicle.avOwner.health == 100 && healed == 35);
 Reset(true);
 assert(RepairVehicleDamage(17, 0) && vehicle.avOwner.health == 20 && visuals == 17 && !heals);
 Reset(true);
 assert(RepairVehicle(17) && vehicle.avOwner.health == 100 && healed == 80);
 Reset(true); vehicle.avOwner.health = 120;
 assert(RepairVehicleDamage(17, 50) && vehicle.avOwner.health == 120 && !heals && visuals == 17);
 for (bool actor : {false, true}) for (float amount : {-1.0f, NAN, INFINITY}) {
  Reset(actor); assert(!RepairVehicleDamage(17, amount) && !visuals && !heals);
 }
 for (int reason : {0, 1, 2, 3, 4, 5}) {
  Reset(true);
  if (reason == 0) exists = false;
  if (reason == 1) profile = false;
  if (reason == 2) blocked = true;
  if (reason == 3) vehicle.avOwner.base = NAN;
  if (reason == 4) vehicle.avOwner.health = INFINITY;
  if (reason == 5) { vehicle.actor = false; vehicle.typeID = 9; }
  assert(!RepairVehicleDamage(17, 45) && !visuals && !heals);
 }
 for (int reason : {0, 1}) {
  Reset(true);
  onHeal = [=] { if (reason == 0) exists = false; else ++generation; };
  assert(RepairVehicleDamage(17, 45) && heals == 1 && !visuals);
 }
 puts("repair health: bounded hull/actor healing, body-only service, free full API, invalid inputs and AV callback invalidation passed");
}
'''
with tempfile.TemporaryDirectory(prefix='drivables-repair-health-') as temp:
    work = Path(temp)
    cpp = work / 'health.cpp'
    cpp.write_text(prefix + body + tests)
    for mode, flags in [('optimized', ['-O2']), ('sanitized', ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie'])]:
        exe = work / mode
        subprocess.run(['g++', '-std=c++17', *flags, str(cpp), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
