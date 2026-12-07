"""The player rides an ai ride as a passenger: one seat table, its own body, its own gun, a driver that waits for it."""
from pathlib import Path
from tempfile import TemporaryDirectory
import re
import subprocess

root = Path(__file__).resolve().parents[1]


def flat(path):
    return re.sub(r'\s+', ' ', (root / path).read_text())


def body(source, marker):
    start = source.index(marker)
    brace = source.index('{', start)
    depth, end = 1, brace + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


fixture = r'''
#include "drivables/MountPairRegistry.h"
#include "drivables/AiRideEnd.h"
#include <cassert>
#include <cstdio>
using Drivables::MountProxyPair::Registry;
using namespace Drivables::AiRideEnd;

int main()
{
	//a vehicle carries its driver and the player at once, each rider keeps a single pairing
	Registry vehicles;
	assert(vehicles.BindRider(10, 500) && vehicles.BindRider(20, 500));
	assert(vehicles.HorseForRider(10) == 500 && vehicles.HorseForRider(20) == 500);
	assert(vehicles.BindRider(20, 600));
	assert(vehicles.HorseForRider(10) == 500 && vehicles.HorseForRider(20) == 600);
	vehicles.Unbind(10);
	assert(!vehicles.HorseForRider(10) && vehicles.HorseForRider(20) == 600);
	assert(!vehicles.BindRider(0, 1) && !vehicles.BindRider(1, 0) && !vehicles.BindRider(7, 7));
	//a horse pairing stays one to one
	Registry pairs;
	assert(pairs.Bind(10, 500) && pairs.Bind(20, 500));
	assert(!pairs.HorseForRider(10) && pairs.HorseForRider(20) == 500);

	//a driver carrying the player holds where it arrives, whatever its ride was told
	Pending carried;
	carried.reason = carried.arrival = carried.canStepOff = carried.playerAboard = true;
	assert(Decide(carried) == kHold);
	carried.canStepOff = false;
	assert(Decide(carried) == kHold);
	carried.driverLost = true;
	assert(Decide(carried) == kStop);
	carried.driverLost = false;
	carried.arrival = false;
	assert(Decide(carried) == kStop);
	carried.canStepOff = true;
	assert(Decide(carried) == kStepOff);
	Pending alone;
	alone.reason = alone.arrival = alone.canStepOff = true;
	assert(Decide(alone) == kStepOff);
	std::puts("PASS registry and ride end policy");
	return 0;
}
'''
with TemporaryDirectory() as directory:
    source = Path(directory) / 'player_seat.cpp'
    binary = Path(directory) / 'player_seat'
    source.write_text(fixture)
    subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Wno-unused-parameter', '-I', str(root), str(source), '-o', str(binary)], check=True)
    subprocess.run([str(binary)], check=True)

#one seat table: the player is a kind of occupant, never crew, never a held corpse, never turned to the ride's heading
table = flat('drivables/SeatOccupancy.cpp')
header = flat('drivables/SeatOccupancy.h')
assert re.search(r'enum Kind : UInt8 \{ kCompanion, kNpc, (//.*? )?kPlayer \}', header)
crew = body(table, 'UInt32 Crew(UInt32 vehicleID, UInt32 seat)')
assert 'state.kind == kPlayer' in crew
assert 'state.kind != kPlayer && (actor->GetDead() || down) && HoldCorpse(' in table
out = body(table, 'static void MovePassengerOut(')
assert 'if (state.kind != kPlayer) SetAngleZ(actor, 0, 0, session->heading);' in out
release = body(table, 'static void ReleaseBodyOccupant(')
assert 'else if (state.kind != kPlayer) ReleaseOccupantBody(actor, vehicle, exit);' in release
assert release.index('state = PassengerState();') < release.index('if (player) PlayerSeat::Left(vehicleID, seat, reason);')
seat = body(table, 'bool Seat(UInt32 vehicleID, UInt32 slot, UInt32 actorID, Kind kind')
assert 'BodyOf(state).player = kind == kPlayer;' in seat and 'kind != kPlayer && SeatFire::Enabled()' in seat
assert 'bool PresentBody(UInt32 vehicleID, UInt32 seat)' in table

#its own body: no restraint, ghost, heading or gun orders, the seat and its parts as any other body
seated = flat('drivables/SeatedBody.cpp')
update = body(seated, 'void Update(Pose& pose, Actor* actor, TESObjectREFR* vehicle, const VehicleSessionState& session,')
assert update.index('if (pose.player)') < update.index('pose.guard.ApplyProtection(')
keep = body(seated, 'static void KeepPlayer(')
for refused in ('Restrain', 'ApplyProtection', 'SetAngleZ', 'HoldArms', 'SetLifeState', 'MoveToRef', 'SeatSights'):
    assert refused not in keep, refused
assert keep.index('PlayerSeat::Carry(') < keep.index('MaintainIdle(') < keep.index('KeepSeatParts(') < keep.index('SeatAim::Step(')
assert 'bool wanted = pose.player ? process->GetWantsWeaponOut() : pose.armsManaged && pose.armsWanted;' in seated
assert 'if (!exposedRider && (pose.seatPart.laid ? gun || pose.player : changing)) {' in seated
assert 'if (actor && pose.player) PlayerSeat::Free(actor, reason);' in body(seated, 'void End(Pose& pose,')
assert 'if (pose.player && actor) PlayerSeat::Free(actor, "seat-suspended");' in body(seated, 'void Suspend(Pose& pose,')
assert '(pose.player || (pose.armsManaged && pose.armsWanted)) && process && process->IsWeaponOut()' in body(seated, 'void ApplyAim(')
present = body(seated, 'void Present(Pose& pose, Actor* actor, TESObjectREFR* vehicle)')
assert 'if (pose.player) UpdateSceneObject((UInt8*)root);' in present and 'root->SetHidden(firstPerson);' in present

#seat fire never takes the player's gun or line
fire = flat('drivables/SeatFire.cpp')
assert fire.count('SeatOccupancy::kPlayer') == 2

#the passenger gives up movement, activation and sneak and keeps the fight a driver gives up
module = flat('drivables/PlayerSeat.cpp')
mask = int(re.search(r'kControlMask = (0x[0-9A-Fa-f]+);', flat('drivables/PlayerSeat.h')).group(1), 16)
driving = int(re.search(r'constexpr UInt8 kDrivingControlMask = (0x[0-9A-Fa-f]+);', flat('Drivables.cpp')).group(1), 16)
assert mask == driving & ~0x08 and mask & 0x01 and mask & 0x20
carry = body(module, 'void Carry(Actor* actor,')
assert carry.index('MountProxyPair::BindVehicle(') < carry.index('TeleportActor(player, paired ? seat : parked);')
#the controls a seat holds are its mask, with the view switch on a seat that holds first person
assert 's_heldFlags = kControlMask | (s_firstPerson ? kViewControl : 0);' in carry
assert 'SetPlayerControlFlags(player, player->pcControlFlags | s_heldFlags);' in carry
free = body(module, 'void Free(Actor* actor,')
assert 'MountProxyPair::Unbind(player->refID);' in free
assert 'player->pcControlFlags & ~(s_heldFlags & ~s_savedFlags)' in free
take = body(module, 'UInt32 Take(TESObjectREFR* vehicle,')
assert 's_playerSession.driving || s_playerSession.transition.phase' in take
assert 'NpcPassengers::SeatBody(vehicle, player, seatNumber, SeatOccupancy::kPlayer, &seat, error)' in take
assert 'kVev_SeatEnter' in take and 'kVev_SeatExit' in body(module, 'void Left(UInt32 vehicleID,')
assert 'RideControls::ControlHeld(RideControls::kActivate)' in body(module, 'static bool ExitHeld()')
reset = body(module, 'void OnWorldReset()')
assert 's_held = false;' in reset

#admission is the npc body's, without the npc passenger switch
passengers = flat('drivables/NpcPassengers.cpp')
admit = body(passengers, 'static bool Admit(')
assert 'if (kind == SeatOccupancy::kNpc && !s_cfgGlobal.npcPassengers)' in admit
assert 'SeatOccupancy::Seat(admitted.vehicleID, admitted.slot, actorID, kind, bank->cfg,' in passengers

#the pairing carries several riders and two riders of one vehicle pass through each other
pairing = flat('drivables/MountProxyPair.cpp')
assert 's_vehicles.BindRider(id, vehicle->refID)' in pairing and 's_hulls.BindRider(id, hull)' in pairing
assert 's_vehicles.HorseForRider(secondID) == vehicle' in pairing and '!horsePair && !vehiclePair && !crewPair' in pairing

#the view: the body pinned and the eye taken before the engine's camera update, the arms aligned after it
camera = flat('drivables/DriveCamera.cpp')
hook = body(camera, 'int __fastcall CameraUpdateHook(void* cameraNode, void*, void* updateData)')
eye = hook.index('PlayerSeat::Eye(riderPC, eye)')
original = hook.rindex('int result = s_originalCameraUpdate(cameraNode, updateData);')
assert eye < original < hook.index('if (seatEyeCamera) AlignHorseFirstPersonArms(renderedPlayer, (NiAVObject*)cameraNode);')
assert '!s_playerSession.driving && PlayerSeat::Vehicle()' in hook
clearance = flat('camera/DrivingCameraClearance.cpp')
assert 'if (body && PlayerSeat::Carries(Reference(body))) return true;' in body(clearance, 'static bool Ignored(const hkCdBody* body)')
assert 'return ride ? ride : PlayerSeat::Vehicle();' in body(clearance, 'static unsigned Ridden()')

#a driver carrying the player holds on arrival and says so, a script reroutes the live ride, the save carries the seat
core = flat('Drivables.cpp')
end = body(core, 'static bool ConsumeAiEndReason(bool canStepOff)')
assert 'const bool carriesPlayer = PlayerSeat::Vehicle() == s_vehRefID;' in end
assert 'canStepOff, carriesPlayer});' in end
assert 'if (carriesPlayer) QueueVehicleEvent(s_vehRefID, s_aiNpc.RefID(), kVev_Arrive);' in end
assert 'if (!s_playerSession.driving) return PlayerSeat::Leave("a script");' in body(core, 'bool DismountPlayer()')
assert core.index('PlayerSeat::OnWorldReset();') < core.index('SeatOccupancy::OnWorldReset();')
assert 'SeatBodyRelease::Update(dt); PlayerSeat::Update(dt); RouteRecorder::Update();' in core
redirect = body(core, 'Redirect RedirectLive(const RideRequests::Request& req, const char** outError)')
assert 'bank->rideSource != kRide_Script || req.source != kRide_Script' in redirect
assert 's_cur->navigation.route = kept;' in redirect and 'return Redirect::Refused;' in redirect
assert 'out.playerSeat = PlayerSeat::Vehicle() == b.vehRefID ? (UInt8)PlayerSeat::Seat() : 0;' in core
requests = flat('drivables/RideRequests.cpp')
version = int(re.search(r'constexpr UInt32 kRideRecordVersion = (\d+);', requests).group(1))
assert version >= 4
assert "ser->OpenRecord('DRVR', kRideRecordVersion)" in requests and 'version > kRideRecordVersion' in requests
assert 'ser->WriteRecord8(r.playerSeat);' in requests and 'if (version >= 4) r.playerSeat = ser->ReadRecord8();' in requests
assert 'if (r.playerSeat) PlayerSeat::Resume(r.vehID, r.playerSeat, r.paceStep, r.liftStep);' in requests
start = body(requests, 'bool StartRide(const RideRequest& request, const char** outError)')
assert start.index('RideRequestsAccess::RedirectLive(req, outError)') < start.index('RideRequests::Submit(req, outError)')
assert 'req.source == kRide_Script && VehicleAccess::LentToCompanion(veh, driver)' in requests
lend = body(flat('drivables/VehicleAccess.cpp'), 'bool LentToCompanion(TESObjectREFR* vehicle, Actor* driver)')
assert 'driver->isTeammate' in lend and 'vehicle->GetOwner() == pc->baseForm' in lend

#a seated player, and the press that got it out, is not on foot at a ride: no rob prompt, no activation
assert 'return s_playerSession.driving || s_playerSession.transition.phase || PlayerSeat::Rides();' in body(core, 'bool PlayerRideBlocksPrompt()')
container = core[core.index('static char __fastcall ContainerActivateHook(TESForm* contForm, void*, TESObjectREFR* target, TESObjectREFR* activator, UInt8 arg3, TESForm* arg4, UInt32 arg5) {'):]
assert container.index('if (activator == PlayerCharacter::GetSingleton() && PlayerSeat::Rides()) return 1;') < container.index('bool hull = OneBody::IsHull(target->refID);')
talk = core[core.index('static char __fastcall NpcActivateHook(TESForm* npcForm, void*, TESObjectREFR* target, TESObjectREFR* activator, UInt8 arg3, TESForm* arg4, UInt32 arg5) {'):]
assert talk.index('activator == PlayerCharacter::GetSingleton() && PlayerSeat::Rides()) return 1;') < talk.index('UInt32 horse = ActorVehicle(target->refID);')
interaction = flat('drivables/VehicleInteraction.cpp')
assert 'bool onFoot = !Racing::Active() && !VehicleInteractionAccess::PlayerRideBlocksPrompt();' in body(interaction, 'void UpdateRobPrompt(TESObjectREFR* xref)')
prompt_source = (root / 'drivables/VehicleInteraction.cpp').read_text()
prompt_fixture = r'''
#include <cassert>
#include <cstdio>
#include <cstring>
using UInt8 = unsigned char;
using UInt32 = unsigned;
#define __thiscall
struct TESObjectREFR { UInt32 refID; };
struct Tile { const char* text; unsigned writes; };
struct HUDMainMenu {
	TESObjectREFR* crosshairRef;
	Tile* tile09C;
	static HUDMainMenu* Get();
} hud;
HUDMainMenu* HUDMainMenu::Get() { return &hud; }
constexpr unsigned kTileValue_string = 1;
const char* kAddr_TileGetString(Tile* tile, UInt32) { return tile->text; }
void TileString(UInt8* raw, const char*, const char* text) {
	auto tile = (Tile*)raw;
	assert(!strcmp(text, "E) Steal"));
	tile->text = "E) Steal";
	++tile->writes;
}
TESObjectREFR driver{1}, bystander{2};
namespace Racing { bool Active() { return false; } }
namespace VehicleInteractionAccess { bool PlayerRideBlocksPrompt() { return false; } }
namespace VehicleServicePolicy { enum { kRob }; }
bool RobbableRider(TESObjectREFR* ref, unsigned*) { return ref == &driver; }
unsigned s_robPromptRefID;
void ClearRobPrompt(unsigned) { s_robPromptRefID = 0; }
void BuildActivatePromptText(char* out, unsigned size, int, const char*, const char*) { snprintf(out, size, "E) Steal"); }
void SetActivatePromptText(TESObjectREFR*, const char*) {}
void Log(const char*, ...) {}
'''
prompt_fixture += body(prompt_source, 'static void SetHudAction(') + '\n'
prompt_fixture += body(prompt_source, 'void UpdateRobPrompt(') + r'''
int main() {
	Tile action{"Talk", 0};
	hud = {&driver, &action};
	UpdateRobPrompt(&driver);
	assert(!strcmp(action.text, "E) Steal") && action.writes == 1);
	UpdateRobPrompt(&driver);
	assert(action.writes == 1);
	action.text = "Talk";
	UpdateRobPrompt(&driver);
	assert(!strcmp(action.text, "E) Steal") && action.writes == 2);
	hud.crosshairRef = &bystander;
	action.text = "Talk";
	UpdateRobPrompt(&driver);
	UpdateRobPrompt(&bystander);
	assert(!strcmp(action.text, "Talk") && action.writes == 2);
}
'''
with TemporaryDirectory() as directory:
    source = Path(directory) / 'driver_prompt.cpp'
    binary = Path(directory) / 'driver_prompt'
    source.write_text(prompt_fixture)
    subprocess.run(['g++', '-std=c++17', str(source), '-o', str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
assert 'Racing::Active() || VehicleInteractionAccess::PlayerRideBlocksPrompt()' in body(interaction, 'void UpdateRobProximity(TESObjectREFR* xref)')
seat = flat('drivables/PlayerSeat.cpp')
assert 'bool Rides() { return s_vehicleID || s_leaving; }' in seat
update = body(seat, 'void Update(float dt)')
assert 'if (s_leaving && !RideControls::ControlHeld(RideControls::kActivate)) s_leaving = false;' in update
assert 'if (pressed && !SaveLoadWindowOpen() && BailPlayerFromSeat()) s_leaving = true;' in update
#the exit key leaves a moving ride as a driver bails out, a script's dismount stands the player beside it
bail = body(core, 'bool BailPlayerFromSeat()')
assert bail.index('snapshot = CaptureBailout(veh);') < bail.index('if (!PlayerSeat::Leave("the exit key")) return false;') \
    < bail.index('ThrowBailedPlayer(snapshot, vehicleID, nullptr);')
assert 'if (!pc || snapshot.outcome.kind == VehicleBailout::kSafe) return true;' in bail
driver = body(core, 'static void CompleteMovingBailout(const BailoutSnapshot& snapshot)')
assert 'ThrowBailedPlayer(snapshot, vehID, fall ? &fallPose : nullptr);' in driver and 'PushActorAway' not in driver
thrown = body(core, 'static void ThrowBailedPlayer(const BailoutSnapshot& snapshot, UInt32 vehID, const BicycleFall::Pose* fallPose)')
for line in ('ArmChuteFall(false, "airborne exit");', 'ShoveOffBike::ArmGetUpWatch(pc, vehID);',
             'pc->baseProcess->PushActorAway(pc, origin.x, origin.y, origin.z, pushForce);',
             'if (damage > 0) pc->DamageHealthAndFatigue(damage, 0, nullptr);'):
    assert line in thrown, line
assert '#if DRIVABLES_BUILD_MODE == 0' in body(seat, 'static void ReportCost()')

#the player's body seats behind a machine's exposed rider, never on a living mount, on a clip that owns its root
policy = flat('drivables/SeatedBodyPolicy.h')
assert 'inline bool SeatsPlayer(bool livingMount, bool enclosedCabin) { return !livingMount && !enclosedCabin; }' in policy
admission = flat('drivables/NpcPassengers.cpp')
#and at the open door of an enclosed cabin, seat by seat
assert 'return SeatedBodyPolicy::SeatsPlayer(cfg.livingMount, HasEnclosedCabin(cfg) && !cfg.passengerSeats[slot].door);' in body(admission, 'static bool SeatOpen(const Config& cfg, UInt32 slot, SeatOccupancy::Kind kind)')
assert 'if (kind != SeatOccupancy::kPlayer && !Open(cfg))' in admission
assert admission.count('SeatOpen(cfg, ') == 2 and 'if (key[0] == \'b\' && !strcmp(suffix, "Door")) {' in flat('drivables/ConfigKeys.cpp')
assert 'MaintainIdle(pose, actor, false, dt);' in body(flat('drivables/SeatedBody.cpp'), 'static void KeepPlayer(')
import json
parts = json.loads((root / 'assets/game/seat-armed/manifest.json').read_text())
armed = {Path(row['source'].replace('\\', '/')).name: row for row in parts['pairs']}
for clip in ('SpecialIdle_DrvPillion.kf', 'SpecialIdle_DrvHoverBikePillion.kf'):
    assert set(armed[clip]['clips']) == {'Seat', 'Arms'}, clip
    for part in armed[clip]['clips'].values():
        assert (root / 'mod' / part['path']).is_file(), part['path']
assert not any('Pillion' in row['source'] for row in parts['refused'])

#native foot placement is refused for a seated passenger as for a driver
assert 'active = !SeatsRider(s_playerSession, s_player.motorcycle) && !PlayerSeat::Vehicle();' in flat('drivables/RiderAnim.cpp')

#the script surface
commands = flat('commands/DrvCommands.cpp')
for name in ('Drv:OnPassengerEnter', 'Drv:OnPassengerExit', 'Drv:OnRideArrive'):
    assert commands.count('"' + name + '"') == 2, name
seats = flat('commands/SeatCommands.cpp')
assert 'nvse->SetOpcodeBase(0x40EC);' in seats
assert seats.index('RegisterCommand(&kCommandInfo_DrvSeatPlayer)') < seats.index('RegisterCommand(&kCommandInfo_DrvRecordRoute)')
assert 'Drivables::RegisterSeatCommands(nvse)' in flat('main.cpp')
project = (root / 'DrivablesNVSE.vcxproj').read_text()
for name in ('drivables\\PlayerSeat.cpp', 'drivables\\RouteRecorder.cpp', 'commands\\SeatCommands.cpp'):
    assert '<ClCompile Include="' + name + '" />' in project, name
recorder = flat('drivables/RouteRecorder.cpp')
assert 'Data\\\\config\\\\drivables\\\\routes\\\\%s.txt' in recorder and 'Data\\\\config\\\\drivables\\\\routes\\\\%s.txt' in flat('drivables/RideNavigation.cpp')
print('PASS the player takes a passenger seat through the seat table, keeps its gun and its look, and its driver waits for it')
