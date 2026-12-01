"""Spawn timing: every step of a traffic placement laps the same clock in order, each director rider and group logs its
milliseconds, a vehicle base's first placement is marked, and the frame after a group logs its time. Logging only."""
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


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


def main():
	timing = squash((ROOT / 'drivables/SpawnTiming.h').read_text(encoding='utf-8'))
	assert 'QueryPerformanceCounter(&now);QueryPerformanceFrequency(&frequency);' in timing
	assert 'floatPlaced()const{returnclear+vehicle+hull+driver+start;}' in timing

	traffic_h = squash((ROOT / 'drivables/Traffic.h').read_text(encoding='utf-8'))
	assert 'namespaceDrivables::SpawnTiming{structRider;}' in traffic_h, 'Traffic.h keeps windows.h out of its consumers'
	assert 'SpawnTiming::Rider*timing=nullptr;' in traffic_h

	traffic = (ROOT / 'drivables/Traffic.cpp').read_text(encoding='utf-8')
	ride = squash(block(traffic, 'bool SpawnRide(const NiVector3& requested'))
	order = ['SpawnTiming::Clockclock;', 'timing.clear+=clock.Lap();TESObjectCELL*cell=pc->parentCell;', 'TESObjectREFR*veh=moved?', 'timing.vehicle+=clock.Lap();if(!veh){',
		'at.z-pc->position.z);timing.vehicle+=clock.Lap();boolhull=OneBody::EnsureHull(veh);', 'NoteSeenVehicle(veh->refID);timing.hull+=clock.Lap();',
		'TrafficOwnership::Assign(veh,driver);timing.driver+=clock.Lap();', 'boolstarted=StartRide(request,&error);timing.start+=clock.Lap();if(!started){']
	at = [ride.index(step) for step in order]
	assert at == sorted(at), 'the steps lap in the order they run'
	assert ride.count('timing.clear+=clock.Lap();') == 4, 'every footprint refusal laps the clear step before it returns'

	encounters = (ROOT / 'drivables/Encounters.cpp').read_text(encoding='utf-8')
	fire = squash(block(encounters, 'static UInt32 Fire('))
	rider = squash(block(encounters, 'static RiderOutcome SpawnRider('))
	advance = squash(block(encounters, 'static ColumnStep Advance('))
	finish = squash(block(encounters, 'static UInt32 FinishColumn('))
	assert fire.index('SpawnTiming::ClockgroupClock,riderClock;') < fire.index('if(placement==kAdopt)returnAdoptSquad(quest,slot,refusal);')
	adopt = squash(block(encounters, 'static UInt32 AdoptSquad('))
	assert adopt.startswith('staticUInt32AdoptSquad(TESQuest*quest,Slot&slot,EncounterRefusals::Refusal*refusal){SpawnTiming::ClockgroupClock;')
	assert 'LogGroupTiming(quest,mounted,groupClock.Peek());Stamp(' in adopt, 'a squad mounted by the adoption tick is timed too'
	assert 'c.groupClock=groupClock;c.riderClock=riderClock;' in fire and 'if(i)riderClock=SpawnTiming::Clock();' in rider, \
		'the leader\'s search includes the group\'s planning'
	assert 'SpawnTiming::Ridertiming;options.timing=&timing;' in rider
	assert 'LogRiderTiming(quest,i,vehBase,timing,riderClock.Peek());if(!rode){' in rider, 'a refused rider is timed as well'
	assert finish.index('Log("encounter:%sfired(%s)') < finish.index('LogGroupTiming(quest,c.spawned,c.frames,c.worst,c.sum);')
	#a staged group logs every frame it places riders on, the leader's frame with the group's planning, then the frame after
	assert 'floatms=first?stage.Peek():c.groupClock.Peek();c.frames++;c.sum+=ms;c.worst=(std::max)(c.worst,ms);s_timedGroup=true;' in advance
	assert 'Log("encounter:%sstage%u,riders%uto%uof%u,%uplaced,%.1fms"' in advance
	assert 'constUInt32budget=s_cfgGlobal.groupSpawnsPerFrame?s_cfgGlobal.groupSpawnsPerFrame:c.count;' in advance
	assert 'LogGroupTiming(quest,1,groupClock.Peek());' in fire, 'a journey times its one rider'
	rider = squash(block(encounters, 'static void LogRiderTiming('))
	assert 'std::find(s_timedBases.begin(),s_timedBases.end(),base->refID)==s_timedBases.end()' in rider and 'timing.vehicle>0' in rider
	update = squash(block(encounters, 'void Update(float dt)'))
	assert update.index('if(s_timedGroup)Log(') < update.index('s_tick-=dt;'), 'the frame after a group is logged before the tick waits'

	project = (ROOT / 'DrivablesNVSE.vcxproj').read_text(encoding='utf-8-sig')
	assert 'drivables\\SpawnTiming.h' in project
	print('spawn timing: steps lap in order, riders, groups, first models and the next frame are logged')


if __name__ == '__main__':
	main()
