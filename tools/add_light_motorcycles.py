"""Register both single-seat bikes, their wrecks and private rider idles."""
from copy import deepcopy
import configparser
import json
import math
import re
from pathlib import Path
import struct

from make_esp import build_esp, manifest_records, manifest_blob_records, update_metadata, write_atomic

ROOT = Path(__file__).resolve().parents[1]
BIKES = (('shuriken', 52, 0xDB0, 110, 100, 13.5), ('scrambler', 53, 0xDB4, 105, 115, 13.5))


def main():
	path = ROOT / 'tools/esp_manifest.json'
	manifest = json.loads(path.read_text())
	records = {int(r['form_id'], 16): r for r in manifest_records(manifest)}
	blobs = {fid for _, fid in manifest_blob_records(manifest)}
	groups = {g['signature']: g['records'] for g in manifest['groups']}
	config_path = ROOT / 'config/NewVegasDrivables.ini'
	text = config_path.read_text()
	text = re.sub(r'(?ms)^\[Vehicle5[23]\]\n.*?(?=^\[|\Z)', '', text).rstrip() + '\n'
	parser = configparser.ConfigParser(interpolation=None)
	parser.optionxform = str
	parser.read_string(text)
	for name, section, low, torque, mph, tank in BIKES:
		report = json.loads((ROOT / f'assets/work/new_bikes/{name}/build_report.json').read_text())
		title = name.title()
		for offset, donor, suffix, model in (
			(0, 0xAE9, '', f'drivables\\{name}\\{name}_onebody.nif'),
			(1, 0xAEA, 'Hulk', f'drivables\\{name}\\{name}_hulk.nif'),
			(2, 0xB28, 'BodyIdle', f'Characters\\_male\\IdleAnims\\Drivables\\SpecialIdle_Drv{title}Rider.kf'),
			(3, 0xB27, 'ArmsIdle', f'Characters\\_1stperson\\IdleAnims\\Drivables\\SpecialIdle_Drv{title}Arms.kf')):
			fid = 0x1000000 | low + offset
			edid = 'Drv' + title + suffix
			assert fid not in blobs and (fid not in records or records[fid].get('editor_id') == edid), hex(fid)
			record = deepcopy(records[0x1000000 | donor])
			record.update(form_id=f'{fid:08X}', editor_id=edid)
			for sub in record['subrecords']:
				if sub['type'] in ('EDID', 'MODL', 'FULL'):
					sub.pop('hex', None)
					sub['text'] = {'EDID': edid, 'MODL': model, 'FULL': title + (' Wreck' if offset == 1 else '')}[sub['type']] + '\0'
				if sub['type'] == 'OBND':
					sub['hex'] = struct.pack('<6h', *[math.floor(v) for v in report['bounds'][0]],
						*[math.ceil(v) for v in report['bounds'][1]]).hex()
			group = groups[record['signature']]
			group[:] = [r for r in group if int(r['form_id'], 16) != fid]
			group.append(record)
		values = dict(parser['Vehicle4'])
		for key in list(values):
			if key.startswith(('fPassenger', 'sPassenger')):
				del values[key]
		values.update(sClass='Light enduro' if name == 'shuriken' else 'Light scrambler',
			sTagline=f'{title}. Single seat, light frame, short gearing, 5 lb tool storage.',
			sForm=f'New Vegas Drivables.esm|{low:06X}', sHulkID=f'{low+1:06X}',
			sRiderIdleID=f'{low+3:06X}', sBodyIdleID=f'{low+2:06X}', sPassengerIdleID='0',
			iNumCompanions=0, bHasRadio=0, bBrakeGlow=0, sPrompt='Ride ' + title, sAudioProfile=name,
			fLoadFree=350, fMaxRiderLoad=0, fLoadSpeedLoss=.15, fLoadHandlingLoss=.1, fCargoLimit=5,
			fMass=report['mass'], fDynamicsInertiaScale=1.15, fDynamicsCGHeight=38,
			fEngineTorque=torque, fBrakeTorque=800, fEngineIdleRPM=1500, fEngineRedlineRPM=9000,
			fShiftUpLightRPM=4000, fShiftUpFullRPM=7400, fShiftDownRPM=2800,
			fFinalDrive=2.8, fGearRatio1=6.6, fGearRatio2=4.8, fGearRatio3=3.7,
			fGearRatio4=2.95, fGearRatio5=2.45, fGearRatio6=1.7,
			fTopSpeed=round(mph * .44704 * 70, 3), fPower=.1456, fBoostPower=0, bBoost=0,
			fFuelCap=tank, fFuelBase=.22, fWheelieRiderPull=.35,
			fGripHard=1.7 if name == 'shuriken' else 1.85, fGripSoft=1.85 if name == 'shuriken' else 1.55,
			fGripMetal=1.5 if name == 'shuriken' else 1.6, fGripWood=1.45,
			fTireCornerStiffnessF=14000, fTireCornerStiffnessR=17000,
			fRackInputRate=90, fRackCenterRate=110, fSteerLateralG=1.35 if name == 'shuriken' else 1.25,
			fSteerHighSpeedG=1.45 if name == 'shuriken' else 1.5,
			fSteerHighSpeedRate=.5, SteerMax=45, fProbeHalfWidth=26,
			WheelUpF=0, WheelUpR=0, fRideDampingRatio=.7,
			springStiffnessF=720, springStiffnessR=780, damperStiffnessF=62, damperStiffnessR=58,
			fRiderFwdOffset=report['pelvis'][0], fRiderZOffset=round(report['pelvis'][2]-74.2, 3),
			camDistMin=300, fSeat1stFwd=report['pelvis'][0]+10, fSeat1stZ=report['pelvis'][2]+38)
		for suffix, key in (('F', 'WheelFL'), ('R', 'WheelRL')):
			wheel = report['wheels'][key]
			values['wheelRadiusUnit' + suffix] = round(wheel['radius'], 5)
			values['wheelHalfWidthUnit' + suffix] = round(wheel['half_width'], 5)
			values['fDynamics' + ('FrontDistance' if suffix == 'F' else 'RearDistance')] = round(abs(wheel['centre'][0]), 5)
			values['fProbe' + ('FrontPosX' if suffix == 'F' else 'RearPosX')] = round(wheel['centre'][0], 5)
		text += f'\n[Vehicle{section}]\n' + ''.join(f'{key}={value}\n' for key, value in values.items())
	update_metadata(manifest)
	write_atomic(path, (json.dumps(manifest, indent='\t') + '\n').encode())
	write_atomic(ROOT / 'dist/New Vegas Drivables.esm', build_esp(manifest))
	config_path.write_text(text)
	print('registered Vehicle52 Shuriken and Vehicle53 Scrambler')


if __name__ == '__main__':
	main()
