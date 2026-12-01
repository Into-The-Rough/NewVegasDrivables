#!/usr/bin/env python3
"""A ride's crew: its size against the seats a real body can hold, the budgets it does not draw on, one get-out rule for
every reason the driver leaves the seat, the boarding rule when the ride sets off again, and the crew saved with a ride
that resumes after a load or retired with one that does not."""
import re
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]

FIXTURE = r'''
#include "drivables/RideCrewsPolicy.h"
#include <cmath>
#include <cstdio>

using namespace Drivables::RideCrewsPolicy;

static int failures = 0;

static void Check(bool ok, const char* name)
{
	std::printf("%s %s\n", ok ? "PASS" : "FAIL", name);
	if (!ok) failures++;
}

int main()
{
	Check(CrewSize(3, 3) == 3, "a jeep with three free seats takes a crew of three");
	Check(CrewSize(3, 1) == 1, "a crew never outnumbers the seats a real body can hold");
	Check(CrewSize(2, 0) == 0, "a lead that seats nobody rides without a crew");
	Check(CrewSize(0, 3) == 0 && CrewSize(-1, 3) == 0, "no passengers asked, none spawned");
	Check(SessionsHeld(1, 3) == 1 && SessionsHeld(4, 0) == 4, "passengers hold no ai session and no rider budget");

	Member m;
	m.resolved = true;
	m.loaded = true;
	m.distance = 300;
	Check(Boarding(m) == Board::Seat, "a crew member standing watch by its ride is seated when it sets off");
	m.seated = true;
	Check(Boarding(m) == Board::Keep, "a crew member still in its seat keeps it");
	m.seated = false;
	m.distance = kReach + 1;
	Check(Boarding(m) == Board::LeaveBehind, "a crew member out of reach is left behind");
	m.distance = NAN;
	Check(Boarding(m) == Board::LeaveBehind, "an unmeasurable distance never seats anyone");
	m.distance = 300;
	m.down = true;
	Check(Boarding(m) == Board::Wait, "a knocked down crew member waits for the next set off");
	m.down = false;
	m.loaded = false;
	Check(Boarding(m) == Board::Wait, "a crew member whose body has not streamed in waits");
	m.loaded = true;
	m.elsewhere = true;
	Check(Boarding(m) == Board::LeaveBehind, "a crew member driving or seated in another ride is left to it");
	m.elsewhere = false;
	m.dead = true;
	Check(Boarding(m) == Board::Drop, "a dead crew member is no longer crew");
	Member gone;
	Check(Boarding(gone) == Board::Drop, "a deleted or recycled crew member is no longer crew");

	Check(SpawnDue(true, 2, false, true), "a live ride spawns its next crew member");
	Check(!SpawnDue(false, 2, false, true), "a ride waiting to start spawns nobody");
	Check(!SpawnDue(true, 2, true, true), "one crew spawn a frame");
	Check(!SpawnDue(true, 0, false, true), "a full crew spawns nobody");
	Check(!SpawnDue(true, 1, false, false), "a full seat table spawns nobody");
	return failures ? 1 : 0;
}
'''


def flat(path):
	return re.sub(r"\s+", " ", (ROOT / path).read_text(encoding="utf-8"))


def body(text, signature):
	start = text.index(signature)
	depth = 0
	for pos in range(text.index("{", start), len(text)):
		depth += (text[pos] == "{") - (text[pos] == "}")
		if not depth:
			return text[start:pos + 1]
	raise AssertionError(signature)


def production():
	crews = flat("drivables/RideCrews.cpp")
	#a ride pulling up lets its crew out a seat at a time, the session close releases anyone still aboard
	drivables = flat("Drivables.cpp")
	closed = body(drivables, "static void AiSessionClosed() {")
	assert 'SeatOccupancy::ReleaseVehicle(s_vehRefID, true, "ride ended");' in closed
	assert closed.index("SeatOccupancy::ReleaseVehicle") < closed.index("AiNpcEnd(true);")
	assert 'SeatOccupancy::ReleaseVehicle(veh->refID, true, disabled ? "driver disabled" : "driver lost");' in drivables
	assert "RideCrews::Update(dt);" in drivables and "RideCrews::Reset();" in drivables
	#the ride setting off again is the one place the crew gets back in
	update = body(crews, "void Update(float) {")
	assert "if (!r.live) { r.live = true; Board(r);" in update
	assert "RideCrewsPolicy::Boarding(m)" in crews and "NpcPassengers::Seat(vehicle, actor, seat + 1, &error)" in crews
	assert "NpcPassengers::Spawn(vehicle, pool, 0, orders, &seat, &error)" in crews, "a crew spawns through the one seating path"
	assert "RideCrewsPolicy::SpawnDue(!stopping," in crews, "a ride pulling up seats nobody new"
	stop = flat("drivables/RideExit.cpp")
	assert "return SeatOccupancy::ReleaseSeat(vehicle, seat," in stop, "the stop releases one seat at a time"
	#traffic retires the crew with its ride wherever it lets the ride go, and saves it as a retiree
	traffic = flat("drivables/Traffic.cpp")
	tracked = body(traffic, "static void UpdateTracked(PlayerCharacter* pc) {")
	assert tracked.count("RideCrews::Leave(car.vehID") == 4, "every place traffic lets a ride go leaves its crew"
	assert "RideCrews::Order(veh->refID, options->passengers->refID" in traffic
	save = body(traffic, "void Save(NVSESerializationInterface* ser) {")
	assert "if (!car.borrowed) live.push_back({car.vehID, TrafficLeftovers::kRetiree, 1, now, car.driverID});" in save
	assert "RideCrews::Members(car.vehID, crew)" in save and "TrafficLeftovers::kRetiree, 0, now, car.vehID" in save
	assert "else ReleaseMember(id, identity);" in body(crews, "static void Drop(Record& r, UInt32 seat, const char* why, bool leftover) {")
	assert "ReleaseMembers(copy);" in body(crews, "void Forget(UInt32 refID) {")
	assert "ReleaseMembers(copy);" in update
	assert "TrafficLeftovers::Add(actor, TrafficLeftovers::kLeftover, false, ride);" in body(crews, "static void SpawnOne(Record& r) {")
	assert "RideCrews::Forget(refID);" in body(traffic, "void ForgetRecycledID(UInt32 refID) {")
	#a ride that resumes after a load brings its crew, from record version 3 on
	requests = flat("drivables/RideRequests.cpp")
	assert int(re.search(r"constexpr UInt32 kRideRecordVersion = (\d+);", requests).group(1)) >= 3
	assert "ser->OpenRecord('DRVR', kRideRecordVersion)" in requests and "RideCrews::Members(r.vehID, r.crew)" in requests
	assert "if (version >= 3)" in requests and "RideCrews::Restore(r.vehID, r.crew);" in requests
	#a halted crew stands watch beside its ride as the driver does
	halts = flat("drivables/PatrolHalts.cpp")
	assert "RideCrews::Members(m.vehicle, crew)" in halts and "JourneyPackages::Pool::Walk" in halts
	#only road groups take a crew, never more than the lead can seat
	encounters = flat("drivables/Encounters.cpp")
	assert '"rPassengers", "iPassengers"' in encounters
	assert "RideCrewsPolicy::CrewSize(" in encounters and "NpcPassengers::Seats(*" in encounters
	#the budgets count rides: no crew term in the census or the session budget
	assert "Crew" not in body(traffic, "static Census Count() {") and "Crew" not in body(traffic, "bool SessionBudget(UInt32 riders) {")
	print("PASS production wiring: a staggered get-out and one release on close, one boarding place, traffic retirement, resumed crews, halts, road groups")


def main():
	production()
	with tempfile.TemporaryDirectory() as work:
		cpp = Path(work) / "ride_crews.cpp"
		exe = Path(work) / "ride_crews"
		cpp.write_text(FIXTURE)
		subprocess.run(["g++", "-std=c++17", "-fsanitize=address,undefined", "-g", "-I", str(ROOT), str(cpp),
			"-o", str(exe)], check=True)
		subprocess.run([str(exe)], check=True)


if __name__ == "__main__":
	main()
