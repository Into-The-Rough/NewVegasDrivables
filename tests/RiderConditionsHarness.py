#!/usr/bin/env python3
"""check the actor condition contract using production state queries and handlers."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]


def block(text, signature):
    start = text.index(signature)
    end = text.index('{', start) + 1
    depth = 1
    while depth:
        depth += (text[end] == '{') - (text[end] == '}')
        end += 1
    return text[start:end]


access = (root / 'drivables/VehicleInspectionAccess.h').read_text()
core = (root / 'Drivables.cpp').read_text()
inspection = (root / 'drivables/VehicleInspection.cpp').read_text()
queries = ('namespace VehicleInspectionAccess {\n' + block(access, 'struct ActorRide\n') + ';\n'
           + block(core, 'ActorRide ActorRideFor(UInt32 actorRefID)') + '\n}\n'
           + block(inspection, 'bool ActorIsDriving(UInt32 actorRefID)') + '\n'
           + block(inspection, 'bool ActorIsRiding(UInt32 actorRefID)') + '\n')
source = (root / 'commands/DrvCommands.cpp').read_text()
start = source.index('bool Cmd_IsDriving_Eval(')
end = source.index('\nbool Cmd_DrvStartRide_Execute(', start)
handlers = source[start:end]
sdk = (root / 'nvse/CommandTable.h').read_text()
signatures = '\n'.join(line for line in sdk.splitlines()
                       if line.startswith(('#define COMMAND_ARGS\t', '#define COMMAND_ARGS_EVAL\t')))

fixture = r'''
#include <cassert>
#include <cstdio>
using UInt32 = unsigned int;
using UInt8 = unsigned char;
struct ParamInfo;
struct Script;
struct ScriptLocals;
struct Config { UInt32 livingMount = 0; };
struct VehicleSessionState {
 bool driving = false;
 UInt32 vehRefID = 0;
 struct { UInt32 refID = 0;UInt32 RefID()const{return refID;} } aiNpc;
 Config cfg;
};
constexpr UInt32 kMaxAiSessions = 8;
VehicleSessionState s_playerSession, s_aiSessions[kMaxAiSessions];
struct TESObjectREFR { UInt32 refID; bool actor; };
using Actor = TESObjectREFR;
Actor* AsActor(TESObjectREFR* ref) { return ref && ref->actor ? ref : nullptr; }
'''

tests = r'''
void Check(TESObjectREFR* actor, bool driving, bool riding) {
 double result = 99;
 assert(Cmd_IsDriving_Execute(nullptr, nullptr, actor, nullptr, nullptr, nullptr, &result, nullptr) && result == driving);
 result = 99;
 assert(Cmd_IsDriving_Eval(actor, nullptr, nullptr, &result) && result == driving);
 result = 99;
 assert(Cmd_IsRiding_Execute(nullptr, nullptr, actor, nullptr, nullptr, nullptr, &result, nullptr) && result == riding);
 result = 99;
 assert(Cmd_IsRiding_Eval(actor, nullptr, nullptr, &result) && result == riding);
}
int main() {
 TESObjectREFR player{0x14, true}, npc{123, true}, other{456, true};
 TESObjectREFR object{123, false}, zero{0, true};
 Check(nullptr, false, false);
 Check(&zero, false, false);
 Check(&player, false, false);
 Check(&npc, false, false);
 s_playerSession.vehRefID = 42;
 Check(&player, false, false);
 s_playerSession.driving = true;
 Check(&player, true, false);
 s_playerSession.cfg.livingMount = 1;
 Check(&player, false, true);
 s_playerSession.vehRefID = 0;
 Check(&player, false, false);
 s_playerSession = {};
 for (UInt32 i = 0; i < kMaxAiSessions; ++i) {
  auto& bank = s_aiSessions[i];
  bank.aiNpc.refID = npc.refID;
  bank.vehRefID = 99;
  Check(&npc, false, false);
  bank.driving = true;
  Check(&npc, true, false);
  Check(&other, false, false);
  Check(&object, false, false);
  bank.cfg.livingMount = 1;
  Check(&npc, false, true);
  bank.vehRefID = 0;
  Check(&npc, false, false);
  bank = {};
 }
 s_playerSession.driving = true;
 s_playerSession.vehRefID = 42;
 s_aiSessions[0].driving = true;
 s_aiSessions[0].vehRefID = 99;
 s_aiSessions[0].aiNpc.refID = npc.refID;
 s_aiSessions[0].cfg.livingMount = 1;
 Check(&player, true, false);
 Check(&npc, false, true);
 s_aiSessions[0] = {};
 Check(&npc, false, false);
 puts("rider conditions: player, all npc slots, invalid refs and execute/eval parity passed");
}
'''

with tempfile.TemporaryDirectory(prefix='drivables-rider-conditions-') as directory:
    path = Path(directory)
    cpp = path / 'conditions.cpp'
    cpp.write_text(fixture + signatures + '\n' + queries + handlers + tests)
    executable = path / 'conditions'
    subprocess.run(['g++', '-std=c++17', '-O2', str(cpp), '-o', str(executable)], check=True)
    subprocess.run([str(executable)], check=True)
