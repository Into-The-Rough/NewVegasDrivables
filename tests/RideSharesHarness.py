"""Traffic ride shares: the picker policy, its call sites and the shipped data agree."""
import configparser
import json
import os
import struct
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def policy():
	with tempfile.TemporaryDirectory(prefix='ride-shares-') as tmp:
		for name, flags in [('release', ['-O2']), ('sanitizers', ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer'])]:
			binary = Path(tmp) / name
			subprocess.run([os.environ.get('CXX', 'g++'), '-std=c++17', '-Wall', '-Wextra', '-I', str(ROOT), *flags,
				str(ROOT / 'tests/RideSharesHarness.cpp'), '-o', str(binary)], check=True)
			subprocess.run([str(binary)], check=True)


def call_sites():
	traffic = (ROOT / 'drivables/Traffic.cpp').read_text(encoding='utf-8')
	encounters = (ROOT / 'drivables/Encounters.cpp').read_text(encoding='utf-8')
	assert 'RideShares::ReadSettings(path);' in traffic
	assert 'RideShares::PickRide(s_trafficVehicleForms, "traffic")' in traffic
	assert 'RideShares::PickRide(members, "encounter")' in encounters
	#only a quest that sets iRideShares draws its rides by group share, every other list by repetition
	assert 'PickFrom(vehiclesID, shares)' in encounters and 'PickFrom(driversID, false)' in encounters
	assert encounters.count('bool shares = Num(quest, slot, vRideShares, 0) != 0;') == 2
	assert 'PickUniform' not in encounters and 'PickFrom(vehPool, true)' not in encounters
	assert 's_trafficVehicleForms[rand()' not in traffic
	project = (ROOT / 'DrivablesNVSE.vcxproj').read_text(encoding='utf-8-sig')
	assert 'drivables\\RideShares.cpp' in project and 'drivables\\RideShares.h' in project


def data():
	profiles = configparser.ConfigParser(interpolation=None, strict=False)
	profiles.optionxform = str
	profiles.read(ROOT / 'config/NewVegasDrivables.ini', encoding='utf-8')
	groups = {}
	for section in profiles.sections():
		if section.startswith('Vehicle') and 'sTrafficGroup' in profiles[section]:
			low = int(profiles[section]['sForm'].split('|')[1], 16)
			groups[0x01000000 | low] = profiles[section]['sTrafficGroup']
	manifest = json.loads((ROOT / 'tools/esp_manifest.json').read_text(encoding='utf-8'))
	records = {}
	def walk(node):
		if isinstance(node, dict):
			if 'editor_id' in node and 'form_id' in node:
				records[node['editor_id']] = node
			for value in node.values():
				walk(value)
		elif isinstance(node, list):
			for value in node:
				walk(value)
	walk(manifest)
	members = [struct.unpack('<I', bytes.fromhex(sub['hex']))[0]
		for sub in records['DrvTrafficVehicles']['subrecords'] if sub['type'] == 'LNAM']
	assert len(members) == len(set(members)), 'DrvTrafficVehicles lists a base twice'
	names = {int(record['form_id'], 16): edid for edid, record in records.items()}
	assert all(member in groups for member in members), 'every traffic ride names its group'
	assert not any(names[member].startswith('DrvHorseWild') for member in members), 'wild horses stay out of traffic'
	counts = {}
	for member in members:
		counts[groups[member]] = counts.get(groups[member], 0) + 1
	assert counts == {'Bicycle': 1, 'Comedy': 4, 'Horse': 6, 'Wheelchair': 1}, counts
	traffic = configparser.ConfigParser(interpolation=None)
	traffic.optionxform = str
	traffic.read(ROOT / 'config/DrivablesTraffic.ini', encoding='utf-8')
	assert traffic['Traffic']['sRideShares'] == 'Bicycle:76,Horse:22,Comedy:2,Wheelchair:0.5'
	assert traffic['Traffic']['fUngroupedShare'] == '1'
	fallback = traffic['Traffic']['sVehicles'].split(',')
	assert sorted(fallback) == sorted(names[member] for member in members), 'the ini fallback matches the form list'
	runtime = (ROOT / 'drivables/RideShares.cpp').read_text(encoding='utf-8')
	assert 'ParseShare(number, ungrouped)' in runtime and 'AuditGroups(s_table, profileGroups)' in runtime
	keys = (ROOT / 'drivables/ConfigKeys.cpp').read_text(encoding='utf-8')
	assert 'return RideShares::GroupNameValid(value);' in keys
	assert 'static_assert(sizeof(Config::trafficGroup) == RideShares::kGroupNameCapacity' in keys

	assert '"Bicycle:76,Horse:22,Comedy:2,Wheelchair:0.5"' in runtime and 'kDefaultUngroupedShare = 1.0' in runtime
	generator = (ROOT / 'tools/add_encounter_records.py').read_text(encoding='utf-8')
	listed = generator.split('VEHICLES = [', 1)[1].split(']', 1)[0]
	assert [name.strip().strip('"') for name in listed.replace('\n', '').split(',')] == [names[member] for member in members]


if __name__ == '__main__':
	policy()
	call_sites()
	data()
	print('RideSharesHarness.py: policy, call sites and data pass')
