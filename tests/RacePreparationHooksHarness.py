"""Exercise production loading-close wrappers with distinct chained originals."""
from pathlib import Path
import re
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / 'drivables/RacePreparation.cpp').read_text()
source = re.sub(r'^#include .*\n', '', source, flags=re.M)
source = source.replace('reinterpret_cast<uint32_t>', 'reinterpret_cast<uintptr_t>')
fixture = r'''
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>
#define __cdecl
static unsigned threadID=1,allowed=0,attempts=0,prepares=0,calls[2]{};
static bool menu=true,reenterPrepare=false,reenterOriginal=false;
static uintptr_t hooks[2]{};
static std::vector<unsigned> order;
static uint32_t GetCurrentThreadId(){return threadID;}
template<class R> static R CdeclCall(unsigned address){assert(address==0x705EA0);return static_cast<R>(menu);}
static void Log(const char*,...){}
static unsigned nestedSite=0;
static uint32_t Invoke(unsigned i){return reinterpret_cast<uint32_t(*)()>(hooks[i])();}
template<unsigned I> static uint32_t Original(){
 ++calls[I];order.push_back(I+1);
 if(reenterOriginal){reenterOriginal=false;assert(Invoke(nestedSite)==0x1234AB00+nestedSite);}
 return 0x1234AB00+I;
}
class CallDetour {
 uintptr_t original=0;
public:
 bool ReplaceCall(uint32_t address,uintptr_t hook){
  ++attempts;unsigned i=address==0x457F26?0:1;assert(address==0x457F26||address==0x457F7A);
  if(!(allowed&(1u<<i)))return false;
  original=i?reinterpret_cast<uintptr_t>(Original<1>):reinterpret_cast<uintptr_t>(Original<0>);
  hooks[i]=hook;return true;
 }
 uintptr_t GetOverwrittenAddr()const{assert(original);return original;}
};
namespace Drivables::RaceCrowd {void Prepare();}
PRODUCTION
namespace Drivables::RaceCrowd {void Prepare(){
 assert(RacePreparation::s_busy&&threadID==1&&menu);++prepares;order.push_back(0);
 if(reenterPrepare){reenterPrepare=false;assert(Invoke(nestedSite)==0x1234AB00+nestedSite);}
}}
int main(int argc,char** argv){
 assert(argc==2);allowed=std::atoi(argv[1]);
 Drivables::RacePreparation::InitHooks();Drivables::RacePreparation::InitHooks();assert(attempts==2);
 for(unsigned i=0;i<2;++i){
  if(!(allowed&(1u<<i))){assert(!hooks[i]);continue;}
  nestedSite=allowed==3?1-i:i;
  prepares=0;order.clear();assert(Invoke(i)==0x1234AB00+i);
  assert(prepares==1&&(order==std::vector<unsigned>{0,i+1}));
  menu=false;order.clear();assert(Invoke(i)==0x1234AB00+i&&prepares==1);assert(order.size()==1);menu=true;
  threadID=2;order.clear();assert(Invoke(i)==0x1234AB00+i&&prepares==1);assert(order.size()==1);threadID=1;
  order.clear();reenterPrepare=true;Invoke(i);assert(prepares==2&&order.size()==3&&order[0]==0&&order[1]==nestedSite+1&&order[2]==i+1);
  order.clear();reenterOriginal=true;Invoke(i);assert(prepares==3&&order.size()==3&&order[0]==0&&order[1]==i+1&&order[2]==nestedSite+1);
  assert(!Drivables::RacePreparation::s_busy);Invoke(i);assert(prepares==4);
 }
}
'''.replace('PRODUCTION', source)
with tempfile.TemporaryDirectory(prefix='race-preparation-hooks-') as temporary:
    folder = Path(temporary)
    cpp, binary = folder / 'test.cpp', folder / 'test'
    cpp.write_text(fixture)
    subprocess.run(['g++', '-std=c++17', '-O2', '-Wall', '-Wextra', '-Werror',
                    '-fsanitize=address,undefined', '-fno-sanitize-recover=all', '-no-pie',
                    str(cpp), '-o', str(binary)], check=True)
    for allowed in range(4):
        subprocess.run([str(binary), str(allowed)], check=True)
options = (root / 'drivables/LoadingOptions.cpp').read_text()
assert 'RacePreparation::InitHooks();' in options
project = (root / 'DrivablesNVSE.vcxproj').read_text()
for suffix in ('cpp', 'h'):
    assert project.count('Include="drivables\\RacePreparation.' + suffix + '"') == 1
print('PASS loading-close hooks: independent originals, return forwarding, main-thread/menu gate, recursion through preparation and original, partial installation and wiring')
