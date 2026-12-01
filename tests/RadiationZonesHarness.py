"""The wide radiation list is what FalloutNV.esm places, the plugin refuses spawns inside it and reaches a
destination under it at its edge: Camp Searchlight's marker resolves to the edge of its widest source."""
import re
import struct
import subprocess
import sys
from pathlib import Path
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
sys.path.insert(0, '/mnt/d/plugins/dialogue-editor')
import build_radiation_zones as zones
from add_world_distribution import ESM
from esp_parser import PluginFile

MOJAVE, SEARCHLIGHT_MARKER = 0x0DA726, 0x000CDF02


def squash(text):
	return re.sub(r'\s+', '', text)


found = zones.zones()
shipped = (ROOT / 'config/drivables/patrols/radiation.ini').read_bytes().decode('ascii')
assert shipped == zones.text(found), 'rerun tools/build_radiation_zones.py'
assert found and all(z[5] >= zones.WIDE and z[6] > 0 for z in found)
#the barrels a quest can tip over Cottonwood Cove start switched off, the Cove is not irradiated until then
COVE_SOURCE = 0x00135F64
cove = next(z for z in found if z[1] == COVE_SOURCE)
assert cove[7] and '[Zone' in shipped and 'bStartsDisabled=1' in shipped
assert sum(1 for z in found if z[7]) == shipped.count('bStartsDisabled=1')
assert len({(z[0], z[1]) for z in found}) == len(found)

_, subs = PluginFile(str(ESM)).read_record(SEARCHLIGHT_MARKER)
mx, my, mz = struct.unpack('<3f', next(s.data for s in subs if s.type == 'DATA')[:12])
holding = [z for z in found if z[0] == MOJAVE and not z[7] and (mx - z[2]) ** 2 + (my - z[3]) ** 2 < z[5] ** 2]
assert holding, 'Camp Searchlight lies under a listed source'
widest = max(holding, key=lambda z: z[5])

safety = squash((ROOT / 'drivables/SpawnSafety.cpp').read_text(encoding='utf-8'))
margin = float(re.search(r'kRadiationMargin=([\d.]+)f', safety).group(1))
assert 'patrols\\\\radiation.ini' in safety
assert 'irradiated=s_zones[i].world==s_world&&Irradiated(s_zones[i].source,at)&&Live(s_zones[i]);' in safety, \
	'a spawn inside a listed source that is switched on is refused'
assert 'if(world&&s_zones[i].world==world->refID&&Live(s_zones[i]))' in safety, 'only a source switched on moves an arrival'
live = safety[safety.index('staticboolLive(constZone&zone){'):safety.index('staticvoidReadZones()')]
assert live.index('return!ref->IsDeleted()&&!ref->GetDisabled();') < live.index('GetDisabled()==zone.parentOpposite;') < live.index('return!zone.startsDisabled;')
assert '||ref->IsDeleted()||ref->GetDisabled())return;auto*rads=' in safety, 'a loaded source switched off is no source'
assert 'out[count++]={s_zones[i].source.x,s_zones[i].source.y,s_zones[i].source.radius+kRadiationMargin};' in safety
assert 'RideDestinations::Pick(places,count,rings,ArrivalRings(world,rings),' in safety
assert 'returnRideDestinations::Resolve(place,rings,ArrivalRings(marker->GetParentWorld(),rings));' in safety

code = '#include <cassert>\n#include <cmath>\n#include <cstdio>\n#include "drivables/RideDestinations.h"\n' + '\n'.join(
	line for line in (ROOT / 'drivables/RideDestinations.cpp').read_text().splitlines() if not line.startswith('#include')) + f'''
using namespace Drivables;
int main()
{{
 SpawnPoints::Anchor rings[] = {{ {{ {widest[2]}f, {widest[3]}f, {widest[5] + margin}f }} }};
 RideDestinations::Place marker{{ {SEARCHLIGHT_MARKER}u, {mx}f, {my}f, {mz}f }};
 auto bare = RideDestinations::Resolve(marker, nullptr, 0);
 assert(bare.x == marker.x && bare.radius == RideDestinations::kUnanchoredArrival);
 auto edge = RideDestinations::Resolve(marker, rings, 1);
 assert(edge.x == rings[0].x && edge.y == rings[0].y && edge.radius == rings[0].radius + RideDestinations::kArrivalMargin);
 //a rider coming up the road is there once inside the ring, well short of the marker
 float away = edge.radius - 10;
 assert(RideDestinations::Arrived(edge, edge.x + away, edge.y) && !RideDestinations::Arrived(edge, edge.x + edge.radius + 10, edge.y));
 assert(std::hypot(edge.x + away - marker.x, edge.y - marker.y) > RideDestinations::kUnanchoredArrival);
 puts("radiation zones: list matches the master, spawn refusal and edge arrival wired, Searchlight reached at its edge PASS");
}}
'''
with TemporaryDirectory() as folder:
	cpp = Path(folder) / 'zones.cpp'
	cpp.write_text(code)
	exe = Path(folder) / 'zones'
	subprocess.run(['g++', '-std=c++17', '-O1', '-I', str(ROOT), str(cpp), '-o', str(exe)], check=True)
	subprocess.run([str(exe)], check=True)
