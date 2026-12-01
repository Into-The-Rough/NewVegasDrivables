#!/usr/bin/env python3

from pathlib import Path
from TransitionFixtureSchema import legacy_transition_schema
import argparse
import re

root = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser()
parser.add_argument('--core', type=Path, default=root / 'Drivables.cpp')
core = legacy_transition_schema(parser.parse_args().core.read_text())
manager = (root / "drivables/CompanionMounts.cpp").read_text()
horse_mount = (root / "drivables/HorseMount.cpp").read_text()
tethers = (root / "drivables/HorseTethers.cpp").read_text()


def block(source: str, signature: str) -> str:
    start = source.index(signature)
    brace = source.index("{", start)
    end, depth = brace + 1, 1
    while depth:
        depth += (source[end] == "{") - (source[end] == "}")
        end += 1
    return source[start:end]


start_mount = block(core, "static void StartLivingMount(")
stop_mount = block(core, "static void StopLivingMount(")
update = block(core, "void Update()\n\t{")
if 'namespace RideTransitionAccess' in core:
    transition = (root / 'drivables/RideTransition.cpp').read_text()
    begin_dismount = block(transition, 'void BeginExit(State& state)') + block(core, 'void CommitCompanionExit()')
    assert 'Access::CommitCompanionExit();' in begin_dismount
    assert 'RideTransition::ArmExit(s_cur->transition);' in begin_dismount
else:
    begin_dismount = block(core, "static void BeginDismount()")
tether_ride = block(tethers, "bool Attach(")
save = block(core, "void SerSave(")
load = block(core, "void SerLoad(")
pre_save = block(core, "void OnSaveGame()")
post_load = block(core, "void OnPostLoad(")
world_reset = block(core, "void OnWorldReset(")
ai_mount = block(core, "static void UpdateAiLivingMount(")
seat_hold = block(core, "static void AiHorseSeatHold(UInt32 index, Actor* mount, float dt)\n\t{")
ai_drive = block(core, "static DriveActions AiDriveActions(")
if 'RideNavigation::Controls(' in ai_drive:
    ai_drive = block((root / 'drivables/RideNavigation.cpp').read_text(), 'DriveActions Controls(')
cruise_member = ('s_cur->navigation.cruise' if 's_cur->navigation.cruise' in ai_mount
                 else 's_cur->rideCruise')

assert "CompanionMounts::Begin(mount);" in start_mount
assert "CompanionMounts::End(true);" in stop_mount
assert "CompanionMounts::Update(dt);" in update
assert "CompanionMounts::Dismount(HorseTethers::PendingPost());" in begin_dismount
assert "s_pendingHorseTether.postRefID == postRefID ? 5 : 6" in tether_ride
assert "CompanionMounts::Save(ser);" in save
assert "CompanionMounts::PrepareLoad();" in load
assert "type == 'DCMH'" in load
assert "CompanionMounts::BeforeSave();" in pre_save
assert "CompanionMounts::OnPostLoad(succeeded);" in post_load
assert "CompanionMounts::OnWorldReset();" in world_reset
assert "s_cur->rideSource == kRide_Companion" in ai_mount
assert "AiBrainFrame(mount, dt);" in ai_mount
assert ai_mount.index("AiBrainFrame(mount, dt);") < ai_mount.index("AiDriveActions(mount, dt)")
assert ai_mount.index("HorseMount::AiReady") < ai_mount.index("AiRideEnd::HoldMountRestrained(mount)")
if 'MountMotion::Prepare(' in ai_mount:
    motion = (root / 'drivables/MountMotion.cpp').read_text()
    prepare_motion = block(motion, 'Plan Prepare(')
    assert 'plan.params.topSpeed < cruiseTop' in prepare_motion
    assert 'source.companion && source.cruise > 0.5f' in prepare_motion
    assert re.search(r'\{\s*experienceHorse, s_cur->rideSource == kRide_Companion, ' + re.escape(cruise_member) + r'\s*\}', ai_mount)
    advance_call = 'MountMotion::Advance('
else:
    assert "params.topSpeed < cruiseTop" in ai_mount
    advance_call = 'LivingMount::Step('
reins_call = ai_mount[ai_mount.index("AiMountReins::Reins("):]
reins_call = reins_call[:reins_call.index(";")]
assert cruise_member in reins_call
assert ai_mount.index("AiMountReins::Reins(") < ai_mount.index(advance_call)
assert "else if (a.cruise > 0.5f) in.cap = a.cruise * 70.0f;" in (root / 'drivables/AiMountReins.h').read_text()
assert "s_cur->rideSource != kRide_Companion" in seat_hold
assert "FormationFollow::Step" in ai_drive
assert "CompanionMounts::GetFollowTarget" in ai_drive
assert ai_drive.index("if (companionFollow") < ai_drive.index("WanderSteer::Inputs in;")

begin = block(manager, "void Begin(")
manager_world_reset = block(manager, "void OnWorldReset()")
assert "player->teammates.Begin()" in begin
assert "kFormType_TESNPC" in manager
assert "HumanSkeleton" in manager
assert "actor->GetDisabled()" in manager
assert "actor->GetRestrained()" in manager
assert "actor->lifeState != Actor::kLifeState_Alive" in manager
assert "actor->GetHasKnockedState()" in manager
assert 'variable->name.m_data, "Waiting"' in manager
assert "WaitingAllowsRide(actor, waitingVar)" in manager
assert "kAddr_PlaceAtMe" in begin
assert "request.source = kRide_Companion;" in manager
assert "Racing::Active()" in begin
assert "SafeDeleteSpawnedRef" in manager
assert "RequestRideDismount" in manager
assert "TetherRideHorse(entry.horse, s_tetherPost)" in manager
assert "RideHorseTethered(entry.horse)" in manager
assert "CatchupTopGU" in manager
assert "RecordTrail(s_trail" in manager
assert "TrailFormation(" in manager
assert "CompanionMounts::LeaderUntethered(horseRefID, postRefID);" in tethers
assert "StopImmediate(entry)" in manager_world_reset
assert "horse->baseForm->refID == s_cleanup[i].baseID" in manager
assert "processLevel != 0" in horse_mount
assert "StableAiPair" in horse_mount
assert "SuspendRider" in horse_mount
assert "ForgetVisual(r)" in horse_mount

extracted = 'CompanionMountCatchup::Update(' in ai_mount
if extracted:
    access = block(core, 'namespace CompanionCatchupAccess')
    catchup = (root / 'drivables/CompanionMountCatchup.cpp').read_text()
    recovery = block(catchup, 'bool Update(')
    #the pair move is shared with the unstick repair of a traffic horse, the catchup hands its destination to it
    relocation = block(catchup, 'PairMove MovePair(')
    assert 'MovePair(config, index, mount, leader->refID, point,' in recovery and 'MoveToRef(' not in recovery
    hold = block(access, 'void Hold(')
    eligibility = block(access, 'bool FollowingTarget(')
    assert 'return s_aiNpc.OwnedActor();' in block(access, 'Actor* OwnedRider(')
    assert 'CompanionCatchupAccess::FollowingTarget(target)' in recovery
    assert ai_mount.index("CompanionMountCatchup::Update(") < ai_mount.index("AiRideEnd::HoldMountRestrained(mount)")
    assert 'if (CompanionMountCatchup::Update(s_cur->companionCatchup, s_cfg, index, npc, mount, ready, dt)) return;' in ' '.join(ai_mount.split())
    recovery_rider = 'CompanionCatchupAccess::OwnedRider()'
    recovery_hold = 'CompanionCatchupAccess::Hold'
    assert relocation.index('auto suspension = RideContinuation::Capture(mount);') < relocation.index('HorseMount::AiSuspend(index)')
    assert relocation.index('if (!RideContinuation::Current(suspension)) return PairMove::Lost;') < relocation.index('MoveToRef(mount,')
else:
    recovery = block(core, "static bool UpdateCompanionMountCatchup(")
    hold = block(core, "static void HoldCompanionMount(")
    eligibility = recovery
    assert ai_mount.index("UpdateCompanionMountCatchup(") < ai_mount.index("SetVehicleLifeState")
    assert "if (UpdateCompanionMountCatchup(index, npc, mount, ready, dt)) return;" in ai_mount
    recovery_rider = "s_aiNpc.OwnedActor()" if "s_aiNpc.OwnedActor()" in recovery else "AiNpcOwnedActor()"
    recovery_hold = 'HoldCompanionMount'
    relocation = recovery
suspend = block(horse_mount, "static void SuspendRider(")
owned_driver = "s_aiNpc.OwnedActor()" if "s_aiNpc.OwnedActor()" in ai_mount else "AiNpcOwnedActor()"
live_driver = "s_aiNpc.Resolve()" if "s_aiNpc.Resolve()" in ai_mount else "AiNpcResolve()"
assert "? " + owned_driver + " : " + live_driver in ai_mount
assert relocation.index("HorseMount::AiSuspend(index)") < relocation.index("MoveToRef(mount,")
assert relocation.index("MoveToRef(mount,") < relocation.index("Actor* rider = " + recovery_rider)
assert relocation.index("Actor* rider = " + recovery_rider) < relocation.index("MoveToRef(rider,")
assert "if (!ready) " + recovery_hold + "(mount);" in recovery
assert "return !ready;" in recovery
assert "!npc->isInCombat" in recovery and "!s_cur->aiDismountStage" in eligibility
assert "s_playerSession.driving" in eligibility and "!s_playerSession.mountPhase" in eligibility
assert "processLevel == 0" in recovery and "kState_OnGround" in recovery
assert "FormationFollow::State()" in hold and "s_fLastX = mount->position.x" in hold
for unsafe in ("TeleportActor", "SetAngleZ", "GetCharCtrl", "GetRefNiNode", "StopIdle"):
    assert unsafe not in hold and unsafe not in suspend
assert "ForgetVisual(r)" in suspend
assert "AiMountClipActive(index)" in ai_drive and "AiActionActive(index)" in ai_drive
assert "tuning, dt, held, actionActive)" in ai_drive
assert "data->actor != actor" in horse_mount and "data->nSceneRoot != root" in horse_mount

print("PASS companion availability, lifecycle, race gate, save cleanup and ride wiring")
