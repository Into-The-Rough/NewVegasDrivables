"""A lone road rider is offered a mapped trip before it is left to wander: who qualifies, which journey takes it, and the limits."""
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def squash(path):
	return re.sub(r'\s+', '', (ROOT / path).read_text(encoding='utf-8'))


def main():
	enc = squash('drivables/Encounters.cpp')
	#only the journey encounter that draws from the same rider pool takes the rider, so couriers' trips stay the couriers'
	assert 'if((int)Num(quest,slot,vPlacement,0)!=kJourney||Ref(quest,slot,vDrivers)!=driversID)continue;' in enc
	assert 'if(Gated(quest,slot,&why)||!RiderJourneys::Room(&why))continue;' in enc, 'a journey switched off or full takes nobody'
	assert 'if(!RiderJourneys::Spawn(quest->refID,vehicleBase,riderBase,!avoidCombat,rider))continue;NoteTrip(quest,slot,rider);returnrider;' in enc
	offer = enc[enc.index('leaderBase=fromCensus&&census.vehicles[0]?census.vehicles[0]:PickFrom(vehiclesID,shares);'):]
	offer = offer[:offer.index('floatchase=')]
	assert ('if(count==1&&!hostile&&!hunts&&!borrowID&&budgetClass==PopulationRules::kBudgetOrdinary'
		'&&CategoryOf(quest,slot)==PopulationRules::kAmbient&&RiderJourneys::Takes(leaderBase)){') in offer, \
		'one peaceful ordinary rider on a ride a journey can take, nobody else'
	assert 'TESForm*tripRider=fromCensus&&census.drivers[0]?census.drivers[0]:PickFrom(driversID,false);' in offer, 'the rider the census chose rides the trip'
	assert 'if(UInt32rider=RideTrip(driversID,leaderBase,tripRider,avoidCombat)){if(fromCensus)CensusRiders::Spawned(census);' in offer
	assert offer.index('RideTrip(') < offer.index('returnrider;'), 'a rider with no trip falls through to the ordinary road spawn'
	#the journey encounter's own firing and the hand-over keep the same books
	assert enc.count('NoteTrip(quest,slot,rider);') == 2
	assert 'SetNum(quest,slot,vLastSpawn,day);SetNum(quest,slot,vAlive,1);SetRef(quest,slot,vLastLeader,rider);QueueEvent(kEnc_Spawn,quest->refID,rider);slot.wasAlive=true;' in enc
	journeys = squash('drivables/RiderJourneys.cpp')
	assert 'returnconfig&&!config->hoverBike&&((config->bicycle&&config->oneBody)||config->livingMount);' in journeys
	assert 'if(!Takes(vehicleBase))returnrefuse(kTransient,' in journeys, 'the spawner and the offer use one rule for the ride'
	#four journey riders may be loaded near the player
	assert 'unsignedjourneys=8,loaded=4,legsMin=2,legsMax=4;' in squash('drivables/JourneyContent.h')
	assert 'GetPrivateProfileIntA("Journeys","iLoadedJourneys",4,path)' in squash('drivables/JourneyContent.cpp')
	assert '\niLoadedJourneys=4\n' in (ROOT / 'config/DrivablesTraffic.ini').read_text(encoding='utf-8')
	#the two encounters share one rider pool in the plugin, the couriers have their own
	import json

	def records(group):
		for record in group.get('records', []):
			yield record
			for child in record.get('children', []):
				yield from records(child)
		for child in group.get('groups', []):
			yield from records(child)
	pools = {}
	for group in json.loads((ROOT / 'tools/esp_manifest.json').read_text(encoding='utf-8'))['groups']:
		for record in records(group):
			if record.get('signature') != 'SCPT':
				continue
			for sub in record['subrecords']:
				if sub['type'] == 'SCTX':
					text = sub.get('text') or bytes.fromhex(sub.get('hex', '')).decode('latin1')
					found = re.search(r'set rDrivers to (\w+)', text)
					if found:
						pools[record.get('editor_id')] = found.group(1)
	assert pools['DrvTrafficEncounterScript'] == pools['DrvBicycleJourneyScript'] != pools['DrvMojaveExpressJourneyScript'], pools
	print('trip hand-over: the offer, the journey that takes it, the shared books and the limits passed')


if __name__ == '__main__':
	main()
