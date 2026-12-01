"""Exercise production exhaust resolution against the native subtree lookup contract."""

from pathlib import Path
import subprocess
import tempfile


root = Path(__file__).resolve().parents[1]
source = (root / "drivables/ExhaustFx.cpp").read_text()
start = source.index("namespace Drivables::ExhaustFx")
end = source.index("\n\tstatic void Apply(", start)
resolver = source[start:end] + "\n}\n"
prefix = r'''
#include <cassert>
#include <string>
#include <vector>
#include <cstdio>
#include "drivables/ExhaustFx.h"
using UInt8 = unsigned char;
struct NiFixedString {
    std::string value;
    static NiFixedString Intern(const char* value) { return {value}; }
};
struct NiAVObject {
    std::string name;
    std::vector<NiAVObject*> children;
    NiAVObject* GetObjectByName(NiFixedString* key) {
        if (name == key->value) return this;
        for (auto* child : children)
            if (auto* match = child->GetObjectByName(key)) return match;
        return nullptr;
    }
};
Drivables::ExhaustFx::State session;
namespace ExhaustFx = Drivables::ExhaustFx;
void Log(const char*, ...) {}
'''
checks = r'''
int main() {
    NiAVObject fl{"TireSmokeFL"}, fr{"TireSmokeFR"};
    NiAVObject rl{"TireSmokeRL"}, rr{"TireSmokeRR"};
    NiAVObject heat1{"##ExhaustHeat01"}, heat2{"##ExhaustHeat02"};
    NiAVObject pipe1{"##Exhaust01", {&fr, &heat1}};
    NiAVObject pipe2{"##Exhaust02", {&rr, &heat2}};
    NiAVObject bike{"bike", {&fl, &rl, &pipe1, &pipe2}};
    ExhaustFx::Resolve(session, (UInt8*)&bike);
    assert(session.smoke[0] == &fr && session.smoke[1] == &rr);
    assert(session.heat[0] == &heat1 && session.heat[1] == &heat2);
    pipe1.children = {&fl, &heat1};
    pipe2.children = {&fr, &heat2};
    NiAVObject car{"car", {&rl, &rr, &pipe1, &pipe2}};
    ExhaustFx::Resolve(session, (UInt8*)&car);
    assert(session.smoke[0] == &fl && session.smoke[1] == &fr);
    NiAVObject noPipes{"no pipes", {&fl, &fr, &rl, &rr}};
    ExhaustFx::Resolve(session, (UInt8*)&noPipes);
    assert(!session.smoke[0] && !session.smoke[1]);
    assert(!session.heat[0] && !session.heat[1]);
    NiAVObject soot{"##ExhaustSoot01"}, engineSmoke{"EngineSmoke"};
    NiAVObject sootyCar{"sooty car", {&soot, &engineSmoke}};
    ExhaustFx::Resolve(session, (UInt8*)&sootyCar);
    assert(session.sooty && session.smoke[0] == &engineSmoke);
    assert(!session.smoke[1]);
    ExhaustFx::Resolve(session, nullptr);
    assert(!session.sooty && !session.smoke[0] && !session.smoke[1]);
    puts("exhaust routing: motorcycle, hotrod, no pipes, soot and root replacement passed");
}
'''
with tempfile.TemporaryDirectory() as temporary:
    cpp = Path(temporary) / "exhaust.cpp"
    binary = Path(temporary) / "exhaust"
    cpp.write_text(prefix + resolver + checks)
    subprocess.run(["g++", "-std=c++17", "-O2", "-I", str(root), str(cpp), "-o", str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
