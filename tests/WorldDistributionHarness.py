"""Compile the production distribution module against engine-boundary stubs."""
import os
import re
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
from export_esp_manifest import export_manifest
from make_esp import manifest_records, value_bytes
STUBS = r'''
#pragma once
#define __cdecl
#define __thiscall
#include "drivables/Config.h"
#include <cassert>
#include <cstdio>
#include <map>
#include <set>
#include <string>
#include <vector>
struct NiVector3 { float x=0,y=0,z=0; NiVector3()=default; NiVector3(float a,float b,float c):x(a),y(b),z(c){} };
struct TESWorldSpace { UInt32 refID=0xDA726; };
static TESWorldSpace world;
template<class R> R ThisCall(UInt32 address, void*) { assert(address==0x575D70); return &world; }
enum { kFormType_TESObjectREFR=0x3A, kFormType_Creature=0x3C, kFormType_TESCreature=0x2B, kFormType_TESObjectARMO=0x18, kFormType_TESObjectMISC=0x1F, kFormType_TESObjectCONT=0x1B, kFormType_TESQuest = 0x47, kXData_ExtraEnableStateParent = 0x37 };
struct TESForm { UInt32 refID=0; UInt8 typeID=0; bool GetIsReference() const { return typeID != kFormType_TESQuest; } };
struct TESQuest : TESForm {
    enum { kFlag_Completed=2, kFlag_Failed=0x40 };
    UInt8 questFlags=kFlag_Completed;
    TESQuest(){typeID=kFormType_TESQuest;}
};
struct TESObjectREFR : TESForm {
    TESForm* baseForm = nullptr;
    NiVector3 position;
    bool loaded=true;
    void* GetRefNiNode(){return loaded ? this : nullptr;}
    TESWorldSpace* GetParentWorld(){return &world;}
    void UpdateDeleted(bool) {}
    void SetAltered(bool) {}
    void Set3D(void*, bool) {}
    bool disabled = true;
    void* parentCell = this;
    //set where the record links the ref to an enable parent
    struct { void* link = nullptr; void* GetByType(unsigned type) const { assert(type == 0x37); return link; } } extraDataList;
    bool taken=false, deleted=false;
    bool IsTaken() const {return taken || deleted;}
    bool IsDeleted() const { return deleted; }
    enum Request { None, Enable, Disable } pending = None;
    bool GetDisabled() const { return pending == None ? disabled : pending == Disable; }
};
struct Actor : TESObjectREFR { bool dead=false; bool GetDead() const { return dead; } };
struct PlayerCharacter : Actor { static PlayerCharacter* GetSingleton(); };
struct InterfaceManager { unsigned currentMode = 1; static InterfaceManager* GetSingleton(); };
struct NiAVObject;
struct NiVector3;
struct NiMatrix33;
void Queue(UInt32 address, TESObjectREFR* ref);
template<class R, class... Args> R CdeclCall(UInt32 address, TESObjectREFR* ref, Args...) { Queue(address, ref); }
struct NVSESerializationInterface {
    std::vector<unsigned char> data;
    unsigned cursor = 0, version = 0;
    bool OpenRecord(UInt32, UInt32 v) { data.clear(); version = v; return true; }
    void WriteRecord32(UInt32 value) { for(unsigned i=0;i<4;i++) data.push_back((value>>(i*8))&255); }
    void WriteRecord8(UInt8 value) { data.push_back(value); }
    UInt8 ReadRecord8() { assert(cursor < data.size()); return data[cursor++]; }
    UInt32 ReadRecord32() { UInt32 n=0; for(unsigned i=0;i<4;i++) n |= UInt32(ReadRecord8())<<(i*8); return n; }
    bool ResolveRefID(UInt32 saved, UInt32* resolved);
};
'''


def scenery_links():
    records = export_manifest(ROOT / 'dist/New Vegas Drivables.esm')
    children = {}
    for record in manifest_records(records):
        for field in record['subrecords']:
            if field['type'] == 'XESP':
                parent, flags = struct.unpack('<II', value_bytes(field))
                children.setdefault(parent, []).append((int(record['form_id'], 16), flags & 1))
    rows = []
    for parent, links in children.items():
        if len(links) != 2 or parent >> 24 != 1:
            continue
        (vehicle, same), (scenery, opposite) = sorted(links, key=lambda link: link[1])
        if not same and opposite and vehicle >> 24 == 1 and scenery >> 24 == 0:
            rows.append(f'{{{parent & 0xffffff:#x}, {vehicle & 0xffffff:#x}, {scenery:#x}}}')
    return 'constexpr struct { UInt32 parent, vehicle, scenery; } replacements[] = {' + ','.join(rows) + '};\n'


def main():
    source = (ROOT / 'drivables/WorldDistribution.cpp').read_text()
    version = int(re.search(r"OpenRecord\('DWPL',\s*(\d+)\)", source).group(1))
    with tempfile.TemporaryDirectory(prefix='drivables-distribution-') as directory:
        temp = Path(directory)
        (temp / 'world_distribution_stubs.h').write_text(STUBS + scenery_links())
        (temp / 'nvse').mkdir()
        for name in ('GameAPI', 'GameForms', 'GameObjects', 'GameExtraData', 'GameUI', 'PluginAPI'):
            (temp / 'nvse' / (name + '.h')).write_text('#include "world_distribution_stubs.h"\n')
        for flags in (['-O2'], ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie']):
            binary = temp / 'distribution'
            subprocess.run([os.environ.get('CXX', 'g++'), '-std=c++17', '-Wno-multichar', *flags,
                            '-I', str(temp), '-I', str(ROOT), f'-DWORLD_DISTRIBUTION_SAVE_VERSION={version}', str(ROOT / 'tests/WorldDistributionHarness.cpp'),
                            '-o', str(binary)], check=True)
            subprocess.run([str(binary)], check=True)


if __name__ == '__main__':
    main()
