"""Encounter refusals: every spawn refusal carries its kind from its source, a quest's own back-off, place and session holds,
the director's clock moved only by its rolled pick, journeys sharing one room check with the director, and a cadence
simulation of the 639 minute dev log."""
import os
import re
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
KINDS = ('kTransient', 'kCapacity', 'kPlace', 'kSession')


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


def policy():
	with tempfile.TemporaryDirectory(prefix='encounter-refusals-') as tmp:
		for name, flags in [('release', ['-O2']), ('sanitizers', ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer'])]:
			binary = Path(tmp) / name
			subprocess.run([os.environ.get('CXX', 'g++'), '-std=c++17', '-Wall', '-Wextra', '-Werror', '-I', str(ROOT), *flags,
				str(ROOT / 'tests/EncounterRefusalsHarness.cpp'), str(ROOT / 'drivables/EncounterRefusals.cpp'), '-o', str(binary)], check=True)
			subprocess.run([str(binary)], check=True)


def kinds_at_source():
	encounters = (ROOT / 'drivables/Encounters.cpp').read_text(encoding='utf-8')
	assert 'outError' not in block(encounters, 'static UInt32 Fire(') and 'transient' not in block(encounters, 'static UInt32 Fire(')
	for name in ('static UInt32 Fire(', 'static UInt32 AdoptSquad(', 'static RiderOutcome SpawnRider('):
		body = block(encounters, name)
		calls = re.findall(r'Refuse(?:Rider)?\(refusal,\s*([A-Za-z:]+(?:\(\))?)', body)
		assert calls, name
		for kind in calls:
			assert kind in KINDS or kind in ('kind', 'roadKind', 'Traffic::LastRefusalKind()'), f'{name} refuses with {kind}'
		#a rider's turn that refused filled the refusal through RefuseRider
		assert 'return0;' not in squash(body).replace('if(step==kColumnRefused)return0;', ''), f'{name} returns a refusal, never a bare 0'
	assert 'if(outcome==kRefused)returnkColumnRefused;' in squash(block(encounters, 'static ColumnStep Advance('))
	assert 'Refuse(out,kind,why);returnkRefused;' in squash(block(encounters, 'static RiderOutcome RefuseRider('))
	fire = squash(block(encounters, 'static UInt32 Fire(')) + squash(block(encounters, 'static RiderOutcome SpawnRider('))
	assert 'RiderJourneys::Spawn(questID,vehicleBase,driverBase,!avoidCombat,rider,&error,&kind)' in fire
	assert '&roadWhy,&roadKind);if(!roadCount)returnRefuse(refusal,roadKind,roadWhy);' in fire
	assert 'if(!HasBudget(budgetClass)){if(!i)returnRefuseRider(refusal,kCapacity,' in fire, 'a leader with no driver budget is full, not refused for now'
	assert 'if(s_column.questID)returnRefuse(refusal,kTransient,"Agroupisstillarriving.");' in fire, 'one group arrives at a time'

	journeys = (ROOT / 'drivables/RiderJourneys.cpp').read_text(encoding='utf-8')
	spawn = block(journeys, 'bool Spawn(unsigned quest')
	refusals = re.findall(r'refuse\(([^,)]*)', spawn)
	assert len(refusals) > 20 and all(kind in KINDS for kind in refusals), refusals

	roads = squash(block((ROOT / 'drivables/PatrolRoads.cpp').read_text(encoding='utf-8'), 'UInt32 Candidates('))
	assert 'if(kind)*kind=EncounterRefusals::kPlace;' in roads, 'no road point in reach is the player\'s place'
	assert 'if(!count&&inReach&&kind)*kind=EncounterRefusals::kTransient;' in roads, 'road points in reach but busy are refused for now'
	assert '(listID&&(!form||form->typeID!=kFormType_BGSListForm))' in roads and 'if(form&&!Listed((BGSListForm*)form,end))continue;' in roads, \
		'a population with no destinations list rides any road its rides are admitted on, the ambient traffic quest declares none'

	traffic = squash((ROOT / 'drivables/Traffic.cpp').read_text(encoding='utf-8'))
	start = traffic.index('staticboolRoadSpawnPoint(')
	search = traffic[start:traffic.index('staticfloatRoadHeading(', start)]
	assert search.index('s_lastRefusalKind=EncounterRefusals::kNone;') < search.index('tested=true;')
	assert 's_lastRefusalKind=tested?EncounterRefusals::kTransient:EncounterRefusals::kPlace;returnfalse;' in search, \
		'ground that passed the town and ground tests was refused for now, none is the place'


def director():
	encounters = (ROOT / 'drivables/Encounters.cpp').read_text(encoding='utf-8')
	budget_of = squash(block(encounters, 'static PopulationRules::Budget BudgetOf('))
	assert budget_of.index('if((int)Num(quest,slot,vPlacement,0)==kJourney)returnPopulationRules::kBudgetOrdinary;') \
		< budget_of.index('vPersistent'), 'a journey answers to the ordinary budget, persistent or not'
	eligible = squash(block(encounters, 'static bool Eligible('))
	assert 'if(!RiderJourneys::Room(why))returnfalse;' in eligible, 'the director asks the journey room before it fires'
	journeys = squash((ROOT / 'drivables/RiderJourneys.cpp').read_text(encoding='utf-8'))
	assert 'if(!development&&!Room(&full))returnrefuse(kCapacity,full);' in journeys, 'the spawner asks the same room'
	assert 'Traffic::SpawnBudget()' in squash(block((ROOT / 'drivables/RiderJourneys.cpp').read_text(encoding='utf-8'), 'bool Room('))

	attempt = squash(block(encounters, 'static float Attempt('))
	assert 'kRefusalRetry' not in attempt.replace('floatwait=grace>0?grace:kRefusalRetry;', ''), 'only a gate without a known end retries on the fixed wait'
	assert 'populationWait' not in attempt, 'top-ups never move the clock'
	assert 'if(Timed(quest,slot,where))returnkTick;continue;' in attempt, 'a placed top-up pauses a tick and a refused one only holds its own quest'
	assert 'if(EncounterRefusals::Held(slot.hold,where,&why)){' in attempt
	assert attempt.index('EncounterRefusals::Held(slot.hold,where,&why)') < attempt.index('Eligible(quest,slot,&why,&cooldownLeft,world,&since)')
	assert 'returnEncounterRefusals::NextAttempt(next,true,cooldownLeft+kTick,refused?&chosen.hold:nullptr);' in attempt
	assert 'if(!n)returnEncounterRefusals::NextAttempt(next,false,cooldownLeft+kTick,nullptr);' in attempt
	#the first attempt after a load waits out the arrival grace exactly, one hold line
	assert 'if(TrafficGates::SpawnHeld(&held,&grace)){floatwait=grace>0?grace:kRefusalRetry;if(held!=s_gateLogged)Log(' in attempt
	assert 's_gateLogged=held;returnwait;}s_gateLogged=nullptr;' in attempt
	timed = squash(block(encounters, 'static bool Timed('))
	assert 'EncounterRefusals::Succeeded(slot.hold);' in timed and 'EncounterRefusals::Note(slot.hold,refusal,where);' in timed
	update = squash(block(encounters, 'void Update(float dt)'))
	assert 'EncounterRefusals::Tick(slot.hold,kTick);' in update
	reset = squash(block(encounters, 'void OnWorldReset()'))
	assert 'slot.hold=EncounterRefusals::Hold();' in reset and 's_gateLogged=nullptr;' in reset, 'a reset or load lifts every hold'

	project = (ROOT / 'DrivablesNVSE.vcxproj').read_text(encoding='utf-8-sig')
	assert 'drivables\\EncounterRefusals.cpp' in project and 'drivables\\EncounterRefusals.h' in project


def main():
	policy()
	kinds_at_source()
	director()
	print('encounter refusals: kinds at source, back-off, place and session holds, the clock and room agreement, cadence passed')


if __name__ == '__main__':
	main()
