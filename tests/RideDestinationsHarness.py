"""Passive convoys: the pure destination pick and arrival at a town anchor's edge, the brain's order (combat, hunt,
destination, package) and its wiring through the spawn and the remount watch, and the Crimson Caravan and travelling
merchant records against FalloutNV.esm, the leveled list safety check and the built plugin."""
import json
import os
import re
import struct
import subprocess
import sys
import tempfile
from pathlib import Path
from collections import Counter

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
from make_esp import build_esp, manifest_records, value_bytes  # noqa: E402

TEMPLATE_ALL = 0x03FF
LISTS = {'DrvPopCaravanTrader': 'VarCrimsonCaravanTrader', 'DrvPopCaravanGuard': 'VarCrimsonCaravanGuard',
	'DrvPopMerchant': 'VarMerchantTravelerAllGroups', 'DrvPopMercenary': 'VarMercenaryAllGroups'}
HORSES = {'DrvHorseCreature', 'DrvHorseCreatureBlack', 'DrvHorseCreatureGray', 'DrvHorseCreatureGray2',
	'DrvHorseCreaturePalomino', 'DrvHorseCreatureWhite'}
CARAVAN_STOPS = {0x000EEC30, 0x000CDF4F, 0x000E7795, 0x000E62DF, 0x0009289B, 0x000CDF46}


def squash(text):
	return re.sub(r'\s+', '', text)


def block(source, signature):
	start = source.index(signature)
	brace = source.index('{', start)
	end, depth = brace + 1, 1
	while depth:
		depth += (source[end] == '{') - (source[end] == '}')
		end += 1
	return source[start:end]


def pure():
	with tempfile.TemporaryDirectory(prefix='ride-destinations-') as tmp:
		for name, flags in [('release', ['-O2']), ('sanitizers', ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer'])]:
			binary = Path(tmp) / name
			subprocess.run([os.environ.get('CXX', 'g++'), '-std=c++17', '-Wall', '-Wextra', '-Werror', '-I', str(ROOT), *flags,
				str(ROOT / 'tests/RideDestinationsHarness.cpp'), str(ROOT / 'drivables/RideDestinations.cpp'),
				str(ROOT / 'drivables/SpawnPoints.cpp'), '-o', str(binary)], check=True)
			subprocess.run([str(binary)], check=True)


def wiring():
	brain = (ROOT / 'drivables/RiderBrain.cpp').read_text(encoding='utf-8')
	decide = squash(block(brain, 'bool Decide(Actor* driver'))
	combat = decide.index('out.why="combat";')
	hunt = decide.index('out.why="standingtarget";')
	destination = decide.index('Traffic::DestinationOf(vehicle->refID,&destination)')
	package = decide.index('driver->baseProcess->GetCurrentPackage()')
	assert combat < hunt < destination < package, 'combat, then the standing hunt, then the destination, then the package'
	rung = decide[destination:package]
	assert 'if(traffic&&Traffic::DestinationOf(vehicle->refID,&destination)){' in decide
	assert 'boolarrived=RideDestinations::Arrived(destination,vehicle->position.x,vehicle->position.y);' in rung
	assert 'out.mode=arrived?kDismount:kTravel;' in rung, 'arrival dismounts like a legs-needed package'
	assert 'out.point=NiVector3(destination.x,destination.y,destination.z);out.radius=destination.radius;' in rung, \
		'the ride steers and holds on the same radius it is judged arrived by'
	assert 'out.targetRefID=destination.refID;' in rung and 'returntrue;' in rung
	wants = squash(block(brain, 'static bool WantsToRide(Actor* npc, TESObjectREFR* veh)'))
	assert wants.index('Fighting(npc)') < wants.index('Traffic::DestinationOf(veh->refID,&destination)') \
		< wants.index('GetCurrentPackage()'), 'a fighting rider never remounts, a bound pair rides for its destination'
	assert 'return!RideDestinations::Arrived(destination,veh->position.x,veh->position.y);' in wants, \
		'a pair that reached its destination stays parked for retirement'
	assert 'if(unseated?npc->baseProcess&&npc->baseProcess->GetKnockedState():!WantsToRide(npc,veh))returnfalse;' in squash(block(brain, 'static bool TryMount(')), \
		'a rider that chose to step off remounts when it wants to ride, an unseated one once it is up'
	intent = squash((ROOT / 'drivables/RideIntent.cpp').read_text(encoding='utf-8'))
	assert 'if(navigation.leaderID&&intent.mode!=RiderBrain::kHunt&&intent.mode!=RiderBrain::kDismount){' in intent, \
		'followers keep the leader\'s tail and still park at the edge'

	traffic_h = squash((ROOT / 'drivables/Traffic.h').read_text(encoding='utf-8'))
	assert 'RideDestinations::Destinationdestination;' in traffic_h
	assert 'boolDestinationOf(UInt32vehRefID,RideDestinations::Destination*out);' in traffic_h
	traffic = squash((ROOT / 'drivables/Traffic.cpp').read_text(encoding='utf-8'))
	ride = traffic[traffic.index('boolSpawnRide(constNiVector3&requested'):traffic.index('staticvoidAttemptSpawn(')]
	assert 'car.destination=options->destination;' in ride
	borrow = traffic[traffic.index('boolBorrowRide(TESObjectREFR*veh'):]
	assert 'car.destination=options->destination;' in borrow
	assert 'boolDestinationOf(UInt32vehRefID,RideDestinations::Destination*out){for(constTrafficCar&car:s_cars)' \
		'if(vehRefID&&car.vehID==vehRefID&&car.destination.refID){*out=PatrolHalts::Destination(vehRefID,car.destination);returntrue;}returnfalse;}' in traffic

	safety = squash((ROOT / 'drivables/SpawnSafety.cpp').read_text(encoding='utf-8'))
	pick = safety[safety.index('RideDestinations::DestinationDestination(unsignedlistID,constNiVector3&from){'):]
	assert pick.index('NoteAnchors();') < pick.index('RideDestinations::Pick(places,count,rings,ArrivalRings(world,rings),from.x,from.y,Roll(),&picked);')
	assert 'marker->GetParentWorld()!=world' in pick, 'only destinations in the spawn\'s worldspace'

	encounters = squash((ROOT / 'drivables/Encounters.cpp').read_text(encoding='utf-8'))
	assert '"rDestinations"' in encounters and 'vDestinations' in encounters
	assert 'UInt32destinationsID=Ref(quest,slot,vDestinations);' in encounters
	assert 'if(!leaderVeh)destination=roadCount?SpawnSafety::DestinationAt(roadLead.destinationID):SpawnSafety::Destination(destinationsID,point);options.destination=destination;' in encounters, \
		'the leader draws from its own spawn point or rides for its road\'s end, every follower rides for the same place'
	source = (ROOT / 'drivables/Encounters.cpp').read_text(encoding='utf-8')
	budget_of = squash(block(source, 'static PopulationRules::Budget BudgetOf('))
	assert '(category!=PopulationRules::kAmbient&&category!=PopulationRules::kConvoy)' in budget_of \
		and 'if(own)returnPopulationRules::kBudgetOwn;' in budget_of, 'every category beyond ambient and convoy keeps its own cap'
	assert 'if(category==PopulationRules::kConvoy||Num(quest,slot,vCount,1)>1)returnPopulationRules::kBudgetGroup;' in budget_of \
		and budget_of.endswith('returnPopulationRules::kBudgetOrdinary;}'), 'convoys and groups share the group budget, a lone ambient rider the ordinary one'
	has_budget = squash(block(source, 'static bool HasBudget('))
	assert 'returnbudget==PopulationRules::kBudgetOrdinary?Traffic::SpawnBudget():Traffic::SessionBudget();' in has_budget, \
		'every group category rides on the ai session cap'
	assert 'if(!HasBudget(budgetClass)){' in encounters and '(hostile||persistent)?Traffic::SessionBudget()' not in encounters, \
		'each rider of a group is checked against its budget class'

	project = (ROOT / 'DrivablesNVSE.vcxproj').read_text(encoding='utf-8-sig')
	assert 'drivables\\RideDestinations.cpp' in project and 'drivables\\RideDestinations.h' in project


def subs(record):
	result = {}
	for sub in record['subrecords']:
		result.setdefault(sub['type'], []).append(value_bytes(sub))
	return result


def records():
	import add_hostile_encounter_records as hostile
	import add_population_records as tool
	manifest = json.loads((ROOT / 'tools/esp_manifest.json').read_text(encoding='utf-8'))
	by_edid = {r.get('editor_id'): r for r in manifest_records(manifest) if r.get('editor_id')}
	by_id = {int(r['form_id'], 16): r for r in manifest_records(manifest)}
	esm_by_edid, esm_by_id = hostile.esm_index(hostile.ESM_SIGNATURES | {'RACE'})
	safety = tool.ActorSafety(esm_by_id, tool.placed_bases())

	for name, list_edid in LISTS.items():
		fields = subs(by_edid[name])
		vanilla = esm_by_edid[list_edid.lower()]
		assert vanilla[0] == 'LVLN' and struct.unpack('<I', fields['TPLT'][0])[0] == vanilla[1], f'{name} templates {list_edid}'
		assert struct.unpack_from('<H', fields['ACBS'][0], 22)[0] == TEMPLATE_ALL, f'{name} takes factions and all else from the list'
		assert 'PKID' not in fields and 'SCRI' not in fields and 'CNTO' not in fields, f'{name} adds nothing of its own'
		assert not safety.refusals(vanilla[1]), f'{list_edid} can resolve to a named, unique, quest or child actor'
		assert len(safety.leaves(vanilla[1])) >= 3

	#the check refuses what it is meant to: a named companion, an essential, a child and a placed unique
	assert any('named' in line for line in safety.refusals(esm_by_edid['craigboone'][1]))
	assert any('unique' in line for line in safety.refusals(esm_by_edid['craigboone'][1]))
	essential = next(fid for fid, item in esm_by_id.items() if item[0] == 'NPC_'
		and struct.unpack_from('<I', safety.field(item, 'ACBS'), 0)[0] & tool.ESSENTIAL)
	assert any('essential' in line for line in safety.refusals(essential))
	children = [fid for fid, item in esm_by_id.items() if item[0] == 'NPC_' and safety.field(item, 'RNAM')
		and struct.unpack_from('<I', safety.field(esm_by_id[struct.unpack('<I', safety.field(item, 'RNAM'))[0]], 'DATA'), 32)[0]
		& tool.RACE_CHILD]
	assert children and all(any('child race' in line for line in safety.refusals(fid)) for fid in children)
	holder = next((fid for fid, item in esm_by_id.items() if item[0] == 'LVLN'
		and set(children) & safety.leaves(fid)), None)
	if holder:
		assert any('child race' in line for line in safety.refusals(holder)), 'a child deep in a list refuses the list'

	def members(name):
		return [struct.unpack('<I', v)[0] for v in subs(by_edid[name])['LNAM']]

	def edids(name):
		return [by_id[fid]['editor_id'] for fid in members(name)]

	assert Counter(edids('DrvPopCaravanVehicles')) == Counter({
		'DrvTruckFlatbed': 2, 'DrvTruckArmy': 1, 'DrvOldRustyCar': 1, 'DrvHighwayman': 1,
		'DrvHorseCreaturePalomino': 1, 'DrvHorseCreatureBlack': 1,
	}), 'caravan leaders retain their weighted mix of trucks, cars and horses'
	assert Counter(edids('DrvPopMerchantVehicles')) == Counter({
		'DrvTruckFlatbed': 2, 'DrvOldRustyCar': 2, 'DrvHighwayman': 1,
		'DrvHorseCreature': 1, 'DrvHorseCreatureGray2': 1,
	}), 'merchant leaders retain their weighted mix of trucks, cars and horses'
	caravan = edids('DrvPopCaravanEscorts')
	assert set(caravan) <= HORSES | {'DrvMotorcycle'} and caravan.count('DrvMotorcycle') == 3 and HORSES <= set(caravan)
	merchant = edids('DrvPopMerchantEscorts')
	assert set(merchant) <= HORSES | {'DrvMotorcycle'} and 'DrvMotorcycle' in merchant and set(merchant) & HORSES
	assert set(members('DrvPopCaravanDestinations')) == CARAVAN_STOPS
	merchant_stops = set(members('DrvPopMerchantDestinations'))
	assert len(merchant_stops) >= 6 and 0x000CDF51 in merchant_stops, 'merchants ride between settlements, Goodsprings included'

	#every destination is a WastelandNV map marker inside a town anchor, so the rider parks at an anchor's edge
	import add_town_anchors as anchors_tool
	regions, onam, refs = anchors_tool.read_esm()
	anchors = anchors_tool.derive_anchors(regions, onam, refs)
	for fid in CARAVAN_STOPS | merchant_stops:
		assert fid in refs and fid not in esm_by_id, f'{fid:08X} is a placed WastelandNV ref'
		x, y = refs[fid][:2]
		assert any((x - a['centre'][0]) ** 2 + (y - a['centre'][1]) ** 2 <= a['radius'] ** 2 for a in anchors), \
			f'{fid:08X} lies inside a town anchor'

	encounters = members('DrvEncounters')
	scripts = {}
	for quest, stops, count in (('DrvPopCrimsonCaravan', 'DrvPopCaravanDestinations', 3), ('DrvPopMerchants', 'DrvPopMerchantDestinations', 2)):
		record = by_edid[quest]
		assert int(record['form_id'], 16) in encounters, f'{quest} joins the director'
		fields = subs(record)
		assert fields['DATA'][0][0] & 0x01, f'{quest} runs from game start'
		script = by_id[struct.unpack('<I', fields['SCRI'][0])[0]]
		source = next(s['text'] for s in script['subrecords'] if s['type'] == 'SCTX').replace('\r\n', '\n')
		scripts[quest] = (script, source)
		for line in ('set iCategory to 2', f'set rDestinations to {stops}', f'set iCount to {count}', 'set iPlacement to 6',
				'ref rDestinations', 'float fDensity', 'set iGate to 1', 'set iGate to 0', 'set fDensity to 1'):
			assert line in source, f'{quest}: {line}'
		for absent in ('iRideShares', 'iHostile to 1', 'iPersistent to 1'):
			assert absent not in source, f'{quest} is passive, picks rides by repetition and retires'
		assert 'Player.GetInWorldspace WastelandNV == 1' in source
	caravan_source = scripts['DrvPopCrimsonCaravan'][1]
	for marker in ('FreesideMapMarker', 'CampMcCarranMapMarker', 'SloanMapMarker', 'PrimmMapMarker', 'MojaveOutpostMapMarker'):
		assert f'Player.GetDistance {marker} <' in caravan_source, f'the caravan zone runs past {marker}'
	assert 'if AliceMcLaffertyREF.GetDead == 1\n\t\tset fDensity to 0.5' in caravan_source, 'the caravan thins with Alice dead'

	#the scripts compile from the tool's source to exactly what the manifest holds
	fresh = json.loads(json.dumps(manifest))
	tool.apply(fresh)
	fresh_by_edid = {r.get('editor_id'): r for r in manifest_records(fresh) if r.get('editor_id')}
	for name in tool.new_editor_ids():
		assert fresh_by_edid[name] == by_edid[name], f'{name} is not what the tool builds'
		assert fresh_by_edid[name]['form_id'] == by_edid[name]['form_id']
	for script, _ in scripts.values():
		fields = subs(script)
		assert fields['SCDA'][0] and struct.unpack('<IIIIHH', fields['SCHR'][0])[3] == len(hostile.ENCOUNTER_VARS) + len(tool.EXTRA)

	plugin = (ROOT / 'dist/New Vegas Drivables.esm').read_bytes()
	assert plugin == build_esp(manifest), 'dist/New Vegas Drivables.esm is stale'


def main():
	pure()
	wiring()
	records()
	print('ride destinations: pure pick and arrival, brain order and wiring, convoy records passed')


if __name__ == '__main__':
	main()
