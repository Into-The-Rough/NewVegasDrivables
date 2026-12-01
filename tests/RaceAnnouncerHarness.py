"""The race announcer: every clip name the code can form exists, the line table matches the script, and scripted
races through the director keep one voice, the quiet gap, the place hold, priorities, stale drops, every kind of
limit, the per-minute ceiling, the grid order and the silent 3-2-1, the nameless stand-ins and the challenger."""
import re
import runpy
import subprocess
import sys
from pathlib import Path
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[1]
SCRIPT = ROOT.parent / '_specs/DrivablesNVSE/announcer/announcer_script.py'
CLIPS = ROOT / 'mod/config/drivables/announcer/clips.txt'
RIDES = ROOT / 'mod/config/drivables/announcer/rides.txt'


def flat(path):
	return re.sub(r'\s+', '', (ROOT / path).read_text(encoding='utf-8-sig'))


def table():
	text = (ROOT / 'dynamics/RaceAnnouncerLines.h').read_text()
	rows = re.findall(r'\{"(\w+)", (\w+), (\d), (\d), ([\w |]+), (\d+), (\w+), (\d+), (\w+), (\d), (\d+), (\w+), "[^"]*"\}', text)
	ids = re.search(r'enum Id : std::uint8_t \{(.*?)LineCount', text, re.S).group(1)
	names = [n.strip() for n in ids.split(',') if n.strip()]
	return rows, names


def against_script(rows, names):
	script = runpy.run_path(str(SCRIPT))
	lines = {e['id']: e for e in script['L']}
	assert [r[0] for r in rows] == [e['id'] for e in script['L']], 'the table runs in script order with every line'
	group = {'Grid': 'grid', 'Pos': 'pos', 'Trouble': 'trouble', 'Laps': 'laps', 'Anon': 'anon', 'Fill': 'fill'}
	stands = {}
	for row in rows:
		e = lines[row[0]]
		text = ' '.join(e['texts'])
		axes = set()
		if '{C}' in text: axes.add('kCourse')
		if '{N}' in text: axes.add('kNumber')
		if '{D2}' in text: axes.add('kPair')
		elif '{D}' in text or '{T1}' in text: axes.add('kDriver')
		if '{R}' in text or '{Rc}' in text: axes.add('kRide')
		if '{P}' in text: axes.add('kPlace')
		mine = set() if row[4] == '0' else {a.strip() for a in row[4].split('|')}
		assert mine == axes, (row[0], mine, axes)
		assert group[row[1]] == e['group'] and int(row[2]) == e['prio'] and int(row[3]) == len(e['texts']), row
		if e['group'] == 'anon': stands[re.search(r'Stands in for (\w+)', e['when']).group(1)] = row[0]
	for row in rows:
		anon = row[11]
		want = stands.get(row[0])
		got = None if anon == 'N_' else rows[names.index(anon)][0]
		assert got == want, (row[0], got, want)
	print('PASS the line table matches the script: order, groups, priorities, texts, subjects and stand-ins')
	return script


def limits(rows):
	#the prose limits as data, by line
	want = {
		'lead_d': ('0', 'LeadCalls', 'Unlimited'), 'up_r': ('0', 'YourPlaceCalls', 'Unlimited'),
		'charge_r': ('0', 'NoCooldown', 'PerLap'), 'streak_d': ('0', 'NoCooldown', 'PerSpell'),
		'reel_d': ('40', 'NoCooldown', 'Unlimited'), 'battle_dd': ('45', 'NoCooldown', 'Unlimited'),
		'three_way': ('60', 'NoCooldown', 'Unlimited'), 'rear_d': ('0', 'NoCooldown', 'PerRacer'),
		'rear_r': ('0', 'NoCooldown', 'R1'), 'tow_d': ('60', 'NoCooldown', 'Unlimited'),
		'off_d': ('30', 'NoCooldown', 'Unlimited'), 'wrong_way': ('30', 'NoCooldown', 'Unlimited'),
		'hit_d': ('0', 'CollisionCalls', 'Unlimited'), 'kick_d': ('30', 'NoCooldown', 'Unlimited'),
		'fence': ('20', 'NoCooldown', 'Unlimited'), 'dynamite': ('30', 'NoCooldown', 'Unlimited'),
		'dry_d': ('0', 'NoCooldown', 'PerRacer'), 'fast_d': ('0', 'NoCooldown', 'PerLeaderLap'),
		'still_d': ('60', 'NoCooldown', 'Unlimited'), 'taunt_d': ('0', 'NoCooldown', 'PerRacer'),
		'laps_left': ('0', 'NoCooldown', 'PerLeaderLap'), 'colour': ('0', 'NoCooldown', 'Unlimited'),
	}
	by = {r[0]: r for r in rows}
	for line, (gap, cooldown, per) in want.items():
		assert (by[line][5], by[line][6], by[line][8]) == (gap, cooldown, per), (line, by[line])
	assert by['off_d'][7] == '60' and by['taunt_d'][9] == '2' and by['colour'][9] == '2'
	assert all(by[r][10] == '20' for r in ('rear_d', 'rear_r', 'still_d', 'still_r', 'running_r', 'slippery', 'laps_left'))
	assert by['taunt_d'][10] == '30' and by['colour'][10] == '30'
	core = flat('dynamics/RaceAnnouncerCore.h')
	assert 'kCooldownSeconds[CooldownCount]={0,25,15,20};' in flat('dynamics/RaceAnnouncerLines.h')
	assert 'kBudget[]={0,3,5,7};' in core and 'kQuietGap=4,kMaxWait=3,kPlaceHold=2,kAwayDelay=.5f' in core
	assert 'kRepeatDriverSeconds=60' in core and 'kGridMost=3;' in core
	print('PASS each prose limit is data: seconds between uses, shared cooldowns, per race, racer, lap, leader lap and spell')


def kinds(script, missing):
	ride_kind = {script['slug'](r[0]): r[1] for r in script['RIDES']}
	lines = {e['id']: e for e in script['L']}
	for line, ride in missing:
		assert ride != '-', ('a name without a ride is missing', line)
		assert ride_kind[ride] not in script['SUBSETS'][lines[line]['rides']], (line, ride)
	print(f'PASS the {len(missing)} ride names left unformed are exactly the rides outside each line\'s kinds')


def wiring():
	racing = flat('drivables/Racing.cpp')
	assert 'UpdateAudio(playing,dt);Announce(playing,dt);HoverName(playing,dt);' in racing
	assert 'RaceAudio::Start();RaceAnnouncer::Reset();' in racing
	assert 's_coursePoll=0;RaceAnnouncer::Reset();RaceGridRevs::Reset();RaceAudio::Reset();RaceActorPreload::Release();' in racing
	assert 'Dynamite::ReloadSettings(path);RaceAnnouncer::ReloadSettings(path);' in racing
	assert 'if(result.missed){RaceAnnouncer::Moment(RaceAnnouncerCore::Moment::Fence,index);' in racing
	assert 'kick_impact\\\\",1.0f,&at);RaceAnnouncer::Moment(RaceAnnouncerCore::Moment::Kick,effect.source);' in racing
	assert 'if(!actor||actor->refID!=rider)return;RaceAnnouncer::Moment(RaceAnnouncerCore::Moment::Dynamite,i);' in racing
	assert 'RaceAnnouncer::Update(f,playing,dt);' in racing
	raw = (ROOT / 'drivables/Racing.cpp').read_text()
	for reason in ('Fail(s_racers[i], "Race stopped")', '"Coolant depleted" : "Out of fuel"'):
		assert reason in raw, reason
	assert 'boolwrong=std::fabs(Angle(std::atan2(direction.forward.x,direction.forward.y)-player.car.heading))>1.8f;' in racing
	assert 'r.offTrack=sample.error>1600?r.offTrack+dt:0;' in racing
	assert 'if(record){RaceAnnouncer::Moment(RaceAnnouncerCore::Moment::Record,0);' in flat('drivables/RacePresentation.cpp')
	menu = flat('drivables/ConfigMenu.cpp')
	assert 'kRacePageStart[]={0,5,8,12};' in menu and 'kRacePageCount[]={5,3,2+RaceSettings::kAnnouncerRows,3,0};' in menu
	settings = flat('drivables/RaceSettings.h')
	assert 'CountdownBeep,Announcer,AnnouncerVolume,CrowdVolume,' in settings
	assert '{"iAnnouncer","Announcer",' in settings and 'Choice,0,3,1,kAnnouncerInitial,kAnnouncerChoices}' in settings
	assert '#ifDRIVABLES_BUILD_MODE==0inlineconstexprunsignedkAnnouncerInitial=2,kAnnouncerRows=2;#elseinlineconstexprunsignedkAnnouncerInitial=0,kAnnouncerRows=0;#endif' in settings
	assert '{"iAnnouncerVolume","Announcervolume",' in settings
	engine = flat('drivables/RaceAnnouncer.cpp')
	assert 'staticconstautokQueueSubtitle=(QueueSubtitle)0x705210;' in engine
	assert 'usingQueueSubtitle=void(__cdecl*)(constchar*text,Soundsound,floatx,floaty,floatz,TESObjectREFR*speaker,boolalways);' in engine
	assert 'kQueueSubtitle(clip->second.text.c_str(),voice,pc->position.x,pc->position.y,pc->position.z,pc,false);' in engine
	assert 'Log("raceannouncer:%s(%s)",speech.clip,kLines[speech.line].why);' in engine
	assert 'Data\\\\Sound\\\\fx\\\\drivables\\\\announcer\\\\%s.wav' in engine and 'SoundSourcePolicy::kOggFlag' in engine
	#the test's fly-by length is the game's, and the announcer takes no timing from it
	assert 'kSeconds=5.5f;' in flat('drivables/RaceFlybyPolicy.h') and 'RaceFlyby' not in engine
	project = (ROOT / 'DrivablesNVSE.vcxproj').read_text(encoding='utf-8-sig')
	for item in ('drivables\\RaceAnnouncer.cpp', 'drivables\\RaceAnnouncer.h', 'dynamics\\RaceAnnouncerCore.h', 'dynamics\\RaceAnnouncerLines.h'):
		assert item in project, item
	for header in ('dynamics/RaceAnnouncerCore.h', 'dynamics/RaceAnnouncerLines.h'):
		text = (ROOT / header).read_text()
		includes = re.findall(r'#include [<"]([^>"]+)[>"]', text)
		assert set(includes) <= {'RaceCore.h', 'RaceAnnouncerLines.h', 'cmath', 'cstdint', 'cstring'}, includes
		assert not re.search(r'\bnew\s+[\w:<>]+\s*[(\[{;]|malloc\(|std::(vector|string|map|set|unordered)|printf', text), header
	print('PASS wiring: one snapshot call, resets beside the race audio, settings, moments, subtitles and the project')


def main():
	assert CLIPS.exists() and RIDES.exists(), 'clips.txt and rides.txt are written by convert_clips.py'
	rows, names = table()
	assert len(rows) == len(names) == 102, (len(rows), len(names))
	wiring()
	limits(rows)
	script = against_script(rows, names) if SCRIPT.exists() else None
	courses = re.findall(r'\{"New Vegas Drivables\.esm", "[^"]+", "([^"]+)"', (ROOT / 'drivables/Racing.cpp').read_text())
	with TemporaryDirectory() as folder:
		listing = Path(folder) / 'courses.txt'
		listing.write_text('\n'.join(courses) + '\n')
		binary = Path(folder) / 'RaceAnnouncerHarness'
		subprocess.run(['g++', '-std=c++20', '-O2', '-I', str(ROOT), str(ROOT / 'tests/RaceAnnouncerHarness.cpp'), '-o', str(binary)],
			check=True, timeout=600)
		ran = subprocess.run([str(binary), str(CLIPS), str(RIDES), str(listing)], cwd=ROOT, capture_output=True, text=True, timeout=600)
	out = ran.stdout.splitlines()
	print('\n'.join(line for line in out if not line.startswith('NAME')))
	missing = sorted({(l.split()[1], l.split()[2]) for l in out if l.startswith('NAME')})
	clips = {l.split('\t')[0] for l in CLIPS.read_text(encoding='utf-8').splitlines()}
	for line, ride in missing:
		assert not any(c.startswith(line + '_') and '_' + ride in c for c in clips), ('a ride has some clips of a line but not all', line, ride)
	if script: kinds(script, missing)
	failed = [line for line in out if line.startswith('FAIL')]
	assert ran.returncode == 0 and not failed, f'exit {ran.returncode}\n' + '\n'.join(failed) + ran.stderr[-800:]
	print('PASS race announcer: names, table, limits and scripted races')


if __name__ == '__main__':
	sys.exit(main())
