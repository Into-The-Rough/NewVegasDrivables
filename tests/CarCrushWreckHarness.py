"""Exercise the production hull registry's irreversible crush transition."""
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

root = Path(__file__).resolve().parents[1]
source = (root / 'drivables/OneBody.cpp').read_text()
def function(signature):
    start = source.index(signature)
    end = source.index('{', start) + 1
    depth = 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]
fixture = r'''
#include <map>
#include <cassert>
#include <cmath>
#include <cstdio>
using UInt32=unsigned;
struct Hull { float hp=-1;bool crushed=false,destroyPending=false,datumPending=true;unsigned profileForm=0x42; };
std::map<unsigned,Hull> s_hulls;
unsigned s_destroyPending=0,events=0; bool s_destroyPoll=false,ridden=false;
constexpr float kMaxHealth=1000;
float ProfileHealth(unsigned profileForm){assert(profileForm==0x42);return kMaxHealth;}
unsigned ProfileFormForHull(unsigned id){auto it=s_hulls.find(id);return it==s_hulls.end()?0x42:it->second.profileForm;}
namespace CarCrush {bool claiming=false;bool IsClaiming(unsigned){return claiming;}}
bool AnySessionDriving(unsigned){return ridden;}
void QueueVehicleEvent(unsigned id,unsigned actor,unsigned kind){assert(id==7 && actor==0 && kind==2);++events;}
'''
checks = r'''
int main(){
 assert(!CrushHull(7));s_hulls[7]={};ridden=true;
 assert(!CrushHull(7) && s_hulls[7].hp==-1);ridden=false;
 assert(CrushHull(7) && s_hulls[7].hp==0 && s_hulls[7].crushed && !s_hulls[7].datumPending && events==1);
 assert(CrushHull(7) && events==1);assert(!RepairHull(7) && Repair(7)==0 && s_hulls[7].hp==0);
 s_hulls[7]={0,false,true};s_destroyPending=1;
 assert(CrushHull(7) && !s_hulls[7].destroyPending && s_destroyPending==0 && events==1);
 s_hulls[8]={20,false,false};assert(RepairHull(8,5) && s_hulls[8].hp==25);s_hulls[8].hp=20;CarCrush::claiming=true;
 assert(!RepairHull(8)&&Repair(8)==0&&s_hulls[8].hp==20);CarCrush::claiming=false;assert(RepairHull(8) && s_hulls[8].hp==kMaxHealth);
 std::puts("PASS: occupied refusal, one wreck event, no replacement hulk, no repair, ordinary repair retained");
}
'''
with TemporaryDirectory() as tmp:
    cpp = Path(tmp) / 'wreck.cpp'
    cpp.write_text(fixture + function('bool CrushHull(') + function('float MaxHealth(') + function('bool RepairHull(UInt32 hullRefID, float') + function('bool RepairHull(UInt32 hullRefID)') + function('float Repair(') + checks)
    exe = Path(tmp) / 'wreck'
    subprocess.run(['g++','-std=c++17','-O1','-fsanitize=address,undefined',str(cpp),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
