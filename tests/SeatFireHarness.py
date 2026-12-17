"""Passengers firing from their seats: the pure rules (seat frame, arcs, crew volumes, sight refusals, target order,
reach, firing rhythm, the gun out and away, a body held dead in its seat) compiled and run, then the runtime wiring:
one authority over the gun, the shared fire recipe, the corpse hold and its contact refusal, the stagger exit skipping
the dead, the switch."""
import os
import re
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def squash(text):
	return re.sub(r'\s+', '', text)


def read(path):
	return (ROOT / path).read_text(encoding='utf-8-sig')


def block(source, signature):
	start = source.index(signature)
	brace = source.index('{', start)
	end, depth = brace + 1, 1
	while depth:
		depth += (source[end] == '{') - (source[end] == '}')
		end += 1
	return source[start:end]


def pure(tmp):
	for mode, flags in [('release', ['-O2']), ('sanitizers', ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer'])]:
		binary = Path(tmp) / f'seat-fire-{mode}'
		subprocess.run([os.environ.get('CXX', 'g++'), '-std=c++17', '-Wall', '-Wextra', '-Werror', '-I', str(ROOT), *flags,
			str(ROOT / 'tests/SeatFireHarness.cpp'), '-o', str(binary)], check=True)
		subprocess.run([str(binary)], check=True)


def wiring():
	body = squash(read('drivables/SeatedBody.cpp'))
	update = squash(block(read('drivables/SeatedBody.cpp'), 'void Update(Pose& pose, Actor* actor, TESObjectREFR* vehicle'))
	assert update.index('HoldArms(pose,actor,dt);') < update.index('MaintainIdle(pose,actor,HasExposedRider(session.cfg),dt);'), \
		'the gun and life state are settled before the seat clip is kept'
	idle = squash(block(read('drivables/SeatedBody.cpp'), 'static void MaintainIdle(Pose& pose'))
	assert 'boolwanted=pose.player?process->GetWantsWeaponOut():pose.armsManaged&&pose.armsWanted;' in idle
	assert 'if(process->GetWantsWeaponOut()!=wanted){autobefore=RideContinuation::Capture(actor);actor->SetWantsWeaponOut(wanted);if(!RideContinuation::Current(before))return;}' in idle
	assert 'boolchanging=process->GetWantsWeaponOut()!=wanted||process->IsWeaponOut()!=wanted;' in idle
	assert 'if(!exposedRider&&(pose.seatPart.laid?gun||pose.player:changing)){' in idle, \
		'the seat clip steps aside for a draw or holster, and for the whole time the gun is up once the seat part holds the body'
	arms = squash(block(read('drivables/SeatedBody.cpp'), 'static void HoldArms(Pose& pose'))
	assert 'if(settled&&actor->lifeState==Actor::kLifeState_Alive){SetLifeState(actor,Actor::kLifeState_Restrained);' in arms
	assert 'elseif(!settled&&pose.lifeApplied&&actor->lifeState==Actor::kLifeState_Restrained){SetLifeState(actor,Actor::kLifeState_Alive);' in arms
	assert 'actor->StopCombat(nullptr);' in arms and '!actor->isInCombat||pose.combatRetry>0)return;' in arms and 'GivesUp(arms,pose.armsClock)' in arms
	suspend = squash(block(read('drivables/SeatedBody.cpp'), 'void Suspend(Pose& pose, Actor* actor)'))
	assert 'if(pose.lifeApplied&&restrained)SetLifeState(actor,Actor::kLifeState_Alive);' in suspend
	end = squash(block(read('drivables/SeatedBody.cpp'), 'void End(Pose& pose, Actor* actor, bool living'))
	assert 'Suspend(pose,living?actor:nullptr);' in end, 'a living body leaves its seat alive'
	assert 'kAddr_SetLifeState' in body

	seats = read('drivables/SeatOccupancy.cpp')
	passenger = squash(block(seats, 'static void UpdatePassenger(PassengerState& state, float dt)'))
	assert passenger.index('if(body&&actor&&SaveLoadWindowOpen())return;') \
		< passenger.index('if(body&&actor&&state.kind!=kPlayer&&(actor->GetDead()||down)&&HoldCorpse(state,actor,vehicle,session,dt))return;') \
		< passenger.index('ReleasePassenger(state,body,true,why);'), 'a body killed or put down in its seat is held before it is released'
	assert 'booldown=body&&Down(actor);' in passenger
	assert passenger.index('if(body&&state.corpse&&Standing(actor)&&!SaveLoadWindowOpen()){') \
		< passenger.index('ReleasePassenger(state,true,true,"cameroundinitsseat");') \
		< passenger.index('if(!actor||actor->GetDead()||down||'), 'one that comes round in its seat steps out beside its ride'
	down = squash(block(seats, 'static bool Down(const Actor* actor)'))
	assert 'actor->lifeState==Actor::kLifeState_Unconscious||actor->lifeState==kLifeStateEssentialDown' in down
	assert 'constexprUInt32kLifeStateEssentialDown=6;' in squash(seats)
	assert '!actor->GetDead()&&!Down(actor)' in squash(block(seats, 'static bool Standing(Actor* actor)'))
	hold = squash(block(seats, 'static bool HoldCorpse(PassengerState& state'))
	assert 'SeatedCorpse::Step(actor,vehicle,state.seatYawOffset,dt)!=SeatFirePolicy::Corpse::Leave' in hold
	release = squash(block(seats, 'static void ReleaseBodyOccupant(PassengerState& state'))
	assert release.index('SeatedCorpse::Release(state.refID') < release.index('SeatedBody::End(body,actor,living,reason);')
	assert 'if(!finalRelease&&actor&&!living&&state.corpse){finalRelease=true;' in release, 'a held corpse is left beside the ride for a save'
	assert 'boolliving=Standing(actor);' in release, 'a body down in its seat leaves it the way a dead one does'
	assert 'elseif(state.kind!=kPlayer)ReleaseOccupantBody(actor,vehicle,exit);' in release
	assert release.index('SeatedBody::Suspend(body,living?actor:nullptr);') < release.index('body.guard.BeforeSave(true);')
	present = squash(block(seats, 'static void PresentBodyOccupant(PassengerState& state)'))
	assert 'Actor*actor=!state.corpse?body.guard.Resolve():SeatedCorpse::Holding(state.refID)?nullptr:body.guard.OwnedActor();' in present
	assert 'BodyOf(state).armsManaged=kind!=kPlayer&&SeatFire::Enabled();' in squash(seats)
	crew = squash(block(seats, 'UInt32 Crew(UInt32 vehicleID, UInt32 seat)'))
	assert 'state.corpse' in crew and '!actor->GetDead()' in crew

	exit_ = squash(read('drivables/RideExit.cpp'))
	assert 'unsignedAboard(){returnSeatOccupancy::CrewCount(s_vehRefID);}' in exit_
	assert 'UInt32actor=SeatOccupancy::Crew(vehicle,seat);' in exit_

	havok = squash(block(read('drivables/HavokPhysics.cpp'), 'static void __fastcall HkContactAdded('))
	assert '||SeatedCorpse::IgnorePair(*(consthkCdBody**)(ev+0x00),*(consthkCdBody**)(ev+0x04));' in havok
	assert havok.index('SeatedCorpse::IgnorePair') < havok.index('PedestrianImpact::Capture'), 'a held corpse is no pedestrian to the hull'

	drivables = squash(read('Drivables.cpp'))
	loop = drivables[drivables.index('for(UInt32ai=0;ai<kMaxAiSessions;ai++){if(!s_aiSessions[ai].driving)continue;BankScopescope(&s_aiSessions[ai]);UpdateDriving(dt);'):]
	loop = loop[:loop.index('AiRiderThrow::Flush();')]
	assert loop.index('DriveBy::UpdateForSession') < loop.index(
		'if(s_cur->driving&&s_aiDriving)SeatFire::UpdateForSession(ResolveVehicleRef(),s_aiNpc.RefID()?s_aiNpc.Resolve():nullptr,dt);')
	player = drivables[drivables.index('performance.Next(HordePerformance::UpdatePhase::PlayerDriving);'):]
	player = player[:player.index('performance.Next(HordePerformance::UpdatePhase::Finish);')]
	assert player.index('UpdateDriving(dt);') < player.index(
		'if(s_driving)SeatFire::UpdateForSession(ResolveVehicleRef(),PlayerCharacter::GetSingleton(),dt);'), \
		'the player\'s ride fires its seated companions after its own pass, the player is its driver'
	assert drivables.index('SeatedCorpse::Reset();SeatOccupancy::OnWorldReset();') > 0
	assert 'DriveBy::Reset();SeatFire::Reset();' in drivables and 'DriveBy::Init();SeatFire::Init();' in drivables

	fire = squash(read('drivables/WeaponFire.cpp'))
	assert fire.count('0x523150)(weap,shooter);') == 1 and 'HorseGunfire::Queue(gunfireActorID,gunfireWeaponID,gunfireGeneration);' in fire
	assert fire.index('0x523150)(weap,shooter);') < fire.index('HorseGunfire::Queue') < fire.index('if(options.fired)options.fired(options.firedWeaponID);')
	assert 'RaceWeapons::Blocked(shooter)' in fire
	for path in ['drivables/DriveBy.cpp', 'drivables/VehicleCombat.cpp', 'drivables/SeatFire.cpp']:
		source = squash(read(path))
		assert '))0x523150)(' not in source, f'{path} fires through its own copy of the recipe'
		assert 'WeaponFire::Fire(' in source
	seat_fire = squash(read('drivables/SeatFire.cpp'))
	assert 'options.spare=true;' in seat_fire and 'minSpread' not in seat_fire, 'a passenger fires with the gun\'s own spread'
	assert 'Hostility::Attacks(shooter->refID' in seat_fire
	assert 'SceneQueries::RayRequestrequest{from,to,ride.filter,false,ride.vehicleID,shooter->refID,false};' in seat_fire
	assert 'Crossed(localEye,localAim,others,count)>=0' in seat_fire
	shoot = squash(block(read('drivables/SeatFire.cpp'), 'static bool Shoot(const Ride& ride, Shooter& s'))
	assert shoot.index('if(!WindowFor(ride,s,eye,aim.point,window,through))returntrue;') \
		< shoot.index('NiVector3spawn=travels?ClearOfHull(ride,start,dir):start;') \
		< shoot.index('Struckstruck=SightLine(ride,shooter,start,aim.point,s.targetID,aim.rideID);') \
		< shoot.index('if(window==Window::Smash){') < shoot.index('WeaponFire::Fire(shooter,weap,&spawn,&dir,options);'), \
		'the seat sees out of its own ride, the round leaves on that line and its own pane breaks just before the first round'
	assert 'NiVector3start={from.x+dir.x*along,from.y+dir.y*along,from.z+dir.z*along};' in shoot
	smash = squash(block(read('drivables/SeatFire.cpp'), 'static bool Smash(const Ride& ride, Shooter& s'))
	assert smash.index('ShatterGlassPanel(ride.vehicle,bit,') < smash.index('current=RideContinuation::Current(token)') \
		< smash.index('boolgone=(VehicleGlassState(ride.vehicleID)&bit)!=0;'), 'the pane is read back once the shatter returns'
	look = squash(block(read('drivables/SeatFire.cpp'), 'static bool Look(const Ride& ride, Shooter& s'))
	assert look.index('if(!WindowFor(ride,s,eye,aims[i].point,window,range)){s.look=0;returntrue;}') < look.index('Struckstruck=SightLine('), \
		'a target the seat cannot see out to is never taken'
	window = squash(block(read('drivables/SeatFire.cpp'), 'static bool WindowFor(const Ride& ride, Shooter& s'))
	assert 'if(!s.surveyed||s.surveyKey!=key||!Reuse(eye,dir,s.surveyEye,s.surveyDir)){' in window
	assert 'window=Through(s.seen.shell,range,ride.glassBreaks);' in window
	assert 'ride.glassBreaks=bank&&bank->cfg.glassShatter;' in seat_fire
	sight = squash(read('drivables/SeatSight.cpp'))
	assert 'pick.observeCull=true;' in sight and 'pick.intersectType=NiPick::INTERSECT_TRIANGLE;' in sight, \
		'a lost pane or door is hidden and so no part of the ride'
	assert 'if(s_surveys>=kSurveysPerFrame)returnfalse;' in sight
	assert 'UInt32shell=VehicleGlassState(vehicle->refID)|(UInt32)MissingDoorMask(vehicle->refID)<<8;' in sight
	assert 'return(UInt64)(UInt32)GetVehicleNode(vehicle)<<32|shell;' in sight, 'a rebuilt model is surveyed again'
	assert 'SeatSight::Reset();' in squash(block(read('drivables/SeatFire.cpp'), 'void Reset()'))
	assert 'InArc(info.seatY,info.seatYaw,dirLocal)!=Arc::Inside' in seat_fire
	assert 'constexprUInt32kShooters=(kMaxAiSessions+1)*kPassengerCapacity;' in seat_fire, 'the player\'s ride has its own shooters'
	member = squash(block(read('drivables/SeatFire.cpp'), 'static bool Member(const Ride& ride, UInt32 refID)'))
	assert 'if(ride.driver&&ride.driver->refID==refID)returntrue;' in member, 'the driver is crew whether or not its seat resolves'
	attacks = squash(block(read('drivables/SeatFire.cpp'), 'static bool AttacksRide(const Ride& ride, Actor* actor)'))
	assert 'returnCombatSurrogateHull(aim->refID)==ride.vehicleID;' in attacks, 'an actor fighting the ride\'s surrogate attacks the ride'
	struck = squash(block(read('drivables/SeatFire.cpp'), 'static Struck StruckBy(const Ride& ride'))
	assert struck.index('boolplayerSide=PlayerSide::Holds(shooter);') < struck.index('if(playerSide&&PlayerSide::Holds((Actor*)owner))returnStruck::Friendly;') \
		< struck.index('Hostility::Attacks(shooter->refID,owner->refID)'), 'the player\'s side is never shot through by its own'
	assert 'if(playerSide&&PlayerSide::Holds(rider))returnStruck::FriendlyRide;' in struck
	assert look.index('boolplayerSide=PlayerSide::Holds(shooter);') < look.index('if(playerSide&&PlayerSide::Holds(actor))continue;') \
		< look.index('Hostility::Attacks(shooter->refID,best[i].id)'), 'the player\'s side is never a target of its own'
	update = squash(block(read('drivables/SeatFire.cpp'), 'static bool UpdateSeat(const Ride& ride, UInt32 seat'))
	assert 'info.body&&info.visible&&!info.dead&&!info.suspended' in update, 'a body fires only once its seat shows it'
	surrogate = squash(block(read('drivables/VehicleCombat.cpp'), 'UInt32 CombatSurrogateHull(UInt32 refID)'))
	assert 'entry.phase!=Phase::Empty&&entry.actor.pointer==(uintptr_t)actor&&ResolveIdentity(entry.actor)==actor)returnentry.hull.id;' in surrogate
	refuse = squash(block(read('drivables/SeatFire.cpp'), 'static void Refuse(Shooter& s, Refusal refusal)'))
	assert refuse.startswith('staticvoidRefuse(Shooter&s,Refusalrefusal){if(s.cooldown<kHoldRetry)s.cooldown=kHoldRetry;'), \
		'a refused shot waits before its next ray'
	assert 'refusal==Refusal::NoGun' in refuse, 'a seat with no gun says so once'

	project = read('DrivablesNVSE.vcxproj')
	for name in ['SeatFire.cpp', 'SeatSight.cpp', 'SeatedCorpse.cpp', 'WeaponFire.cpp']:
		assert f'<ClCompile Include="drivables\\{name}" />' in project
	for name in ['SeatFire.h', 'SeatFirePolicy.h', 'SeatSight.h', 'SeatedCorpse.h', 'WeaponFire.h']:
		assert f'<ClInclude Include="drivables\\{name}" />' in project
	ini = read('config/DrivablesDriveBy.ini')
	assert '[SeatFire]' in ini and re.search(r'^bSeatFire=1\s*$', ini, re.M)
	assert 'GetPrivateProfileIntA("SeatFire","bSeatFire",1,path)' in seat_fire


def main():
	with tempfile.TemporaryDirectory(prefix='seat-fire-') as tmp:
		pure(tmp)
	wiring()
	print('seat fire: pure rules and runtime wiring passed')


if __name__ == '__main__':
	main()
