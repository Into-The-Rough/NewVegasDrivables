"""Exercise horse names through the native reference full-name contract."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
source = (root / 'drivables/HorseOwnership.cpp').read_text()
start = source.index('const char* DisplayName(TESObjectREFR* horse)')
end = source.index('{', start) + 1
depth = 1
while depth:
    depth += (source[end] == '{') - (source[end] == '}')
    end += 1

fixture = r'''
#include <cassert>
#include <cstring>
#include <cstdio>
struct TESObjectREFR {
 const char* fullName="Bay Horse";
 const char* custom=nullptr;
 const char* GetName(){return "";}
};
unsigned calls=0;
const char* CustomName(TESObjectREFR* horse){return horse?horse->custom:nullptr;}
template<class T>T ThisCall(unsigned address,TESObjectREFR* horse){
 assert(address==0x55D520&&horse);++calls;return horse->fullName;
}
'''
tests = r'''
int main(){
 TESObjectREFR horse;
 assert(!std::strcmp(DisplayName(&horse),"Bay Horse")&&calls==1);
 horse.custom="Willow";
 assert(!std::strcmp(DisplayName(&horse),"Willow")&&calls==1);
 horse.custom="";
 assert(!std::strcmp(DisplayName(&horse),"Bay Horse")&&calls==2);
 assert(!std::strcmp(DisplayName(nullptr),"")&&calls==2);
 puts("horse display name: native FULL fallback, custom, empty custom and null passed");
}
'''
with TemporaryDirectory() as tmp:
    cpp, exe = Path(tmp) / 'name.cpp', Path(tmp) / 'name'
    cpp.write_text(fixture + source[start:end] + tests)
    subprocess.run(['g++', '-std=c++17', '-fsanitize=undefined', str(cpp), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
