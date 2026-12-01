#!/usr/bin/env python3
"""exercise production modder commands with controlled engine inputs and real policies."""
from pathlib import Path
from TransitionFixtureSchema import legacy_transition_schema
import re
import subprocess
import tempfile
from SuspensionFixtureSchema import legacy_bank_schema

root = Path(__file__).resolve().parents[1]
inspection_owner = 'namespace VehicleInspectionAccess' in (root / 'Drivables.cpp').read_text()


def function(path, name):
    source = legacy_transition_schema((root / path).read_text())
    if path == 'Drivables.cpp':
        source = legacy_bank_schema(source, ('planarMotion',))
    match = re.search(r'^[ \t]*(?:static |inline )?(?:const )?[\w:]+(?:[ \t]*\*+[ \t]*|[ \t]+)' + name + r'\([^;]*?\)\s*\{', source, re.M)
    if not match and path == 'Drivables.cpp' and inspection_owner:
        source = (root / 'drivables/VehicleInspection.cpp').read_text()
        match = re.search(r'^[ \t]*(?:static |inline )?(?:const )?[\w:]+(?:[ \t]*\*+[ \t]*|[ \t]+)' + name + r'\([^;]*?\)\s*\{', source, re.M)
    assert match, name
    start = match.start()
    brace = source.index('{', match.start())
    depth = 1
    end = brace + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end] + '\n'


fixture = r'''
#include <cassert>
#include <cstdio>
#include <type_traits>
#include <cmath>
#include <climits>
#include <map>
#include <string>
#include <cstring>
#include "drivables/VehicleServicePolicy.h"
#include "drivables/HorseOwnershipPolicy.h"
#include "drivables/HorseStamina.h"
namespace VehicleServicePolicy = Drivables::VehicleServicePolicy;
using UInt32 = unsigned int;
using SInt32 = int;
using UInt8 = unsigned char;
struct ParamInfo;
struct Script;
struct ScriptLocals;
struct TESForm {
 UInt32 refID = 0;
 bool actor = false;
 bool IsActor() { return actor; }
};
struct Config {
 bool livingMount = false, havokDrive = true, fuelOn = true, mountStamina = true;
 float fuelCap = 40;
 float regeneration = 0.1f;
};
struct TESObjectREFR : TESForm {
 bool deleted = false, drivable = false;
 bool disabled = false, dead = false, loaded = true;
 float health = 100;
 void* parentCell = this;
 TESForm* baseForm = this;
 Config cfg;
 bool IsDeleted() { return deleted; }
 bool GetDisabled() { return disabled; }
 bool GetDead() { return dead; }
 const char* GetName() { return "horse"; }
 static TESObjectREFR* GetSingleton();
};
using Actor = TESObjectREFR;
using PlayerCharacter = TESObjectREFR;
TESObjectREFR forms[256];
TESObjectREFR* TESObjectREFR::GetSingleton() { return &forms[0x14]; }
TESForm* LookupForm(UInt32 id) { return id && id < 256 ? &forms[id] : nullptr; }
TESObjectREFR* ApiResolveVehicle(UInt32 id) { return id && id < 256 ? &forms[id] : nullptr; }
Config* ProfileForVehicle(TESObjectREFR* ref) { return ref && ref->drivable ? &ref->cfg : nullptr; }
struct VehicleSessionState {
 bool driving = false;
 UInt32 vehRefID = 0;
 struct { UInt32 refID = 0; UInt32 RefID() const { return refID; } } aiNpc;
 Config cfg;
 bool driveActive = false, engineOn = false;
 float speed = 0, fvWX = 0, fvWY = 0;
 UInt32 mountPhase = 0, mountVehID = 0;
 HorseStamina::State livingMountStamina;
 float livingMountPanic = 0;
 bool livingMountPanicRear = false;
};
constexpr UInt32 kMaxAiSessions = 8, kPassengerCapacity = 4;
VehicleSessionState s_playerSession, s_aiSessions[kMaxAiSessions];
@SEATS@struct { UInt32 driverID = 0, vehID = 0; } s_pendingRides[kMaxAiSessions];
namespace RideRequests {bool DriverQueued(UInt32 id) {for (auto& ride:s_pendingRides)if(ride.driverID==id&&ride.vehID)return true;return false;}}
bool racingAllowed = true, keyPresent = true, waterBlocked = false, npcMayUse = true;
bool hostile = false, horseAvailable = true, theftConfirmation = false, rideCapable = true;
bool vehicleReady = true, driverReady = true, capacityAvailable = true, bumped = false;
const char* fault = nullptr;
const char* mountRefusal = nullptr;
namespace Racing { bool MayUse(UInt32, UInt32) { return racingAllowed; } }
namespace VehicleAccess {
 const char* Fault(UInt32) { return fault; }
 const char* MountRefusal(UInt32) { return mountRefusal; }
 bool NpcMayUse(TESObjectREFR*, Actor*) { return npcMayUse; }
}
namespace HorseOwnership { bool RequiresTheftConfirmation(UInt32) { return theftConfirmation; } }
namespace WildHorses {
 bool Untamed(UInt32) { return false; }
 bool Traits(UInt32, HorseExperiencePolicy::State&) { return false; }
}
namespace HorseOwnership {
 enum Command : UInt8 { kCommandFree, kCommandFollow, kCommandWait };
 HorseOwnershipPolicy::State s_state;
 TESObjectREFR* ResolveHorse(UInt32 id) {
  return id && id < 256 && forms[id].actor && !forms[id].deleted
   && forms[id].cfg.livingMount ? &forms[id] : nullptr;
 }
 bool IsStabled(UInt32 id) { return s_state.IsStabled(id); }
 UInt32 ActiveHorseRefID() { return s_state.ActiveHorse(); }
 const char* DisplayName(TESObjectREFR*) { return "horse"; }
}
void Log(const char*, ...) {}
constexpr float kHorseStaminaCapacity = 100;
Config s_cfg;
struct RestingHorseStamina { UInt32 tick = 0; float current = 100, restSeconds = 0; };
std::map<UInt32, RestingHorseStamina> s_restingHorseStamina;
UInt32 clockTicks = 0;
UInt32 GetTickCount() { return clockTicks; }
HorseStamina::Params HorseStaminaParams(const Config& cfg, UInt32) {
 HorseStamina::Params params;
 params.regenIdle = cfg.regeneration;
 params.regenDelay = 0;
 return params;
}
enum VehicleType : UInt32 {
 kVehicleInvalid, kVehicleRoad, kVehicleMotorcycle, kVehiclePedal,
 kVehicleHover, kVehicleAircraft, kVehicleBoat, kVehicleHorse
};
VehicleType VehicleTypeForRef(UInt32 id) {
 if (!id || id >= 256 || !forms[id].drivable || forms[id].deleted) return kVehicleInvalid;
 return forms[id].cfg.livingMount ? kVehicleHorse : kVehicleRoad;
}
enum HorseTrait : UInt32 { kTraitSpeed, kTraitEndurance, kTraitNerve };
namespace VehicleWaterRuntime { bool MountBlocked(TESObjectREFR*, const Config&) { return waterBlocked; } }
namespace OneBody {
 bool IsBumped(UInt32) { return bumped; }
 bool IsHull(UInt32 id) { return forms[id].drivable && !forms[id].actor; }
 float Health(UInt32 id) { return forms[id].health; }
}
namespace HavokBody { constexpr float kMetresToGame = 70; }
enum VehicleUseResult : UInt32 {
 kUseAllowed, kUseInvalidVehicle, kUseInvalidActor, kUseDead,
 kUseOccupied, kUseActorBusy, kUseRaceRestricted, kUseFault,
 kUseLocked, kUseMissingKey, kUseWaterBlocked, kUseOwnership,
 kUseHostile, kUseNotReady, kUseUnsupported, kUseCapacity
};
bool locked = false;
bool IsVehicleLocked(UInt32 id) { return id && locked; }
bool IsMotorized(const Config& cfg) { return !cfg.livingMount; }
void* GetVehicleNode(TESObjectREFR* ref) { return ref->loaded ? ref : nullptr; }
float VehicleCurrentHealth(TESObjectREFR* ref) { return ref->health; }
float VehicleBaseHealth(TESObjectREFR*) { return 100; }
bool InteractionKeyPresent(TESObjectREFR*, const Config&, TESObjectREFR*, bool) { return keyPresent; }
bool MountWaterBlocked(TESObjectREFR*, const Config&, Actor*) { return waterBlocked; }
bool LivingMountHostile(Actor*) { return hostile; }
bool LivingMountAvailable(Actor*) { return horseAvailable; }
bool VehicleCanDrive(TESObjectREFR*, const Config*) { return rideCapable; }
bool AiVehicleReady(TESObjectREFR*) { return vehicleReady; }
bool AiDriverReady(UInt32) { return driverReady; }
VehicleSessionState* AiBankAcquire() { return capacityAvailable ? &s_aiSessions[0] : nullptr; }
VehicleSessionState* UnoccupiedCoastBank(UInt32) { return nullptr; }
VehicleSessionState* SessionForVehicle(UInt32 id) {
 if (s_playerSession.driveActive && s_playerSession.vehRefID == id) return &s_playerSession;
 for(auto& bank : s_aiSessions) if(bank.driveActive && bank.vehRefID == id) return &bank;
 return nullptr;
}
UInt32 requestedSeat = 0;
TESObjectREFR* requestedVehicle = nullptr;
bool extractOkay = true;
struct NVSEScriptInterface {
 template<class T> bool ExtractArgsEx(ParamInfo*, UInt8*, UInt32*, Script*, ScriptLocals*, T* out) {
  if (!extractOkay) return false;
  if constexpr(std::is_same_v<T, UInt32>) *out = requestedSeat;
  else *out = requestedVehicle;
  return true;
 }
} script;
NVSEScriptInterface* s_script = &script;
'''
sdk = (root / 'nvse/CommandTable.h').read_text()
fixture += '\n'.join(line for line in sdk.splitlines() if line.startswith(
    ('#define COMMAND_ARGS\t', '#define COMMAND_ARGS_EVAL\t', '#define EXTRACT_ARGS_EX\t', '#define PASS_COMMAND_ARGS\t'))) + '\n'
fixture += '''
#define __stdcall
#define __fastcall
struct PluginScriptToken;
struct ExpressionEvaluatorUtils {
 void* (__stdcall *CreateExpressionEvaluator)(COMMAND_ARGS) = nullptr;
 void (__fastcall *DestroyExpressionEvaluator)(void*) = nullptr;
 bool (__fastcall *ExtractArgsEval)(void*) = nullptr;
 UInt8 (__fastcall *GetNumArgs)(void*) = nullptr;
 PluginScriptToken* (__fastcall *GetNthArg)(void*, UInt32) = nullptr;
 const char* (__fastcall *ScriptTokenGetString)(PluginScriptToken*) = nullptr;
 bool (__fastcall *ScriptTokenCanConvertTo)(PluginScriptToken*, UInt8) = nullptr;
} s_expEvalUtils;
'''
sdk = (root / 'nvse/PluginAPI.h').read_text()
start = sdk.index('class PluginExpressionEvaluator')
end = sdk.index('\n\tvoid SetExpectedReturnType(', start)
fixture += sdk[start:end] + '\n};\n'
fixture += 'struct PluginScriptToken {\n' + function('nvse/PluginAPI.h', 'CanConvertTo') + function('nvse/PluginAPI.h', 'GetString') + '};\n'
fixture += '''
constexpr UInt8 kTokenType_String = 2;
PluginScriptToken nameToken;
const char* requestedName = "";
bool expressionOkay = true, nameConvertible = true;
UInt8 expressionArgCount = 1;
UInt32 expressionCallerID = 0;
bool deleteCallerInExpression = false;
void* CreateNameExpression(COMMAND_ARGS) { expressionCallerID = thisObj->refID; return &nameToken; }
void DestroyNameExpression(void*) {}
bool ExtractNameExpression(void*) {
 if (deleteCallerInExpression) forms[expressionCallerID].deleted = true;
 return expressionOkay;
}
UInt8 NameArgCount(void*) { return expressionArgCount; }
PluginScriptToken* NameArg(void*, UInt32) { return &nameToken; }
const char* NameString(PluginScriptToken*) { return requestedName; }
bool NameConvertible(PluginScriptToken*, UInt8) { return nameConvertible; }
'''
if inspection_owner:
    access = (root / 'drivables/VehicleInspectionAccess.h').read_text()
    fixture += re.sub(r'^#.*\n', '', access, flags=re.M)
    fixture += '\nnamespace VehicleInspectionAccess = Drivables::VehicleInspectionAccess;\n'
body = '''struct CommandInfo { bool (*eval)(COMMAND_ARGS_EVAL); } counter{};
CommandInfo* s_itemCount = nullptr;
double inventoryCount = 0;
bool CountCondition(COMMAND_ARGS_EVAL) { *result = inventoryCount; return true; }
'''
body += function('commands/ModderCommands.cpp', 'ReferenceItemCount')
occupancy = (root / 'drivables/SeatOccupancy.cpp').read_text()
seats = 'namespace SeatOccupancy {\nstruct PassengerState { bool active = false; UInt32 refID = 0, vehicleRefID = 0; };\n'
seats += '\n'.join(re.findall(r'constexpr UInt32 k(?:SeatVehicle|Occupant)Capacity = [^;]*;', occupancy)) + '\n'
record = re.search(r'struct SeatVehicle \{.*?\n\t\};', occupancy, re.S)
assert record
seats += record.group() + '\nPassengerState s_passengers[kOccupantCapacity];\nSeatVehicle s_vehicles[kSeatVehicleCapacity];\n'
seats += ''.join(function('drivables/SeatOccupancy.cpp', name) for name in (
    'SeatsOf', 'FindVehicle', 'OpenRecord', 'OccupantVehicle', 'Count', 'At')) + '}\n'
fixture = fixture.replace('@SEATS@', seats)
if inspection_owner:
    body += 'namespace Drivables::VehicleInspectionAccess {\n' + ''.join(function('Drivables.cpp', name)
        for name in ('ActorRideFor', 'DriverForVehicle', 'ReadMotion', 'MountStatusFor')) + '}\n'
else:
    body += function('Drivables.cpp', 'RideSessionForActor')
body += ''.join(function('Drivables.cpp', name) for name in (
    'ResolveDrivable', 'IsDrivableRef', 'ActorVehicle', 'VehicleDriver'))
body += 'bool VehicleBusy(UInt32 id) { return VehicleDriver(id) != 0; }\n'
if not inspection_owner: body += function('Drivables.cpp', 'VehicleMotionSession')
body += ''.join(function('Drivables.cpp', name) for name in (
    'VehicleSpeed', 'VehicleEngineRunning', 'VehicleWrecked',
    'VehicleCondition', 'VehicleFuelCapacity', 'VehicleUseFailure'))
body += 'namespace HorseStaminaRuntime {\n' + function('drivables/HorseStaminaRuntime.cpp', 'Resting') + '}\n'
body += function('Drivables.cpp', 'RestingHorseStaminaNow')
body += ''.join(function('Drivables.cpp', name) for name in ('HorseStaminaForRef', 'HorsePanicking'))
body += 'namespace HorseOwnership {\n' + ''.join(function('drivables/HorseOwnership.cpp', name)
    for name in ('Experience', 'GetCommand', 'SetCommand', 'SetCustomName')) + '}\n'
body += ''.join(function('commands/ModderCommands.cpp', name) for name in (
    'ActorID', 'VehicleID', 'HorseID', 'Cmd_DrvGetActorVehicle_Execute', 'Cmd_DrvGetVehicleDriver_Execute',
    'Cmd_IsPassenger_Eval', 'Cmd_IsPassenger_Execute', 'Cmd_IsInVehicle_Eval', 'Cmd_IsInVehicle_Execute',
    'Cmd_IsDrivable_Eval', 'Cmd_IsDrivable_Execute', 'Cmd_DrvGetPassengerCount_Eval',
    'Cmd_DrvGetPassengerCount_Execute', 'Cmd_DrvGetPassenger_Execute'))
commands = (root / 'commands/ModderCommands.cpp').read_text()
start = commands.index('#define REF_CONDITION')
end = commands.index('#undef REF_CONDITION', start) + len('#undef REF_CONDITION')
body += commands[start:end] + '\n'
body += ''.join(function('commands/ModderCommands.cpp', name) for name in (
    'Cmd_DrvGetVehicleUseFailure_Eval', 'Cmd_DrvGetVehicleUseFailure_Execute',
    'Cmd_CanUseVehicle_Eval', 'Cmd_CanUseVehicle_Execute'))
body += ''.join(function('commands/ModderCommands.cpp', name) for name in (
    'Cmd_DrvGetActiveHorse_Execute', 'Cmd_DrvSetHorseCommand_Execute', 'HorseTraitValue',
    'Cmd_DrvGetHorseTrait_Eval', 'Cmd_DrvGetHorseTrait_Execute', 'Cmd_DrvSetHorseName_Execute'))
tests = r'''
int main() {
 for(UInt32 i = 0; i < 256; ++i) forms[i].refID = i;
 assert(ReferenceItemCount(&forms[0x14], &forms[1]) == 0);
 counter.eval = CountCondition; s_itemCount = &counter;
 inventoryCount = 3;
 assert(ReferenceItemCount(&forms[0x14], &forms[1]) == 3);
 inventoryCount = NAN;
 assert(ReferenceItemCount(&forms[0x14], &forms[1]) == 0);
 inventoryCount = -1;
 assert(ReferenceItemCount(&forms[0x14], &forms[1]) == 0);
 inventoryCount = 1e20;
 assert(ReferenceItemCount(&forms[0x14], &forms[1]) == INT_MAX);
 assert(!ReferenceItemCount(nullptr, &forms[1]) && !ReferenceItemCount(&forms[0x14], nullptr));
 forms[0x14].actor = forms[123].actor = forms[124].actor = true;
 forms[42].drivable = forms[99].drivable = true;
 assert(!ActorVehicle(0) && !VehicleDriver(0));
 s_playerSession = {true, 42};
 s_aiSessions[7].driving = true;
 s_aiSessions[7].vehRefID = 99;
 s_aiSessions[7].aiNpc.refID = 123;
 assert(ActorVehicle(0x14) == 42 && VehicleDriver(42) == 0x14);
 assert(ActorVehicle(123) == 99 && VehicleDriver(99) == 123);
 assert(!ActorVehicle(42) && !ActorVehicle(124));
 SeatOccupancy::s_vehicles[0].refID = 42;
 SeatOccupancy::s_vehicles[0].open = true;
 SeatOccupancy::s_passengers[0] = {true, 124, 42};
 assert(ActorVehicle(124) == 42);
 assert(SeatOccupancy::Count(42) == 1 && !SeatOccupancy::Count(99));
 assert(SeatOccupancy::At(42, 1) == 124);
 assert(!SeatOccupancy::At(42, 0) && !SeatOccupancy::At(42, 5));
 assert(!SeatOccupancy::At(99, 1) && !SeatOccupancy::At(42, 2));
 double result = 99;
 assert(Cmd_IsPassenger_Eval(&forms[124], nullptr, nullptr, &result) && result == 1);
 assert(Cmd_IsPassenger_Eval(&forms[42], nullptr, nullptr, &result) && result == 0);
 assert(Cmd_IsInVehicle_Eval(&forms[124], &forms[42], nullptr, &result) && result == 1);
 assert(Cmd_IsInVehicle_Eval(&forms[124], &forms[99], nullptr, &result) && result == 0);
 requestedVehicle = &forms[42];
 assert(Cmd_IsInVehicle_Execute(nullptr, nullptr, &forms[124], nullptr, nullptr, nullptr, &result, nullptr) && result == 1);
 extractOkay = false;
 assert(Cmd_IsInVehicle_Execute(nullptr, nullptr, &forms[124], nullptr, nullptr, nullptr, &result, nullptr) && result == 0);
 extractOkay = true;
 requestedSeat = 1;
 result = 0;
 assert(Cmd_DrvGetPassenger_Execute(nullptr, nullptr, &forms[42], nullptr, nullptr, nullptr, &result, nullptr));
 assert(*(UInt32*)&result == 124);
 forms[42].deleted = true;
 assert(!ActorVehicle(124) && !VehicleDriver(42) && !IsDrivableRef(42));
 assert(Cmd_IsDrivable_Eval(&forms[42], nullptr, nullptr, &result) && result == 0);
 forms[123].deleted = true;
 assert(!ActorVehicle(123));
 SeatOccupancy::s_vehicles[0].open = false;
 assert(!SeatOccupancy::OccupantVehicle(124) && !SeatOccupancy::Count(42) && !SeatOccupancy::At(42, 1));
 forms[42].deleted = forms[123].deleted = false;
 s_playerSession = {};
 s_aiSessions[7] = {};
 assert(VehicleUseFailure(42, 0x14) == kUseAllowed);
 assert(VehicleUseFailure(42, 123) == kUseAllowed);
 assert(VehicleUseFailure(0, 0x14) == kUseInvalidVehicle);
 assert(VehicleUseFailure(42, 42) == kUseInvalidActor);
 assert(VehicleUseFailure(42, 0) == kUseInvalidActor);
 struct Gate { bool* flag; bool reject; VehicleUseResult result; UInt32 actor; };
 Gate gates[] = {
  {&racingAllowed, false, kUseRaceRestricted, 0x14},
  {&keyPresent, false, kUseMissingKey, 0x14},
  {&waterBlocked, true, kUseWaterBlocked, 0x14},
  {&waterBlocked, true, kUseWaterBlocked, 123},
  {&npcMayUse, false, kUseOwnership, 123},
  {&rideCapable, false, kUseUnsupported, 123},
  {&vehicleReady, false, kUseNotReady, 123},
  {&driverReady, false, kUseNotReady, 123},
  {&capacityAvailable, false, kUseCapacity, 123},
  {&locked, true, kUseLocked, 0x14},
 };
 for(auto gate : gates) {
  bool old = *gate.flag;
  *gate.flag = gate.reject;
  assert(VehicleUseFailure(42, gate.actor) == gate.result);
  assert(Cmd_CanUseVehicle_Eval(&forms[42], &forms[gate.actor], nullptr, &result) && result == 0);
  assert(Cmd_DrvGetVehicleUseFailure_Eval(&forms[42], &forms[gate.actor], nullptr, &result) && result == gate.result);
  *gate.flag = old;
 }
 fault = "broken";
 assert(VehicleUseFailure(42, 0x14) == kUseFault);
 fault = nullptr;
 mountRefusal = "capacity";
 assert(VehicleUseFailure(42, 0x14) == kUseCapacity);
 mountRefusal = nullptr;
 forms[42].actor = forms[42].cfg.livingMount = true;
 hostile = true;
 assert(VehicleUseFailure(42, 0x14) == kUseHostile);
 hostile = false; theftConfirmation = true;
 assert(VehicleUseFailure(42, 0x14) == kUseOwnership);
 theftConfirmation = false; horseAvailable = false;
 assert(VehicleUseFailure(42, 0x14) == kUseNotReady);
 horseAvailable = true;
 forms[42].actor = forms[42].cfg.livingMount = false;
 s_pendingRides[0] = {123, 99};
 assert(VehicleUseFailure(42, 123) == kUseActorBusy);
 s_pendingRides[0] = {};
 s_playerSession.mountPhase = 1;
 assert(VehicleUseFailure(42, 0x14) == kUseActorBusy);
 s_playerSession.mountPhase = 0;
 assert(VehicleSpeed(42) == 0 && VehicleSpeed(0) == -1);
 bumped = true; assert(VehicleSpeed(42) == -1); bumped = false;
 s_playerSession.driving = s_playerSession.driveActive = s_playerSession.engineOn = true;
 s_playerSession.vehRefID = 42;
 s_playerSession.fvWX = 3; s_playerSession.fvWY = 4;
 assert(VehicleSpeed(42) == 5 && VehicleEngineRunning(42));
 assert(VehicleUseFailure(42, 123) == kUseOccupied);
 s_playerSession.cfg.livingMount = true;
 s_playerSession.speed = -140;
 assert(VehicleSpeed(42) == 2);
 forms[42].cfg.livingMount = true;
 assert(!VehicleEngineRunning(42));
 forms[42].cfg.livingMount = false;
 forms[42].health = 49.6f;
 assert(VehicleCondition(42) == 50 && VehicleCondition(0) == -1);
 forms[42].health = 0;
 assert(VehicleWrecked(42) && VehicleCondition(42) == 0);
 forms[42].cfg.fuelOn = false;
 assert(VehicleFuelCapacity(42) == -1);
 forms[42].cfg.fuelOn = true;
 assert(VehicleFuelCapacity(42) == 40);
 forms[42].cfg.fuelCap = NAN;
 assert(VehicleFuelCapacity(42) == -1);
 forms[42].loaded = false;
 assert(VehicleSpeed(42) == -1);
 forms[42].loaded = true;
 forms[42].health = 100;
 forms[42].actor = forms[42].cfg.livingMount = true;
 s_playerSession = {};
 assert(HorseStaminaForRef(42) == 100 && HorseStaminaForRef(0) == -1);
 s_cfg.mountStamina = false;
 s_restingHorseStamina[42] = {0, 20, 0};
 clockTicks = 2000;
 assert(HorseStaminaForRef(42) == 40);
 assert(s_restingHorseStamina[42].current == 20);
 s_playerSession.driveActive = s_playerSession.driving = true;
 s_playerSession.vehRefID = 42;
 s_playerSession.livingMountStamina.initialized = true;
 s_playerSession.livingMountStamina.current = 35;
 assert(HorseStaminaForRef(42) == 35);
 s_playerSession.livingMountStamina.current = 1000;
 assert(HorseStaminaForRef(42) == 100);
 s_playerSession.livingMountPanic = 1;
 assert(HorsePanicking(42) && !HorsePanicking(99));
 s_playerSession.livingMountPanic = 0;
 s_playerSession.livingMountPanicRear = true;
 assert(HorsePanicking(42));
 s_playerSession = {};
 assert(!HorsePanicking(42));
 HorseOwnership::s_state.RegisterStable(42, 0, HorseOwnershipPolicy::kOwned);
 HorseOwnership::s_state.SetActiveHorse(42);
 assert(Cmd_IsStabled_Eval(&forms[42], nullptr, nullptr, &result) && result == 1);
 assert(Cmd_IsStabled_Eval(&forms[99], nullptr, nullptr, &result) && result == 0);
 auto traits = HorseOwnership::Experience(42);
 assert(HorseTraitValue(42, kTraitSpeed) == traits.speed);
 assert(HorseTraitValue(42, kTraitEndurance) == traits.endurance);
 assert(HorseTraitValue(42, kTraitNerve) == traits.nerve);
 assert(HorseTraitValue(42, 999) == -1 && HorseTraitValue(99, 0) == -1);
 requestedSeat = kTraitNerve;
 assert(Cmd_DrvGetHorseTrait_Execute(nullptr, nullptr, &forms[42], nullptr, nullptr, nullptr, &result, nullptr) && result == traits.nerve);
 assert(Cmd_DrvGetHorseTrait_Eval(&forms[42], (void*)(std::uintptr_t)kTraitNerve, nullptr, &result) && result == traits.nerve);
 requestedSeat = HorseOwnership::kCommandWait;
 assert(Cmd_DrvSetHorseCommand_Execute(nullptr, nullptr, &forms[42], nullptr, nullptr, nullptr, &result, nullptr) && result == 1);
 assert(Cmd_DrvGetHorseCommand_Eval(&forms[42], nullptr, nullptr, &result) && result == HorseOwnership::kCommandWait);
 requestedSeat = 999;
 assert(Cmd_DrvSetHorseCommand_Execute(nullptr, nullptr, &forms[42], nullptr, nullptr, nullptr, &result, nullptr) && result == 0);
 result = 0;
 assert(Cmd_DrvGetActiveHorse_Execute(nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, &result, nullptr) && *(UInt32*)&result == 42);
 assert(Cmd_DrvGetHorseBond_Eval(&forms[42], nullptr, nullptr, &result) && result == 0);
 s_expEvalUtils = {CreateNameExpression, DestroyNameExpression, ExtractNameExpression,
  NameArgCount, NameArg, NameString, NameConvertible};
 requestedName = "  Dusty  ";
 assert(Cmd_DrvSetHorseName_Execute(nullptr, nullptr, &forms[42], nullptr, nullptr, nullptr, &result, nullptr) && result == 1);
 assert(!std::strcmp(HorseOwnership::s_state.CustomName(42), "Dusty"));
 requestedName = "Other";
 expressionOkay = false;
 assert(Cmd_DrvSetHorseName_Execute(nullptr, nullptr, &forms[42], nullptr, nullptr, nullptr, &result, nullptr) && result == 0);
 expressionOkay = true;
 expressionArgCount = 2;
 assert(Cmd_DrvSetHorseName_Execute(nullptr, nullptr, &forms[42], nullptr, nullptr, nullptr, &result, nullptr) && result == 0);
 expressionArgCount = 1;
 nameConvertible = false;
 assert(Cmd_DrvSetHorseName_Execute(nullptr, nullptr, &forms[42], nullptr, nullptr, nullptr, &result, nullptr) && result == 0);
 nameConvertible = true;
 assert(!std::strcmp(HorseOwnership::s_state.CustomName(42), "Dusty"));
 std::string longName(100000, 'x');
 requestedName = longName.c_str();
 assert(Cmd_DrvSetHorseName_Execute(nullptr, nullptr, &forms[42], nullptr, nullptr, nullptr, &result, nullptr) && result == 0);
 assert(!std::strcmp(HorseOwnership::s_state.CustomName(42), "Dusty"));
 requestedName = "";
 assert(Cmd_DrvSetHorseName_Execute(nullptr, nullptr, &forms[42], nullptr, nullptr, nullptr, &result, nullptr) && result == 1);
 assert(!HorseOwnership::s_state.CustomName(42));
 requestedName = "Ghost";
 deleteCallerInExpression = true;
 assert(Cmd_DrvSetHorseName_Execute(nullptr, nullptr, &forms[42], nullptr, nullptr, nullptr, &result, nullptr) && result == 0);
 forms[42].deleted = false;
 deleteCallerInExpression = false;
 assert(Cmd_DrvSetHorseName_Execute(nullptr, nullptr, &forms[99], nullptr, nullptr, nullptr, &result, nullptr) && result == 0);
 puts("modder api: occupants, vehicle state, eligibility, horse queries and safe setters passed");
}
'''
if 'mountTemperament.seconds' in (root / 'Drivables.cpp').read_text():
    state_source = (root / 'drivables/MountTemperament.h').read_text()
    state = re.search(r'\bstruct State\s*\{.*?\n\t\};', state_source, re.S).group(0)
    fixture = fixture.replace('struct VehicleSessionState {',
        'namespace Drivables::MountTemperament {\n' + state + '\n}\nstruct VehicleSessionState {')
    fixture = fixture.replace('float livingMountPanic = 0;\n bool livingMountPanicRear = false;',
        'Drivables::MountTemperament::State mountTemperament;')
    tests = tests.replace('s_playerSession.livingMountPanicRear', 's_playerSession.mountTemperament.rear')
    tests = tests.replace('s_playerSession.livingMountPanic', 's_playerSession.mountTemperament.seconds')

if 'engineDemand.running' in (root / 'Drivables.cpp').read_text():
    engine_header = (root / 'drivables/EngineDemand.h').read_text()
    engine_state = engine_header[engine_header.index('\tstruct State\n'):engine_header.index('\n\tstruct Outputs')]
    fixture = fixture.replace('struct VehicleSessionState {',
        'namespace Drivables::EngineDemand {\n' + engine_state + '\n}\nstruct VehicleSessionState {', 1)
    fixture = fixture.replace('bool driveActive = false, engineOn = false;', 'bool driveActive = false;Drivables::EngineDemand::State engineDemand;')
    tests = tests.replace('s_playerSession.engineOn', 's_playerSession.engineDemand.running')

with tempfile.TemporaryDirectory(prefix='drivables-modder-api-') as directory:
    path = Path(directory)
    cpp = path / 'api.cpp'
    cpp.write_text(fixture + body + tests)
    executable = path / 'api'
    subprocess.run(['g++', '-std=c++17', '-O2', '-fno-strict-aliasing', '-I', str(root), str(cpp), '-o', str(executable)], check=True)
    subprocess.run([str(executable)], check=True)
