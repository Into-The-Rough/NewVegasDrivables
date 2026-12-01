"""Execute the production package readers against the verified engine reference contract."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
source = (root / 'drivables/RiderPackageRefs.cpp').read_text()
source = '\n'.join(line for line in source.splitlines() if not line.startswith('#include'))

fixture = r'''
#include <cassert>
#include <cstdio>
#include <cstdint>
using UInt8 = unsigned char;
struct TESForm {
    virtual bool GetIsReference() { return false; }
};
struct TESObjectREFR : TESForm {
    TESObjectREFR* linked = nullptr;
    bool GetIsReference() override { return true; }
};
struct Actor : TESObjectREFR {};
struct TESPackage {
    struct LocationData {
        enum { kPackLocation_NearReference = 0, kPackLocation_LinkedReference = 6 };
        UInt8 locationType = 0;
        struct { TESForm* form = nullptr; } object;
    };
    enum { kTargetType_Refr = 0 };
    struct TargetData {
        UInt8 targetType = 0;
        struct { TESForm* form = nullptr; } target;
    };
    LocationData* location = nullptr;
    TargetData* target = nullptr;
};
unsigned linkedCalls = 0;
TESObjectREFR* lastLinkedOwner = nullptr;
template <typename T>
T ThisCall(std::uintptr_t address, TESObjectREFR* ref)
{
    assert(address == 0x569B80 && ref);
    ++linkedCalls;
    lastLinkedOwner = ref;
    return ref->linked;
}
'''

tests = r'''
int main()
{
    using namespace Drivables::RiderPackageRefs;
    Actor rider, leader, secondRider, secondLeader;
    TESObjectREFR marker, secondMarker, misleadingField;
    TESForm baseForm;
    TESPackage package;
    TESPackage::LocationData location;
    TESPackage::TargetData target;

    assert(!Linked(nullptr));
    assert(!Location(nullptr, &rider) && !Target(nullptr, &rider));
    assert(!Location(&package, &rider) && !Target(&package, &rider));
    assert(linkedCalls == 0);
    package.location = &location;
    package.target = &target;

    //plain reference packages keep their own target, independent of actor links
    rider.linked = &leader;
    for (TESObjectREFR* ref : {static_cast<TESObjectREFR*>(&leader), &marker}) {
        location.object.form = ref;
        target.target.form = ref;
        assert(Location(&package, &rider) == ref && Target(&package, &rider) == ref);
        assert(Location(&package, nullptr) == ref && Target(&package, nullptr) == ref);
    }
    assert(linkedCalls == 0);
    location.object.form = &baseForm;
    target.target.form = &baseForm;
    assert(!Location(&package, &rider) && !Target(&package, &rider));
    location.object.form = nullptr;
    target.target.form = nullptr;
    assert(!Location(&package, &rider) && !Target(&package, &rider));

    //linked packages use the actor's link, including when their own field is empty
    location.locationType = 6;
    target.targetType = 3;
    rider.linked = &leader;
    assert(Target(&package, &rider) == &leader && lastLinkedOwner == &rider);
    rider.linked = &marker;
    assert(Location(&package, &rider) == &marker && lastLinkedOwner == &rider);
    location.object.form = &misleadingField;
    target.target.form = &misleadingField;
    assert(Location(&package, &rider) == &marker && Target(&package, &rider) == &marker);
    secondRider.linked = &secondLeader;
    assert(Target(&package, &secondRider) == &secondLeader);
    secondRider.linked = &secondMarker;
    assert(Location(&package, &secondRider) == &secondMarker);
    assert(Location(&package, &rider) == &marker);

    //a lost link never falls back to a stale package field or another actor's link
    rider.linked = nullptr;
    assert(!Location(&package, &rider) && !Target(&package, &rider));
    const unsigned beforeNullActor = linkedCalls;
    assert(!Location(&package, nullptr) && !Target(&package, nullptr));
    assert(linkedCalls == beforeNullActor);

    //patrol chains use each marker's link, with no cached actor or package state
    marker.linked = &secondMarker;
    secondMarker.linked = &marker;
    assert(Linked(&marker) == &secondMarker && Linked(&secondMarker) == &marker);
    marker.linked = nullptr;
    assert(!Linked(&marker));

    for (UInt8 type = 0; type < 8; ++type) {
        location.locationType = type;
        target.targetType = type;
        if (type != 0 && type != 6) assert(!Location(&package, &rider));
        if (type != 0 && type != 3) assert(!Target(&package, &rider));
    }
    std::puts("PASS rider package refs: plain, linked, per-actor, missing, invalid and patrol markers");
}
'''

with TemporaryDirectory(prefix='rider-package-refs-') as directory:
    path = Path(directory)
    (path / 'test.cpp').write_text('#include <initializer_list>\n' + fixture + source + tests)
    for mode, flags in [('release', ['-O2']), ('sanitised', ['-O1', '-g',
                         '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie'])]:
        exe = path / mode
        subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', *flags,
                        str(path / 'test.cpp'), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
