#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameExtraData.h"
#include "nvse/GameProcess.h"
#include "nvse/GameOSDepend.h"
#include "nvse/GameUI.h"
#include "nvse/nvse/SafeWrite.h"
#include <cstring>
#include "drivables/RideContinuation.h"
#include "drivables/Log.h"
#include "dynamics/ContactFilter.h"
#include "dynamics/DynamicsCore.h"
#include "dynamics/TumbleCore.h"
#include "dynamics/HavokBody.h"
#include "dynamics/GroundHitSelection.h"
#include "dynamics/TyrePatch.h"
#include "dynamics/SkidMarks.h"
#include "audio/BicycleAudioState.h"
#include "audio/VehicleImpactProfile.h"
#include "camera/RiderFirstPerson.h"
#include "camera/VehicleCameraState.h"
#include "drivables/Config.h"
#include "drivables/CoreState.h"
#include "drivables/DriveCamera.h"
#include "drivables/ConfigMenu.h"
#include "drivables/EngineUI.h"
#include "drivables/Hints.h"
#include "drivables/HudApi.h"
#include "drivables/MountProxyPair.h"
#include "drivables/MountedPlayerController.h"
#include "drivables/NpcPassengers.h"
#include "drivables/PilotAim.h"
#include "drivables/PlayerSeat.h"
#include "drivables/RideControls.h"
#include "drivables/RideEvents.h"
#include "drivables/RideRequests.h"
#include "drivables/OneBody.h"
#include "drivables/SealedCab.h"
#include "drivables/VehicleCombat.h"
#include "drivables/CameraShakeApi.h"
#include "drivables/DashboardAccess.h"
#include "drivables/GroundWatch.h"
#include "drivables/HeadlightRuntime.h"
#include "drivables/Searchlight.h"
#include "drivables/VehicleInteractionAccess.h"
#include "internal/xinput.h"
#include "drivables/SeatGauge.h"
#include "drivables/SeatOccupancy.h"
#include "drivables/SpentRide.h"
#include "drivables/ThermalView.h"
#include "drivables/VehicleServiceTransactions.h"
#include <windows.h>
#include <psapi.h>
#include <cmath>
#include <cstdlib>
#include <iterator>

namespace Drivables {
	void SuppressMappedControl(OSInputGlobals*, ControlCode);
}

namespace Drivables::PlayerSeat {
	static UInt32 s_vehicleID = 0, s_seat = 0, s_hullID = 0;
	static UInt8 s_savedFlags = 0, s_heldFlags = 0;
	static bool s_held = false;
	//the seat's own rules: its view held in first person, the gun it hands the player
	static bool s_firstPerson = false;
	static UInt32 s_seatGunID = 0, s_handedGunID = 0, s_priorWeaponID = 0;
	//the guns the seat changes between and the one in hand, the weapon the player carried is already put by
	static UInt32 s_seatGuns[2] = {}, s_gun = 0;
	static bool s_priorKept = false;
	//wheel notches since the last change, the d-pad side still down, s until the next change
	static int s_gunSteps = 0;
	static bool s_gunPad = false;
	static float s_gunWait = 0;
	constexpr UInt16 kPadLeft = 0x0004, kPadRight = 0x0008;
	//up on the d-pad, a car's lights button
	constexpr UInt16 kPadLights = 0x0001;
	//the ride's searchlight is the passenger's: lit from the first dark frame of a sitting until switched, the switch
	//still down
	static bool s_searchlight = false, s_lit = false, s_litKnown = false, s_litDown = false;
	//a key down as the seat is taken is the one that asked for it
	static bool s_exitDown = true;
	//the kill cam's timer a frame ago: the press that ends it is seen a frame after it has gone
	static float s_killCamBefore = 0;
	//the press that left the seat is still held
	static bool s_leaving = false;
	//the last view asked for came from the seated body's eye
	static bool s_eyeView = false;
	//radians: the seat's yaw in its ride, the arc its look is held within to each side of it
	static float s_seatYaw = 0, s_lookArc = 0;
	//the share of its own pace ordered of the driver, 0 a stand, the key that reached the driver's own pace still held,
	//a key down since the order began
	static float s_pace = 1.0f;
	static UInt8 s_paceStep = kPaceOwn, s_liftStep = kLiftOwn;
	static bool s_paceHeld = false, s_liftHeld = false;
	//the ride is a rotorcraft, its pilot takes a height
	static bool s_vtol = false;
	//s the seat has been settled under the black screen, below zero with the screen clear, and s waited for it to settle
	static float s_cover = -1.0f, s_coverWait = 0;
	//the pilot has been asked for its orders this sitting, the control that asks again is down
	static bool s_aimAsked = false, s_aimDown = false;
	//the ride carries a thermal sight, the ride flies, the seconds the sight's switch has been down
	static bool s_thermalFitted = false, s_aircraft = false;
	//the share of the rounds that reach the player on this seat that the ride's hull takes
	static float s_hullCover = 0;
	static float s_readyHold = 0;
	static CallDetour s_casingRig;

	struct Cost {
		double total = 0, peak = 0;
		unsigned calls = 0;
	};
	static Cost s_costs[kTimedParts];
	static double s_ticksPerMs = 0, s_frameTotal = 0, s_framePeak = 0;
	static long long s_lastFrame = 0;
	static unsigned s_frames = 0;

	static long long Ticks()
	{
		LARGE_INTEGER now;
		return QueryPerformanceCounter(&now) ? now.QuadPart : 0;
	}

	Timed::Timed(unsigned timedPart)
	{
#if DRIVABLES_BUILD_MODE == 0
		if (timedPart >= kTimedParts || !s_vehicleID) return;
		part = timedPart;
		start = Ticks();
#endif
	}

	Timed::~Timed()
	{
		if (!start || part >= kTimedParts || !(s_ticksPerMs > 0)) return;
		double ms = (Ticks() - start) / s_ticksPerMs;
		Cost& cost = s_costs[part];
		cost.total += ms;
		cost.calls++;
		if (ms > cost.peak) cost.peak = ms;
	}

	//once a frame while seated: the frame's length, and each second what the seat's parts took of it
	static void ReportCost()
	{
#if DRIVABLES_BUILD_MODE == 0
		if (!(s_ticksPerMs > 0)) {
			LARGE_INTEGER frequency;
			if (!QueryPerformanceFrequency(&frequency) || frequency.QuadPart <= 0) return;
			s_ticksPerMs = frequency.QuadPart / 1000.0;
		}
		long long now = Ticks();
		if (s_lastFrame && now > s_lastFrame) {
			double ms = (now - s_lastFrame) / s_ticksPerMs;
			s_frameTotal += ms;
			s_frames++;
			if (ms > s_framePeak) s_framePeak = ms;
		}
		s_lastFrame = now;
		if (s_frameTotal < 1000.0 || !s_frames) return;
		auto each = [](unsigned part) {
			return s_costs[part].total / s_frames;
		};
		//the process's own committed memory and the address space it has left, to see whether a flight eats either
		PROCESS_MEMORY_COUNTERS_EX memory = {};
		memory.cb = sizeof memory;
		MEMORYSTATUSEX space = {};
		space.dwLength = sizeof space;
		K32GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS*)&memory, sizeof memory);
		GlobalMemoryStatusEx(&space);
		Log("player seat memory: private %u MiB, address space free %u MiB", (unsigned)(memory.PrivateUsage >> 20),
			(unsigned)(space.ullAvailVirtual >> 20));
		Log("player seat cost: frames %u frame avg %.2f max %.2f ms, a frame's pose %.3f (carry %.3f, move %.3f) present %.3f x%u eye %.3f x%u, "
			"max pose %.3f carry %.3f move %.3f present %.3f eye %.3f ms",
			s_frames, s_frameTotal / s_frames, s_framePeak, each(kTimedPose), each(kTimedCarry), each(kTimedMove),
			each(kTimedPresent), s_costs[kTimedPresent].calls, each(kTimedEye), s_costs[kTimedEye].calls, s_costs[kTimedPose].peak,
			s_costs[kTimedCarry].peak, s_costs[kTimedMove].peak, s_costs[kTimedPresent].peak, s_costs[kTimedEye].peak);
		for (Cost& cost : s_costs) cost = Cost();
		s_frameTotal = s_framePeak = 0;
		s_frames = 0;
#endif
	}
	static UInt32 s_resumeVehicleID = 0, s_resumeSeat = 0;
	static UInt8 s_resumePace = kPaceOwn, s_resumeLift = kLiftOwn;
	static float s_resumeClock = 0;

	static UInt32 Refuse(const char** error, const char* why)
	{
		if (error) *error = why;
		return 0;
	}

	UInt32 Vehicle() { return s_vehicleID; }

	UInt32 Seat() { return s_vehicleID ? s_seat : 0; }

	bool Rides() { return s_vehicleID || s_leaving; }

	bool Carries(UInt32 refID) { return refID && s_vehicleID && (refID == s_vehicleID || refID == s_hullID); }

	//the seat's gun in the player's hands, equipped so that it cannot be put away
	static void HandGun(PlayerCharacter* player)
	{
		TESForm* gun = LookupForm(s_seatGunID);
		if (!gun || gun->typeID != kFormType_TESObjectWEAP) {
			Log("player seat: the seat's gun %08X is no weapon", s_seatGunID);
			s_seatGunID = 0;
			return;
		}
		//the weapon the player carried is noted at the seat's first gun, a change of gun leaves it put by
		ContChangesEntry* current = player->baseProcess ? player->baseProcess->GetWeaponInfo() : nullptr;
		if (!s_priorKept && (!current || current->type != gun)) s_priorWeaponID = current && current->type ? current->type->refID : 0;
		s_priorKept = true;
		if (player->GetItemCount(gun) <= 0) player->AddItem(gun, nullptr, 1);
		player->EquipItem(gun, 1, nullptr, true, true, true);
		player->SetWantsWeaponOut(true);
		s_handedGunID = s_seatGunID;
		Log("player seat: handed the seat's gun %08X, %08X put by", s_handedGunID, s_priorWeaponID);
	}

	//thiscall(actor, form, count, extra list, remove enchantment, lock, sound): the unequip itself, at once as the
	//inventory menu does it. Actor::UnequipItem queues it on a live process
	constexpr UInt32 kAddr_UnequipNow = 0x88D7D0;

	static ContChangesEntry* InventoryEntry(PlayerCharacter* player, TESForm* item)
	{
		//0x4BF220 = TESObjectREFR::GetInventoryChanges, cdecl, entry list at data+0
		void* changes = ((void*(__cdecl*)(TESObjectREFR*))0x4BF220)(player);
		ContChangesEntryList* list = changes ? *(ContChangesEntryList**)changes : nullptr;
		for (auto* node = list ? list->Head() : nullptr; node; node = node->next)
			if (node->data && node->data->type == item) return node->data;
		return nullptr;
	}

	//the gun leaves the player's hands: with the seat the weapon the player carried comes back to hand, for the
	//seat's other gun it stays put by
	static void TakeGun(PlayerCharacter* player, bool restore = true)
	{
		TESForm* gun = s_handedGunID ? LookupForm(s_handedGunID) : nullptr;
		TESForm* prior = s_priorWeaponID ? LookupForm(s_priorWeaponID) : nullptr;
		s_handedGunID = 0;
		if (!player || !gun) return;
		//the lock that keeps it in hand refuses the engine's own unequip as well, it comes off first
		ExtraDataList* worn = nullptr;
		ContChangesEntry* entry = InventoryEntry(player, gun);
		for (auto* stack = entry && entry->extendData ? entry->extendData->Head() : nullptr; stack; stack = stack->next) {
			if (!stack->data) continue;
			if (stack->data->HasType(kXData_ExtraCannotWear)) stack->data->RemoveByType(kXData_ExtraCannotWear);
			if (stack->data->HasType(kXData_ExtraWorn)) worn = stack->data;
		}
		//the gun's muzzle flash goes before the gun: the engine reads its node on the next change of view
		if (worn && player->baseProcess) player->baseProcess->ClearMuzzleFlash();
		//a queued unequip would outlive the gun it names
		if (worn) ThisCall(kAddr_UnequipNow, player, gun, 1, worn, true, false, true);
		SInt32 held = player->GetItemCount(gun);
		//stack by stack: a removal that names no extra list passes over a stack that has one
		for (SInt32 pass = 0; pass < 8 && player->GetItemCount(gun) > 0; pass++) {
			entry = InventoryEntry(player, gun);
			ExtraDataList* stack = entry && entry->extendData ? entry->extendData->Head()->data : nullptr;
			player->RemoveItem(gun, stack, 1, true, false, nullptr, 0, 0, true, false);
		}
		if (restore) s_priorKept = false;
		if (restore && prior && player->GetItemCount(prior) > 0) player->EquipItem(prior, 1, nullptr, true, false, true);
		Log("player seat: the seat's gun taken back (%d held, %s, %d left), %08X to hand", held,
			worn ? "unequipped" : "not in hand", player->GetItemCount(gun), prior ? prior->refID : 0);
	}

	UInt32 Take(TESObjectREFR* vehicle, UInt32 seatNumber, const char** error)
	{
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		if (!player || player->GetDead() || !player->GetRefNiNode()) return Refuse(error, "The player cannot take a seat now.");
		if (s_playerSession.driving || s_playerSession.transition.phase)
			return Refuse(error, "The player is driving or getting on a ride.");
		if (s_vehicleID) return Refuse(error, "The player already has a seat.");
		UInt32 seat = 0;
		if (!NpcPassengers::SeatBody(vehicle, player, seatNumber, SeatOccupancy::kPlayer, &seat, error)) return 0;
		s_vehicleID = vehicle->refID;
		s_seat = seat;
		s_hullID = 0;
		s_exitDown = true;
		s_resumeVehicleID = 0;
		const VehicleSessionState* session = SessionForVehicle(vehicle->refID);
		const PassengerSeatConfig* rules = session ? &session->cfg.passengerSeats[seat - 1] : nullptr;
		s_firstPerson = rules && rules->firstPerson;
		s_seatGuns[0] = rules && rules->weaponLow ? SiblingFormID(vehicle, rules->weaponLow) : 0;
		s_seatGuns[1] = s_seatGuns[0] && rules->secondWeaponLow ? SiblingFormID(vehicle, rules->secondWeaponLow) : 0;
		s_seatGunID = s_seatGuns[s_gun = 0];
		s_priorKept = false;
		s_gunSteps = 0;
		s_gunWait = 0;
		s_searchlight = session && UsesRotorcraftPresentation(session->cfg);
		s_lit = s_litKnown = false;
		s_litDown = true;
		GroundWatch::Reset();
		s_seatYaw = rules ? rules->yawOffset * kRadians : 0;
		s_lookArc = rules ? rules->lookArc * kRadians : 0;
		s_thermalFitted = session && session->cfg.thermalSight;
		s_hullCover = rules && OneBody::IsHull(vehicle->refID) ? rules->hullCover : 0;
		s_aircraft = session && (IsVtolAircraft(session->cfg) || session->cfg.fixedWing);
		s_vtol = session && IsVtolAircraft(session->cfg);
		s_liftStep = kLiftOwn;
		s_liftHeld = true;
		s_pace = 1.0f;
		s_paceStep = kPaceOwn;
		s_paceHeld = true;
		s_aimAsked = false;
		s_aimDown = true;
		s_readyHold = 0;
		s_cover = s_coverWait = 0;
		TileFloat(HudTileChild(HudRootTile(), "vehMountSCR"), "alpha", 255.0f);
		QueueVehicleEvent(s_vehicleID, player->refID, kVev_SeatEnter);
		const char* name = vehicle->baseForm ? vehicle->baseForm->GetEditorID() : nullptr;
		Log("player seat: seat %u of %s %08X taken", seat, name && *name ? name : "vehicle", s_vehicleID);
		return seat;
	}

	bool Request(TESObjectREFR* vehicle, UInt32 seat, const char** error)
	{
		if (vehicle && !s_vehicleID && !SessionForVehicle(vehicle->refID) && RideRequests::Contains(vehicle->refID)) {
			Resume(vehicle->refID, seat);
			return true;
		}
		return Take(vehicle, seat, error) != 0;
	}

	bool Leave(const char* reason)
	{
		return s_vehicleID && SeatOccupancy::ReleaseSeat(s_vehicleID, s_seat, reason ? reason : "left");
	}

	void Left(UInt32 vehicleID, UInt32 seat, const char* reason)
	{
		Log("player seat: seat %u of %08X left, %s", seat, vehicleID, reason ? reason : "released");
		if (PlayerCharacter* player = PlayerCharacter::GetSingleton())
			QueueVehicleEvent(vehicleID, player->refID, kVev_SeatExit);
		if (vehicleID != s_vehicleID) return;
		if (s_thermalFitted) ThermalView::Off("seat left");
		if (VehicleSessionState* bank = SessionForVehicle(vehicleID)) {
			bank->navigation.ordered = 1.0f;
			bank->navigation.orderedLift = 0;
		}
		s_vtol = false;
		s_liftStep = kLiftOwn;
		PilotAim::Clear(vehicleID);
		SeatGauge::Hide();
		SealedCab::Cover(0, 0, 0);
		if (s_cover >= 0) TileFloat(HudTileChild(HudRootTile(), "vehMountSCR"), "alpha", 0);
		s_cover = -1.0f;
		s_vehicleID = s_seat = s_hullID = 0;
		s_seatGunID = s_seatGuns[0] = s_seatGuns[1] = 0;
		s_firstPerson = s_thermalFitted = s_searchlight = false;
		s_lookArc = 0;
		s_pace = 1.0f;
		s_paceStep = kPaceOwn;
	}

	void Carry(Actor* actor, TESObjectREFR* vehicle, const VehicleSessionState& session, const NiVector3& seat,
		const NiVector3& parked)
	{
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		if (!player || actor != player || !vehicle) return;
		Timed timed(kTimedCarry);
		s_hullID = session.hkProxyID;
		bool paired = MountProxyPair::BindVehicle(player, vehicle, session.hkProxyID);
		{
			Timed move(kTimedMove);
			TeleportActor(player, paired ? seat : parked);
		}
		MountedPlayerController::Hold(player);
		if (!s_held) {
			s_savedFlags = player->pcControlFlags;
			s_heldFlags = kControlMask | (s_firstPerson ? kViewControl : 0);
			s_held = true;
			player->autoMove = false;
			if (s_firstPerson && player->IsThirdPerson()) player->ToggleFirstPerson(true);
			Log("player seat: capsule %s, control flags %02X", paired ? "in its seat" : "parked over the ride, its pairing refused",
				s_savedFlags);
		}
		SetPlayerControlFlags(player, player->pcControlFlags | s_heldFlags);
		//a seat with a look arc holds the look within it of the way the seat faces
		float off = std::remainder(player->rotation.z - session.heading - s_seatYaw, kTurn);
		if (s_lookArc <= 0 || std::fabs(off) <= s_lookArc) return;
		float yaw = std::fmod(player->rotation.z - off + (off < 0 ? -s_lookArc : s_lookArc), kTurn);
		player->rotation.z = yaw < 0 ? yaw + kTurn : yaw;
	}

	float Pace(UInt32 vehicleID) { return s_vehicleID && s_vehicleID == vehicleID ? s_pace : 1.0f; }

	bool ThermalFitted() { return s_vehicleID && s_thermalFitted; }

	UInt32 Guns() { return !s_vehicleID ? 0 : s_seatGuns[1] ? 2
			: s_seatGuns[0]                                 ? 1
															: 0; }

	bool Searchlit() { return s_vehicleID && s_searchlight; }

	void Free(Actor* actor, const char* why)
	{
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		if (!player || actor != player) return;
		MountProxyPair::Unbind(player->refID);
		if (MountedPlayerController::Owned()) MountedPlayerController::Restore(player, why ? why : "seat");
		TakeGun(player);
		if (!s_held) return;
		s_held = false;
		SetPlayerControlFlags(player, player->pcControlFlags & ~(s_heldFlags & ~s_savedFlags));
	}

	static bool InputOpen()
	{
		InterfaceManager* ui = InterfaceManager::GetSingleton();
		return ui && ui->currentMode == 1 && !ui->pipBoyMode && !ConsoleIsOpen() && !ConfigMenu::IsOpen();
	}

	static bool ExitHeld() { return InputOpen() && RideControls::ControlHeld(RideControls::kActivate); }

	void SuppressWheel(OSInputGlobals* input)
	{
		if (input && s_vehicleID && s_handedGunID && s_seatGuns[1] && InputOpen())
			input->currMouseWheelScroll = input->lastMouseWheelScroll = 0;
	}

	void Withhold(OSInputGlobals* input)
	{
		if (!input || !s_vehicleID || !InputOpen()) return;
		//the d-pad's buttons a seat uses never reach the engine's quick keys: up for a lamp, the sides for a second gun
		UInt16 pad = s_searchlight ? kPadLights : 0;
		if (s_handedGunID) {
			SuppressMappedControl(input, eCtrlID_ReadyItem);
			if (s_seatGuns[1]) {
				//the wheel changes the seat's gun, the engine's zoom never sees it
				if (input->currMouseWheelScroll) s_gunSteps += input->currMouseWheelScroll > 0 ? 1 : -1;
				input->currMouseWheelScroll = input->lastMouseWheelScroll = 0;
				pad |= kPadLeft | kPadRight;
			}
		}
		//0x11F35A8 and 0x11F35B8 are the game's stored pad state and the one before it
		if (pad)
			for (UInt32 stored : {0x11F35A8u, 0x11F35B8u}) ((XINPUT_GAMEPAD_EX*)stored)->wButtons &= ~pad;
	}

	static void Tell(const char* what)
	{
		char line[64];
		snprintf(line, sizeof line, what, s_aircraft ? "pilot" : "driver");
		CornerMessage(line);
	}

	//forward and back are the passenger's orders to the driver: a press is a step faster or slower, the lowest a stand
	static void OrderPace()
	{
		bool open = InputOpen();
		//a stick pushed more sideways than along is a height order
		int stick = abs(RideControls::Pad().leftY) >= abs(RideControls::Pad().leftX) ? RideControls::Pad().leftY : 0;
		bool faster = open && (RideControls::ControlHeld(RideControls::kForward) || stick > RideControls::kStickThreshold);
		bool slower = open && !faster
			&& (RideControls::ControlHeld(RideControls::kBackward) || stick < -RideControls::kStickThreshold);
		bool pressed = (faster || slower) && !s_paceHeld;
		s_paceHeld = faster || slower;
		if (!pressed) return;
		Hints::Used("seat.pace");
		UInt8 before = s_paceStep;
		if (faster && s_paceStep + 1 < std::size(kPaceSteps)) ++s_paceStep;
		else if (slower && s_paceStep > 0) --s_paceStep;
		s_pace = kPaceSteps[s_paceStep];
		//the step is named on every press, at the end of the range too
		static const char* const kSteps[] = {nullptr, "Your %s goes slowly.", "Your %s is at cruising speed.", "Your %s is at full speed."};
		if (s_paceStep) Tell(kSteps[s_paceStep]);
		else Tell(s_aircraft ? "Your %s hovers." : "Your %s stops.");
		if (before != s_paceStep) Log("player seat: the driver is ordered to %.0f%% of its pace", s_pace * 100.0f);
	}

	//left and right are the passenger's orders to an ai pilot: a press is a step lower or higher over the ground
	static void OrderLift()
	{
		bool open = InputOpen();
		int stick = abs(RideControls::Pad().leftX) > abs(RideControls::Pad().leftY) ? RideControls::Pad().leftX : 0;
		bool higher = open && (RideControls::ControlHeld(RideControls::kRight) || stick > RideControls::kStickThreshold);
		bool lower = open && !higher && (RideControls::ControlHeld(RideControls::kLeft) || stick < -RideControls::kStickThreshold);
		bool pressed = (higher || lower) && !s_liftHeld;
		s_liftHeld = higher || lower;
		if (!pressed) return;
		Hints::Used("seat.flight");
		UInt8 before = s_liftStep;
		if (higher && s_liftStep + 1 < std::size(kLiftSteps)) ++s_liftStep;
		else if (lower && s_liftStep > 0) --s_liftStep;
		static const char* const kSteps[] = {"Your pilot flies low.", "Your pilot flies at its usual height.", "Your pilot flies high.",
			"Your pilot flies very high."};
		CornerMessage(kSteps[s_liftStep]);
		if (before != s_liftStep) Log("player seat: the pilot is ordered %+.0f units from its own height", kLiftSteps[s_liftStep]);
	}

	//the sneak control, given up in a seat, asks an ai pilot with no route for its orders
	static void OrderAim()
	{
		bool down = InputOpen() && RideControls::ControlHeld(RideControls::kCrouch);
		if (down && !s_aimDown) PilotAim::Ask(s_vehicleID);
		s_aimDown = down;
	}

	//black from the moment the seat is taken until the body, the view and the seat's gun have settled, then cleared
	static void Cover(float dt)
	{
		if (s_cover < 0) return;
		bool settled = s_held && (!s_seatGunID || s_handedGunID);
		s_coverWait += dt;
		if (settled || s_coverWait >= kCoverLongest) s_cover += dt;
		float left = 1.0f - (s_cover - kCoverHold) / kCoverClear;
		if (left <= 0) s_cover = -1.0f;
		TileFloat(HudTileChild(HudRootTile(), "vehMountSCR"), "alpha", left <= 0 ? 0 : fminf(left, 1.0f) * 255.0f);
	}

	//the ready control splits as it does for a pilot: a tap switches the ride's thermal sight
	static void SwitchThermal(TESObjectREFR* vehicle, float dt)
	{
		if (!s_thermalFitted) return;
		if (InputOpen() && RideControls::ControlHeld(RideControls::kReadyItem)) s_readyHold += dt;
		else {
			if (s_readyHold > 0 && s_readyHold < kThermalTap) {
				ThermalView::Toggle(vehicle);
				Hints::Used("seat.thermal");
			}
			s_readyHold = 0;
		}
		ThermalView::Update(vehicle, nullptr, false, dt);
	}

	//the wheel, or a side of a pad's d-pad, puts the seat's other gun in the player's hands
	static void ChangeGun(PlayerCharacter* player, float dt)
	{
		int steps = s_gunSteps;
		s_gunSteps = 0;
		bool pad = InputOpen() && (RideControls::Pad().buttons & (kPadLeft | kPadRight));
		if (pad && !s_gunPad) ++steps;
		s_gunPad = pad;
		s_gunWait -= dt;
		//a gun is never pulled out of a burst
		if (!steps || s_gunWait > 0 || !s_seatGuns[1] || !s_handedGunID || SaveLoadWindowOpen()
			|| RideControls::ControlHeld(RideControls::kAttack))
			return;
		s_gunWait = kGunChangeSeconds;
		s_gun ^= 1;
		TakeGun(player, false);
		s_seatGunID = s_seatGuns[s_gun];
		HandGun(player);
		TESForm* gun = s_handedGunID ? LookupForm(s_handedGunID) : nullptr;
		if (gun && gun->typeID == kFormType_TESObjectWEAP) CornerMessage(((TESObjectWEAP*)gun)->fullName.name.m_data);
		Hints::Used("seat.guns");
	}

	//the ride's searchlight follows the passenger's look: lit by itself in the dark, switched as a car's lights are, on
	//the lights key or up on a pad's d-pad
	static void Light(TESObjectREFR* ride, float dt)
	{
		bool dark = AutomaticHeadlightsWanted(ride);
		if (!s_litKnown && dark) {
			s_lit = s_litKnown = true;
			CornerMessage("Searchlight on. The lights key switches it.");
		}
		UInt8 key = RideControls::KeyFor(RideControls::Action::Lights);
		bool down = InputOpen() && ((key && RideControls::KeyHeldRaw(key)) || (RideControls::Pad().buttons & kPadLights));
		if (down && !s_litDown) {
			s_lit = !s_lit;
			s_litKnown = true;
			CornerMessage(s_lit ? "Searchlight on." : "Searchlight off.");
		}
		s_litDown = down;
		Searchlight::Follow(ride, s_lit);
		NiVector3 origin, direction;
		if (!CameraAimRay(origin, direction)) return;
		NiVector3 aim(origin.x + direction.x * kLightReach, origin.y + direction.y * kLightReach, origin.z + direction.z * kLightReach);
		Searchlight::Update(ride, &aim, dt, false);
	}

	//the hull's health and the gun in hand, for the passenger's own reading
	static void Gauge()
	{
		TESForm* ride = LookupForm(s_vehicleID);
		TESForm* gun = s_handedGunID ? LookupForm(s_handedGunID) : nullptr;
		const char* name = gun && gun->typeID == kFormType_TESObjectWEAP ? ((TESObjectWEAP*)gun)->fullName.name.m_data : nullptr;
		if (!s_held || s_cover >= 0 || !ride || !ride->GetIsReference()) SeatGauge::Hide();
		else SeatGauge::Show(DashboardAccess::HealthPercent((TESObjectREFR*)ride) * 0.01f, name);
	}

	static void TakeResumed(float dt)
	{
		TESForm* form = LookupForm(s_resumeVehicleID);
		TESObjectREFR* vehicle = form && form->GetIsReference() ? (TESObjectREFR*)form : nullptr;
		VehicleSessionState* bank = vehicle ? SessionForVehicle(vehicle->refID) : nullptr;
		bool driving = bank && IsAiBank(bank) && bank->driving && bank->aiDriving;
		s_resumeClock += dt;
		if (!driving && vehicle && s_resumeClock < kResumeWait) return;
		const char* error = nullptr;
		UInt32 vehicleID = s_resumeVehicleID, seat = s_resumeSeat;
		s_resumeVehicleID = 0;
		if (!driving || !Take(vehicle, seat, &error)) {
			Log("player seat: seat %u of ride %08X not taken, %s", seat, vehicleID, error ? error : "the ride never drove");
			return;
		}
		//the orders the save recorded stand again
		if (s_resumePace < std::size(kPaceSteps)) s_paceStep = s_resumePace;
		if (s_resumeLift < std::size(kLiftSteps)) s_liftStep = s_resumeLift;
		s_pace = kPaceSteps[s_paceStep];
	}

	void Update(float dt)
	{
		if (s_resumeVehicleID && !s_vehicleID && !SaveLoadWindowOpen()) TakeResumed(dt);
		if (s_leaving && !RideControls::ControlHeld(RideControls::kActivate)) s_leaving = false;
		if (!s_vehicleID) {
			s_lastFrame = 0;
			return;
		}
		ReportCost();
		//a seat the table let go without a word is no longer the player's
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		if (!player || SeatOccupancy::At(s_vehicleID, s_seat) != player->refID) {
			Free(player, "seat-lost");
			Left(s_vehicleID, s_seat, "the seat table no longer holds it");
			return;
		}
		//handed here, outside the seat table's own pass: an equip can run a script
		if (s_held && s_seatGunID && !s_handedGunID && !SaveLoadWindowOpen()) HandGun(player);
		//the control that draws it is withheld, so the wish for the seat's gun stands whatever lowered it: once it is the
		//gun in hand, the engine lowers the player's own weapon to change to it
		ContChangesEntry* inHand = player->baseProcess ? player->baseProcess->GetWeaponInfo() : nullptr;
		if (s_held && s_handedGunID && inHand && inHand->type && inHand->type->refID == s_handedGunID
			&& !player->baseProcess->GetWantsWeaponOut())
			player->SetWantsWeaponOut(true);
		Cover(dt);
		if (s_held) {
			OrderPace();
			if (PilotAim::Offered(s_vehicleID)) {
				//the pilot is asked once the screen has cleared
				if (!s_aimAsked && s_cover < 0) {
					s_aimAsked = true;
					if (!PilotAim::Aimed(s_vehicleID)) PilotAim::Ask(s_vehicleID);
				}
				OrderAim();
			}
			PilotAim::Update(s_vehicleID, dt);
			if (s_vtol) OrderLift();
			if (VehicleSessionState* bank = SessionForVehicle(s_vehicleID)) {
				bank->navigation.ordered = s_pace > 0 ? s_pace : 1.0f;
				bank->navigation.orderedLift = kLiftSteps[s_liftStep] + PilotAim::Lift(s_vehicleID);
			}
			TESForm* form = LookupForm(s_vehicleID);
			if (form && form->GetIsReference()) SwitchThermal((TESObjectREFR*)form, dt);
			//a body carried in a seat posts no movement of its own: the ride is heard in its place, a craft from afar
			if (form && form->GetIsReference()) PostRiderDetectionEvent((TESObjectREFR*)form, s_aircraft, dt);
			if (s_searchlight && form && form->GetIsReference()) Light((TESObjectREFR*)form, dt);
			if (s_aircraft && form && form->GetIsReference()) GroundWatch::Update((TESObjectREFR*)form, dt);
			ChangeGun(player, dt);
		}
		SealedCab::Cover(s_held ? player->refID : 0, s_vehicleID, s_hullCover);
		Gauge();
		//a spent ride that is down puts the player out before it blows
		bool fell = false;
		if (SpentRide::Ejects(s_vehicleID, fell) && BailPlayerFromSeat()) {
			float hurt = fell ? fminf(SpentRide::kCrashHurt, player->avOwner.GetActorValue(kAVCode_Health) - SpentRide::kCrashLeft) : 0;
			if (hurt > 0) player->DamageHealthAndFatigue(hurt, 0, nullptr);
			if (fell) TriggerCameraShake(1.0f, 0.6f, -0.7f, 0);
			CornerMessage("You are down. Get clear before it blows.");
			Log("player seat: put out of the spent ride, %.0f health taken", hurt > 0 ? hurt : 0.0f);
			return;
		}
		bool down = ExitHeld();
		//activate ends the kill cam inside PlayerCharacter::Update, that press never leaves the seat
		bool killCam = player->killCamTimer > 0 || s_killCamBefore > 0;
		s_killCamBefore = player->killCamTimer;
		bool pressed = down && !s_exitDown && !killCam;
		if (down && !s_exitDown && killCam) Hints::Used("seat.killcam");
		s_exitDown = down;
		if (pressed && !SaveLoadWindowOpen() && BailPlayerFromSeat()) s_leaving = true;
		if (pressed && s_leaving) Hints::Used("seat.leave");
	}

	bool Eye(PlayerCharacter* player, NiVector3& eye)
	{
		s_eyeView = false;
		if (!s_vehicleID || !player || player != PlayerCharacter::GetSingleton()) return false;
		Timed timed(kTimedEye);
		if (!SeatOccupancy::PresentBody(s_vehicleID, s_seat) || player->IsThirdPerson()) return false;
		s_eyeView = RiderFirstPerson::BodyEyePosition(player, eye);
		return s_eyeView;
	}

	//once a second while rounds leave: how far the skeleton was carried and where the fire node then is from the eye
	static void ReportRound(PlayerCharacter* player, const NiVector3& eye, float carried)
	{
#if DRIVABLES_BUILD_MODE == 0
		static DWORD logged = 0;
		DWORD now = GetTickCount();
		if (now - logged < 1000) return;
		logged = now;
		NiNode* node = player->GetProjectileNode();
		bool inside = false;
		for (NiAVObject* at = node; at && !inside; at = at->m_parent) inside = at == player->node1stPerson;
		NiVector3 muzzle = node ? node->m_transformWorld.translate : eye;
		float dx = muzzle.x - eye.x, dy = muzzle.y - eye.y, dz = muzzle.z - eye.z;
		float yaw = player->rotation.z, pitch = -player->rotation.x;
		float fx = sinf(yaw) * cosf(pitch), fy = cosf(yaw) * cosf(pitch), fz = sinf(pitch);
		float rx = cosf(yaw), ry = -sinf(yaw);
		Log("player seat: the gun's skeleton carried %.0f units to the seat's eye for a round, fire node %s it, %.0f ahead %.0f right "
			"%.0f up of the eye",
			carried, inside ? "inside" : "outside", dx * fx + dy * fy + dz * fz, dx * rx + dy * ry,
			dx * ry * fz - dy * rx * fz + dz * (rx * fy - ry * fx));
#endif
	}

	//the engine keeps the first-person skeleton at the capsule while the seat draws it at the body's eye: it is carried
	//there before the engine reads a node of it
	static void CarryRig(PlayerCharacter* player)
	{
		NiVector3 eye;
		if (!s_vehicleID || !s_eyeView || player->IsThirdPerson() || !RiderFirstPerson::BodyEyePosition(player, eye)) return;
		ReportRound(player, eye, AlignFirstPersonArms(player, eye));
	}

	template<UInt32 kAddr>
	class FireHook {
		static inline CallDetour s_detour;

		static void __fastcall Hook(TESObjectWEAP* weapon, void*, TESObjectREFR* shooter)
		{
			if (shooter && shooter == PlayerCharacter::GetSingleton()) CarryRig((PlayerCharacter*)shooter);
			ThisCall<void>(s_detour.GetOverwrittenAddr(), weapon, shooter);
		}

	public:
		FireHook()
		{
			if (!s_detour.ReplaceCall(kAddr, (UInt32)Hook)) Log("player seat: no fire call at %08X", kAddr);
		}
	};

	static NiNode* __fastcall CasingRigHook(PlayerCharacter* player)
	{
		CarryRig(player);
		return ThisCall<NiNode*>(s_casingRig.GetOverwrittenAddr(), player);
	}

	//the pip-boy's item filter, true leaves an entry out: the seat's gun is not the player's to see or handle
	static bool __cdecl HandedGun(ContChangesEntry* entry)
	{
		return entry && entry->type && s_handedGunID && entry->type->refID == s_handedGunID;
	}

	//InventoryMenu's item filter 0x782620, entered by the menu and by search filters that wrap it, so the handed gun stays out of every list
	__declspec(naked) static void ListedHook()
	{
		__asm {
			push dword ptr [esp + 4]
			call HandedGun
			add esp, 4
			test al, al
			jz original
			mov al, 1
			retn
		original:
			push ebp
			mov ebp, esp
			sub esp, 0x2C
			mov eax, 0x782626
			jmp eax
		}
	}

	void InitHooks()
	{
		static const UInt8 kListedPrologue[6] = {0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x2C};
		if (std::memcmp((void*)0x782620, kListedPrologue, sizeof(kListedPrologue)) == 0) {
			WriteRelJump(0x782620, (UInt32)ListedHook);
			SafeWrite8(0x782625, 0x90);
		} else Log("player seat: item filter 00782620 already hooked, the handed gun may show in the inventory");
		//FireWeaponMain callers, the round leaves from the fire node the actor's process holds
		FireHook<0x5DA5F8>();
		FireHook<0x87BA71>();
		FireHook<0x8BADE9>();
		//0x524DB0 looks the spent casing's node up in the skeleton this returns
		if (!s_casingRig.ReplaceCall(0x524E46, (UInt32)CasingRigHook)) Log("player seat: no casing call at 00524E46");
	}

	void Orders(UInt8& paceStep, UInt8& liftStep)
	{
		paceStep = s_paceStep;
		liftStep = s_liftStep;
	}

	void Resume(UInt32 vehicleID, UInt32 seat, UInt8 paceStep, UInt8 liftStep)
	{
		s_resumeVehicleID = vehicleID;
		s_resumeSeat = seat;
		s_resumePace = paceStep;
		s_resumeLift = liftStep;
		s_resumeClock = 0;
		if (s_resumeVehicleID) Log("player seat: seat %u of ride %08X waits for the ride to drive", seat, vehicleID);
	}

	void OnWorldReset()
	{
		s_held = false;
		s_leaving = false;
		s_resumeVehicleID = 0;
		s_handedGunID = 0;
		s_priorKept = false;
		s_cover = -1.0f;
		PilotAim::Reset();
		SpentRide::Reset();
		SealedCab::Cover(0, 0, 0);
		SeatGauge::Hide();
	}
}
