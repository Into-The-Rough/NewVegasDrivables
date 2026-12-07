"""A traffic ride's mount, rider and crew are retained where they are spawned, before anything can let the engine destroy them."""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def between(text, first, wanted, last, what):
	start = text.index(first)
	end = text.index(last, start)
	at = text.find(wanted, start, end)
	assert at >= 0, f'{what}: {wanted} must sit between {first} and {last}'


def main():
	traffic = (ROOT / 'drivables/Traffic.cpp').read_text(encoding='utf-8', errors='replace')
	#the engine's process level update destroys a nonpersistent actor whose cell unloads, the retirement queue never sees it
	between(traffic, 'ForgetRecycledID(veh->refID);', 'RetainForRetirement(veh);', 'OneBody::EnsureHull(veh)', 'traffic mount')
	#one call covers a rider traffic spawned and one an encounter handed it
	between(traffic, 'bool started = StartRide(request, &error);', 'RetainForRetirement(driver);\n\t\t\tTrafficCar car{veh->refID, driverID', 's_cars.push_back(car);', 'traffic rider')
	between(traffic, 'bool BorrowRide(', 'RetainForRetirement(spawned);', 'RideBoarding::PlaceDriver(driver, veh);', 'borrowed ride rider')
	crews = (ROOT / 'drivables/RideCrews.cpp').read_text(encoding='utf-8', errors='replace')
	between(crews, 'static void SpawnOne(Record& r)', 'RetainForRetirement((TESObjectREFR*)LookupForm(actor));', 'bool Order(', 'traffic crew')
	rigs = (ROOT / 'drivables/TowedRigs.cpp').read_text(encoding='utf-8', errors='replace')
	between(rigs, 'Traffic::ForgetRecycledID(id);', 'RetainForRetirement(trailer);', 'MoveToRefRaw(trailer', 'traffic trailer')
	patrol = (ROOT / 'drivables/PatrolRoads.cpp').read_text(encoding='utf-8', errors='replace')
	between(patrol, 'if (ArcPilot::Enabled())', 'TrafficLeftovers::NoteBlocking(report.askOn);', 'PatrolDetour::Ask(', 'patrol pilot ask blocker')
	between(patrol, 'if (ArcPilot::Enabled())', 'TrafficLeftovers::NoteBlocking(report.blocker);', 'if (report.clear)', 'patrol pilot stuck blocker')
	retirement = (ROOT / 'drivables/SpawnRetirement.cpp').read_text(encoding='utf-8', errors='replace')
	assert 'ThisCall<void>(kSetRefPersists, ref, true);' in retirement, 'retaining makes the ref persistent'
	assert '!ref->IsActor()' not in retirement[retirement.index('void RetainForRetirement'):retirement.index('static void DisableRetiringActor')], 'non-actor traffic vehicles stay persistent until deletion'
	print('traffic spawn retention: vehicle, trailer, rider and crew are retained at spawn, and patrol pilot notes blockers')


if __name__ == '__main__':
	main()
