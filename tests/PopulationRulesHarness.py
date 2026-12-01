"""Population rules: categories, caps, the driver reserve, night and density, the repeat penalty, and their wiring and data."""
import configparser
import contextlib
import copy
import io
import json
import os
import re
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def squash(text):
	return re.sub(r'\s+', '', text)


def policy():
	with tempfile.TemporaryDirectory(prefix='population-rules-') as tmp:
		for name, flags in [('release', ['-O2']), ('sanitizers', ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer'])]:
			binary = Path(tmp) / name
			subprocess.run([os.environ.get('CXX', 'g++'), '-std=c++17', '-Wall', '-Wextra', '-Werror', '-I', str(ROOT), *flags,
				str(ROOT / 'tests/PopulationRulesHarness.cpp'), str(ROOT / 'drivables/PopulationRules.cpp'), '-o', str(binary)], check=True)
			subprocess.run([str(binary)], check=True)


def wiring():
	encounters = squash((ROOT / 'drivables/Encounters.cpp').read_text(encoding='utf-8'))
	for name in ('"iCategory"', '"fDensity"', '"iRideShares"'):
		assert name in encounters, f'the director reads {name} by name'
	assert 'world.groups[CategoryOf(quest,slot)]+=Traffic::GroupsFor(slot.questID);' in encounters
	assert 'returnPopulationRules::Refusal(rules,world,s_cfgGlobal.population);' in encounters
	assert 'if(placement==kRoads&&!hostile&&!hunts&&BudgetOf(quest,slot)==PopulationRules::kBudgetGroup){UInt32named=count;doubleroll=Roll();int32_tsizing=(int32_t)Num(quest,slot,vSizing,PopulationRules::kSizeConvoy);count=PopulationRules::GroupRiders(sizing,Traffic::ConvoySizes(),count,roll);' in encounters, 'a road group draws its riders by its quest sizing'
	assert 'if(UInt32leadersID=Ref(quest,slot,vLeaders);leadersID&&Roll()<Num(quest,slot,vLeaderChance,0)){autospecial=RouteAccess::Capture(leadersID,shares);if(special.classes)leaders=special;}' in encounters, 'a leader pool leads only where the road admits it'
	assert '"iSizing","rLeaders","fLeaderChance"' in encounters
	assert 'if(budgetClass==PopulationRules::kBudgetGroup&&why&&!strcmp(why,"command"))budgetClass=PopulationRules::kBudgetOwn;' in encounters, 'a commanded convoy leaves the natural convoy slot free'
	assert 'sConvoyRiders=' in (ROOT / 'config/DrivablesTraffic.ini').read_text(encoding='utf-8')
	assert 'PopulationRules::Pick(candidates.data(),n,hour,tune,Roll(),&empty,&total);' in encounters
	assert 'PopulationRules::TopUp(density,kJourney,hour,tune,Roll())' in encounters, 'journeys take the shared night rule per attempt'
	assert 'Log("encounter:%s",PopulationRules::Describe(' in encounters, 'every roll is logged'
	assert 'held(%s)' in encounters, 'a held hit squad names why'
	assert 'nightShare' not in encounters and 'hour>=20' not in encounters, 'no private night rule is left'
	assert encounters.count('Eligible(quest,slot,&why,&cooldownLeft,world,&since)') == 1
	traffic = squash((ROOT / 'drivables/Traffic.cpp').read_text(encoding='utf-8'))
	assert 'UInt32GroupsFor(UInt32questID)' in traffic and 'car.leaderVehID?car.leaderVehID:car.vehID' in traffic
	assert 'UInt32GroupsFor(UInt32questID);' in squash((ROOT / 'drivables/Traffic.h').read_text(encoding='utf-8'))
	for path in ('drivables/JourneyContent.cpp', 'drivables/JourneyContent.h', 'config/DrivablesTraffic.ini'):
		assert 'NightShare' not in (ROOT / path).read_text(encoding='utf-8'), f'{path} still carries the journey night share'
	assert 'PopulationRules::Tunablespopulation;' in squash((ROOT / 'drivables/Config.h').read_text(encoding='utf-8'))
	project = (ROOT / 'DrivablesNVSE.vcxproj').read_text(encoding='utf-8-sig')
	assert 'drivables\\PopulationRules.cpp' in project and 'drivables\\PopulationRules.h' in project


def tunables():
	header = squash((ROOT / 'drivables/PopulationRules.h').read_text(encoding='utf-8'))
	keys = squash((ROOT / 'drivables/ConfigKeys.cpp').read_text(encoding='utf-8'))
	config = squash((ROOT / 'drivables/Config.h').read_text(encoding='utf-8'))
	ini = configparser.ConfigParser(interpolation=None, strict=False)
	ini.optionxform = str
	ini.read(ROOT / 'config/NewVegasDrivables.ini', encoding='utf-8')
	section = ini['Encounters']
	fields = {'fNightFactor': 'nightFactor', 'fNightStart': 'nightStart', 'fNightEnd': 'nightEnd',
		'fRepeatWindow': 'repeatWindow', 'fRepeatFactor': 'repeatFactor', 'iHostileGroups': 'hostileGroups',
		'iWaterGroups': 'waterGroups', 'iAiSessionReserve': 'sessionReserve'}
	shipped = {'fNightFactor': 1, 'fNightStart': 20, 'fNightEnd': 6, 'fRepeatWindow': 360, 'fRepeatFactor': 0.25,
		'iHostileGroups': 2, 'iWaterGroups': 1, 'iAiSessionReserve': 2}
	for key, field in fields.items():
		assert float(section[key]) == shipped[key], f'[Encounters] {key}={section[key]}'
		default = re.search(rf'(?:float|uint32_t){field}=([0-9.]+)f?;', header)
		assert default and float(default.group(1)) == shipped[key], f'{field} default matches the shipped ini'
		assert f'key=="{key}"' in keys and f'c.population.{field}=' in keys, f'{key} is read into the config'
	assert section['iAiAircraftMax'] == '2' and 'UInt32aiAircraftMax=2;' in config, 'the air cap defaults to two aircraft'
	assert 'iConvoyGroups' not in section and 'iConvoyGroups' not in keys, 'convoys share the level group budget'
	traffic = configparser.ConfigParser(interpolation=None, strict=False)
	traffic.optionxform = str
	traffic.read(ROOT / 'config/DrivablesTraffic.ini', encoding='utf-8')
	assert traffic['Traffic']['iDensity'] == '1' and 'iMaxTraffic' not in traffic['Traffic'], 'the level budgets replace iMaxTraffic'


def records():
	manifest = json.loads((ROOT / 'tools/esp_manifest.json').read_text(encoding='utf-8'))
	scripts = {}
	def walk(node):
		if isinstance(node, dict):
			if node.get('signature') == 'SCPT' and 'editor_id' in node:
				text = next(sub for sub in node['subrecords'] if sub['type'] == 'SCTX')
				scripts[node['editor_id']] = text.get('text') or bytes.fromhex(text['hex']).decode('cp1252')
			for value in node.values():
				walk(value)
		elif isinstance(node, list):
			for value in node:
				walk(value)
	walk(manifest)
	traffic = scripts['DrvTrafficEncounterScript']
	assert 'int iRideShares' in traffic and 'set iRideShares to 1' in traffic, 'ambient traffic asks for the ride shares'
	for name, text in scripts.items():
		if name != 'DrvTrafficEncounterScript':
			assert 'iRideShares' not in text, f'{name} picks its rides by repetition'
	for name in ('DrvHitSquadNCRScript', 'DrvHitSquadLegionScript'):
		assert 'set iCategory to 1' in scripts[name] and 'set iPlacement to 4' in scripts[name], f'{name} counts as a hostile group'
	for name in ('DrvBossNCRArmourScript', 'DrvBossFiendWarlordScript', 'DrvBossLegionChariotScript', 'DrvBossRaiderRamScript'):
		assert 'iCategory' not in scripts[name] and 'set iHostile to 1' in scripts[name], f'{name} resolves to hostile from iHostile'
	for name in ('DrvHitSquadNCRAirScript', 'DrvDogfightAlienScript'):
		assert 'iCategory' not in scripts[name] and 'set iPlacement to 5' in scripts[name], f'{name} resolves to air from its placement'
	tool = (ROOT / 'tools/add_encounter_records.py').read_text(encoding='utf-8')
	assert '("iRideShares", 1)' in tool and 'TRAFFIC_EXTRA = ["int iRideShares"]' in tool


def hostile_records():
	sys.path.insert(0, str(ROOT / 'tools'))
	import add_hostile_encounter_records as author
	from make_esp import manifest_records, value_bytes
	manifest = json.loads((ROOT / 'tools/esp_manifest.json').read_text())
	by_name = {r.get('editor_id'): r for r in manifest_records(manifest) if r.get('editor_id')}
	levels = {'DrvBossRaiderRam': 30, 'DrvBossFiendWarlord': 20,
		'DrvBossNCRArmour': 30, 'DrvBossLegionChariot': 20, 'DrvHitSquadNCRAir': 30}
	sources = {name: next(s['text'] for s in by_name[name + 'Script']['subrecords'] if s['type'] == 'SCTX')
		for name in levels}
	for name, level in levels.items():
		gate = next(line for line in sources[name].splitlines() if 'if ' in line and 'Player.GetLevel' in line)
		assert f'Player.GetLevel >= {level}' in gate, f'{name} minimum player level'
		assert author.IN_MOJAVE in gate, f'{name} stays in the Mojave'
		if name.startswith('DrvBoss'):
			assert 'iDefeated == 0' in gate, f'{name} stays defeated'
			assert 'iRolled == 1' in gate, f'{name} comes only on a roll that sent it out'
			assert author.BOSS_CHANCE == 5 and sources[name].count('if GetRandomPercent < 5') == 1, f'{name} rolls one in twenty'
			if name == 'DrvBossNCRArmour':
				assert 'if GameDaysPassed >= fRollDay' in sources[name] and 'set fRollDay to GameDaysPassed + 1' in sources[name], \
					f'{name} rolls once a game day'
			else:
				visit = sources[name][sources[name].index('if Player.IsInInterior == 0'):]
				assert 'if iVisiting == 0' in visit and visit.count('set iVisiting to 0') == 1, f'{name} rolls once a visit'
	ncr = ('VEFR02NCRBad2MostWanted.iDeathThreat >= 4 && VEFR02NCRBad2MostWanted.iDeathThreat <= 5'
		' && VFactionSquad.bNCRHit == 1')
	assert all(ncr in sources[name] for name in ('DrvBossNCRArmour', 'DrvHitSquadNCRAir'))
	assert 'GetReputationThreshold RepNVCaesarsLegion 2 >= 2' in sources['DrvBossLegionChariot']
	assert 'Player.GetDistance CottonwoodCoveMapMarker < 16000' in sources['DrvBossLegionChariot']
	assert 'Player.GetDistance Vault3MapMarkerREF < 16000' in sources['DrvBossFiendWarlord']
	air = sources['DrvHitSquadNCRAir']
	assert 'GetReputationPct RepNVNCR 0 >= 1' in air, 'air hunt requires infamy at the reputation maximum'
	assert 'DisguiseFactionPulseQuest.bFactionArmorEquipped == 0' in air and 'GetRandomPercent < 20' in air
	assert 'GetReputationPct' not in sources['DrvBossNCRArmour'], 'armour keeps its existing infamy gate'
	viper = sources['DrvBossRaiderRam']
	assert 'Player.GetDistance NiptonMapMarker < 20000' in viper and 'MojaveOutpostMapMarker' not in viper
	assert 'Reputation' not in viper and 'Reputation' not in sources['DrvBossFiendWarlord']
	for name in ('DrvRaiderRamVehicles', 'DrvRaiderRamEscorts'):
		entries = [struct.unpack('<I', value_bytes(s))[0] for s in by_name[name]['subrecords'] if s['type'] == 'LNAM']
		assert entries == [int(by_name['DrvBuggy']['form_id'], 16)], f'{name} supplies one ordinary buggy'
	body = re.search(r'if iInit == 0\s+(.*?)endif', viper, re.S)[1]
	assignments = dict(re.findall(r'set (\w+) to ([^\r\n]+)', body))
	assert assignments['iCount'] == assignments['iMaxAlive'] == '2', 'Vipers use two buggies'
	assert not assignments.keys() & {'iDefeated', 'fLastSpawn', 'iAlive', 'rLastLeader'}, 'reseeding preserves encounter history'
	encounters = squash((ROOT / 'drivables/Encounters.cpp').read_text(encoding='utf-8'))
	assert 'if(slot.var[vInit]>=0)SetNum(quest,slot,vInit,0);' in encounters, 'existing saves receive the new encounter settings'
	again = copy.deepcopy(manifest)
	with contextlib.redirect_stdout(io.StringIO()):
		assert not author.add_hostile(again), 'compiled quest scripts and vehicle pools match their authoring source'
	assert again == manifest, 'authoring retains form IDs and unrelated records'


if __name__ == '__main__':
	policy()
	wiring()
	tunables()
	records()
	hostile_records()
	print('PopulationRulesHarness.py: rules, wiring, tunables and records pass')
