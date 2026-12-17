"""Exercise production hint consent and inspection learning across real process restarts."""
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
BOUNDARY = r'''
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cctype>
using UInt8=uint8_t;
using UInt32=uint32_t;
using LONG=long;
constexpr unsigned MAX_PATH=260,MAX_CONTROL_BIND=28;
constexpr size_t _TRUNCATE=size_t(-1);
template<size_t N> void strcpy_s(char (&out)[N],const char* text){std::snprintf(out,N,"%s",text);}
template<size_t N> void strcat_s(char (&out)[N],const char* text){std::strncat(out,text,N-std::strlen(out)-1);}
template<size_t N> void strncpy_s(char (&out)[N],const char* text,size_t){std::snprintf(out,N,"%s",text);}
inline void strncpy_s(char* out,size_t size,const char* text,size_t){std::snprintf(out,size,"%s",text);}
template<size_t N> void _strupr_s(char (&out)[N]){for(char& c:out)c=char(std::toupper(static_cast<unsigned char>(c)));}
unsigned GetModuleFileNameA(void*,char*,unsigned);
int GetPrivateProfileIntA(const char*,const char*,int,const char*);
unsigned GetPrivateProfileStringA(const char*,const char*,const char*,char*,unsigned,const char*);
int WritePrivateProfileStringA(const char*,const char*,const char*,const char*);
unsigned GetLastError();
int GetKeyNameTextA(LONG,char*,int);
struct OSInputGlobals {uint8_t keyBinds[28]{},mouseBinds[28]{},controllerBinds[28]{};static OSInputGlobals* GetSingleton();};
void Log(const char*,...);
namespace Drivables::ConfigMenu {unsigned ToggleKey();}
namespace Drivables::Plane {bool ManualAerobatics();}
'''


def main():
    with tempfile.TemporaryDirectory(prefix='vehicle-hints-onboarding-') as directory:
        tmp = Path(directory)
        (tmp / 'nvse').mkdir()
        (tmp / 'Boundary.h').write_text(BOUNDARY)
        for name in ['nvse/GameAPI.h', 'nvse/GameOSDepend.h', 'ConfigMenu.h', 'Plane.h', 'Log.h']:
            (tmp / name).write_text('#include "Boundary.h"\n')
        for name in ['Hints.cpp', 'Hints.h', 'HintsPolicy.h', 'MountNoun.h', 'RideControls.h', 'RideControlsPolicy.h']:
            shutil.copyfile(ROOT / 'drivables' / name, tmp / name)
        for mode, flags in [('release', ['-O2']), ('sanitizers', ['-O1', '-g',
                    '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie'])]:
            binary = tmp / mode
            subprocess.run([os.environ.get('CXX', 'g++'), '-std=c++17', '-I', str(tmp), *flags,
                            str(ROOT / 'tests/VehicleHintsOnboardingHarness.cpp'), str(tmp / 'Hints.cpp'),
                            '-o', str(binary)], check=True)
            for character, cases in [('yes', ['first', 'reload_unshown', 'reload_shown']),
                                     ('no', ['no', 'reload_no']), ('fallback', ['fallback']), ('legacy', ['legacy'])]:
                path = tmp / f'{mode}-{character}.ini'
                if character == 'legacy':
                    path.write_text('iMode=1\nsLearned=car.service\n')
                for case in cases:
                    subprocess.run([str(binary), case, str(path)], check=True)
            print(f'PASS production onboarding and INI restart scenarios: {mode}')


if __name__ == '__main__':
    main()
