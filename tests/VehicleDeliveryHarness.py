"""Run full fresh-delivery implementation and extracted production SpawnVehicle."""
import json
import os
import struct
from pathlib import Path
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
BOUNDARY = r'''
#pragma once
#include <cstdint>
using UInt32=uint32_t;
using SInt16=int16_t;
#define __cdecl
struct NiVector3 {float x=0,y=0,z=0;NiVector3()=default;NiVector3(float a,float b,float c):x(a),y(b),z(c){}};
struct TESForm {UInt32 refID=0;bool bound=true,reference=false;bool IsBoundObject(){return bound;}bool GetIsReference(){return reference;}};
struct TESBoundObject:TESForm {SInt16 bounds[6]{-20,-40,-10,20,40,30};};
struct TESObjectCELL {void* worldSpace=nullptr;};
struct ExtraDataList {};
struct DataHandler {static DataHandler* GetSingleton(){static DataHandler data;return &data;}};
struct TESObjectREFR:TESForm {NiVector3 position,rotation;TESForm* baseForm=nullptr;TESObjectCELL* parentCell=nullptr;bool deleted=false;bool IsDeleted(){return deleted;}};
struct PlayerCharacter:TESObjectREFR {static PlayerCharacter* GetSingleton();};
namespace Drivables {
 struct Config {bool spawnDebug=false,worldVehicleSpawning=false,rotor=false;unsigned boat=0;int marker=42;};
 bool UsesRotorcraftPresentation(const Config&);
 namespace VertibirdGear {constexpr float kRestGap=30;}
 namespace FlightShell {struct Vec3{float x=0,y=0,z=0;};}
 namespace FlightQuery {bool ReadShapeAabb(TESObjectREFR*,FlightShell::Vec3&,FlightShell::Vec3&);}
 namespace ArenaVehicleAccess {const char* Refusal(UInt32);}
 namespace Thunderdome {bool InArena();}
 namespace ConfigMenu {bool GetGlobalConfig(Config&);}
 namespace SceneQueries {bool ProbeWaterHeight(const NiVector3&,void*,float&);}
 namespace OneBody {
  UInt32 WalkerProbeFilter();bool IsHull(UInt32);bool EnsureHull(TESObjectREFR*);
  void Relocate(TESObjectREFR*,const NiVector3&,float,float pitch=0,float roll=0);
  bool SettleWhenConfigured(UInt32);
 }
 namespace DeliveryCue {const char* Select(const Config&);void Play(const char*,unsigned,const NiVector3&);}
 namespace CrashMarker {enum {kDelivery=1};void Place(unsigned,int);}
 namespace VehicleDelivery {
  const char* Refusal(UInt32);const char* DebugRefusal(UInt32);
  bool FindSpawnAhead(PlayerCharacter*,TESForm*,NiVector3&,float&,float&);
  float FootprintRadius(TESForm*);float RestZ(TESForm*,const Config&,float,TESObjectREFR* hull=nullptr);
  UInt32 Deliver(UInt32,const char**);UInt32 DeliverReward(UInt32,const char**);
  bool ClearGround(PlayerCharacter*,TESForm*,const Config&,NiVector3&,float,float,float,float* =nullptr,float* =nullptr,float* =nullptr,float maxTilt=0,bool diagnostics=false,float searchedRadius=0);
 }
 Config* ProfileForForm(UInt32);bool IsRegisteredVehicleBase(TESForm*);TESForm* LookupForm(UInt32);UInt32 SpawnedActorWorld();
 UInt32 GetPlayerVehicle();UInt32 SpawnVehicle(UInt32,TESObjectREFR*);
 bool RecoveryFloorAt(TESObjectREFR*,float,float,float,float*);
 bool FindClearGround(TESObjectREFR*,const Config&,UInt32,const NiVector3&,float,float,float,const NiVector3&,float,NiVector3*,float*,float*,float*,float*,float maxTilt=0,UInt32 diagnosticBase=0,float searchedRadius=0);
 void MoveToRefRaw(TESObjectREFR*,TESObjectREFR*,float,float,float);
 void SetAngleZ(TESObjectREFR*,float,float,float);
 bool RefuelVehicle(UInt32);bool RepairVehicle(UInt32);
 TESObjectREFR* ApiResolveVehicle(UInt32);bool IsLivingMountActor(TESObjectREFR*);bool IsRegisteredVehicleActor(TESObjectREFR*);
 void NoteSeenVehicle(UInt32);bool SafeDeleteSpawnedRef(TESObjectREFR*,float fuse=2.f);
 extern uintptr_t kAddr_PlaceAtMe;
}
void Log(const char*,...);
'''


def extract(source, signature):
    begin = source.index(signature)
    end = source.index('{', begin) + 1
    depth = 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[begin:end]


def main():
    with tempfile.TemporaryDirectory(prefix='vehicle-delivery-') as directory:
        tmp = Path(directory)
        (tmp / 'drivables').mkdir()
        (tmp / 'audio').mkdir()
        (tmp / 'nvse').mkdir()
        (tmp / 'Boundary.h').write_text(BOUNDARY)
        shutil.copyfile(ROOT / 'drivables/VehicleDelivery.cpp', tmp / 'drivables/VehicleDelivery.cpp')
        for name in ['nvse/GameAPI.h', 'nvse/GameObjects.h', 'audio/DeliveryCue.h']:
            (tmp / name).write_text('#include "Boundary.h"\n')
        for name in ['VehicleDelivery.h', 'ArenaVehicleAccess.h', 'Thunderdome.h', 'RaceRewards.h',
                     'ConfigMenu.h', 'Config.h', 'OneBody.h', 'RideApi.h', 'SceneApi.h', 'SceneQueries.h',
                     'VehicleRecovery.h', 'CrashMarker.h', 'FlightQuery.h', 'Log.h', 'SpawnRetirement.h']:
            (tmp / 'drivables' / name).write_text('#include "Boundary.h"\n')
        core = (ROOT / 'Drivables.cpp').read_text()
        commands = (ROOT / 'commands/DrvCommands.cpp').read_text()
        factory = [extract(core, name) for name in ('static UInt32 CreateVehicle(', 'UInt32 SpawnVehicle(', 'UInt32 SpawnVehicleBeside(')]
        factory += [extract(commands, name) for name in ('static TESObjectREFR* AsRef(', 'static TESObjectREFR* OptionalVehicle(', 'bool Cmd_DrvSpawnVehicle_Execute(')]
        manifest = json.loads((ROOT / 'tools/esp_manifest.json').read_text())
        def records(node):
            if isinstance(node, dict):
                if node.get('editor_id') == 'DrvMarineAPC':
                    yield node
                for value in node.values():
                    yield from records(value)
            elif isinstance(node, list):
                for value in node:
                    yield from records(value)
        apc, = records(manifest)
        bounds, = [s['hex'] for s in apc['subrecords'] if s['type'] == 'OBND']
        values = struct.unpack('<6h', bytes.fromhex(bounds))
        factory.append('constexpr SInt16 apcBounds[] = {' + ','.join(map(str, values)) + '};')
        (tmp / 'Factory.h').write_text('\n'.join(factory))
        for name, flags in [('release', ['-O2']), ('sanitizers', ['-O1', '-g',
                    '-fsanitize=address,undefined', '-fno-omit-frame-pointer'])]:
            binary = tmp / name
            subprocess.run([os.environ.get('CXX', 'g++'), '-std=c++17', '-I', str(tmp), *flags,
                            str(ROOT / 'tests/VehicleDeliveryHarness.cpp'), str(tmp / 'drivables/VehicleDelivery.cpp'),
                            '-o', str(binary)], check=True)
            subprocess.run([str(binary)], check=True)


if __name__ == '__main__':
    main()
