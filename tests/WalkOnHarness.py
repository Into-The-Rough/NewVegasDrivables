"""A rider that gave up walks on to its ride's destination on a lease of its own, released before save and on delete."""
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def squash(text):
	return re.sub(r'\s+', '', text)


traffic = squash((ROOT / 'drivables/Traffic.cpp').read_text(encoding='utf-8'))
packages = squash((ROOT / 'drivables/JourneyPackages.cpp').read_text(encoding='utf-8'))
header = squash((ROOT / 'drivables/JourneyPackages.h').read_text(encoding='utf-8'))
leftovers = squash((ROOT / 'drivables/TrafficLeftovers.cpp').read_text(encoding='utf-8'))
main = squash((ROOT / 'Drivables.cpp').read_text(encoding='utf-8'))

assert 'boolinsane=car.questID==InsaneMode::kQuestTag;boolleft=!insane&&(car.persistent||dead);' in traffic
assert 'boolgaveUp=!insane&&(car.gaveUp||PatrolRoads::EndedStuck(car.vehID));' in traffic, 'a ride that ended stuck on its road gave up, an insane mode ride never walks on'
assert 'if(gaveUp&&!driverDead)WalkOn(car,driver);PatrolRoads::Unbind(car.vehID);' in traffic, 'only a living rider that gave up walks on'
assert 'RiderWalks::Start(car.driverID,driver->baseForm->refID,car.destination.refID,car.destination.x,car.destination.y,' in traffic
walks = squash((ROOT / 'drivables/RiderWalks.cpp').read_text(encoding='utf-8'))
assert 'JourneyPackages::Set(w.rider,w.base,JourneyPackages::Kind::Travel,w.destination,(unsigned)w.radius,JourneyPackages::Pool::Walk,w.run);' in walks, \
	'the walk lease is set again every check, the engine puts the rider\'s own package back when it reevaluates'
assert 'if(dx*dx+dy*dy<=w.radius*w.radius){Release(w,"arrived");' in walks, 'an arrived walker gives its lease back'
assert 'Release(*slot,"stopsWalkingforanewerwalker");'.replace('W','w') in walks, 'a full pool frees its longest walker for the newest'
assert 'OrphanHorses::Update(dt);RiderWalks::Update(dt);' in traffic and 'OrphanHorses::Clear();RiderWalks::Clear();' in traffic
assert 'if(!driver||!driver->baseForm||!car.destination.refID)return;' in traffic, 'a ride with no destination leaves its rider be'
assert 'enumclassPool{Journey,Hold,Walk};' in header
assert 'constexprunsignedkMaxLeases=8,kPools=3;' in packages
assert 'returns_states[pool==Pool::Hold?1:pool==Pool::Walk?2:0];' in packages
assert 'state.pool!=Pool::Hold&&state.world!=SpawnedActorWorld()' in packages, 'a walk lease belongs to the spawned world like a journey'
assert 'TrafficOwnership::Release(partner,ref,true);JourneyPackages::End(id,JourneyPackages::Pool::Walk);' in leftovers, \
	'a rider removed as a leftover gives its lease back'
assert 'RiderJourneys::BeforeSave();JourneyPackages::End(JourneyPackages::Pool::Walk);' in main, 'created packages never reach a save'
assert 'RiderJourneys::Reset();PatrolRoads::Reset();JourneyPackages::Reset(JourneyPackages::Pool::Walk);' in main
brain = squash((ROOT / 'drivables/RiderBrain.cpp').read_text(encoding='utf-8'))
assert 'RiderWalks::Start(npc->refID,npc->baseForm->refID,veh->refID,veh->position.x,veh->position.y,' in brain, \
	'a thrown rider walks back to its ride, so its order is aimed at the ride itself'
assert 'voidStopTo(uint32_tdestination){for(Walk&w:s_walks)if(destination&&w.rider&&w.destination==destination)Release(w,' in walks, \
	'a walk ends when where it was going is about to go'
assert 'voidEndFor(unsignedtarget){if(!target)return;for(auto&pool:s_states)for(State&state:pool)if(state.lease.package&&state.target==target)EndSlot(state);}' in packages, \
	'every lease aimed at a reference ends with it, in every pool'
forget = main[main.index('voidForgetVehicleRef(UInt32refID){'):]
forget = forget[:forget.index('GlassDamage::Forget(refID);')]
assert 'RiderWalks::StopTo(refID);JourneyPackages::EndFor(refID);' in forget, 'a ride that is forgotten takes the orders aimed at it with it'
retire = squash((ROOT / 'drivables/SpawnRetirement.cpp').read_text(encoding='utf-8'))
immediate = retire.split('if(!ref->IsActor()){', 1)[1].split('returntrue;', 1)[0]
assert immediate.index('ForgetVehicleRef(id);') < immediate.index('ReleasePersistence(ref);') < immediate.index('DeleteTemporaryReference(ref);'), \
	'a spawned ride is forgotten before it is deleted'
assert 'boolqueued=SafeDeleteSpawnedRef(ref);if(vehicle)ForgetVehicleRef(id);' in leftovers, 'a living mount removed as a leftover is forgotten too'
print('walk on: give-up riders travel to their destination on walk leases, released before save, on delete and when their ride goes')
