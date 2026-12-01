"""Riderless horses the plugin created and nothing owns are abandoned after going unclaimed, never one anything still holds."""
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def squash(text):
	return re.sub(r'\s+', '', text)


orphan = squash((ROOT / 'drivables/OrphanHorses.cpp').read_text(encoding='utf-8'))
mount = squash((ROOT / 'drivables/HorseMount.cpp').read_text(encoding='utf-8'))
traffic = squash((ROOT / 'drivables/Traffic.cpp').read_text(encoding='utf-8'))
project = (ROOT / 'DrivablesNVSE.vcxproj').read_text(encoding='utf-8')

assert 'if((id>>24)!=0xFF)returnClaim::Drop;' in orphan, 'a horse the game placed is never touched'
assert 'if(static_cast<Actor*>(ref)->GetDead())returnClaim::Drop;' in orphan, 'a dead horse is a body, not an orphan'
for guard in ('HorseOwnership::IsKnown(id)', 'HorseOwnership::IsStabled(id)', 'VehicleAccess::IsRetained(id)', 'HorseTethers::Contains(id)',
		'RideStateForVehicle(id)!=kState_None', 'RideDriverForVehicle(id)', 'Traffic::Tracks(id)', 'TrafficLeftovers::Tracks(id)',
		'RiderBrain::ParkedVehicle(id)', 'RiderJourneys::Owns(id)', 'MountedTravellers::OwnsHorse(id)', 'CompanionMounts::OwnsHorse(id)',
		'Racing::IsLoanVehicle(id)', 'WildHorses::Untamed(id)'):
	assert guard in orphan, f'a horse held by {guard} is never abandoned'
assert 'if(claim==Claim::Held){w.unclaimed=0;continue;}' in orphan, 'any claim restarts the unclaimed clock'
assert 'if(w.unclaimed<kUnclaimedFor)continue;TrafficLeftovers::Add(w.refID,TrafficLeftovers::kAbandoned,true);' in orphan, \
	'only a horse unclaimed for the whole wait is handed to the leftovers as abandoned'
assert 'constexprfloatkUnclaimedFor=20.0f;' in orphan
assert 'Drivables::HorseDroppings::Observe(refID);Drivables::OrphanHorses::Note(refID);' in mount, 'every riderless horse seen is watched'
assert 'TrafficLeftovers::Update(pc,dt,s_despawnDistance);OrphanHorses::Update(dt);' in traffic
assert 'TrafficLeftovers::Clear();OrphanHorses::Clear();' in traffic, 'a load starts the watch afresh'
assert 'drivables\\OrphanHorses.cpp' in project
print('orphan horses: placed, dead and every owned horse left alone, unclaimed ones abandoned after the wait, wiring passed')
