"""An ai pilot holding where it arrived, or standing at a route stop, sets its craft down: it sinks all the way, slower
over its last metres, the flight planner rests it, and it lifts clear of the ground before it flies on. A flight that
is not landing keeps its height rules. A pilot on a parked craft takes off: its climb command is the climb key, the
rotors spool from idle to flight on it, and it does not move off until it has lifted clear."""
from pathlib import Path
from tempfile import TemporaryDirectory
import os
import re
import subprocess

root = Path(__file__).resolve().parents[1]


def flat(path):
    return re.sub(r'\s+', ' ', (root / path).read_text())


fixture = r'''
#include "drivables/AiAltitude.h"
#include "dynamics/RotorDynamics.h"
#include <cassert>
#include <cmath>
using namespace Drivables::AiAltitude;

//the command the pilot settles on at this height over the ground
static float Settled(Input in)
{
	float command = 0;
	in.dt = 1 / 60.0f;
	for (int i = 0; i < 600; i++) Command(command, in);
	return command;
}

int main()
{
	Input cruise;
	cruise.groundValid = true;
	cruise.groundZ = 1000;
	cruise.minGap = 300;
	cruise.cruiseGap = 900;
	cruise.climbRate = 12;

	//a flight holds its cruise gap and never sinks under its floor
	cruise.z = 1900;
	assert(Settled(cruise) == 0);
	cruise.z = 1200;
	assert(Settled(cruise) > 9.0f);
	cruise.z = 4000;
	assert(std::fabs(Settled(cruise) + 9.0f) < 0.01f);

	//a landing sinks from height at the descent rate, slows over its last metres and stops commanding on the ground
	Input land = cruise;
	land.land = true;
	land.z = 4000;
	assert(std::fabs(Settled(land) + 9.0f) < 0.01f);
	land.z = 1000 + 6 * 70;
	float flare = Settled(land);
	assert(flare < -2.5f && flare > -6.5f);
	land.z = 1000 + 70;
	float low = Settled(land);
	assert(low < -2.5f && low > flare);
	land.z = 1000;
	assert(std::fabs(Settled(land) + 2.5f) < 0.01f);

	//with no ground seen under it a landing keeps sinking, a flight holds where it is
	land.groundValid = false;
	land.z = 4000;
	assert(Settled(land) < -8.0f);
	cruise.groundValid = false;
	assert(Settled(cruise) == 0);

	//a target's height never keeps a landing up
	land.groundValid = true;
	land.targetValid = true;
	land.targetZ = 5000;
	land.z = 3000;
	assert(Settled(land) < -8.0f);

	//a parked craft: the pilot's command climbs, the idling rotors spool to flight on it, never without it
	Input parked = cruise;
	parked.groundValid = true;
	parked.z = 1000 + 32;
	parked.dt = 1 / 60.0f;
	RotorDynamics::State rotor, unasked;
	rotor.speed = unasked.speed = RotorDynamics::kIdleSpeed;
	float command = 0;
	float flightAt = -1;
	for (int i = 0; i < 600; i++) {
		Command(command, parked);
		RotorDynamics::Input keys;
		keys.motor = true;
		keys.climb = Climbs(command);
		RotorDynamics::Update(rotor, keys, parked.dt);
		keys.climb = false;
		RotorDynamics::Update(unasked, keys, parked.dt);
		if (rotor.flight && flightAt < 0) flightAt = i * parked.dt;
		//on its gear it stays put, whatever height it thinks it has
		assert(Grounded(false, false, !rotor.flight, true, 32, parked.minGap) == !rotor.flight);
	}
	assert(flightAt > 1.0f && flightAt < 4.0f);
	assert(!unasked.flight && unasked.speed == RotorDynamics::kIdleSpeed);
	assert(!Climbs(0) && !Sinks(0) && Sinks(-2.5f) && !Climbs(-2.5f));

	//lifted off, it holds still until it is clear of the ground, then stays released
	assert(Grounded(true, false, false, true, 100, 300));
	assert(!Grounded(true, false, false, true, 300, 300));
	assert(!Grounded(false, false, false, true, 100, 300));
	assert(!Grounded(true, false, false, false, 0, 300));
	//a landing grounds it from any height
	assert(Grounded(false, true, false, true, 2000, 300));
	return 0;
}
'''

with TemporaryDirectory() as tmp:
    path = Path(tmp) / 'landing.cpp'
    binary = Path(tmp) / 'landing'
    path.write_text(fixture)
    subprocess.run([os.environ.get('CXX', 'g++'), '-std=c++17', '-Wall', '-I', str(root), str(path),
                    str(root / 'drivables/AiAltitude.cpp'), '-o', str(binary)], check=True)
    subprocess.run([str(binary)], check=True)

air = flat('drivables/AirCombat.cpp')
assert 'in.land = !target && (nav.mode == kNav_Hold || nav.route.standing);' in air
assert air.index('in.land = !target') < air.index('AiAltitude::Command(s_cur->hoverVertCmd, in);')
assert 'if (s_cur->flight.landing == FlightPlanner::kLandingRest) s_cur->hoverVertCmd = 0;' in air
assert 'bool rotorsIdle = UsesRotorcraftPresentation(s_cfg) && !Rotorcraft::Get(veh->refID).flight;' in air
hold = air[air.index('st.landed = grounded;'):]
assert hold.index('} else if (grounded) {') < hold.index('actions.brake = 1.0f;') < hold.index('nav.route.stuckTime = 0;')

drive = flat('Drivables.cpp')
keys = drive[drive.index("//an ai pilot's altitude command stands in for the keys"):]
keys = keys[:keys.index('if (ascending) {')]
assert 'bool aiPilot = s_aiDriving && IsVtolAircraft(s_cfg) && s_cfgGlobal.aiAirCombat;' in keys
assert 'bool ascending = aiPilot ? AiAltitude::Climbs(s_hoverVertCmd)' in keys
assert 'aiPilot ? AiAltitude::Sinks(s_hoverVertCmd)' in keys
assert 's_cur->hoverClimbRequested = ascending;' in keys
#the player's key spool never bleeds the pilot's command away
assert 'if (!aiPilot) { s_hoverVertCmd += (vertTarget - s_hoverVertCmd) * vertK;' in keys
assert drive.index('AirCombat::Update(veh, s_actions, dt);') < drive.index("//an ai pilot's altitude command stands in for the keys")
#a pilot with nowhere to go has no road or ground under it to steer by: its wander is ranged about where it began
navigation = flat('drivables/RideNavigation.cpp')
assert 'if (state.mode == kNav_Wander && !huntRoutes && IsVtolAircraft(config)) in.homeRange = kAirWanderRange;' in navigation
assert 'constexpr float kAirWanderRange = 6000.0f;' in navigation
steer = flat('dynamics/WanderSteer.h')
assert steer.index('else if (in.destValid) { target = destBearing;') < steer.index('else if (s.homing) {') < steer.index('else if (haveRoad || s.rejoining) {')
print('PASS an ai pilot lands where it holds, takes off from parked on its own command, lifts clear before it flies on and wanders within a range of where it began')
