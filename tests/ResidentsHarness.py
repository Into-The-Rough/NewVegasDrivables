"""A passive rider never appears among people who would attack it and an ambient population sends a neutral
trader there: the trader's record against FalloutNV.esm's faction relations, and the wiring of the test."""
import json
import re
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
sys.path.insert(0, '/mnt/d/plugins/dialogue-editor')
from add_world_distribution import ESM
from esp_parser import PluginFile
from make_esp import manifest_records, value_bytes

LEGION, CIVILIAN = 0x000EE68A, 0x00152E91
PROSPECTOR = 0x001532FD
ENEMY = 1


def squash(text):
	return re.sub(r'\s+', '', text)


esm = PluginFile(str(ESM))


def relations(faction):
	_, subs = esm.read_record(faction)
	return {struct.unpack('<I', s.data[:4])[0]: struct.unpack('<I', s.data[8:12])[0] for s in subs if s.type == 'XNAM'}


def factions(subs):
	return [struct.unpack('<I', data[:4])[0] for kind, data in subs if kind == 'SNAM']


#the vanilla contract the trader is built on: the Legion and the civilian faction are enemies both ways and every
#prospector carries that faction
assert relations(LEGION).get(CIVILIAN) == ENEMY and relations(CIVILIAN).get(LEGION) == ENEMY
record, subs = esm.read_record(PROSPECTOR)
assert record.edid == 'NVProspectorMale' and CIVILIAN in factions((s.type, s.data) for s in subs)

manifest = json.loads((ROOT / 'tools/esp_manifest.json').read_text(encoding='utf-8'))
by_edid = {r.get('editor_id'): r for r in manifest_records(manifest)}
trader = by_edid['DrvPopNeutralTrader']
fields = [(s['type'], value_bytes(s)) for s in trader['subrecords']]
kinds = [kind for kind, _ in fields]
acbs = next(data for kind, data in fields if kind == 'ACBS')
assert struct.unpack('<H', acbs[22:24])[0] == 0x03FB, 'every template flag but its own factions'
own = factions(fields)
assert len(own) == 2 and CIVILIAN not in own
assert kinds.index('ACBS') < kinds.index('SNAM') < kinds.index('TPLT'), 'factions sit where the engine reads them'
for faction in own:
	name = esm.read_record(faction)[0].edid
	assert name in ('vMojaveCivilianDialogueFaction', 'vMojaveCivilianTraderDialogueFaction'), name
	assert faction not in relations(LEGION) and LEGION not in relations(faction), 'the Legion has no quarrel with it'
riders = by_edid['DrvNeutralRiders']
assert [struct.unpack('<I', value_bytes(s))[0] for s in riders['subrecords'] if s['type'] == 'LNAM'] == [int(trader['form_id'], 16)]

safety = squash((ROOT / 'drivables/SpawnSafety.cpp').read_text(encoding='utf-8'))
note = safety[safety.index('staticvoidNoteResident(TESObjectREFR*ref){'):safety.index('staticvoidNoteAnchors()')]
for clause in ('ref->typeID!=kFormType_Character', 'ref==PlayerCharacter::GetSingleton()',
		'ref->IsDeleted()', 'ref->GetDisabled()', '((Actor*)ref)->GetDead()'):
	assert clause in note, clause
assert 'NoteSource(it.Get());NoteResident(it.Get());' in safety, 'every loaded cell is read once for both'
begin = safety[safety.index('voidBegin(boolavoidCombat,boolavoidTowns){'):]
assert begin.index('s_residentCount=0;') < begin.index('WalkCell('), 'each search snapshots the residents afresh'
assert '0xFF' not in note, 'a rider passing through counts as much as someone placed there'
assert '(!Hostility::Attacks(s_residents[i].refID,actorID)&&!Hostility::Attacks(actorID,s_residents[i].refID))' in safety, \
	'a fight is a fight whichever side starts it, by the engine rule'

traffic = squash((ROOT / 'drivables/Traffic.cpp').read_text(encoding='utf-8'))
ride = traffic[traffic.index('boolSpawnRide(constNiVector3&requested,'):]
refusal = ride.index('SpawnSafety::Unwelcome(spawned->refID,at,&resident)')
assert ride.index('s_residentsRefused=false;') < refusal < ride.index('RiderOutfit::Dress(spawned);')
undone = ride[refusal:ride.index('RiderOutfit::Dress(spawned);')]
assert 'SafeDeleteSpawnedRef(spawned);OneBody::ForgetHull(veh->refID);SafeDeleteSpawnedRef(veh);ForgetVehicleRef(veh->refID);returnfalse;' in undone
assert 's_placementRefused=true' not in undone, 'another point at the same place is not tried'

encounters = squash((ROOT / 'drivables/Encounters.cpp').read_text(encoding='utf-8'))
assert 'options.welcomeOnly=!hostile&&!hunts;' in encounters
assert 'options.welcomeOnly&&!leaderVeh&&CategoryOf(quest,slot)==PopulationRules::kAmbient?NeutralRider():nullptr;' in encounters
assert encounters.count('NoteUnwelcome();') == 2 and '("DrvNeutralRiders")' in encounters
assert 'if(!ok&&Traffic::ResidentsRefused()&&neutral&&driverBase!=neutral){' in encounters
assert 'if(!started&&RiderJourneys::ResidentsRefused()&&neutral&&driverBase!=neutral){' in encounters

journeys = squash((ROOT / 'drivables/RiderJourneys.cpp').read_text(encoding='utf-8'))
start = journeys[journeys.index('boolSpawn(unsignedquest,'):]
assert 'boolunwelcome=SpawnSafety::Unwelcome(entry.rider,c.at,&resident);' in start and 'boolunwelcome=fights(chosen);' in start
assert 'stops[stop].parkingAt[0],stops[stop].parkingAt[1],stops[stop].parkingAt[2]),&resident);' in start, 'both ends of the trip are asked'
assert 'if(other.trip==chosen.trip||!JourneyContent::At(other.trip).faction.empty()||fights(other))continue;' in start, 'another trip in reach is tried before the rider is refused'
assert start.index('Finish(j,"theriderandthepeopleonitstripwouldfight",Ending::Clears);') < start.index('s_residentsRefused=true;')
print('residents: neutral trader record, Legion relations, snapshot, refusal teardown and fallback wiring PASS')
