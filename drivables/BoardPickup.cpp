#ifndef BOARD_PICKUP_TEST
#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "nvse/GameUI.h"
#include "internal/havok.h"
#include "ArenaVehicleAccess.h"
#include "CarriedBoard.h"
#include "ConfigMenu.h"
#include "EngineUI.h"
#include "HavokBodyApi.h"
#include "OneBody.h"
#include "Racing.h"
#include "RideApi.h"
#include "RideControls.h"
#include "RideTransitionAccess.h"
#include "SceneApi.h"
#include "SeatOccupancy.h"
#include "SpawnRetirement.h"
#include "VehicleAccess.h"
#include "VehicleInteractionAccess.h"
#include "VehicleProfiles.h"
#include "VehicleServiceAccess.h"
#endif
#include "BoardPickup.h"

namespace Drivables::BoardPickup {
	constexpr UInt32 kHoldMS = 350;

	struct Pending {
		UInt32 board, playerCell, boardCell, world, started;
	};

	static Pending s_pending = {};
	static UInt32 s_untilRelease = 0;

	static bool GameplayOpen()
	{
		auto* ui = InterfaceManager::GetSingleton();
		return ui && ui->currentMode == 1 && !ui->pipBoyMode && !ConfigMenu::IsOpen()
			&& !ConsoleIsOpen() && !MessageMenu::Get();
	}

	static bool Parked(TESObjectREFR* board)
	{
		UInt8* wrapper = nullptr;
		NiAVObject* root = nullptr;
		auto* body = reinterpret_cast<hkpRigidBody*>(HkResolveBody(board, &wrapper, &root));
		if (!body || body->motion.type != hkpMotion::kMotionType_KeyframedRigid) return false;
		//onebody zeros both velocities when parking the hull
		const auto& linear = body->motion.linVelocity;
		const auto& angular = body->motion.angVelocity;
		return linear.x == 0 && linear.y == 0 && linear.z == 0
			&& angular.x == 0 && angular.y == 0 && angular.z == 0;
	}

	bool Available(TESObjectREFR* board)
	{
		if (!board || !board->baseForm || BuiltinVehicleLow(board->baseForm->refID) != kVehicleBase
			|| !CarriedBoard::Ready() || board->IsDeleted() || board->GetDisabled() || !board->parentCell) return false;
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		UInt32 id = board->refID;
		return player && player->parentCell && !player->GetDead() && !SaveLoadWindowOpen()
			&& !VehicleInteractionAccess::PlayerRideBlocksPrompt() && !Racing::Active()
			&& !Racing::IsLoanVehicle(id) && !ArenaVehicleAccess::IsLoan(id)
			&& !VehicleBusy(id) && !SeatOccupancy::Count(id) && !IsUnoccupiedCoasting(id)
			&& !OneBody::IsBumped(id) && OneBody::ReadyForParkedAction(id)
			&& OneBody::Health(id) >= 1 && !IsVehicleLocked(id)
			&& !VehicleAccess::MountRefusal(id) && !VehicleAccess::Prompt(board, nullptr)
			&& Parked(board);
	}

	static bool MountAction(TESObjectREFR* board, PlayerCharacter* player)
	{
		Config* profile = ProfileForVehicle(board);
		return profile && !MountWaterBlocked(board, *profile, player)
			&& ClassifyVehicleInteraction(board, *profile, player, VehicleServicePolicy::kDirectHullFrame, true)
			== VehicleServicePolicy::kMount;
	}

	bool CanUseShortcut()
	{
		auto* player = PlayerCharacter::GetSingleton();
		return GameplayOpen() && !s_pending.board && player && player->parentCell && !player->GetDead()
			&& !player->GetSitSleepState() && !player->GetHasKnockedState()
			&& !Racing::Active() && !VehicleInteractionAccess::PlayerRideBlocksPrompt();
	}

	TESObjectREFR* ShortcutTarget()
	{
		//the native activation pick has already applied iactivatepicklength at 0x70c300
		auto* board = RideTransitionAccess::CrosshairRef();
		return Available(board) && LookupForm(board->refID) == board && MountAction(board, PlayerCharacter::GetSingleton()) ? board : nullptr;
	}

	bool Begin(TESObjectREFR* board)
	{
		if (!board || !board->refID) return false;
		if (board->refID == s_pending.board || board->refID == s_untilRelease) return true;
		if (s_pending.board || !Available(board) || !GameplayOpen()
			|| RideTransitionAccess::CrosshairRef() != board || !RideControls::ControlHeld(eCtrlID_Activate)) return false;
		auto* player = PlayerCharacter::GetSingleton();
		s_pending = {board->refID, player->parentCell->refID, board->parentCell->refID,
			SpawnedActorWorld(), GetTickCount()};
		return true;
	}

	void Update()
	{
		if (!s_pending.board && !s_untilRelease) return;
		bool held = RideControls::ControlHeld(eCtrlID_Activate);
		if (!held) s_untilRelease = 0;
		if (!s_pending.board) return;
		auto* board = RideTransitionAccess::CrosshairRef();
		auto* player = PlayerCharacter::GetSingleton();
		if (!GameplayOpen() || s_pending.world != SpawnedActorWorld() || !board || LookupForm(s_pending.board) != board
			|| !Available(board) || !ServiceContextMatches(board, s_pending.playerCell, s_pending.boardCell)) {
			s_untilRelease = held ? s_pending.board : 0;
			s_pending = {};
			return;
		}
		if (held && GetTickCount() - s_pending.started < kHoldMS) return;
		s_untilRelease = held ? s_pending.board : 0;
		s_pending = {};
		if (!MountAction(board, player)) return;
		if (held) CarriedBoard::Pack(board);
		else OneBody::BeginMount(board, player, 0, nullptr, 0);
	}

	void Reset()
	{
		s_pending = {};
		s_untilRelease = 0;
	}
}
