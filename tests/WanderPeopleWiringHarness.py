"""Wandering and following yield to people; pursuit retains its separate behaviour."""
from pathlib import Path
import re

root = Path(__file__).resolve().parents[1]


def block(source, marker):
    start = source.index(marker)
    brace = source.index('{', start)
    depth, end = 1, brace + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


navigation = block((root / 'drivables/RideNavigation.cpp').read_text(), 'DriveActions Controls(')
wander = navigation[navigation.index('else if (huntRoutes || state.mode == kNav_Wander'):]
wander = wander[:wander.index('WanderSteer::Command wc = WanderSteer::Step(state.wander, in);')]
#folded after the vehicle feelers and before the wander step, for cars, bicycles and horses alike
assert navigation.count('WanderPeople::Fold(') == 1 and 'WanderPeople::Fold(in, veh, nose,' in wander
assert wander.index('RideNavigationAccess::VisitObstacles(') < wander.index('WanderPeople::Fold(')
assert 'livingMount' not in wander[wander.index('WanderPeople::Fold('):]
follow = navigation[navigation.index('if (companionFollow ||'):navigation.index('else if (state.chaseTargetID && huntSeen) {')]
chase = navigation[navigation.index('else if (state.chaseTargetID && huntSeen) {'):navigation.index('else if (huntRoutes || state.mode == kNav_Wander')]
assert 'WanderPeople::Following(' in follow and 'WanderPeople' not in chase
assert 'FormationPeople::GiveWay(' in follow and 'cmd.pace = followCommand.pace;' in follow

people = (root / 'drivables/WanderPeople.cpp').read_text()
fold = block(people, 'void Fold(')
#riders float above their seats, passengers sit in them, vehicles have their own feelers
for rule in ('IsRegisteredVehicleActor(actor)', 'IsCombatSurrogate(id)', 'SeatOccupancy::IsSeatedOccupant(id)',
             'RideVehicleForDriver(id)'):
    assert rule in fold
assert '!GetPlayerVehicle()' in fold and 'highActors' in fold
on_foot = block(people, 'static bool OnFoot(')
assert '!actor->GetDead()' in on_foot and 'actor != (Actor*)ride' in on_foot
assert 'WanderSteer::FoldPerson(in, dx * s + dy * c, dx * c - dy * s, nose, tail, halfWidth);' in block(people, 'static void Consider(')
#the ride's own length both ways: feelers start at the nose, a back off is measured from the tail
assert 'WanderPeople::Fold(in, veh, nose, EffectiveDynamicsRearDistance(config),' in wander
#a person holding the ride is waited for and gone round, logged apart from a wedge
assert 'state.wander.goRounds > goRoundsBefore' in navigation
steer = (root / 'dynamics/WanderSteer.h').read_text()
step = block(steer, 'inline Command Step(State& s, const Inputs& in)')
assert 'in.personAheadFrac' in step and 'in.personBehind > kObstacleStandoff' in step
assert step.index('bool personHolds = personNearest && obstacleBound && !cliffC;') < step.index('s.stuckTime += in.dt;')
assert 'in.personBehind > kObstacleStandoff' in block(steer, 'inline void Escape(State& s, const Inputs& in, float side)')
assert 'WanderSteer.h' in (root / 'tests/WanderSteerHarness.cpp').read_text()
assert 'WanderPeople.cpp' in (root / 'DrivablesNVSE.vcxproj').read_text()
feel = re.sub(r'\s+', '', (root / 'drivables/RideNavigation.cpp').read_text())
assert '{&frac,&actorID,nullptr,nullptr,nullptr,&normal,nullptr,&support}' in feel, 'a wander feeler reads the struck face'
assert 'boolground=hit&&!actorID&&support&&up>=kFeelerGround;' in feel and 'obstacleFrac=(hit&&!ground&&(!actorID||vehicleActor))?frac:1.0f;' in feel, \
	'rising ground a ride can climb is not a wall'
print('PASS wandering and formation following see people, feelers ride up walkable ground; pursuit remains separate')
