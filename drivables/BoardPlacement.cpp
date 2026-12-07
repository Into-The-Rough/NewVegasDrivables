#ifndef BOARD_PLACEMENT_TEST
#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameOSDepend.h"
#include "nvse/GameUI.h"
#include "internal/havok.h"
#include "EngineUI.h"
#include "BoardPickup.h"
#include "HavokBodyApi.h"
#include "FlightQuery.h"
#include "OneBody.h"
#include "Log.h"
#include "RideControls.h"
#include "RideNavigationAccess.h"
#include "SceneApi.h"
#include "SpawnRetirement.h"
#include "VehicleIntroduction.h"
#include "VehicleServiceAccess.h"
#include "VehicleProfiles.h"
#include "ConfigMenu.h"
#include "dynamics/RecoveryPlacement.h"
#endif
#include "BoardPlacement.h"
#include <cmath>

namespace Drivables::BoardPlacement {
	struct Ride {
		UInt32 board, playerCell, world;
		unsigned frames;
	};

	static Ride s_ride;

	static bool Clear(PlayerCharacter* player, TESObjectREFR* ignore, float heading,
		FlightShell::Vec3 start, FlightShell::Vec3 end, FlightShell::Vec3 size)
	{
		hkMatrix3x4 rotation{};
		if (!RecoveryPlacement::GroundRotation(heading, 0, 0, rotation.cr)) return false;
		FlightQuery::Params params{};
		params.characterController = true;
		params.driveSurface = true;
		params.strictRecovery = true;
		params.rotation = &rotation;
		params.driveMin = {-size.x, -size.y, 0};
		params.driveMax = size;
		params.excludeRefID[0] = player->refID;
		params.excludeRefID[1] = ignore ? ignore->refID : 0;
		FlightShell::CastRequest cast{};
		cast.kind = FlightShell::kCastOverlapVerify;
		cast.shape = FlightShell::kShapeDriveEnvelope;
		cast.useLiveOrientation = false;
		cast.startPos = start;
		cast.endPos = end;
		FlightShell::CastResult hit{};
		bool clear = FlightQuery::Execute(player, cast, hit, params) && hit.valid
			&& !hit.hasObstruction && !hit.trafficVeto && !hit.startOverlap
			&& !(hit.rejectMask & (FlightShell::kReject_NonFinite | FlightShell::kReject_OutOfRange));
		if (!clear) Log("skateboard: blocked placement at %.1f/%.1f/%.1f, stage %u obstruction %08X overlap %08X traffic %08X",
			end.x, end.y, end.z, unsigned(hit.stage), hit.obstructionRefID, hit.startRefID, hit.trafficRefID);
		return clear;
	}

	bool Find(PlayerCharacter* player, NiVector3& position, float& heading, TESObjectREFR* drop)
	{
		if (!player || !player->parentCell || !player->parentCell->IsAttached()) return false;
		const auto& origin = player->position;
		float yaw = player->rotation.z;
		if (!std::isfinite(yaw) || !std::isfinite(origin.x) || !std::isfinite(origin.y) || !std::isfinite(origin.z)) return false;
		float x = sinf(yaw), y = cosf(yaw);
		NiVector3 target{origin.x + 72 * x, origin.y + 72 * y, origin.z};
		auto* cell = player->parentCell;
		if (cell->worldSpace) {
			cell = cell->worldSpace->GetCellAtPos(target.PS());
			if (!cell || !cell->IsAttached()) return false;
		}
		GroundProbePolicy policy{};
		policy.parkedSupport = true;
		policy.ignoreWater = true;
		policy.axleZ = origin.z + 40;
		policy.above = 40;
		policy.below = 64;
		auto context = RideNavigationAccess::GroundContext();
		UInt32 filter = VehicleFilterInfo(player, LAYER_CAMERAPICK);
		float top = origin.z - policy.below, bottom = origin.z + policy.above;
		for (float axle : {-14.585f, 14.585f}) {
			for (float side : {-5.0f, 5.0f}) {
				NiVector3 wheel{target.x + axle * x + side * y, target.y + axle * y - side * x, origin.z};
				float z;
				NiVector3 normal{};
				if (!SceneQueries::ProbeGroundSelected(context, {wheel, filter, player, drop, &policy},
						{&z, nullptr, nullptr, nullptr, nullptr, &normal})
					|| !std::isfinite(z) || !(normal.z >= 0.7f)) {
					Log("skateboard: no stable ground under wheel at %.1f/%.1f", wheel.x, wheel.y);
					return false;
				}
				top = fmaxf(z, top);
				bottom = fminf(z, bottom);
			}
		}
		float water;
		if (top - bottom > 16 || (SceneQueries::ProbeWaterHeight(target, cell, water) && water > bottom)) return false;
		target.z = top + OneBody::kRestClearance;
		float carryZ = fmaxf(target.z, origin.z) + 24;
		FlightShell::Vec3 above{target.x, target.y, carryZ};
		//rounded out from the ride mesh, local x follows the deck
		constexpr FlightShell::Vec3 deck{28.5f, 6.7f, 8.6f};
		if (!Clear(player, drop, yaw, {origin.x + 28.5f * x, origin.y + 28.5f * y, carryZ}, above, deck)
			|| !Clear(player, drop, yaw, above, {target.x, target.y, target.z}, deck)) return false;
		position = target;
		heading = yaw;
		return true;
	}

	bool ForwardHeld()
	{
		return RideControls::ControlHeld(eCtrlID_Forward);
	}

	void Reset()
	{
		s_ride = {};
	}

	void QueueRide(TESObjectREFR* board, PlayerCharacter* player)
	{
		if (board && player && player->parentCell)
			s_ride = {board->refID, player->parentCell->refID, SpawnedActorWorld(), 0};
	}

	void Update()
	{
		if (!s_ride.board) return;
		auto* ui = InterfaceManager::GetSingleton();
		if (!ui || ui->currentMode != 1 || ui->pipBoyMode || ConfigMenu::IsOpen() || ConsoleIsOpen()) return;
		auto* player = PlayerCharacter::GetSingleton();
		auto* form = LookupForm(s_ride.board);
		auto* board = form && form->GetIsReference() ? static_cast<TESObjectREFR*>(form) : nullptr;
		if (s_ride.world != SpawnedActorWorld() || !player || player->GetDead() || !player->parentCell
			|| player->parentCell->refID != s_ride.playerCell || !board || board->IsDeleted() || board->GetDisabled()
			|| (board->parentCell && board->parentCell != player->parentCell
				&& (!player->parentCell->worldSpace || board->parentCell->worldSpace != player->parentCell->worldSpace))
			|| ++s_ride.frames > 180) {
			Reset();
			return;
		}
		if (!board->parentCell || !board->parentCell->IsAttached() || !board->GetRefNiNode() || !OneBody::ReadyForDrive(board->refID)) return;
		float dx = board->position.x - player->position.x, dy = board->position.y - player->position.y;
		float dz = board->position.z - player->position.z;
		Reset();
		if (!(dx * dx + dy * dy + dz * dz <= 130 * 130) || !BoardPickup::Available(board)) return;
		const Config* profile = ProfileForVehicle(board);
		if (!profile || MountWaterBlocked(board, *profile, player)) return;
		FlightShell::Vec3 feet{board->position.x, board->position.y, board->position.z + 9};
		if (!Clear(player, board, player->rotation.z, feet, feet, {18, 18, 112})) return;
		UInt32 id = board->refID, world = SpawnedActorWorld();
		if (!VehicleIntroduction::Defer(board, VehicleIntroduction::Action::Board)
			&& world == SpawnedActorWorld() && LookupForm(id) == board && BoardPickup::Available(board))
			ServiceBeginMount(board);
	}
}
