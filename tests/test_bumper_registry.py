#!/usr/bin/env python3
"""Exercise the production hull snapshot without loading the game."""

import subprocess
import tempfile
from pathlib import Path

ROOT=Path(__file__).resolve().parents[1]


def main():
    source=(ROOT/'drivables/OneBody.cpp').read_text()
    snapshot=source[source.index('\t\tUInt32 CopyHullRefs('):source.index('\t\tvoid GetHullRecord(')]
    profiles=(ROOT/'drivables/VehicleProfiles.cpp').read_text()
    builtin=profiles[profiles.index('\tUInt32 BuiltinVehicleLow(UInt32 formID)'):profiles.index('\tUInt32 SharedVehicleForm(')]
    code=r'''
#include <cassert>
#include <map>
#include <cstdio>
using UInt32=unsigned;
struct Hull {unsigned profileForm;float hp;};
static std::map<unsigned,Hull> s_hulls;
static bool s_builtinModLoaded=true;static UInt32 s_builtinModBits=0x53000000;
BUILTIN
SNAPSHOT
int main(){
    unsigned refs[3]={99,99,99};
    assert(CopyHullRefs(0xB17,refs,3)==0&&refs[0]==99);
    s_hulls={{1,{0x53000B17,80}},{2,{0x53000AFE,100}},{3,{0x53000B17,0}},
        {4,{0x54000B17,80}},{5,{0x53000B17,-1}},{6,{0x53000B17,10}},{7,{0x53000B17,50}}};
    assert(CopyHullRefs(0xB17,nullptr,3)==0);
    assert(CopyHullRefs(0xB17,refs,0)==0&&refs[0]==99);
    assert(CopyHullRefs(0xB17,refs,2)==2&&refs[0]==1&&refs[1]==6&&refs[2]==99);
    assert(CopyHullRefs(0xB17,refs,3)==3&&refs[2]==7);
    s_builtinModLoaded=false;assert(CopyHullRefs(0xB17,refs,3)==0);s_builtinModLoaded=true;
    s_hulls.clear();
    assert(refs[0]==1&&refs[1]==6&&refs[2]==7);
    puts("production hull snapshot PASS (built-in profile, health, capacity, null, stable IDs)");
}
'''.replace('BUILTIN',builtin).replace('SNAPSHOT',snapshot)
    with tempfile.TemporaryDirectory(prefix='bumper-registry-') as tmp:
        path=Path(tmp)/'snapshot.cpp';path.write_text(code)
        for flags in (['-O2'],['-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer']):
            exe=Path(tmp)/'snapshot'
            subprocess.run(['g++','-std=c++17',*flags,str(path),'-o',str(exe)],check=True)
            subprocess.run([str(exe)],check=True)


if __name__=='__main__':main()
