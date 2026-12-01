#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameData.h"
#include "nvse/GameProcess.h"
#include "nvse/GameExtraData.h"
#include "nvse/GameUI.h"
#include "nvse/nvse/SafeWrite.h"
#include "internal/havok.h"
#include "HorseGateTransit.h"
#include "HorseArrival.h"
#include "HorseGateTransitAccess.h"
#include "HorseGateTransitPolicy.h"
#include "HorseWhistle.h"
#include "CompanionMounts.h"
#include "ReferenceMoveApi.h"
#include "ActorAnimationApi.h"
#include "HavokBodyApi.h"
#include "SceneApi.h"
#include "Hints.h"
#include "Log.h"
#include <cmath>
#include <cfloat>
#include <cstring>

namespace Drivables::HorseGateTransit
{
	using namespace HorseGateTransitPolicy;

	enum class Phase { Idle, Pending, Armed, Committed, Settling, Placing, Waiting, Finishing };
	enum class Action { None, Activate, Commit, Move, Return, Strand, Reseat };

	struct Landing
	{
		UInt32 anchorID = 0;
		NiVector3 position = {};
		float heading = 0;
	};

	struct State
	{
		Phase phase = Phase::Idle;
		Action action = Action::None;
		UInt32 horseID = 0;
		UInt32 doorID = 0;
		UInt32 sourceWorldID = 0;
		UInt32 destinationWorldID = 0;
		NiVector3 origin = {};
		Landing destination;
		Landing back;
		float timer = 0;
		float held = 0;
		UInt32 heldFrames = 0;
		const char* strandMessage = nullptr;
		NiVector3 stand = {};
		float heading = 0;
		float waitLog = 0;
		bool moveRetried = false;
		bool fastTravel = false;
	};

	static State s_state;

	void Reset(const char* reason)
	{
		if (s_state.phase != Phase::Idle)
			Log("gate: transit reset (%s) phase %d door %08X horse %08X",
				reason, (int)s_state.phase, s_state.doorID, s_state.horseID);
		s_state = State();
	}

	bool Active() { return s_state.phase != Phase::Idle; }

	static CallDetour s_inAirDetour;

	//0x8849C0 thiscall(actor) -> bool reads the player's own controller, which hangs unsupported
	//at the saddle for the whole ride, so a rider is as grounded as the horse under him
	static bool __fastcall FastTravelInAir(Actor* actor)
	{
		bool inAir = ((bool(__thiscall*)(Actor*))s_inAirDetour.GetOverwrittenAddr())(actor);
		if (!inAir || actor != PlayerCharacter::GetSingleton()
			|| !HorseGateTransitAccess::RiderGrounded())
			return inAir;
		Log("gate: fast travel check counts the rider grounded with the horse");
		return false;
	}

	void InitHooks()
	{
		//the in-air refusal inside PlayerCharacter's fast travel check 0x93D660
		if (!s_inAirDetour.ReplaceCall(0x93DA22, (UInt32)FastTravelInAir))
			Log("gate: fast travel in-air site 0x93DA22 is not a call, mounted fast travel stays refused");
	}

	static Actor* ResolveHorse(UInt32 horseID = s_state.horseID)
	{
		TESForm* form = horseID ? LookupForm(horseID) : nullptr;
		Actor* horse = form && form->IsActor() ? (Actor*)form : nullptr;
		return horse && !horse->IsDeleted() && !horse->GetDead() ? horse : nullptr;
	}

	static TESObjectREFR* ResolveRef(UInt32 refID)
	{
		TESForm* form = refID ? LookupForm(refID) : nullptr;
		return form && form->GetIsReference() ? (TESObjectREFR*)form : nullptr;
	}

	static TESWorldSpace* OutdoorWorld(TESObjectREFR* ref)
	{
		TESObjectCELL* cell = ref ? ref->parentCell : nullptr;
		return cell && !cell->IsInterior() ? cell->worldSpace : nullptr;
	}

	static ExtraTeleport::Data* Teleport(TESObjectREFR* door)
	{
		return door ? ThisCall<ExtraTeleport::Data*>(0x568E50, door) : nullptr;
	}

	//mirrors the door's own request builder 0x518B70: destination cell from the linked door
	//(0x43A2B0), interior only when that cell is interior, otherwise its worldspace (0x43A320)
	static const char* Disqualify(TESObjectREFR* door, TESWorldSpace*& destination)
	{
		destination = nullptr;
		if (!door || door->IsDeleted() || door->GetDisabled() || !door->baseForm
			|| door->baseForm->typeID != kFormType_TESObjectDOOR)
			return "not a door";
		ExtraTeleport::Data* teleport = Teleport(door);
		if (!teleport || !teleport->linkedDoor) return "no teleport";
		if (teleport->linkedDoor == door) return "door links to itself";
		TESObjectCELL* cell = ThisCall<TESObjectCELL*>(0x43A2B0, teleport);
		if (cell && cell->IsInterior()) return "interior destination";
		destination = ThisCall<TESWorldSpace*>(0x43A320, teleport);
		if (!destination) return "no destination worldspace";
		//0x586210 = worldspace no-fast-travel flag, the engine's own fast travel gate
		if (ThisCall<bool>(0x586210, destination)) return "destination forbids fast travel";
		return nullptr;
	}

	static bool InReach(Actor* horse, TESObjectREFR* door, float& distance)
	{
		float dx = door->position.x - horse->position.x;
		float dy = door->position.y - horse->position.y;
		float dz = door->position.z - horse->position.z;
		distance = sqrtf(dx * dx + dy * dy + dz * dz);
		if (!std::isfinite(distance) || distance > kGateReach) return false;
		if (distance < 1.0f) return true;
		float flat = sqrtf(dx * dx + dy * dy);
		if (flat < 1.0f) return true;
		float facing = (dx * sinf(horse->rotation.z) + dy * cosf(horse->rotation.z)) / flat;
		return facing >= kGateFacingCos;
	}

	struct DoorScan
	{
		TESObjectREFR* door = nullptr;
		float distance = FLT_MAX;
		TESObjectREFR* refused = nullptr;
		const char* refusedWhy = nullptr;
		float refusedDistance = FLT_MAX;
	};

	static void Consider(DoorScan& scan, Actor* horse, TESObjectREFR* ref)
	{
		if (!ref || !ref->baseForm || ref->baseForm->typeID != kFormType_TESObjectDOOR) return;
		float distance = 0;
		if (!InReach(horse, ref, distance)) return;
		TESWorldSpace* destination = nullptr;
		const char* why = Disqualify(ref, destination);
		if (!why) {
			if (distance < scan.distance) {
				scan.door = ref;
				scan.distance = distance;
			}
		}
		else if (strcmp(why, "no teleport") && distance < scan.refusedDistance) {
			scan.refused = ref;
			scan.refusedWhy = why;
			scan.refusedDistance = distance;
		}
	}

	static void ScanCell(DoorScan& scan, Actor* horse, TESObjectCELL* cell)
	{
		//xnvse's wrapper needs the LightCS sdk object this plugin does not link
		((void(__thiscall*)(TESObjectCELL*))0x541AC0)(cell);
		for (auto it = cell->objectList.Begin(); (bool)it; ++it) Consider(scan, horse, it.Get());
		((void(__thiscall*)(TESObjectCELL*))0x541AE0)(cell);
	}

	//the landing a door's XTEL gives on its far side, relative to the linked door
	static Landing LandingThrough(TESObjectREFR* door)
	{
		Landing landing;
		ExtraTeleport::Data* teleport = Teleport(door);
		if (!teleport || !teleport->linkedDoor) return landing;
		landing.anchorID = teleport->linkedDoor->refID;
		landing.position = teleport->position;
		landing.heading = teleport->rotation.z;
		return landing;
	}

	static void ScanDoors(DoorScan& scan, PlayerCharacter* player, Actor* horse, TESObjectREFR* crosshair)
	{
		Consider(scan, horse, crosshair);
		if (scan.door) return;
		ScanCell(scan, horse, player->parentCell);
		TES* tes = TES::GetSingleton();
		GridCellArray* grid = tes ? tes->gridCellArray : nullptr;
		if (!grid || !grid->gridCells) return;
		UInt32 count = grid->gridSize * grid->gridSize;
		for (UInt32 index = 0; index < count; index++) {
			TESObjectCELL* cell = grid->gridCells[index];
			if (cell && cell != player->parentCell) ScanCell(scan, horse, cell);
		}
	}

	static bool LinkedBack(TESObjectREFR* door, Landing& through, Landing& back)
	{
		through = LandingThrough(door);
		back = LandingThrough(ResolveRef(through.anchorID));
		return through.anchorID && back.anchorID == door->refID;
	}

	bool DoorNear(PlayerCharacter* player, Actor* horse)
	{
		if (s_state.phase != Phase::Idle || !player || !horse || !OutdoorWorld(player)) return false;
		DoorScan scan;
		ScanDoors(scan, player, horse, nullptr);
		Landing through, back;
		return scan.door && LinkedBack(scan.door, through, back);
	}

	bool TryActivate(PlayerCharacter* player, Actor* horse, TESObjectREFR* crosshair, bool settled)
	{
		if (s_state.phase != Phase::Idle) return true;
		TESWorldSpace* source = OutdoorWorld(player);
		if (!player || !horse || !source) return false;
		DoorScan scan;
		ScanDoors(scan, player, horse, crosshair);
		if (!scan.door) {
			if (scan.refused)
				Log("gate: door %08X at %.0f refused (%s), normal exit", scan.refused->refID,
					scan.refusedDistance, scan.refusedWhy);
			return false;
		}
		//a jump or solo clip carries controller and clip state the save-resume start cannot rebuild
		if (!settled) {
			Log("gate: door %08X in reach but the horse is airborne or in a clip, press ignored",
				scan.door->refID);
			return true;
		}
		TESWorldSpace* destination = nullptr;
		Disqualify(scan.door, destination);
		Landing through, back;
		if (!LinkedBack(scan.door, through, back)) {
			Log("gate: door %08X has no linked return, normal exit", scan.door->refID);
			return false;
		}
		s_state = State();
		s_state.phase = Phase::Pending;
		s_state.action = Action::Activate;
		s_state.horseID = horse->refID;
		s_state.doorID = scan.door->refID;
		s_state.sourceWorldID = source->refID;
		s_state.destinationWorldID = destination ? destination->refID : 0;
		s_state.origin = player->position;
		s_state.destination = through;
		s_state.back = back;
		Log("gate: door %08X at %.0f (%s) leads from world %08X to world %08X landing %.0f/%.0f/%.0f, activating for horse %08X",
			scan.door->refID, scan.distance, scan.door == crosshair ? "crosshair" : "scan",
			s_state.sourceWorldID, s_state.destinationWorldID, through.position.x, through.position.y,
			through.position.z, horse->refID);
		Hints::Used("horse.door");
		return true;
	}

	static void Strand(const char* message, const char* why)
	{
		Log("gate: stranded (%s), horse %08X", why, s_state.horseID);
		s_state.phase = Phase::Finishing;
		s_state.action = Action::Strand;
		s_state.strandMessage = message;
	}

	static HighProcess* PlayerHighProcess(PlayerCharacter* player)
	{
		BaseProcess* process = player ? player->baseProcess : nullptr;
		return process && process->processLevel == 0 ? (HighProcess*)process : nullptr;
	}

	static void ActivateDoor()
	{
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		TESObjectREFR* door = ResolveRef(s_state.doorID);
		Actor* horse = ResolveHorse();
		TESWorldSpace* destination = nullptr;
		if (!player || !door || !horse || Disqualify(door, destination)) {
			Reset("door no longer eligible");
			return;
		}
		//0x573170 refuses while the view is switching person
		if (player->is3rdPerson != player->byte64C) {
			Log("gate: camera switching, activation skipped");
			Reset("camera switching");
			return;
		}
		const UInt32 doorID = s_state.doorID;
		bool result = door->Activate(player, 0, 0, 1);
		//door scripts run inside the activation and may end the ride
		if (s_state.doorID != doorID || s_state.phase != Phase::Pending) return;
		HighProcess* high = PlayerHighProcess(player);
		bool faded = high && high->fadeType == 4 && high->unk3F0 == (UInt32)door;
		bool queued = player->posRequest != nullptr;
		Log("gate: activated %08X result %u fade %u target %08X request %p",
			door->refID, result ? 1u : 0u, high ? high->fadeType : 0xFFu,
			high && high->unk3F0 ? ((TESObjectREFR*)high->unk3F0)->refID : 0, player->posRequest);
		if (!faded && !queued) {
			Reset("door refused");
			return;
		}
		s_state.phase = Phase::Armed;
		s_state.timer = 0;
	}

	static void LogHorse(const char* what, Actor* horse)
	{
		TESObjectCELL* cell = horse ? horse->parentCell : nullptr;
		Log("gate: %s horse %08X cell %08X world %08X 3d %u at %.0f/%.0f/%.0f", what,
			s_state.horseID, cell ? cell->refID : 0,
			cell && cell->worldSpace ? cell->worldSpace->refID : 0,
			horse && horse->GetRefNiNode() ? 1u : 0u,
			horse ? horse->position.x : 0, horse ? horse->position.y : 0, horse ? horse->position.z : 0);
	}

	//moveto on a ref in a worldspace that is not loaded files it under that world and the cell at
	//its position, the old cell releases it while still loaded, and the area load brings it in
	static bool SendHorse(const Landing& landing, const char* what)
	{
		Actor* horse = ResolveHorse();
		TESObjectREFR* door = ResolveRef(landing.anchorID);
		if (!horse || !door) return false;
		NiVector3 at = {
			landing.position.x + sinf(landing.heading) * kLandingAhead,
			landing.position.y + cosf(landing.heading) * kLandingAhead,
			landing.position.z + kLandingRise
		};
		MoveToRef(horse, door, at.x - door->position.x, at.y - door->position.y, at.z - door->position.z);
		horse = ResolveHorse();
		if (!horse) return false;
		SetAngleZ(horse, 0, 0, landing.heading);
		LogHorse(what, horse);
		return true;
	}

	static void Commit()
	{
		Actor* horse = ResolveHorse();
		if (!horse) {
			Reset("horse lost before travel");
			return;
		}
		//a created horse must keep a world to be filed in while no cell holds it
		if (!horse->IsPersistent()) {
			ThisCall<void>(0x565480, horse, true);
			Log("gate: horse %08X made persistent for travel", horse->refID);
		}
		CompanionMounts::ReleaseForTravel();
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		PositionRequest* request = player ? player->posRequest : nullptr;
		if (request)
			Log("gate: committed, request world %08X cell %08X to %.0f/%.0f/%.0f rot %.2f callback %p arg %08X dest %08X",
				request->worldSpace ? request->worldSpace->refID : 0,
				request->cell ? request->cell->refID : 0,
				request->position.x, request->position.y, request->position.z, request->rotation.z,
				request->callback, request->cbArg ? ((TESObjectREFR*)request->cbArg)->refID : 0,
				request->destRef ? request->destRef->refID : 0);
		LogHorse("sending", horse);
		if (s_state.phase != Phase::Committed) return;
		if (!SendHorse(s_state.destination, "sent ahead"))
			Log("gate: horse could not be sent ahead, it follows after arrival");
	}

	static void MoveHorse()
	{
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		Actor* horse = ResolveHorse();
		if (!player || !horse) {
			Strand(nullptr, "horse lost before the move");
			return;
		}
		LogHorse("placing", horse);
		const NiVector3 stand = s_state.stand;
		const float heading = s_state.heading;
		MoveToRef(horse, player, stand.x - player->position.x, stand.y - player->position.y,
			stand.z - player->position.z);
		//moveto dispatches package events and replaces the horse's process and 3d
		if (s_state.phase != Phase::Waiting) return;
		horse = ResolveHorse();
		if (!horse) {
			Strand(nullptr, "horse lost in the move");
			return;
		}
		SetAngleZ(horse, 0, 0, heading);
		HorseGateTransitAccess::SyncHome(horse);
	}

	static Side Where(PlayerCharacter* player)
	{
		TESWorldSpace* world = OutdoorWorld(player);
		return Locate(player->position, world ? world->refID : 0, s_state.origin, s_state.sourceWorldID,
			s_state.destination.position, s_state.destinationWorldID);
	}

	static const char* SideName(Side side)
	{
		return side == Side::Destination ? "far side" : side == Side::Source ? "near side" : "elsewhere";
	}

	static bool PlayerReady(PlayerCharacter* player)
	{
		return player->parentCell && player->parentCell->loadingStage == TESObjectCELL::kState_Attached
			&& player->baseProcess && player->baseProcess->processLevel == 0
			&& player->GetRefNiNode();
	}

	static bool HorseReady(PlayerCharacter* player, Actor* horse)
	{
		return horse && HorseWhistleSameSpace(player, horse) && horse->parentCell->IsAttached()
			&& horse->GetRefNiNode() && horse->baseProcess
			&& horse->baseProcess->processLevel == 0 && GetCharCtrl(horse);
	}

	static void LogWaiting(PlayerCharacter* player, Actor* horse, float dt)
	{
		s_state.waitLog -= dt;
		if (s_state.waitLog > 0) return;
		s_state.waitLog = kWaitLogSeconds;
		TESObjectCELL* cell = horse ? horse->parentCell : nullptr;
		Log("gate: waiting %.2fs phase %d horse %08X cell %08X world %08X attached %u same space %u 3d %u process %d controller %u at %.0f/%.0f/%.0f",
			s_state.timer, (int)s_state.phase, s_state.horseID, cell ? cell->refID : 0,
			cell && cell->worldSpace ? cell->worldSpace->refID : 0,
			cell && cell->IsAttached() ? 1u : 0u, horse && HorseWhistleSameSpace(player, horse) ? 1u : 0u,
			horse && horse->GetRefNiNode() ? 1u : 0u,
			horse && horse->baseProcess ? (int)horse->baseProcess->processLevel : -1,
			horse && GetCharCtrl(horse) ? 1u : 0u,
			horse ? horse->position.x : 0, horse ? horse->position.y : 0, horse ? horse->position.z : 0);
	}

	//map fast travel queues the same position request from a menu, while the ride frame is not
	//running, so it is taken up here and the horse is sent before the request is processed
	void ObserveTravel(PlayerCharacter* player, Actor* horse)
	{
		if (s_state.phase != Phase::Idle || !player || !horse) return;
		PositionRequest* request = player->posRequest;
		TESObjectREFR* marker = request ? request->fastTravelRef : nullptr;
		if (!marker) return;
		//0x93BEA0 travels to the marker's linked heading ref when it has one
		TESObjectREFR* anchor = ThisCall<TESObjectREFR*>(0x569B80, marker);
		if (!anchor) anchor = marker;
		TESWorldSpace* world = ThisCall<TESWorldSpace*>(0x575D70, anchor);
		if (!world) {
			Log("gate: fast travel to %08X has no worldspace, horse left to the travel follow", marker->refID);
			return;
		}
		s_state = State();
		s_state.phase = Phase::Committed;
		s_state.fastTravel = true;
		s_state.horseID = horse->refID;
		s_state.doorID = marker->refID;
		s_state.destinationWorldID = world->refID;
		s_state.destination.anchorID = anchor->refID;
		s_state.destination.position = anchor->position;
		s_state.destination.heading = anchor->rotation.z;
		Log("gate: fast travel to marker %08X anchor %08X world %08X, horse %08X follows",
			marker->refID, anchor->refID, world->refID, horse->refID);
		Commit();
	}

	bool Hold(PlayerCharacter* player, float dt)
	{
		if (s_state.phase == Phase::Idle || s_state.phase == Phase::Pending) return false;
		if (!player) return false;
		if (!std::isfinite(dt) || dt < 0) dt = 0;
		if (s_state.phase == Phase::Armed) {
			if (player->posRequest) {
				s_state.phase = Phase::Committed;
				s_state.action = Action::Commit;
				s_state.timer = 0;
				return true;
			}
			//a request queued and run within one frame is never seen, the rider's position still shows the trip
			if (Where(player) == Side::Destination) {
				Log("gate: rider on the far side at %.0f/%.0f/%.0f with no request seen, committing",
					player->position.x, player->position.y, player->position.z);
				s_state.phase = Phase::Committed;
				s_state.action = Action::Commit;
				s_state.timer = 0;
				return true;
			}
			s_state.timer += dt;
			if (s_state.timer > kArmSeconds) Reset("no teleport request after activation");
			return false;
		}
		s_state.held += dt;
		s_state.heldFrames++;
		s_state.timer += dt;
		if (s_state.action != Action::None) return true;
		if (s_state.phase == Phase::Committed) {
			if (player->posRequest) {
				if (s_state.timer > kTravelTimeout) {
					s_state.phase = Phase::Finishing;
					s_state.action = Action::Return;
				}
				return true;
			}
			TESObjectCELL* cell = player->parentCell;
			if (!cell) return true;
			if (cell->IsInterior()) {
				s_state.phase = Phase::Finishing;
				s_state.action = Action::Return;
				Log("gate: arrived indoors, sending the horse back");
				return true;
			}
			InterfaceManager* ui = InterfaceManager::GetSingleton();
			//wherever the request left the rider, the stand search brings the horse to him
			Log("gate: arrived world %08X cell %08X at %.0f/%.0f/%.0f (%s) facing %.1f after %.2fs %u frames, menu mode %u",
				cell->worldSpace ? cell->worldSpace->refID : 0, cell->refID,
				player->position.x, player->position.y, player->position.z,
				s_state.fastTravel ? "fast travel" : SideName(Where(player)),
				player->rotation.z * 57.2957795f, s_state.held, s_state.heldFrames,
				ui ? ui->currentMode : 0);
			s_state.phase = Phase::Settling;
			s_state.timer = 0;
			return true;
		}
		if (s_state.phase == Phase::Settling) {
			if (s_state.timer < kSettleSeconds || !PlayerReady(player)) {
				if (s_state.timer > kTravelTimeout)
					Strand("was left behind. Whistle to call it.", "arrival never settled");
				return true;
			}
			s_state.phase = Phase::Placing;
			s_state.timer = 0;
			return true;
		}
		Actor* horse = ResolveHorse();
		//the ride's per-frame home sync is held with the ride; the missed-package logic warps a
		//horse back to a home left in the worldspace it came from
		if (horse && horse->parentCell && HorseWhistleSameSpace(player, horse))
			HorseGateTransitAccess::SyncHome(horse);
		if (s_state.phase == Phase::Placing) {
			LogWaiting(player, horse, dt);
			bool ready = HorseReady(player, horse);
			if (!ready && s_state.timer < kMountReadySeconds) return true;
			NiVector3 point = {};
			float heading = 0;
			if (!HorseArrival::FindStand(player, horse, point, heading)) {
				s_state.phase = Phase::Finishing;
				s_state.action = Action::Return;
				Log("gate: no clear ground at the arrival, sending the horse back");
				return true;
			}
			s_state.stand = point;
			s_state.heading = heading;
			s_state.phase = Phase::Waiting;
			s_state.timer = 0;
			float dx = ready ? horse->position.x - point.x : FLT_MAX;
			float dy = ready ? horse->position.y - point.y : FLT_MAX;
			if (ready && dx * dx + dy * dy <= kStandTolerance * kStandTolerance) {
				LogHorse("landed clear", horse);
				return true;
			}
			if (!ready) Log("gate: horse not loaded with the area after %.2fs, moving it to the stand",
				kMountReadySeconds);
			s_state.action = Action::Move;
			return true;
		}
		if (s_state.phase == Phase::Waiting) {
			if (HorseReady(player, horse)) {
				Log("gate: horse %08X ready at %.0f/%.0f/%.0f after %.2fs, reseating",
					horse->refID, horse->position.x, horse->position.y, horse->position.z,
					s_state.timer);
				s_state.phase = Phase::Finishing;
				s_state.action = Action::Reseat;
				return true;
			}
			LogWaiting(player, horse, dt);
			if (!s_state.moveRetried && s_state.timer > kMoveRetrySeconds) {
				s_state.moveRetried = true;
				s_state.action = Action::Move;
				Log("gate: horse not ready, moving it again");
				return true;
			}
			if (s_state.timer > kMountReadySeconds)
				Strand("was left behind. Whistle to call it.", "horse never loaded at the arrival");
			return true;
		}
		return true;
	}

	void Finish()
	{
		Action action = s_state.action;
		if (action == Action::None) return;
		s_state.action = Action::None;
		switch (action) {
		case Action::Activate:
			ActivateDoor();
			return;
		case Action::Commit:
			Commit();
			return;
		case Action::Move:
			MoveHorse();
			if (s_state.action != Action::Strand) return;
			s_state.action = Action::None;
			break;
		case Action::Return:
			if (s_state.fastTravel) s_state.strandMessage = "was left behind. Whistle to call it.";
			else {
				if (!SendHorse(s_state.back, "sent back")) Log("gate: horse could not be sent back");
				s_state.strandMessage = "waits outside the gate.";
			}
			break;
		default:
			break;
		}
		if (action == Action::Reseat) {
			Actor* horse = ResolveHorse();
			Reset("arrived");
			if (!horse || !HorseGateTransitAccess::Reseat(horse)) {
				Log("gate: reseat failed, ending the ride");
				HorseGateTransitAccess::Strand();
			}
			return;
		}
		const char* message = s_state.strandMessage;
		const UInt32 horseID = s_state.horseID;
		Reset("stranded");
		HorseGateTransitAccess::Strand();
		Actor* horse = ResolveHorse(horseID);
		if (horse && message) WhistleHorseMessage(horse, message);
	}
}
