"""Check authored car reach against the native size-subtraction contract."""
from pathlib import Path
from tempfile import TemporaryDirectory
import re
import struct
import subprocess
import sys

root = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(root / 'tools'))
from add_combat_target_record import top_groups, records, subrecords

esp = (root / 'dist/New Vegas Drivables.esm').read_bytes()
for offset, size, kind in top_groups(esp):
    if kind != b'CONT':
        continue
    for start, end, _, form in records(esp, offset, size):
        if form == 0x01000B10:
            bounds = struct.unpack('<6h', dict(subrecords(esp[start:end]))[b'OBND'])
assert bounds == (-92, -186, 0, 84, 187, 144)

source = (root / 'drivables/VehicleCombat.cpp').read_text()
start = source.index('float HullCombatRadius(TESObjectREFR* hull,')
end, depth = source.index('{', start) + 1, 1
while depth:
    depth += (source[end] == '{') - (source[end] == '}')
    end += 1
radius = source[start:end]
surrogate = source.index('static Actor* MaintainSurrogate(')
call = re.search(r'HullCombatRadius\(\s*hull\s*,\s*([^()]*?)\s*\)', source[surrogate:])
assert call, 'MaintainSurrogate no longer sizes the surrogate through HullCombatRadius'
policy = '\n'.join(line for line in (root / 'drivables/Config.h').read_text().splitlines()
                   if 'inline bool HasExposed' in line)
fixture = r'''
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <initializer_list>
struct Config {
 bool livingMount=false,bicycle=false,humanPowered=false,hoverBike=false;
 bool standingRider=false,openCab=false;
} s_cfg;
struct {float combatRadiusMult=1;} s_cfgGlobal;
struct TESForm {bool bound=true;bool IsBoundObject(){return bound;}};
struct TESBoundObject : TESForm {short bounds[6];};
struct NiBound {float radius=900;};
struct NiNode {NiBound* m_kWorldBound;};
struct TESObjectREFR {
 TESForm* baseForm;NiNode* root;float scale=1;
 NiNode* GetRefNiNode(){return root;}float GetScale(){return scale;}
};
'''
tests = r'''
int main(){
 TESBoundObject base;base.bounds[0]=-92;base.bounds[1]=-186;base.bounds[2]=0;
 base.bounds[3]=84;base.bounds[4]=187;base.bounds[5]=144;
 NiBound render;NiNode node{&render};TESObjectREFR hull{&base,&node};
 assert(Radius(&hull,0)==187);
 //0x9a64d0 subtracts both actor sizes from centre distance before melee reach
 assert(900-Radius(&hull,0)-40>128);
 render.radius=100000;assert(Radius(&hull,0)==187);
 hull.root=nullptr;assert(Radius(&hull,0)==187);hull.root=&node;
 hull.scale=2;assert(Radius(&hull,0)==374);
 s_cfgGlobal.combatRadiusMult=.5f;assert(Radius(&hull,0)==187);
 hull.scale=1;s_cfgGlobal.combatRadiusMult=1;render.radius=900;
 assert(Radius(&hull,1)==900);
 for(bool Config::* flag:{&Config::openCab,&Config::livingMount,&Config::bicycle,
   &Config::humanPowered,&Config::hoverBike,&Config::standingRider}){
  s_cfg={};s_cfg.*flag=true;assert(Radius(&hull,0)==187);
 }
 s_cfg={};hull.scale=NAN;assert(!std::isfinite(Radius(&hull,0)));hull.scale=1;
 base.bounds[4]=base.bounds[1];assert(Radius(&hull,0)==900);
 render.radius=1;assert(Radius(&hull,0)==150);render.radius=900;
 base.bound=false;assert(Radius(&hull,0)==900);
 hull.baseForm=nullptr;assert(Radius(&hull,0)==900);
 hull.root=nullptr;assert(Radius(&hull,0)==150);
 std::puts("car combat radius: authored bounds for every cab, native distance, render independence, scale, AI owner and boundless fallbacks passed");
}
'''
with TemporaryDirectory(prefix='car-combat-radius-') as directory:
    path = Path(directory)
    (path / 'harness.cpp').write_text(fixture + policy
        + '\n' + radius + '\nfloat Radius(TESObjectREFR* hull,unsigned owner){\nreturn HullCombatRadius(hull,'
        + call[1] + ');\n}\n' + tests)
    subprocess.run(['g++', '-std=c++20', '-O1', '-g', '-fsanitize=address,undefined',
                    '-fno-omit-frame-pointer', '-no-pie', str(path / 'harness.cpp'),
                    '-o', str(path / 'harness')], check=True)
    subprocess.run([str(path / 'harness')], check=True)
