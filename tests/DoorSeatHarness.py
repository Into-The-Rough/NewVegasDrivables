"""A door seat of an enclosed cabin: its door is a node of the ride's model that stands shut until the seat is taken
and shuts again behind whoever leaves, the player's view is held in first person there by the engine's own view
control, and the seat hands the player a gun it cannot put away or drop, takes it back whenever the seat lets the
player go, a save included, and returns the weapon the player carried. The Vertibird's door seat is set up so and its
gun is the minigun without ammunition."""
from pathlib import Path
import configparser
import json
import re
import struct

root = Path(__file__).resolve().parents[1]


def flat(path):
    return re.sub(r'\s+', ' ', (root / path).read_text())


def body(source, start, end=None):
    at = source.index(start)
    return source[at:source.index(end, at) if end else len(source)]


keys = flat('drivables/ConfigKeys.cpp')
for suffix, field in (('DoorNode', 'strncpy_s(seat.doorNode, val.c_str(), _TRUNCATE);'),
                      ('FirstPerson', 'seat.firstPerson = value != 0;')):
    block = body(keys, f'!strcmp(suffix, "{suffix}")) {{', 'return true;')
    assert field in block, suffix
#the seat's gun and the one it is changed for share a parse
guns = body(keys, '(!strcmp(suffix, "WeaponID") || !strcmp(suffix, "SecondWeaponID"))) {', 'return true;')
assert "(suffix[0] == 'S' ? seat.secondWeaponLow : seat.weaponLow) = value;" in guns
assert 'if (val.size() >= sizeof(seat.doorNode)) return false;' in keys
config = flat('drivables/Config.h')
assert 'char doorNode[32] = "";' in config and 'bool firstPerson = false;' in config and 'UInt32 weaponLow = 0;' in config
assert 'UInt32 secondWeaponLow = 0;' in config

table = flat('drivables/SeatOccupancy.cpp')
doors = body(table, 'static void PresentDoors(SeatVehicle& vehicle)', 'bool UpdateVehicle(')
assert 'bool open = seats[seat].active && vehicle.doorNode[seat][0];' in doors
assert 'if (!open && !was) continue;' in doors
assert 'if (door && open) door->m_flags |= NiAVObject::kNiFlag_Hidden;' in doors
assert 'else if (door) door->m_flags &= ~NiAVObject::kNiFlag_Hidden;' in doors
assert 'vehicle.doorsOpen = open ? vehicle.doorsOpen | bit : vehicle.doorsOpen & ~bit;' in doors
assert 'strncpy_s(record->doorNode[slot], seat.doorNode, _TRUNCATE);' in body(table, 'bool Seat(UInt32 vehicleID')
late = body(table, 'void LateUpdate()', 'static void PresentBodyOccupant')
assert late.index('PresentDoors(vehicle);') < late.index('LateUpdatePassenger(seats[seat]);')
#a record given up shuts its doors first
release = body(table, 'bool ReleaseVehicle(UInt32 vehicleID', 'void BeforeSave()')
assert release.index('PresentDoors(*vehicle);') < release.index('*vehicle = SeatVehicle();')

header = flat('drivables/PlayerSeat.h')
assert 'constexpr UInt8 kControlMask = 0x61;' in header and 'constexpr UInt8 kViewControl = 0x10;' in header
seat = flat('drivables/PlayerSeat.cpp')
take = body(seat, 'UInt32 Take(TESObjectREFR* vehicle', 'bool Request(')
assert 's_firstPerson = rules && rules->firstPerson;' in take
assert 's_seatGuns[0] = rules && rules->weaponLow ? SiblingFormID(vehicle, rules->weaponLow) : 0;' in take
assert 's_seatGuns[1] = s_seatGuns[0] && rules->secondWeaponLow ? SiblingFormID(vehicle, rules->secondWeaponLow) : 0;' in take
assert 's_seatGunID = s_seatGuns[s_gun = 0];' in take and 's_priorKept = false;' in take
carry = body(seat, 'void Carry(Actor* actor', 'void Free(')
assert 's_heldFlags = kControlMask | (s_firstPerson ? kViewControl : 0);' in carry
assert 'if (s_firstPerson && player->IsThirdPerson()) player->ToggleFirstPerson(true);' in carry
assert 'SetPlayerControlFlags(player, player->pcControlFlags | s_heldFlags);' in carry
#an equip can run a script, the gun is never handed inside the seat table's pass
assert 'HandGun' not in carry
#the engine fires from the fire node the player's process holds, a node of the first-person skeleton: the seat puts that
#skeleton where it is drawn before the engine's fire call and before a spent casing's node is looked up
carried = body(seat, 'static void CarryRig(PlayerCharacter* player)', 'template<UInt32 kAddr>')
assert '!s_vehicleID || !s_eyeView || player->IsThirdPerson() || !RiderFirstPerson::BodyEyePosition(player, eye)' in carried
assert 'AlignFirstPersonArms(player, eye)' in carried
fired = body(seat, 'class FireHook {', 'static NiNode* __fastcall CasingRigHook(')
assert fired.index('CarryRig((PlayerCharacter*)shooter);') < fired.index('ThisCall<void>(s_detour.GetOverwrittenAddr(), weapon, shooter);')
assert 'shooter == PlayerCharacter::GetSingleton()' in fired
casing = body(seat, 'static NiNode* __fastcall CasingRigHook(', 'void InitHooks()')
assert casing.index('CarryRig(player);') < casing.index('ThisCall<NiNode*>(s_casingRig.GetOverwrittenAddr(), player)')
hooks = body(seat, 'void InitHooks()', 'void Resume(')
for site in ('FireHook<0x5DA5F8>();', 'FireHook<0x87BA71>();', 'FireHook<0x8BADE9>();', 's_casingRig.ReplaceCall(0x524E46, (UInt32)CasingRigHook)'):
    assert site in hooks, site
view = body(seat, 'bool Eye(PlayerCharacter* player, NiVector3& eye)', 'static void ReportRound(')
assert view.index('s_eyeView = false;') < view.index('if (!s_vehicleID') and 's_eyeView = RiderFirstPerson::BodyEyePosition(player, eye);' in view
#the look is held within the seat's arc of the way it faces, at the end of the seat's carry
block = body(keys, '!strcmp(suffix, "LookArc")) {', 'return true;')
assert 'value < 0 || value > 180.0f' in block and 'seat.lookArc = value;' in block
assert 'float lookArc = 0;' in config
assert 's_lookArc = rules ? rules->lookArc * kRadians : 0;' in take and 's_seatYaw = rules ? rules->yawOffset * kRadians : 0;' in take
assert carry.index('SetPlayerControlFlags(player, player->pcControlFlags | s_heldFlags);') \
    < carry.index('float off = std::remainder(player->rotation.z - session.heading - s_seatYaw, kTurn);')
assert 'if (s_lookArc <= 0 || std::fabs(off) <= s_lookArc) return;' in carry
#forward and back order the driver's pace: the cruise scales by it, a stand brakes the ride and is no stall, and a new
#ride or a seat left puts the driver's own pace back
order = body(seat, 'static void OrderPace()', 'static void OrderLift()')
assert 'RideControls::ControlHeld(RideControls::kForward) || stick > RideControls::kStickThreshold' in order
assert 'RideControls::ControlHeld(RideControls::kBackward) || stick < -RideControls::kStickThreshold' in order
#a press is one step and every press names the step it lands on
assert 'constexpr float kPaceSteps[] = {0, 0.5f, 1.0f, 1.5f};' in flat('drivables/PlayerSeat.h')
assert 'bool pressed = (faster || slower) && !s_paceHeld;' in order and 'if (!pressed) return;' in order
assert 'if (faster && s_paceStep + 1 < std::size(kPaceSteps)) ++s_paceStep;' in order
assert 'else if (slower && s_paceStep > 0) --s_paceStep;' in order and 's_pace = kPaceSteps[s_paceStep];' in order
assert order.index('s_pace = kPaceSteps[s_paceStep];') < order.index('if (s_paceStep) Tell(kSteps[s_paceStep]);')
assert 'else Tell(s_aircraft ? "Your %s hovers." : "Your %s stops.");' in order
#the screen is black from the seat taken until the body, the view and the seat's gun have settled, then clears
cover = body(seat, 'static void Cover(float dt)', 'static void SwitchThermal(')
assert 'bool settled = s_held && (!s_seatGunID || s_handedGunID);' in cover
assert 'if (settled || s_coverWait >= kCoverLongest) s_cover += dt;' in cover
assert 'float left = 1.0f - (s_cover - kCoverHold) / kCoverClear;' in cover
assert 'TileFloat(HudTileChild(HudRootTile(), "vehMountSCR"), "alpha", 255.0f);' in body(seat, 'UInt32 Take(TESObjectREFR* vehicle', 'bool Request(')
left = body(seat, 'void Left(UInt32 vehicleID', 'void Carry(')
assert 'if (s_cover >= 0) TileFloat(HudTileChild(HudRootTile(), "vehMountSCR"), "alpha", 0);' in left
#an ai pilot with no route is asked for its aim once the screen has cleared, and again on the sneak control
update = body(seat, 'void Update(float dt)', 'bool Eye(')
assert 'if (!s_aimAsked && s_cover < 0) {' in update and 'PilotAim::Update(s_vehicleID, dt);' in update
assert 'RideControls::ControlHeld(RideControls::kCrouch)' in body(seat, 'static void OrderAim()', 'static void Cover(')
assert 'PilotAim::Clear(vehicleID);' in left and 'PilotAim::Reset();' in body(seat, 'void OnWorldReset()')
aim = flat('drivables/PilotAim.cpp')
offered = body(aim, 'bool Offered(UInt32 vehicleID)', 'void Ask(')
assert 'return bank->navigation.mode == kNav_Wander || bank->navigation.mode == kNav_Hold;' in offered
assert 'IsAiBank(bank) && bank->driving && bank->aiDriving && IsVtolAircraft(bank->cfg)' in aim
#the aim owns the pilot's navigation: its brain is off, and a pilot in the air gets its wander and brain back
taken = body(aim, 'static void Order(VehicleSessionState& bank', 'static Actor* Live(')
assert 'bank.intent.enabled = false;' in taken and 's_priorCruise = bank.navigation.cruise;' in taken
handed = body(aim, 'void Clear(UInt32 vehicleID)', 'static void __cdecl Chosen()')
assert 'bank->navigation.mode = kNav_Wander;' in handed and 'bank->intent.enabled = s_priorBrain;' in handed
assert 'if (s_kind == kLand) s_landedBrain = s_priorBrain;' in handed
#the point steered for is never arrived at, round the circle it leads the craft anticlockwise so the left door looks in
steer = body(aim, 'static void Steer(RideNavigation::State& nav', 'void Update(UInt32 vehicleID')
assert 'x += std::cos(angle + kCircleLead) * kCircleRadius;' in steer and 'y += std::sin(angle + kCircleLead) * kCircleRadius;' in steer
assert 'nav.arriveRadius = 1.0f;' in steer and 'nav.cruise = inside ? kCircleMS : s_priorCruise;' in steer
import math
radius, lead = 2400.0, 0.6
assert 2 * radius * math.sin(lead / 2) > 350.0, 'the point led round the circle sits inside the arrival slow-down'
#the engine's own fields: the placed marker ref is null with no marker, the list is the player's worldspace's markers
bound = body(aim, 'static void Bound(PlayerCharacter* player', 'static void Steer(')
assert 'TESObjectREFR* marker = player->placedMarkerRef;' in bound
assert 'player->mapMarkersWorldspace != world' in body(aim, 'static TESObjectREFR* Place(', 'static void Circle(')
layout = flat('nvse/GameObjects.h')
for field, at in (('placedMarkerRef', '0x6F4'), ('mapMarkers', '0x7C8'), ('mapMarkersWorldspace', '0x7D0')):
    assert f'static_assert(offsetof(PlayerCharacter, {field}) == {at});' in layout, field
assert 'if (Hostility::Attacks(ids[i], player->refID)) s_preyID = ids[i];' in aim
#a tour leaves where it was ordered: the map's places within sight of that spot, or of a place circled, count as seen
assert "if (s_kind == kTour) See(s_homeX, s_homeY);" in taken
assert 'Seen(info->markerRef)' in body(aim, 'static TESObjectREFR* Place(', 'static void Circle(')
assert 'dx * dx + dy * dy < kSeenRange * kSeenRange' in body(aim, 'static bool Seen(', 'static TESObjectREFR* Place(')
assert 'See(x, y);' in bound and 's_visited' not in aim
assert 'constexpr float kSeenRange = 16384.0f;' in flat('drivables/PilotAim.h')
#the ready control would put the seat's gun away: it never reaches the game in a seat whose gun cannot be, and the
#thermal tap still reads it from the snapshot taken before
held = body(seat, 'void Withhold(OSInputGlobals* input)', 'static void Tell(')
assert 'if (!input || !s_vehicleID || !InputOpen()) return;' in held
assert held.index('if (s_handedGunID) {') < held.index('SuppressMappedControl(input, eCtrlID_ReadyItem);') < held.index('if (s_seatGuns[1]) {')
assert 'UInt16 pad = s_searchlight ? kPadLights : 0;' in held and 'pad |= kPadLeft | kPadRight;' in held
#a seat with two guns changes between them on the wheel and the d-pad's sides, which the engine then never sees
assert "if (input->currMouseWheelScroll) s_gunSteps += input->currMouseWheelScroll > 0 ? 1 : -1;" in held
assert 'input->currMouseWheelScroll = input->lastMouseWheelScroll = 0;' in held
assert '((XINPUT_GAMEPAD_EX*)stored)->wButtons &= ~pad;' in held
change = body(seat, 'static void ChangeGun(PlayerCharacter* player, float dt)', 'static void Light(')
assert 'RideControls::ControlHeld(RideControls::kAttack))' in change and 's_gunWait = kGunChangeSeconds;' in change
assert change.index('s_gun ^= 1;') < change.index('TakeGun(player, false);') < change.index('s_seatGunID = s_seatGuns[s_gun];') < change.index('HandGun(player);')
poll = flat('drivables/CamTrim.cpp')
idle = body(poll, 'static void __fastcall PlayerIdleUpdateHook', 'static void __fastcall PollDevicesHook')
assert idle.index('RideControls::SuppressWheel(input);') < idle.index('PlayerSeat::SuppressWheel(input);') < idle.index('s_playerIdleDetour.GetOverwrittenAddr()')
assert 's_playerIdleDetour.ReplaceCall(0x86E760, (UInt32)PlayerIdleUpdateHook)' in body(poll, 'void InstallHook()', 'bool InputHookLive()')
seat_wheel = body(seat, 'void SuppressWheel(OSInputGlobals* input)', 'void Withhold(OSInputGlobals* input)')
assert 's_vehicleID && s_handedGunID && s_seatGuns[1] && InputOpen()' in seat_wheel
poll = body(poll, 'static void __fastcall PollDevicesHook', 'void InstallHook()')
assert poll.index('RideControls::Capture(') < poll.index('RideControls::Suppress((OSInputGlobals*)base);') < poll.index('PlayerSeat::Withhold((OSInputGlobals*)base);')
#the wish for the seat's gun is held only once that gun is in hand: the engine lowers the player's own weapon to change
assert 'if (s_held && s_handedGunID && inHand && inHand->type && inHand->type->refID == s_handedGunID' in update
assert update.index('ContChangesEntry* inHand = player->baseProcess ? player->baseProcess->GetWeaponInfo() : nullptr;') < update.index('player->SetWantsWeaponOut(true);')
#a save records the pilot's own mode and cruise in place of the aim's moving point, and the aim and the passenger's
#orders beside them: the loaded ride resumes, the aim is given back without the question, the steps stand again
recorded = body(aim, 'UInt8 Recorded(UInt32 vehicleID', 'void Restore(UInt32 vehicleID')
assert 'navMode = s_kind == kLand ? kNav_Hold : kNav_Wander;' in recorded and 'cruise = s_priorCruise;' in recorded
assert 'destRefID = 0;' in recorded and "return s_landedID == vehicleID ? kLand : kNone;" in recorded
record = body(flat('Drivables.cpp'), 'bool ReadResumableRide(unsigned index', 'return true;')
assert 'out.aim = PilotAim::Recorded(b.vehRefID, out.navMode, out.destRefID, out.cruise);' in record
assert 'if (out.playerSeat) PlayerSeat::Orders(out.paceStep, out.liftStep);' in record
requests = flat('drivables/RideRequests.cpp')
assert int(re.search(r'constexpr UInt32 kRideRecordVersion = (\d+);', requests).group(1)) >= 6
saved = body(requests, 'void RideRequests::Save(', 'void RideRequests::Load(')
assert saved.index('ser->WriteRecord8(r.standing ? 1 : 0);') < saved.index('ser->WriteRecord8(r.aim);') \
    < saved.index('ser->WriteRecord8(r.paceStep);') < saved.index('ser->WriteRecord8(r.liftStep);')
loaded = body(requests, 'void RideRequests::Load(', 'void RideRequests::Resume()')
assert 'if (version >= 6) { r.aim = ser->ReadRecord8(); r.paceStep = ser->ReadRecord8(); r.liftStep = ser->ReadRecord8(); }' in loaded
#an older record written under an aim cannot resume as it stands: it resumes as the wander it was
assert '} else if (r.playerSeat && r.navMode == kNav_Destination && !destID) {' in loaded and 'r.navMode = kNav_Wander;' in loaded
resumed = body(requests, 'void RideRequests::Resume()')
assert resumed.index('PilotAim::Restore(r.vehID, r.aim);') < resumed.index('PlayerSeat::Resume(r.vehID, r.playerSeat, r.paceStep, r.liftStep);')
restore = body(aim, 'void Restore(UInt32 vehicleID', 'bool Aimed(')
assert 's_restoreID = vehicleID;' in restore and 's_landedID = vehicleID;' in restore
assert 'if (s_restoreID == vehicleID) { s_restoreID = 0; Order(*bank, vehicle, s_restoreKind - 1); }' in body(aim, 'void Update(UInt32 vehicleID')
assert 'if (!PilotAim::Aimed(s_vehicleID)) PilotAim::Ask(s_vehicleID);' in update
taken = body(seat, 'static void TakeResumed(float dt)', 'void Update(float dt)')
assert 'if (s_resumePace < std::size(kPaceSteps)) s_paceStep = s_resumePace;' in taken
assert 'if (s_resumeLift < std::size(kLiftSteps)) s_liftStep = s_resumeLift;' in taken and 's_pace = kPaceSteps[s_paceStep];' in taken
#b42 recoil gives a weapon named in its blacklist folder no recoil
assert (root / 'mod/config/B42Recoil/Blacklist/DrvVertibirdDoorGun.ini').is_file()
assert '<ClCompile Include="drivables\\PilotAim.cpp" />' in (root / 'DrivablesNVSE.vcxproj').read_text()
assert 'float Pace(UInt32 vehicleID) { return s_vehicleID && s_vehicleID == vehicleID ? s_pace : 1.0f; }' in seat
assert 'bank->navigation.ordered = s_pace > 0 ? s_pace : 1.0f;' in body(seat, 'void Update(float dt)', 'bool Eye(')
assert 'bank->navigation.ordered = 1.0f;' in body(seat, 'void Left(UInt32 vehicleID', 'void Carry(')
navigation = flat('drivables/RideNavigation.cpp')
assert 'return OwnCruiseMS(state, config, tuning) * (state.ordered > 0 ? state.ordered : 1.0f);' in navigation
assert 'PlayerSeat' not in body(navigation, 'DriveActions Controls(', 'bool LoadRoute(')
core = flat('Drivables.cpp')
stand = body(core, 'if (s_aiDriving && (PlayerSeat::Pace(veh->refID) <= 0 || s_cur->spentFuse > 0)) {', 'Racing::RiderControls(')
assert 's_actions = DriveActions(); s_actions.brake = 1;' in stand
assert 's_cur->navigation.route.stuckTime = s_cur->navigation.pursuit.stuckTime = s_cur->navigation.wander.stuckTime = 0;' in stand
assert core.index('if (Racing::Hold(veh->refID)) {') < core.index('if (s_aiDriving && (PlayerSeat::Pace(veh->refID) <= 0 || s_cur->spentFuse > 0)) {')
assert 'bank->navigation.ordered = 1.0f;' in body(core, 'static void ResetRideFields(VehicleSessionState* bank)', 'bank->rideEndReason')
#a tap of the ready control switches the ride's thermal sight, which goes off with the seat
thermal = body(seat, 'static void SwitchThermal(TESObjectREFR* vehicle, float dt)', 'static void TakeResumed(')
assert 'if (!s_thermalFitted) return;' in thermal and 'RideControls::ControlHeld(RideControls::kReadyItem)' in thermal
assert 'if (s_readyHold > 0 && s_readyHold < kThermalTap) {' in thermal and 'ThermalView::Update(vehicle, nullptr, false, dt);' in thermal
assert 'if (s_thermalFitted) ThermalView::Off("seat left");' in body(seat, 'void Left(UInt32 vehicleID', 'void Carry(')
assert '|| PlayerSeat::ThermalFitted())' in body(core, 'ThermalView::UpdateAudio(', 'TimeGlobal::Get()->lastSecondsPassed')
#the passenger's cards
hints = flat('drivables/HintsPolicy.h')
for card in ('"seat.pace", R(Ride::OnFoot), Kind::Basic, State::PassengerDriver', '"seat.thermal", R(Ride::OnFoot), Kind::Situation, State::PassengerThermal',
             '"seat.leave", R(Ride::OnFoot), Kind::Basic, State::Passenger',
             '"seat.flight", R(Ride::OnFoot), Kind::Situation, State::PassengerPilot'):
    assert card in hints, card
shown = flat('drivables/Hints.cpp')
assert 'if (!s_riding && in.passenger) states |= Bit(State::Passenger);' in shown
assert 'if (!s_riding && in.passenger && !in.passengerPilot) states |= Bit(State::PassengerDriver);' in shown
#the two cards that name the seat's orders show with the tips off as well, the pilot's before the thermal card
assert hints.index('"seat.flight"') < hints.index('"seat.thermal"')
for card in ('seat.flight', 'seat.pace'):
    row = hints[hints.index(f'{{"{card}"'):]
    assert row[:row.index('},')].endswith('false, true'), card
assert 'if (kHints[i].repeat || (!tips && !kHints[i].always) || !Eligible(runtime, progress, settings, frame, i)) continue;' in hints
assert 'int next = Pick(runtime, progress, settings, frame, progress.mode == HintMode::On);' in hints
#left and right step an ai pilot's height over the ground, the pilot's height control adds it to its own
lift = body(seat, 'static void OrderLift()', 'static void OrderAim()')
assert 'constexpr float kLiftSteps[] = {-400.0f, 0, 900.0f, 2200.0f};' in flat('drivables/PlayerSeat.h')
assert 'RideControls::ControlHeld(RideControls::kRight) || stick > RideControls::kStickThreshold' in lift
assert 'RideControls::ControlHeld(RideControls::kLeft) || stick < -RideControls::kStickThreshold' in lift
assert 'bool pressed = (higher || lower) && !s_liftHeld;' in lift and 'CornerMessage(kSteps[s_liftStep]);' in lift
assert 'if (s_vtol) OrderLift();' in update and 'bank->navigation.orderedLift = kLiftSteps[s_liftStep] + PilotAim::Lift(s_vehicleID);' in update
assert 'bank->navigation.orderedLift = 0;' in left
assert 'bank->navigation.orderedLift = 0;' in body(core, 'static void ResetRideFields(VehicleSessionState* bank)', 'bank->rideEndReason')
assert 'in.cruiseGap = s_cfgGlobal.aiFlightHeight + kBreakLift + nav.orderedLift;' in flat('drivables/AirCombat.cpp')
assert -400.0 + 600.0 + 300.0 > 300.0, 'the lowest step sits under the height the pilot never goes below'
for token, control in (('Forward', 'kForward'), ('Back', 'kBackward'), ('Ready', 'kReadyItem'), ('Sneak', 'kCrouch'), ('Left', 'kLeft'), ('Right', 'kRight')):
    assert f'!strncmp(name, "{token}", {len(token)})) {{ BoundControl(RideControls::{control}, pad, label);' in shown, token
feed = flat('drivables/PresentationFeed.cpp')
assert 'in.passenger = !riding && PlayerSeat::Vehicle() != 0;' in feed and 'in.passengerThermal = in.passenger && PlayerSeat::ThermalFitted();' in feed
assert 'in.passengerPilot = in.passenger && PilotAim::Offered(PlayerSeat::Vehicle());' in feed
#a kill cam in the seat names the press that ends it, with the tips off as well, until that press has been made once
row = hints[hints.index('{"seat.killcam"'):]
row = row[:row.index('},')]
assert 'State::PassengerKillCam, "{Activate} Skip the kill cam. You stay in your seat.", kEvent, false, true' in row and row.endswith('false, true')
alerts = body(hints, 'inline void Alerts(', 'inline Output Update(')
assert '!frame.calm || !settings.repeatCards || (progress.mode != HintMode::On && !hint.always)' in alerts
assert '(progress.learned[i] && hint.state != State::Bailout)' in alerts
assert 'in.passengerKillCam = in.passenger && pc->killCamTimer > 0;' in feed
assert 'in.passengerGuns = in.passenger && PlayerSeat::Guns() > 1;' in feed
assert 'if (!s_riding && in.passengerGuns) states |= Bit(State::PassengerGuns);' in shown
assert '"seat.guns", R(Ride::OnFoot), Kind::Situation, State::PassengerGuns' in hints and 'Hints::Used("seat.guns");' in seat
assert 'if (!s_riding && in.passengerKillCam) states |= Bit(State::PassengerKillCam);' in shown
assert 'if (down && !s_exitDown && killCam) Hints::Used("seat.killcam");' in update
#the pip-boy's list leaves the seat's gun out: the filter itself is entered, so search filters that wrap or restore
#the menu's operands (stewie's menu search writes 0x782620 back when it closes) still pass through it
listed = body(seat, 'static bool __cdecl HandedGun(', 'void InitHooks()')
assert 'return entry && entry->type && s_handedGunID && entry->type->refID == s_handedGunID;' in listed
listed_flat = re.sub(r'\s+', ' ', listed)
assert 'push dword ptr [esp + 4] call HandedGun add esp, 4 test al, al jz original mov al, 1 retn' in listed_flat
assert 'original: push ebp mov ebp, esp sub esp, 0x2C mov eax, 0x782626 jmp eax' in listed_flat
listed_init = re.sub(r'\s+', ' ', body(seat, 'void InitHooks()', 'void Orders('))
assert '{0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x2C}' in listed_init and 'std::memcmp((void*)0x782620, kListedPrologue, sizeof(kListedPrologue)) == 0' in listed_init
assert 'WriteRelJump(0x782620, (UInt32)ListedHook); SafeWrite8(0x782625, 0x90);' in listed_init
assert 'SafeWrite32(kAddr + 1' not in seat and 'ListedHook<' not in seat
#a seat of a ride that supplies a parachute packs one, as its controls do
assert 'bool ChutePlayerDriving() { return s_playerSession.driving || PlayerSeat::Vehicle() != 0; }' in core
supply = body(core, 'bool ChuteSupplyEnabled()', 'bool ChuteDriveCameraPinned()')
assert 'if (s_playerSession.driving) return s_playerSession.cfg.parachuteSupply;' in supply
assert 'const VehicleSessionState* ride = SessionForVehicle(PlayerSeat::Vehicle());' in supply and 'return ride && ride->cfg.parachuteSupply;' in supply
rides = (root / 'config/NewVegasDrivables.ini').read_text()
assert 'bParachuteSupply=1' in rides[rides.index('[Vehicle20]'):rides.index('[Vehicle21]')]
#a hull spent under an ai driver: a craft in the air comes down before it is wrecked, the player is put out of a ride
#that is down and the blast waits a fuse
spent = flat('drivables/SpentRide.cpp')
holds = body(spent, 'bool Holds(TESObjectREFR* ride, float dt)', 'bool Ejects(')
assert 'bool falling = IsVtolAircraft(bank.cfg) && bank.rotorAloft && bank.spentClock < kFallLongest;' in holds
assert 'if (!falling && !carried) return false;' in holds and 'if (bank.spentFuse < kFuse) return true;' in holds
assert holds.index('if (falling) return true;') < holds.index('s_ejectID = ride->refID;') < holds.index('bank.spentFuse = 0.001f;')
wrecked = body(core, 'bool spent = directHull && OneBody::Health(veh->refID) <= 0;', 'SwapHulkWithMotion(wreck, motion);')
assert 'if ((actor && actor->GetDead()) || (spent && !SpentRide::Holds(veh, dt))) {' in wrecked
assert 's_cur->rotorAloft = !in.support || in.gap > in.restGap + 16.0f;' in core
assert 's_cur->spentClock = s_cur->spentFuse = 0;' in core
assert 'if (SpentRide::Ejects(s_vehicleID, fell) && BailPlayerFromSeat()) {' in update
assert 'fminf(SpentRide::kCrashHurt, player->avOwner.GetActorValue(kAVCode_Health) - SpentRide::kCrashLeft)' in update
assert 'if (s_aiDriving && damage.stage && PlayerSeat::Vehicle() == veh->refID)' in core
project = (root / 'DrivablesNVSE.vcxproj').read_text()
for unit in ('SpentRide', 'SeatGauge'):
    assert f'<ClCompile Include="drivables\\{unit}.cpp" />' in project, unit
#ground fire: the ride is heard in the carried player's place, most rounds that reach the player on the door seat are
#spent on the hull, a pilot whose craft is badly hurt leaves what it circles once, a hostile circled is made to notice
assert 'PostRiderDetectionEvent((TESObjectREFR*)form, s_aircraft, dt);' in update
assert 'SealedCab::Cover(s_held ? player->refID : 0, s_vehicleID, s_hullCover);' in update and 'SealedCab::Cover(0, 0, 0);' in left
assert 's_hullCover = rules && OneBody::IsHull(vehicle->refID) ? rules->hullCover : 0;' in seat
sealed = flat('drivables/SealedCab.cpp')
takes = body(sealed, 'static bool CoverTakes(Actor* target, const HitData* data)', 'static bool AttackerIsCreature(')
assert '!data->projectile || (data->flags & kHitExplosion)) return false;' in takes
assert takes.index('s_coverOwed += 1.0f - s_coverShare;') < takes.index('if (s_coverOwed < 1.0f) return true;') < takes.index('s_coverOwed -= 1.0f;')
hit = body(sealed, 'static void __fastcall HitMeHook(', 'static void ApplyReach(')
assert 'if (!vehicleID && mainThread && target && data && CoverTakes(target, data)) {' in hit
assert hit.index('route = HitRoute::Hull;') < hit.index('if (route == HitRoute::Native) {')
owed, reached = 0.0, 0
for _ in range(100):
    owed += 1.0 - 0.75
    if owed >= 1.0:
        owed -= 1.0
        reached += 1
assert reached == 25, reached
assert 'seat.hullCover = value;' in body(keys, '!strcmp(suffix, "HullCover")) {', 'return true;')
assert 'fPassenger2HullCover=0.75' in rides[rides.index('[Vehicle20]'):rides.index('[Vehicle21]')]
steered = body(aim, 'void Update(UInt32 vehicleID, float dt)')
assert 'if (s_kind != kLand && s_brokeID != vehicleID && bank->rotorDamageStage >= kBreakStage) {' in steered
assert steered.index('s_brokeID = vehicleID;') < steered.index('s_kind = kTour;') < steered.index('RideNavigation::State& nav = bank->navigation;')
assert 's_ejectFell = bank.rotorFallAge < kCrashRecent;' in spent
assert 's_cur->rotorFallAge = s_cur->rotorAloft && damage.stage >= 3 ? 0 : s_cur->rotorFallAge + dt;' in core
#the passenger reads the hull's health and the gun in hand off its own gauge
gauge = body(seat, 'static void Gauge()', 'static void TakeResumed(')
assert 'SeatGauge::Show(DashboardAccess::HealthPercent((TESObjectREFR*)ride) * 0.01f, name);' in gauge
assert 'SeatGauge::Hide();' in left and 'frame.seatShown = SeatGauge::Visible();' in flat('drivables/Overlays.cpp')
#a frame is drawn for the gauge alone, with no card up
assert '|| HordeChallenge::Active() || SeatGauge::Visible() || Balloon::GaugeVisible() || HangGlider::GaugeVisible() || TrafficDraw::Enabled() || TrainHud::Visible());' in flat('drivables/ConfigMenu.cpp')
#a driver the ride refuses goes back where it stood, and the door's refusal reads as one
seated = body(core, 'static UInt32 SeatDriver(TESObjectREFR* vehicle', 'UInt32 AddDriver(')
assert 'NiVector3 stood = driver->position;' in seated and 'else TeleportActor(driver, stood);' in seated
assert 'lent ? "No one is here to take the controls." : "No driver pool, name a base."' in seated
ini = (root / 'config/NewVegasDrivables.ini').read_text()
assert 'fPassenger2LookArc=75' in ini[ini.index('sPassenger2DoorNode=VertibirdBayDoor'):][:400]
drawn = flat('drivables/DriveCamera.cpp')
assert 'AlignFirstPersonArms(pc, camera->m_transformWorld.translate);' in body(drawn, 'static void AlignHorseFirstPersonArms(', 'static void HoldFirstPersonArms(')
assert 'PlayerSeat::InitHooks();' in flat('Drivables.cpp')
free = body(seat, 'void Free(Actor* actor', 'static bool ExitHeld()')
assert free.index('TakeGun(player);') < free.index('if (!s_held) return;')
assert 'SetPlayerControlFlags(player, player->pcControlFlags & ~(s_heldFlags & ~s_savedFlags));' in free
update = body(seat, 'void Update(float dt)', 'bool Eye(')
assert 'if (s_held && s_seatGunID && !s_handedGunID && !SaveLoadWindowOpen()) HandGun(player);' in update
hand = body(seat, 'static void HandGun(PlayerCharacter* player)', 'static void TakeGun(')
#the weapon the player carried is noted once a sitting: a change of the seat's gun leaves it put by
assert 'if (!s_priorKept && (!current || current->type != gun)) s_priorWeaponID' in hand and 's_priorKept = true;' in hand
assert 'if (player->GetItemCount(gun) <= 0) player->AddItem(gun, nullptr, 1);' in hand
assert 'player->EquipItem(gun, 1, nullptr, true, true, true);' in hand
back = body(seat, 'static void TakeGun(PlayerCharacter* player, bool restore = true)', 'UInt32 Take(')
#the equip lock refuses the engine's unequip, so it comes off, the gun is unequipped at once and every stack removed
assert 'constexpr UInt32 kAddr_UnequipNow = 0x88D7D0;' in seat
#the flash goes before the gun it belongs to, and the press that ends a kill cam never leaves the seat
assert back.index('player->baseProcess->ClearMuzzleFlash();') < back.index('ThisCall(kAddr_UnequipNow, player, gun, 1, worn, true, false, true);')
leaving = body(seat, 'void Update(float dt)', 'bool Eye(')
assert 'bool killCam = player->killCamTimer > 0 || s_killCamBefore > 0;' in leaving
assert 'bool pressed = down && !s_exitDown && !killCam;' in leaving
assert back.index('stack->data->RemoveByType(kXData_ExtraCannotWear);') \
    < back.index('if (worn) ThisCall(kAddr_UnequipNow, player, gun, 1, worn, true, false, true);') \
    < back.index('player->RemoveItem(gun, stack, 1, true, false, nullptr, 0, 0, true, false);') \
    < back.index('player->EquipItem(prior, 1, nullptr, true, false, true);')
assert 'player->UnequipItem(' not in back
assert 'if (restore && prior && player->GetItemCount(prior) > 0)' in back and 'if (restore) s_priorKept = false;' in back
#a loaded player was never handed this ride's gun
assert 's_handedGunID = 0;' in body(seat, 'void OnWorldReset()')

ini = configparser.ConfigParser(interpolation=None, strict=False)
ini.read(root / 'config/NewVegasDrivables.ini')
vertibird = ini['Vehicle20']
assert vertibird['bpassenger2door'] == '1' and vertibird['spassenger2doornode'] == 'VertibirdBayDoor'
assert vertibird['bpassenger2firstperson'] == '1' and int(vertibird['spassenger2weaponid'], 16) == 0xE0F
#no other seat holds the view or hands a gun
for name in ini.sections():
    for key in ini[name]:
        if key.endswith(('firstperson', 'weaponid', 'doornode')) and key.startswith(('bpassenger', 'spassenger')):
            assert name == 'Vehicle20', f'{name} {key}'

manifest = json.loads((root / 'tools/esp_manifest.json').read_text())
weapons = next(group for group in manifest['groups'] if group['signature'] == 'WEAP')['records']
gun = next(record for record in weapons if record.get('editor_id') == 'DrvVertibirdDoorGun')
assert gun['form_id'] == '01000E0F'
subs = {sub['type']: sub for sub in gun['subrecords']}
assert subs['FULL']['text'] == '5mm Door Cannon\0' and subs['MODL']['text'] == 'Weapons\\2HandHandle\\Minigun.NIF\0'
#no ammunition, repair list or modification slots, its first person model kept
assert not {'NAM0', 'REPL', 'WMI1', 'WMI2', 'SCRI'} & set(subs) and 'WNAM' in subs
worth, health, weight, damage, clip = struct.unpack('<iifhB', bytes.fromhex(subs['DATA']['hex']))
#the donor's weight and damage stay: a recoil mod that divides by the log of a gun's weight sends a weightless gun wild
assert worth == 0 and weight == 25 and health >= 1000000 and damage == 12
dnam = bytes.fromhex(subs['DNAM']['hex'])
assert struct.unpack_from('<I', dnam, 0)[0] == 8
#automatic, cannot be dropped, playable so the engine equips and draws it as any gun
assert dnam[12] & 0x02 and dnam[12] & 0x08 and not dnam[12] & 0x80
#its tracer is its own, the donor's flown fast enough to stay on the barrel's line from a craft crossing it
assert struct.unpack_from('<I', dnam, 36)[0] == 0x01000E10
shots = next(group for group in manifest['groups'] if group['signature'] == 'PROJ')['records']
tracer = {sub['type']: sub for sub in next(r for r in shots if r.get('editor_id') == 'DrvVertibirdDoorTracer')['subrecords']}
flags, kind, gravity, speed, reach = struct.unpack_from('<HHfff', bytes.fromhex(tracer['DATA']['hex']))
#still a hitscan tracer of the donor's reach
assert flags == 0x8D and kind == 1 and gravity == 0 and reach == 10000 and speed >= 40000
#the seat's other gun: the grenade machinegun with no ammunition, half its donor's rate, thrown straight, its grenade
#the donor's flown faster so that it reaches what it is aimed at from the air
launcher = {sub['type']: sub for sub in next(r for r in weapons if r.get('editor_id') == 'DrvVertibirdDoorLauncher')['subrecords']}
assert launcher['FULL']['text'] == '25mm Door Launcher\0' and not {'NAM0', 'REPL', 'WMI1', 'SCRI'} & set(launcher)
thrown = bytes.fromhex(launcher['DNAM']['hex'])
assert thrown[12] & 0x02 and thrown[12] & 0x08 and not thrown[12] & 0x80
assert struct.unpack_from('<I', thrown, 36)[0] == 0x01000E12 and struct.unpack_from('<f', thrown, 64)[0] == 1.5
assert struct.unpack_from('<ff', thrown, 16) == (0.5, 0.0)
grenade = {sub['type']: sub for sub in next(r for r in shots if r.get('editor_id') == 'DrvVertibirdDoorGrenade')['subrecords']}
flags, kind, gravity, speed, reach = struct.unpack_from('<HHfff', bytes.fromhex(grenade['DATA']['hex']))
assert not flags & 0x80 and flags & 0x02 and gravity == 1.5 and speed == 3500 and reach == 10000
assert int(vertibird['spassenger2secondweaponid'], 16) == 0xE11
assert (root / 'mod/config/B42Recoil/Blacklist/DrvVertibirdDoorLauncher.ini').is_file()
#the craft's searchlight is the passenger's while it is dark, aimed along the player's look
lit = body(seat, 'static void Light(TESObjectREFR* ride, float dt)', 'static void Gauge()')
assert 'bool dark = AutomaticHeadlightsWanted(ride);' in lit and 'if (!s_litKnown && dark) {' in lit
assert 'Searchlight::Follow(ride, s_lit);' in lit and 'Searchlight::Update(ride, &aim, dt, false);' in lit
#the lamp is switched as a car's lights are: the lights key, or up on a pad's d-pad
assert '(key && RideControls::KeyHeldRaw(key)) || (RideControls::Pad().buttons & kPadLights)' in lit and 'kJump' not in lit
assert 'Put(layout, Action::Lights, PadButton(kPadUp));' in flat('drivables/RideControlsPolicy.h')
assert lit.index('if (down && !s_litDown) {') < lit.index('s_lit = !s_lit;') < lit.index('Searchlight::Follow(ride, s_lit);')
#a pilot stopped on its way climbs over what stopped it, three steps at most, then gives up what it flies to, so its
#steering never calls the ride wedged in the air
blocked = body(aim, 'static void Blocked(RideNavigation::State& nav, const TESObjectREFR* vehicle)', 'static void Steer(')
assert blocked.index('nav.wander.strikes = 0;') < blocked.index('if (s_clearLift < kClimbMost) {') < blocked.index('s_placeID = s_preyID = 0;')
assert 's_clearLift += kClimbStep;' in blocked and 's_blockedPreyID = s_preyID;' in blocked and 'actor->refID == s_blockedPreyID) continue;' in aim
assert 'if (nav.wander.strikes > 0) Blocked(nav, vehicle);' in steered and 'if (s_clearLift > 0 && s_clearClock >= kClimbHold) {' in steered
assert 'constexpr float kClimbStep = 600.0f, kClimbMost = 1800.0f, kClimbHold = 20.0f;' in flat('drivables/PilotAim.h')
assert 'constexpr int kMaxStrikes = 6;' in flat('dynamics/WanderSteer.h')
assert 'float Lift(UInt32 vehicleID) { return s_owned && s_vehicleID == vehicleID ? s_clearLift : 0; }' in aim
#a ride that ends in the air drops the player it carries the way the exit key does, into a fall the parachute can end
stopped = body(core, 'static void StopDriving(bool placeAtVehicle, bool audioFade, bool deferPlayerHandoff,', 'const bool closeAiSession')
assert stopped.index('DropCarriedPlayer();') < stopped.index('MountSwimming::Stop(')
dropped = body(core, 'static void DropCarriedPlayer()', 'static void StopDriving(bool placeAtVehicle, bool audioFade, bool deferPlayerHandoff,')
assert 's_cur != &s_playerSession && s_driving && s_aiDriving && s_cur->rotorAloft && PlayerSeat::Vehicle() == s_vehRefID' in dropped
assert 'BailPlayerFromSeat();' in dropped
#the loaded area's own boundary is held off a craft the player rides in as it is off one the player flies
flown = body(core, 'static const VehicleSessionState* PlayerFlight()', 'static SoundPlayback::Source CurrentSoundSource();')
assert 'if (s_playerSession.driving && s_playerSession.driveActive) return &s_playerSession;' in flown
assert 'const VehicleSessionState* ride = SessionForVehicle(PlayerSeat::Vehicle());' in flown
assert 'return ride && IsAiBank(ride) && ride->driving && ride->aiDriving ? ride : nullptr;' in flown
assert 'const auto* bank = PlayerFlight();' in flown and 'actor != PlayerCharacter::GetSingleton()' in flat('drivables/FlightBoundary.cpp')
#no hostile is made to fight: what the hostiles near the craft make of the player is only written to the log
assert 'if (s_aircraft && form && form->GetIsReference()) GroundWatch::Update((TESObjectREFR*)form, dt);' in update
watch = flat('drivables/GroundWatch.cpp')
assert 'ThisCall<SInt32>(0x8A8230, actor, player)' in watch and '#if DRIVABLES_BUILD_MODE == 0' in watch
for forced in ('ForceAttackActor', 'StartCombat', 'SetWantsWeaponOut'):
    assert forced not in watch and forced not in aim, forced
assert '<ClCompile Include="drivables\\GroundWatch.cpp" />' in project
assert 'Searchlight::Gate((flightPresentationAllowed || seatLight) && std::isfinite(dt) && dt > 0.0001f);' in core
assert 'if (!seatLight && (!s_playerSession.driving || !UsesRotorcraftPresentation(s_playerSession.cfg))) Searchlight::Reset();' in core
followed = body(flat('drivables/Searchlight.cpp'), 'void Follow(TESObjectREFR* hull, bool lit)', 'static bool Pool()')
assert 'Mode mode = lit && Find(hull->GetRefNiNode(), "SearchlightBeam") ? kAim : kOff;' in followed
#the craft the player rides in is heard from inside and its wash is never the one left out
rotors = flat('drivables/Rotorcraft.cpp')
assert 'UInt32 own = s_playerSession.driveActive ? s_playerSession.vehRefID : PlayerSeat::Vehicle();' in rotors
assert 'bool player = own && own == it->first;' in rotors
assert 's_aiDriving && PlayerSeat::Vehicle() != s_vehRefID, s_cur->flightAuthority}' in core
#a free door seat on a ride an npc drives is boarded at its door, the driver's ride is not taken
policy = flat('drivables/VehicleServicePolicy.h')
assert 'if (state.riddenByNpc) return state.seatOffered ? kBoard : kRob;' in policy
assert 'case kBoard: std::snprintf(label, sizeof(label), "Ride as passenger");' in policy
reach = flat('drivables/VehicleInteraction.cpp')
assert 'state.seatOffered = SeatBoarding::Offered(vehicle) != 0;' in reach
assert 'if (state.seatOffered) return kBoard;' in policy[policy.index('if (state.keyRequired && !state.keyPresent) return kLocked;'):]
assert 'interaction != VehicleServicePolicy::kBoard' in body(reach, 'void UpdateOneBodyPrompt(', 'static void SetActivatePromptText(')
#the press that boards never also takes the ride from where the player stands
assert 'if (slot == kMaxAiSessions || competing || SeatBoarding::Offered(xref)) {' in body(reach, 'void UpdateRobProximity(', 'void ResetRobPrompts()')
boarding = flat('drivables/SeatBoarding.cpp')
offered = body(boarding, 'UInt32 Offered(TESObjectREFR* ride)', 'void Board(')
assert 'if (!place.doorNode[0] || SeatOccupancy::Inspect(ride->refID, seat, info)) continue;' in offered
assert 'return pilotID && Hostility::Attacks(pilotID, player->refID) ? 0 : seat + 1;' in offered
assert 'VehicleInteractionAccess::PlayerRideBlocksPrompt()) return 0;' in offered
board = body(boarding, 'void Board(')
assert 'if (PlayerSeat::Take(ride, seat, &error))' in board
#an empty ride that is the player's to use gets a pilot: a companion with the player, or one spawned, and waits on the ground for its first order
pilot = body(boarding, 'static UInt32 Pilot(', 'UInt32 Offered(')
assert 'if (!RideRequests::Contains(ride->refID) && !VehicleAccess::Prompt(ride, nullptr)) rules = ProfileForVehicle(ride);' in pilot
assert board.index('AppointDriver(ride, companion, &error)') < board.index('PilotAim::Grounded(rideID);') < board.index('PlayerSeat::Resume(rideID, seat);')
assert 'ref->baseForm->typeID != kFormType_TESNPC' in boarding and 'IsAiSessionDriver(actor->refID) || SeatOccupancy::IsSeatedOccupant(actor->refID)' in boarding
assert 'return SeatDriver(vehicle, driver, nullptr, kNav_Hold, true, outError);' in core and 'return SeatDriver(vehicle, nullptr, driverBase, kNav_Wander, false, outError);' in core
assert 'request.driverSpawned = lent && spawned;' in core
assert 's_landedID = vehicleID; s_landedBrain = true;' in body(aim, 'void Grounded(UInt32 vehicleID)', 'bool Aimed(')
#a pilot the player put at the controls is never robbed: the ride reads as the player's own and is handed back
assert 'NpcDrivesVehicle(vehicle->refID) && !VehicleInteractionAccess::Lent(vehicle->refID);' in reach
assert 'if (slot == kMaxAiSessions || VehicleInteractionAccess::LentAt(slot)) return false;' in reach
assert '|| VehicleInteractionAccess::LentAt(i)) continue;' in reach
assert 'RobbableProfile(*mountConfig) && !bank->lent;' in core and 'bank->lent = req.lent;' in core and 'out.lent = b.lent;' in core
assert 'bank->lent = false;' in body(core, 'static void ResetRideFields(VehicleSessionState* bank)', 'bank->rideEndReason')
assert 'ser->WriteRecord8(r.lent ? 1 : 0);' in requests and 'if (version >= 7) r.lent = ser->ReadRecord8() != 0;' in requests and 'req.lent = r.lent;' in requests
assert '!req.lent && !VehicleAccess::NpcMayUse(veh, driver)' in requests
assert int(re.search(r'constexpr UInt32 kRideRecordVersion = (\d+);', requests).group(1)) >= 7
assert core.count('if (interaction == VehicleServicePolicy::kBoard) { SeatBoarding::Board(') == 2
print('PASS a door seat opens its door while taken, holds the player in first person and hands over a gun that stays in hand')
