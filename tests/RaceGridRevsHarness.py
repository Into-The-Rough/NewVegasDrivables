"""Engines rev on the start line: each ai racer blips on its own rhythm, busier in the last second, the player's throttle
revs their own engine, the box sits in neutral so nothing creeps, engineless rides stay idle, and GO hands over clean."""
import re
import subprocess
import sys
from pathlib import Path
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[1]
SOURCES = ['drivables/RaceGridRevs.h', 'drivables/RaceGridRevs.cpp', 'dynamics/DynamicsCore.h', 'drivables/DriveActions.h',
	'drivables/Racing.cpp', 'drivables/Racing.h', 'Drivables.cpp', 'drivables/Config.h']


def flat(path):
	return re.sub(r'\s+', '', (ROOT / path).read_text(encoding='utf-8-sig'))


def wiring():
	core = flat('Drivables.cpp')
	hold = ('if(Racing::Hold(veh->refID)){boolengine=IsMotorized(s_cfg)&&UsesTyreContact(s_cfg)&&!s_cfg.deckPropulsion;'
		'floatrev=engine?Racing::GridRev(veh->refID,s_actions.throttle):0;s_actions=DriveActions();s_actions.brake=1;'
		's_actions.handbrake=1;s_actions.throttle=rev;s_actions.neutral=engine;}')
	assert hold in core, 'the grid hold no longer revs in neutral'
	assert core.count('input.neutral=s_actions.neutral;') == 1, 'the drive model no longer hears neutral'
	config = flat('drivables/Config.h')
	assert 'inlineboolIsMotorized(constConfig&c){return!c.livingMount&&!IsPedalBike(c)&&!c.hangGlider;}' in config
	assert 'inlineboolIsPedalBike(constConfig&c){returnc.humanPowered||(c.bicycle&&!c.motorcycle);}' in config
	assert 'inlineboolUsesTyreContact(constConfig&c){return!c.hopper&&!c.hoverBike&&!c.boat&&!c.fixedWing;}' in config
	racing = flat('drivables/Racing.cpp')
	assert ('floatGridRev(UInt32vehicle,floatthrottle){for(unsignedi=0;i<s_entrants&&vehicle;++i)'
		'if(s_racers[i].vehicle==vehicle)returni?RaceGridRevs::Throttle(i):throttle;return0;}') in racing
	assert ('RaceGridRevs::Advance(dt,s_phase==Countdown||(s_phase==Preparing&&RacePresentation::FlybyRunning()),'
		's_phase==Countdown?3-s_phaseTime:RaceGridRevs::kUnknownTimeToGo);') in racing
	assert 'RacePresentation::Reset();RaceGridRevs::Reset();' in racing
	assert 'RaceGridRevs::Reset();RaceAudio::Reset();' in racing
	assert 'floatGridRev(unsignedlongvehicle,floatthrottle);' in flat('drivables/Racing.h')
	model = flat('dynamics/DynamicsCore.h')
	assert 'if(input.neutral)clutchTarget=0;' in model
	assert 'if(input.driveDirection!=0&&!input.neutral){' in model
	assert 'if(AllWheelDrive::Enabled(p)&&combustion>0&&!input.neutral){' in model
	revs = flat('drivables/RaceGridRevs.cpp')
	assert 'new' not in re.findall(r'[a-z]+', (ROOT / 'drivables/RaceGridRevs.cpp').read_text()), 'grid revs allocate'
	assert revs.count('Log(') == 2, 'grid revs log more than their start and end'


def main():
	for source in SOURCES:
		assert (ROOT / source).exists(), source
	wiring()
	with TemporaryDirectory() as folder:
		binary = Path(folder) / 'RaceGridRevsHarness'
		subprocess.run(['g++', '-std=c++20', '-O2', '-I', str(ROOT), str(ROOT / 'tests/RaceGridRevsHarness.cpp'), '-o',
			str(binary)], check=True, timeout=600)
		ran = subprocess.run([str(binary)], cwd=ROOT, capture_output=True, text=True, timeout=600)
	print(ran.stdout)
	failed = [line for line in ran.stdout.splitlines() if line.startswith('FAIL')]
	assert ran.returncode == 0 and not failed, f'exit {ran.returncode}\n' + '\n'.join(failed) + ran.stderr[-800:]
	print('PASS race grid revs: own rhythms building to GO, neutral hold with no drive, engineless rides idle, clean GO')


if __name__ == '__main__':
	sys.exit(main())
