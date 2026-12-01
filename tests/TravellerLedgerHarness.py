"""Exercise the production traveller ledger with the NVSE serializer contract."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
api = (root / "nvse/PluginAPI.h").read_text()
for signature in (
    "bool\t(*OpenRecord)(UInt32 type, UInt32 version)",
    "bool\t(*WriteRecordData)(const void * buf, UInt32 length)",
    "UInt32\t(*ReadRecordData)(void * buf, UInt32 length)",
    "bool\t(*ResolveRefID)(UInt32 refID, UInt32 * outRefID)",
):
    assert signature in api

stub = r'''
#pragma once
#include <cstdint>
using UInt32 = std::uint32_t;
using UInt8 = std::uint8_t;
struct NVSESerializationInterface {
    bool (*OpenRecord)(UInt32, UInt32);
    bool (*WriteRecordData)(const void*, UInt32);
    UInt32 (*ReadRecordData)(void*, UInt32);
    bool (*ResolveRefID)(UInt32, UInt32*);
};
'''

fixture = r'''
#include "nvse/PluginAPI.h"
#include "drivables/TravellerLedger.h"
#include <cassert>
#include <cmath>
#include <cstring>
#include <cstdio>
#include <limits>
#include <unordered_map>
#include <unordered_set>
#include <vector>
using namespace Drivables::TravellerLedger;
static std::vector<UInt8> bytes;
static unsigned position, writes, resetRead, resetResolve, resolves, resetWrite;
static std::unordered_map<UInt32, UInt32> remap;
static std::unordered_set<UInt32> missing;
void Log(const char*, ...) {}
static bool Open(UInt32 type, UInt32 version) {
    assert(type == kRecordType && version == 1);
    bytes.clear(); writes = 0; return true;
}
static bool Write(const void* data, UInt32 length) {
    const UInt8* first = (const UInt8*)data;
    bytes.insert(bytes.end(), first, first + length);
    if (++writes == resetWrite) Clear();
    return true;
}
static UInt32 Read(void* data, UInt32 length) {
    UInt32 available = (UInt32)bytes.size() - position;
    if (length > available) length = available;
    memcpy(data, bytes.data() + position, length);
    position += length;
    if (resetRead && position >= resetRead) { resetRead = 0; Clear(); }
    return length;
}
static bool Resolve(UInt32 id, UInt32* out) {
    if (++resolves == resetResolve) Clear();
    if (missing.count(id)) return false;
    auto found = remap.find(id);
    *out = found == remap.end() ? id : found->second;
    return true;
}
static NVSESerializationInterface ser{Open, Write, Read, Resolve};
static Entry Make(UInt32 leader = 1, UInt32 rider = 2) {
    Entry result; result.leader = leader; result.rider = rider;
    result.riderBase = 3; result.horseBase = 4; result.horse = 5; result.roll = 9.5f;
    return result;
}
static void Restore(UInt32 length = 0, UInt32 version = 1) {
    position = resolves = 0;
    Load(&ser, version, length ? length : (UInt32)bytes.size());
}
static void Empty() {
    Entry result;
    float roll;
    assert(!Get(2, result) && !GroupRoll(1, roll));
    UInt32 keys[16]; assert(CopyAttached(keys, 16) == 0);
}
template <class T> static void Patch(unsigned offset, T value) {
    assert(offset + sizeof value <= bytes.size());
    memcpy(bytes.data() + offset, &value, sizeof value);
}
static void Roundtrip() {
    Clear(); assert(Put(Make()));
    Entry copy; assert(Get(2, copy) && !Get(1, copy)); copy.horse = 999;
    Entry untouched; assert(Get(2, untouched) && untouched.horse == 5 && untouched.leader == 1);
    float roll = 0;
    assert(GroupRoll(1, roll) && roll == 9.5f && !GroupRoll(2, roll));
    UInt32 keys[2]{};
    assert(!CopyAttached(keys, 0) && !CopyAttached(nullptr, 2));
    assert(CopyAttached(keys, 2) == 1 && keys[0] == 2);
    Save(&ser); assert(bytes.size() == 29);
    remap = {{1, 11}, {2, 12}, {3, 13}, {4, 14}, {5, 15}};
    Restore();
    assert(!Get(2, copy) && Get(12, copy));
    assert(copy.leader == 11 && copy.rider == 12 && copy.riderBase == 13
        && copy.horseBase == 14 && copy.horse == 15 && copy.roll == 9.5f);
    assert(GroupRoll(11, roll) && roll == 9.5f && !GroupRoll(1, roll));
    remap.clear();
}
static void MissingForms() {
    Clear(); assert(Put(Make())); Save(&ser);
    missing = {4, 5}; Restore();
    Entry result; assert(Get(2, result) && !result.horse && !result.horseBase && result.roll == 9.5f);
    missing = {4}; Restore();
    assert(Get(2, result) && !result.horse && !result.horseBase && result.roll == 9.5f);
    for (UInt32 required : {1u, 2u, 3u}) {
        missing = {required}; Restore(); Empty();
    }
    missing.clear();
    Clear(); Entry noBase = Make(); noBase.horseBase = 0;
    assert(Put(noBase)); Save(&ser); Restore();
    assert(Get(2, result) && !result.horse && !result.horseBase);
}
static void Fates() {
    for (Fate fate : {Fate::Claimed, Fate::HorseDead, Fate::RiderDead}) {
        Clear(); Entry original = Make(); original.fate = fate;
        assert(Put(original)); Save(&ser); Restore();
        Entry result; assert(Get(2, result) && result.fate == fate);
        UInt32 terminal[1]; assert(!CopyAttached(terminal, 1));
        result.fate = Fate::Available; assert(!Put(result));
        result = original; result.roll = 20; assert(!Put(result));
        result = original; result.leader = 20; assert(!Put(result));
        result = original; result.horse = 0; assert(Put(result));
        UInt32 keys[1]; assert(!CopyAttached(keys, 1));
    }
}
static void Malformed() {
    Clear(); assert(Put(Make())); Save(&ser);
    const auto good = bytes;
    for (unsigned cut = 0; cut < good.size(); ++cut) {
        bytes = good; bytes.resize(cut); Restore((UInt32)good.size()); Empty();
    }
    bytes = good; Restore((UInt32)good.size() + 1); Empty();
    bytes = good; Restore(0, 2); Empty();
    for (float bad : {-1.0f, 100.0f, std::numeric_limits<float>::infinity(), std::nanf("")}) {
        bytes = good; Patch(24, bad); Restore(); Empty();
    }
    bytes = good; Patch<UInt8>(28, 4); Restore(); Empty();
    for (unsigned field : {4u, 8u, 12u}) {
        bytes = good; Patch<UInt32>(field, 0); Restore(); Empty();
    }
    bytes = good; Patch<UInt32>(0, kMaxEntries + 1); Restore(); Empty();
    bytes = good; Patch<UInt32>(0, 2); Restore(); Empty();
}
static void Duplicates() {
    Clear(); Entry a = Make(), b = Make(10, 20); b.horse = 50;
    assert(Put(a) && Put(b)); Save(&ser); const auto good = bytes;
    Entry found;
    for (unsigned offset : {8u, 20u}) {
        bytes = good;
        UInt32 id; memcpy(&id, bytes.data() + offset, 4); Patch(offset + 25, id);
        Restore(); Empty(); assert(!Get(20, found));
    }
    for (auto alias : {std::pair<UInt32, UInt32>{20, 2}, {50, 5}}) {
        bytes = good; remap = {alias}; Restore(); Empty(); assert(!Get(20, found));
    }
    // two riders of one leader are one group, saved under the leader both name
    bytes = good; remap = {{10, 1}}; Restore();
    assert(Get(2, found) && found.leader == 1 && Get(20, found) && found.leader == 1);
    UInt32 both[4]; assert(CopyAttached(both, 4) == 2);
    remap.clear();
    // a group whose saved rolls disagree is no group
    bytes = good;
    UInt32 leader; memcpy(&leader, bytes.data() + 4, 4); Patch(4 + 25, leader); Patch(24 + 25, 50.0f);
    Restore(); Empty(); assert(!Get(20, found));
    Clear(); assert(Put(a)); b.horse = 5; assert(!Put(b));
    b.horse = 50; b.rider = 2; assert(!Put(b));
    // a second rider joins its leader's group on the group's roll alone
    float roll = 0;
    Entry c = Make(1, 30); c.horse = 60; c.roll = 50; assert(!Put(c) && !Get(30, found));
    c.roll = 9.5f; assert(Put(c) && Get(30, found) && found.leader == 1 && GroupRoll(1, roll) && roll == 9.5f);
    assert(Get(2, found) && found.horse == 5 && CopyAttached(both, 4) == 2);
}
static void Capacity() {
    Clear();
    for (UInt32 i = 0; i < kMaxEntries; ++i) {
        Entry entry = Make(100 + i, 10000 + i); entry.horse = 0;
        assert(Put(entry));
    }
    Entry extra = Make(99999, 99998); assert(!Put(extra));
    Entry updated; assert(Get(10000, updated)); updated.horseBase = 9; assert(Put(updated));
    Save(&ser); assert(bytes.size() == 4 + 25 * kMaxEntries); Restore();
    for (UInt32 i = 0; i < kMaxEntries; ++i) assert(Get(10000 + i, updated) && updated.leader == 100 + i);
}
static void ReentrantReset() {
    Clear(); assert(Put(Make())); Save(&ser);
    resetRead = 4; Restore(); Empty(); resetRead = 0;
    for (unsigned call = 1; call <= 5; ++call) {
        resetResolve = call; Restore(); Empty();
    }
    resetResolve = 0;
    for (unsigned call = 1; call <= 8; ++call) {
        Clear(); assert(Put(Make())); resetWrite = call; Save(&ser);
        assert(writes == call); Empty();
    }
    resetWrite = 0;
}
int main() {
    Roundtrip(); MissingForms(); Fates(); Malformed(); Duplicates(); Capacity(); ReentrantReset();
    puts("TravellerLedgerHarness: passed");
}
'''

with tempfile.TemporaryDirectory() as directory:
    temp = Path(directory)
    (temp / "nvse").mkdir()
    (temp / "nvse/PluginAPI.h").write_text(stub)
    (temp / "harness.cpp").write_text(fixture)
    subprocess.run([
        "g++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-Wno-multichar",
        "-I", str(temp), "-I", str(root), str(temp / "harness.cpp"),
        str(root / "drivables/TravellerLedger.cpp"), "-o", str(temp / "harness"),
    ], check=True)
    subprocess.run([str(temp / "harness")], check=True)
