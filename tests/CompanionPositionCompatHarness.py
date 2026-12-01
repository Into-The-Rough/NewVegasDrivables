"""Exercise the real command wrapper against the NVSE command dispatch contract."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / 'drivables/CompanionPositionCompat.cpp').read_text()
source = '\n'.join(line for line in source.splitlines() if not line.startswith('#include'))
stubs = r'''
#include <cassert>
#include <cstring>
#include <cstdint>
using UInt32 = uint32_t;
using UInt8 = uint8_t;
constexpr int kFormType_Script = 17;
struct TESForm {
    UInt32 refID; int typeID; const char* name;
    const char* GetEditorID() { return name; }
};
struct Script : TESForm {};
struct TESObjectREFR {};
struct ParamInfo {};
struct ScriptLocals {};
#define COMMAND_ARGS ParamInfo* paramInfo, UInt8* scriptData, TESObjectREFR* thisObj, TESObjectREFR* containingObj, Script* scriptObj, ScriptLocals* eventList, double* result, UInt32* opcodeOffsetPtr
#define PASS_COMMAND_ARGS paramInfo, scriptData, thisObj, containingObj, scriptObj, eventList, result, opcodeOffsetPtr
using Cmd_Execute = bool (*)(COMMAND_ARGS);
struct CommandInfo { Cmd_Execute execute; unsigned numParams; };
struct PluginInfo { const char* name; };
struct NVSECommandTableInterface {
    CommandInfo* (*GetByName)(const char*);
    const PluginInfo* (*GetParentPlugin)(const CommandInfo*);
};
Script known{{0x2A022CB4, kFormType_Script, "xFollowerFixCompanionsPositionScript"}};
Script other{{0x2A022CB5, kFormType_Script, "OtherScript"}};
UInt32 vehicle = 0, resolved = known.refID;
int calls = 0;
bool recurse = false;
ParamInfo params;
UInt8 bytes[256]{};
TESObjectREFR actor, container;
ScriptLocals locals;
UInt32 offset = 201;
double value = 8;
CommandInfo command{};
PluginInfo plugin{"JIP LN NVSE"};
TESForm* LookupForm(UInt32 id) { return id == known.refID ? &known : nullptr; }
void Log(const char*, ...) {}
namespace Drivables {
    UInt32 GetPlayerVehicle() { return vehicle; }
    namespace Racing {
        UInt32 ResolveForm(const char* mod, UInt32 low) {
            assert(std::strcmp(mod, "OliverSwanickFollower.esp") == 0);
            assert(low == 0x022CB4); return resolved;
        }
    }
}
CommandInfo* Find(const char* name) { assert(!std::strcmp(name, "SetPosEx")); return &command; }
const PluginInfo* Owner(const CommandInfo* cmd) { assert(cmd == &command); return &plugin; }
bool Original(COMMAND_ARGS) {
    assert(scriptObj == &known || scriptObj == &other || scriptObj == nullptr);
    assert(paramInfo == &params && scriptData == bytes && thisObj == &actor);
    assert(containingObj == &container && eventList == &locals);
    assert(result == &value && opcodeOffsetPtr == &offset);
    ++calls;
    if (recurse) {
        recurse = false;
        assert(command.execute(paramInfo, scriptData, thisObj, containingObj,
            &known, eventList, result, opcodeOffsetPtr));
    }
    *result = 42;
    return false;
}
int outerCalls = 0;
Cmd_Execute chained;
bool LaterWrapper(COMMAND_ARGS) { ++outerCalls; return chained(PASS_COMMAND_ARGS); }
'''
tests = r'''
int main() {
    using namespace Drivables::CompanionPositionCompat;
    NVSECommandTableInterface table{Find, Owner};
    command = {Original, 4};
    resolved = 0; InitHooks(&table); assert(command.execute == Original);
    resolved = known.refID;
    known.typeID = 99; InitHooks(&table); assert(command.execute == Original);
    known.typeID = kFormType_Script;
    known.name = "DifferentScript"; InitHooks(&table); assert(command.execute == Original);
    known.name = "xFollowerFixCompanionsPositionScript";
    InitHooks(nullptr); assert(command.execute == Original);
    plugin.name = "Unrelated"; InitHooks(&table); assert(command.execute == Original);
    plugin.name = "JIP LN NVSE";
    command.numParams = 3; InitHooks(&table); assert(command.execute == Original);
    command.numParams = 4; InitHooks(&table); assert(command.execute != Original);
    auto invoke = [](Script* script) {
        return command.execute(&params, bytes, &actor, &container, script, &locals, &value, &offset);
    };
    //on foot, even the known script retains the previous handler's result and return value.
    assert(!invoke(&known) && calls == 1 && value == 42);
    vehicle = 0xFF0028F4;
    value = 8;
    assert(invoke(&known) && calls == 1 && value == 0 && offset == 201);
    //unrelated scripts and console calls retain every argument and existing handler.
    assert(!invoke(&other) && calls == 2);
    assert(!invoke(nullptr) && calls == 3);
    //a previous handler can reenter with the blocked script without shared per-call state.
    recurse = true;
    assert(!invoke(&other) && calls == 4 && value == 42);
    //a later plugin can chain us; repeated init must never reclaim that slot.
    chained = command.execute; command.execute = LaterWrapper;
    InitHooks(&table); assert(command.execute == LaterWrapper);
    assert(invoke(&known) && outerCalls == 1 && calls == 4);
    vehicle = 0;
    assert(!invoke(&known) && outerCalls == 2 && calls == 5);
}
'''
with tempfile.TemporaryDirectory(prefix='companion-position-') as temp:
    cpp = Path(temp) / 'test.cpp'
    exe = Path(temp) / 'test'
    cpp.write_text(stubs + source + tests)
    subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror',
                    '-fsanitize=address,undefined', '-fno-omit-frame-pointer',
                    str(cpp), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
print('Companion position command contract: PASS (ASan/UBSan)')
