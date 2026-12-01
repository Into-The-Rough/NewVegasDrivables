from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

root = Path(__file__).resolve().parents[1]
source = (root / 'drivables/SceneRootGuard.cpp').read_text()
source = '\n'.join(line for line in source.splitlines() if not line.startswith('#include'))

stubs = r'''
#include <cassert>
#include <cstdint>
#include <cstring>
#include <cstdio>
#define __thiscall
#define __fastcall
using UInt32 = uintptr_t;
using LONG = int;
struct TESForm { UInt32 refID = 0x3B; };
struct TESObjectREFR { UInt32 refID = 0xFF0028E7; TESForm* baseForm = nullptr; };
struct BSFadeNode;
struct NiAVObject {
    virtual BSFadeNode* GetFadeNode() { return nullptr; }
};
struct BSFadeNode : NiAVObject {
    BSFadeNode* GetFadeNode() override { return this; }
};
int logs = 0, installs = 0, calls = 0;
UInt32 original = 0;
bool allowInstall = false;
void Log(const char*, ...) { ++logs; }
LONG InterlockedCompareExchange(volatile LONG* p, LONG value, LONG expected) {
    return __sync_val_compare_and_swap(p, expected, value);
}
LONG InterlockedIncrement(volatile LONG* p) { return __sync_add_and_fetch(p, 1); }
struct CallDetour {
    UInt32 target = 0;
    UInt32 GetOverwrittenAddr() const { return target; }
    bool ReplaceCall(UInt32 site, UInt32 hook) {
        assert(site == 0x570D97 && hook);
        ++installs;
        if (!allowInstall) return false;
        target = original;
        return true;
    }
};
NiAVObject* expectedNode;
TESObjectREFR* expectedRef;
NiAVObject returnValue;
NiAVObject* NativeSetter(NiAVObject* node, TESObjectREFR* ref) {
    assert(node == expectedNode && ref == expectedRef);
    ++calls;
    //ida 0x56c7dd writes a 32-bit ref at +0xcc, beyond a plain ninode's 0xac bytes
    auto value = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(ref));
    std::memcpy(reinterpret_cast<unsigned char*>(node) + 0xCC, &value, sizeof value);
    return &returnValue;
}
'''

checks = r'''
int main() {
    using namespace Drivables::SceneRootGuard;
    InitHooks();
    assert(!s_setLinkedRef.GetOverwrittenAddr() && installs == 1);
    original = reinterpret_cast<UInt32>(&NativeSetter);
    allowInstall = true;
    InitHooks();
    InitHooks();
    assert(installs == 2 && s_setLinkedRef.GetOverwrittenAddr() == original);

    struct PlainAllocation { NiAVObject node; unsigned char tail[0x100]; } plain;
    struct FadeAllocation { BSFadeNode node; unsigned char tail[0x100]; } fade;
    TESForm base;
    TESObjectREFR ref;
    ref.baseForm = &base;
    expectedNode = &plain.node;
    expectedRef = &ref;
    std::memset(plain.tail, 0xA5, sizeof plain.tail);
    auto canary = reinterpret_cast<unsigned char*>(&plain) + 0xCC;
    NativeSetter(&plain.node, &ref);
    assert(*canary != 0xA5);
    std::memset(plain.tail, 0xA5, sizeof plain.tail);
    calls = logs = 0;
    for (int i = 0; i < 100; ++i)
        assert(SetLinkedRef(&plain.node, nullptr, &ref) == &plain.node);
    for (auto byte : plain.tail) assert(byte == 0xA5);
    assert(calls == 0 && logs == kLogLimit);
    assert(SetLinkedRef(nullptr, nullptr, nullptr) == nullptr);

    expectedNode = &fade.node;
    std::memset(fade.tail, 0xA5, sizeof fade.tail);
    assert(SetLinkedRef(&fade.node, nullptr, &ref) == &returnValue);
    assert(calls == 1);
    uint32_t owner = 0;
    std::memcpy(&owner, reinterpret_cast<unsigned char*>(&fade) + 0xCC, sizeof owner);
    assert(owner == static_cast<uint32_t>(reinterpret_cast<uintptr_t>(&ref)));
    expectedRef = nullptr;
    assert(SetLinkedRef(&fade.node, nullptr, nullptr) == &returnValue);
    std::memcpy(&owner, reinterpret_cast<unsigned char*>(&fade) + 0xCC, sizeof owner);
    assert(!owner && calls == 2);
    std::puts("scene root guard: bounds, chaining, null owner, install and log cap passed");
}
'''

with TemporaryDirectory() as directory:
    path = Path(directory)
    (path / 'guard.cpp').write_text(stubs + source + checks)
    subprocess.run(['g++', '-std=c++17', '-O2', '-Wall', '-Wextra',
                    str(path / 'guard.cpp'), '-o', str(path / 'guard')], check=True)
    subprocess.run([str(path / 'guard')], check=True)
