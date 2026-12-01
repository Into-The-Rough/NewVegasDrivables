"""Compile production HordePerformanceHooks.cpp with independent pre-existing call targets."""
from pathlib import Path
import re
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / "drivables/HordePerformanceHooks.cpp").read_text()
source = re.sub(r'^#include .*\n', '', source, flags=re.M)
source = source.replace('reinterpret_cast<uint32_t>', 'reinterpret_cast<uintptr_t>')
fixture = r'''
#include "drivables/HordePerformance.h"
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <type_traits>
#define __fastcall
#define __thiscall
#define __cdecl
namespace Perf = Drivables::HordePerformance;
constexpr uint32_t addresses[] = {0x4BA9B0, 0x86EDE8, 0x86EC9B, 0x86EE62, 0x86EE4E,
    0x86EE6A, 0x86EB1F, 0x86EA49, 0x86EAA7};
constexpr Perf::Section stages[] = {Perf::Section::Physics, Perf::Section::Render,
    Perf::Section::Scene, Perf::Section::ActorPost, Perf::Section::WorkerWait,
    Perf::Section::Tasks, Perf::Section::Cells, Perf::Section::ActorCleanup, Perf::Section::ActorCleanup};
constexpr unsigned count = sizeof(addresses) / sizeof(*addresses);
static unsigned attempts = 0, calls[count] = {}, scopes = 0, allowed = 0;
static uintptr_t hooks[count] = {};
static void* expected = nullptr;
static Perf::Section current;
uint32_t OriginalPhysics(float delta) {
    assert(delta == 0.03125f && scopes == 1 && current == stages[0]);
    ++calls[0];
    return 0x89ABCDA5;
}
template<unsigned Index> using Result = std::conditional_t<(Index >= 6), uint8_t, uint32_t>;
template<unsigned Index> Result<Index> Original(void* p) {
    assert(p == expected && scopes == 1 && current == stages[Index]);
    ++calls[Index];
    return static_cast<Result<Index>>(0x1234AB00 + Index);
}
const uintptr_t originals[] = {reinterpret_cast<uintptr_t>(OriginalPhysics),
    reinterpret_cast<uintptr_t>(Original<1>), reinterpret_cast<uintptr_t>(Original<2>),
    reinterpret_cast<uintptr_t>(Original<3>), reinterpret_cast<uintptr_t>(Original<4>),
    reinterpret_cast<uintptr_t>(Original<5>), reinterpret_cast<uintptr_t>(Original<6>),
    reinterpret_cast<uintptr_t>(Original<7>), reinterpret_cast<uintptr_t>(Original<8>)};
void Log(const char*, ...) {}
class CallDetour {
    uintptr_t original = 0;
public:
    bool ReplaceCall(uint32_t address, uintptr_t hook) {
        ++attempts;
        unsigned index = 0;
        while (index < count && addresses[index] != address) ++index;
        assert(index < count);
        if (!(allowed & (1u << index))) return false;
        original = originals[index];
        hooks[index] = hook;
        return true;
    }
    uintptr_t GetOverwrittenAddr() const { assert(original); return original; }
};
namespace Drivables::HordePerformance {
Scope::Scope(Section section) : m_section(section) { ++scopes; current = section; }
Scope::~Scope() { assert(scopes); --scopes; }
}
PRODUCTION
int main(int argc, char** argv) {
    assert(argc == 2);
    allowed = std::atoi(argv[1]);
    Perf::InitHooks(); Perf::InitHooks();
    assert(attempts == count);
    static int object = 123; expected = &object;
    for (unsigned i = 0; i < count; ++i) {
        if (!(allowed & (1u << i))) { assert(!hooks[i] && !calls[i]); continue; }
        if (!i) {
            assert(reinterpret_cast<uint32_t(*)(float)>(hooks[i])(0.03125f) == 0x89ABCDA5);
        } else if (i >= 6) {
            assert(reinterpret_cast<uint8_t(*)(void*, void*)>(hooks[i])(expected, nullptr) == i);
        } else {
            assert(reinterpret_cast<uint32_t(*)(void*, void*)>(hooks[i])(expected, nullptr) == 0x1234AB00 + i);
        }
        assert(calls[i] == 1 && scopes == 0);
    }
}
'''.replace('PRODUCTION', source)
with tempfile.TemporaryDirectory(prefix="horde-hooks-") as temporary:
    folder = Path(temporary)
    cpp, binary = folder / "test.cpp", folder / "test"
    cpp.write_text(fixture)
    subprocess.run(["g++", "-std=c++20", "-O2", "-Wall", "-Wextra", "-Werror",
                    "-Wno-cast-function-type", "-I", str(root), str(cpp), "-o", str(binary)], check=True)
    all_sites = (1 << 9) - 1
    for allowed in [all_sites, 0, *(all_sites ^ (1 << i) for i in range(9))]:
        subprocess.run([str(binary), str(allowed)], check=True)
print("horde hooks: nine independent originals, float/this/AL/EAX forwarding, sections, idempotence and unavailable sites passed")
