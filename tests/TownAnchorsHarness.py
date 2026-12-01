"""Town anchors and marker spawns: the pure anchor and marker search, their wiring into every spawn point, and the
anchor records against their FalloutNV.esm derivation and the built plugin, with no test markers left."""
import json
import math
import os
import re
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
from make_esp import build_esp, manifest_records, value_bytes  # noqa: E402

WASTELAND, WASTELAND_PERSISTENT = 0x000DA726, 0x000846EA
XMARKER = 0x3B
SETTLEMENTS = ('Goodsprings', 'Primm', 'Novac', 'Nipton', 'Sloan', 'BoulderCity', 'CrimsonCaravan', 'CampMcCarran',
	'MojaveOutpost', 'TradingPost188', 'FreesideEastGate', 'FreesideNorthGate', 'Westside', 'CampGolf', 'BitterSprings')


def squash(text):
	return re.sub(r'\s+', '', text)


def pure():
	with tempfile.TemporaryDirectory(prefix='town-anchors-') as tmp:
		for name, flags in [('release', ['-O2']), ('sanitizers', ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer'])]:
			binary = Path(tmp) / name
			subprocess.run([os.environ.get('CXX', 'g++'), '-std=c++17', '-Wall', '-Wextra', '-Werror', '-I', str(ROOT), *flags,
				str(ROOT / 'tests/TownAnchorsHarness.cpp'), str(ROOT / 'drivables/SpawnPoints.cpp'), '-o', str(binary)], check=True)
			subprocess.run([str(binary)], check=True)


def wiring():
	safety = squash((ROOT / 'drivables/SpawnSafety.cpp').read_text(encoding='utf-8'))
	assert '("DrvTownAnchors")' in safety, 'the anchors are found by their form list'
	clear = safety[safety.index('boolClear(constNiVector3&at,constchar**why){'):safety.index('boolClearOfDanger(')]
	assert 'if(InTown(at)){' in clear and 'returnClearOfDanger(at,why);' in clear, \
		'Clear refuses a town before radiation and fights'
	assert safety.count('RefRadius(ref)') == 2, 'radiation sources and anchors share one ExtraRadius read'
	assert 'ref->GetParentWorld()!=world' in safety, 'only anchors of the player\'s worldspace count'
	begin = safety[safety.index('voidBegin(boolavoidCombat,boolavoidTowns){'):]
	assert begin.index('NoteAnchors();s_avoidTowns=avoidTowns;') < begin.index('if(!pc||!pc->parentCell)return;'), \
		'every search snapshots the anchors and whether its towns count'
	assert safety.count('s_anchorCount=0;') == 2, 'only the declaration and the anchor refresh reset the anchors'
	town = safety[safety.index('boolInTown(constNiVector3&at){'):]
	assert town.startswith('boolInTown(constNiVector3&at){returns_avoidTowns&&SpawnPoints::InAnchor(s_anchors,s_anchorCount,'), \
		'InTown tests the search snapshot'
	assert 'returnSpawnPoints::RayExit(s_anchors,s_avoidTowns?s_anchorCount:0,from.x,from.y,sinf(bearing),cosf(bearing),radius,margin);' in safety
	assert 'return!Clear(NiVector3(marker.x,marker.y,marker.z),why);' in safety, 'a marker takes the full Clear'
	assert 'SpawnPoints::Band(listed,count,pc->position.x,pc->position.y,minReach,maxReach,Roll,out,' in safety

	traffic = squash((ROOT / 'drivables/Traffic.cpp').read_text(encoding='utf-8'))
	ride = traffic[traffic.index('boolSpawnRide(constNiVector3&requested'):traffic.index('staticvoidAttemptSpawn(')]
	town = ride.index('if(SpawnSafety::InTown(at)){timing.clear+=clock.Lap();s_lastRefusal="insidetownlimits";s_placementRefused=true;')
	assert ride.index('if(grounded){') < town < ride.index('kAddr_PlaceAtMe'), 'every grounded final footprint is tested before it spawns'
	assert 'floatEncounterReach(){returns_encounterReach;}' in traffic
	point = traffic[traffic.index('staticboolRoadSpawnPoint('):traffic.index('boolSpawnRide(constNiVector3&requested')]
	assert 'boolanyDirection=false,boolavoidTowns=true)' in point and 'SpawnSafety::Begin(avoidCombat,avoidTowns);' in point
	push = point[point.index('floatedgeLimit=s_despawnDistance-kClearSearch;'):point.index('for(intpass=0;')]
	assert 'SpawnSafety::OutsideTown(pc->position,sample.bearing,sample.radius,kClearSearch);' in push, \
		'a sample in town moves past the edge by the footprint search, so the footprint never slides back in'
	assert 'boollanded=inner&&inner->bearing==sample.bearing&&inner->radius>=pushed;' in push, 'one probe per spoke edge'
	assert 'if(!landed&&pushed<=edgeLimit)continue;sample.state=kRejected;' in push, 'an edge past retirement is dropped'
	assert 'RoadSpawnPoint(pc,at,bearing,false,avoidCombat,base,reach,true,avoidTowns);' in traffic

	encounters = squash((ROOT / 'drivables/Encounters.cpp').read_text(encoding='utf-8'))
	assert 'MarkerPlacement' not in encounters, 'one marker path'
	assert 'staticboolHunts(TESQuest*quest,constSlot&slot){returnNum(quest,slot,vHostile,0)!=0||CategoryOf(quest,slot)==PopulationRules::kHostile;}' in encounters
	assert encounters.count('boolhunts=Hunts(quest,slot);') == 2, 'road, marker, air and adopted spawns know a hunt'
	assert 'Traffic::FindEncounterSpawn(&at,&bearing,avoidCombat,leaderBase,reach,!hunts)' in encounters
	assert 'AirPlacement(&at,&heading,avoidCombat,!hunts,&air)' in encounters
	assert 'boolavoidTowns=!hunts&&placement!=kRoads;' in encounters, 'a road patrol starts anywhere along its road'
	assert encounters.count('SpawnSafety::Begin(avoidCombat,avoidTowns);') == 6, 'borrowed, road, ordinary road, marker and follower searches snapshot before SpawnRide tests the town'
	assert 'SpawnSafety::Begin(true,!hunts);' in encounters, 'an adopted hunter mounts where it stands'
	assert 'SpawnSafety::Begin(avoidCombat);' not in encounters
	assert 'Refused("Nospawnpointwithinreach",last)' in encounters and 'Refused("Noclearairbehindtheplayer",air)' in encounters
	assert 'markerCount=SpawnSafety::MarkerBand(Ref(quest,slot,vMarkers),Traffic::SpawnDistance(),Traffic::EncounterReach(),markers);' in encounters
	assert 'if(!markerCount)returnRefuse(refusal,kPlace,"Nomarkerwithinreach.");' in encounters \
		and 'if(!roadCount)returnRefuse(refusal,roadKind,roadWhy);' in encounters, 'no marker in reach waits like the road search'
	roads = squash((ROOT / 'drivables/PatrolRoads.cpp').read_text(encoding='utf-8'))
	assert 'if(why)*why="Nopatrolroadwithinreach.";if(kind)*kind=EncounterRefusals::kPlace;' in roads, \
		'both hold until the player moves on'
	search = encounters[encounters.index('if(!leaderVeh&&marked){'):encounters.index('}elseif(!leaderVeh&&roadCount){')]
	assert 'SpawnPoints::FirstPlaced(markers,markerCount,SpawnSafety::MarkerInView,SpawnSafety::MarkerUnsafe,place,tally);' in search
	assert 'heading=m.heading;if(spawnAt(0,false,0,true))returnSpawnPoints::kPlaced;' in search, \
		'the leader holds an exact footprint facing the marker'
	assert 'returnrefused?SpawnPoints::kRefused:SpawnPoints::kFailed;' in search
	assert 'if(won<0)returnRefuseRider(refusal,kTransient,' in search, 'no marker passing is a transient refusal'
	assert 'if(tested&&(SpawnSafety::PointInView(point)||!SpawnSafety::Clear(point,&why))){' in encounters
	assert encounters.count('spawnAt(columnBack+spacing,marked||roadCount,') == 2, 'every follower point of a marker or road group is tested'
	assert 'if(!rode&&follower&&refused){' in encounters, 'a follower whose point was skipped searches wider'
	retry = encounters[encounters.index('autospawnAt=[&]'):encounters.index('boolfollower=leaderVeh&&!airborne;')]
	assert 'refused=true;returnfalse;' in retry and 'refused=!ok&&Traffic::PlacementRefused();' in retry
	assert 'returnEncounterRefusals::NextAttempt(next,true,cooldownLeft+kTick,refused?&chosen.hold:nullptr);' in encounters, \
		'a transient refusal looks again on the quest\'s own back-off'

	journeys = squash((ROOT / 'drivables/RiderJourneys.cpp').read_text(encoding='utf-8'))
	assert '!SpawnSafety::ClearOfDanger(at,nullptr)' in journeys, 'a trip under way resumes where its clock is'
	assert 'elseif(!SpawnSafety::ClearOfDanger(place,&unsafeReason))++unsafe;' in journeys, 'a trip leaves its own stop'
	assert 'if(!SpawnSafety::Clear(at,&unsafeReason)){++unsafe;continue;}' in journeys, 'a mid-route start keeps out of towns'
	travellers = squash((ROOT / 'drivables/MountedTravellers.cpp').read_text(encoding='utf-8'))
	assert 'if(!SpawnSafety::Clear(actor->position,&why)){' in travellers, 'a traveller is never mounted in town'

	project = (ROOT / 'DrivablesNVSE.vcxproj').read_text(encoding='utf-8-sig')
	assert 'drivables\\SpawnPoints.cpp' in project and 'drivables\\SpawnPoints.h' in project


def subs(record):
	result = {}
	for sub in record['subrecords']:
		result.setdefault(sub['type'], []).append(value_bytes(sub))
	return result


def records():
	manifest = json.loads((ROOT / 'tools/esp_manifest.json').read_text(encoding='utf-8'))
	by_edid = {r.get('editor_id'): r for r in manifest_records(manifest) if r.get('editor_id')}
	by_id = {int(r['form_id'], 16): r for r in manifest_records(manifest)}
	cell = by_id[WASTELAND_PERSISTENT]
	persistent = cell['children'][0]['groups'][0]
	assert struct.unpack_from('<I', bytes.fromhex(persistent['header_hex']), 4)[0] == 8
	world = next(r for r in next(g for g in manifest['groups'] if g['signature'] == 'WRLD')['records'] if int(r['form_id'], 16) == WASTELAND)
	assert any(r is cell for child in world['children'] for r in child['records']), 'the persistent cell is WastelandNV\'s'
	in_persistent = {int(r['form_id'], 16) for r in persistent['records']}

	def placed(form_id, base):
		record = by_id[form_id]
		fields = subs(record)
		assert record['signature'] == 'REFR' and form_id in in_persistent, f'{form_id:08X} is a WastelandNV persistent ref'
		assert int(record['flags'], 16) & 0x400, f'{record["editor_id"]} is persistent'
		assert struct.unpack('<I', fields['NAME'][0])[0] == base
		data = struct.unpack('<6f', fields['DATA'][0])
		assert all(math.isfinite(v) for v in data)
		return record, fields, data

	anchors = [struct.unpack('<I', v)[0] for v in subs(by_edid['DrvTownAnchors'])['LNAM']]
	keys = []
	derived = {}
	for form_id in anchors:
		record, fields, data = placed(form_id, XMARKER)
		radius = struct.unpack('<f', fields['XRDS'][0])[0]
		assert radius > 1000, f'{record["editor_id"]} radius {radius}'
		keys.append(record['editor_id'].removeprefix('DrvTownAnchor'))
		derived[keys[-1]] = (data[0], data[1], radius)
	assert len(set(keys)) == len(keys) and set(SETTLEMENTS) <= set(keys), f'settlements missing: {set(SETTLEMENTS) - set(keys)}'

	#every centre and radius is the tool's derivation from FalloutNV.esm as it stands
	import add_town_anchors as tool
	regions, onam, refs = tool.read_esm()
	fresh = tool.derive_anchors(regions, onam, refs)
	assert [a['key'] for a in fresh] == keys
	for anchor in fresh:
		x, y, radius = derived[anchor['key']]
		assert abs(x - anchor['centre'][0]) < 0.5 and abs(y - anchor['centre'][1]) < 0.5 and abs(radius - anchor['radius']) < 0.5, anchor['key']
		for marker in anchor['markers']:
			assert math.dist(refs[marker][:2], (x, y)) <= radius + 0.5, f'{anchor["key"]} holds its own map marker'
	primm = derived['Primm']
	assert math.dist(refs[0x000CDF46][:2], primm[:2]) < primm[2], 'PrimmMapMarker lies inside the Primm anchor'

	#the placement 1 test markers and their console quest are gone from the plugin
	for name in tool.RETIRED:
		assert name not in by_edid, name

	#the shipped plugin is the manifest, the anchors sit in the WastelandNV persistent cell group
	plugin = (ROOT / 'dist/New Vegas Drivables.esm').read_bytes()
	assert plugin == build_esp(manifest), 'dist/New Vegas Drivables.esm is stale'
	paths = {}

	def walk(start, end, trail):
		pos = start
		while pos < end:
			size = struct.unpack_from('<I', plugin, pos + 4)[0]
			if plugin[pos:pos + 4] == b'GRUP':
				label, kind = struct.unpack_from('<Ii', plugin, pos + 8)
				walk(pos + 24, pos + size, trail + ((kind, label),))
				pos += size
			else:
				form_id = struct.unpack_from('<I', plugin, pos + 12)[0]
				if form_id in anchors:
					paths[form_id] = trail
				pos += 24 + size

	walk(24 + struct.unpack_from('<I', plugin, 4)[0], len(plugin), ())
	for form_id in anchors:
		trail = paths[form_id]
		assert [kind for kind, _ in trail] == [0, 1, 6, 8], f'{form_id:08X} group path {trail}'
		assert trail[1][1] == WASTELAND and trail[2][1] == WASTELAND_PERSISTENT == trail[3][1]


def main():
	pure()
	wiring()
	records()
	print('town anchors: pure search, spawn point wiring, anchor and marker records passed')


if __name__ == '__main__':
	main()
