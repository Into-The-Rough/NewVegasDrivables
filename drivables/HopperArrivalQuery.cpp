#include "nvse/GameAPI.h"
#include "nvse/GameData.h"
#include "nvse/GameObjects.h"
#include "nvse/GameOSDepend.h"
#include "FlightQuery.h"
#include "HopperArrivalQuery.h"
#include <cmath>
#include <cfloat>

namespace Drivables::HopperArrivalQuery
{
	bool Clear(const NiVector3& ground, float halfWidth, float height, UInt32 hopperID)
	{
		constexpr UInt32 required = FlightQuery::kCapEnvelopeCast | FlightQuery::kCapStartOverlapClassify;
		if ((FlightQuery::Capabilities() & required) != required || !hopperID
			|| !std::isfinite(ground.x) || !std::isfinite(ground.y) || !std::isfinite(ground.z)
			|| !std::isfinite(halfWidth) || halfWidth <= 0 || halfWidth > 1024
			|| !std::isfinite(height) || height <= 4 || height > 2048) return false;
		auto* os = OSGlobals::GetSingleton();
		if (!os || GetCurrentThreadId() != os->mainThreadID) return false;
		auto* player = PlayerCharacter::GetSingleton();
		auto* tes = TES::GetSingleton();
		auto* cell = player ? player->parentCell : nullptr;
		if (!tes || tes->currentInterior || !cell || cell->IsInterior()
			|| !cell->worldSpace || !cell->IsAttached()) return false;
		auto* wrapper = bhkWorldM::GetSingleton();
		auto* world = wrapper ? static_cast<hkpWorld*>(wrapper->refObject) : nullptr;
		//0xc93ae0 joins physics workers before the main loop; never query a locked world
		if (!world || world->criticalOperationsLockCount) return false;

		constexpr float units = FlightShell::kGameUnitsPerHavokPos;
		if (halfWidth < 36) halfWidth = 36;
		alignas(16) float half[4] = { halfWidth / units, halfWidth / units, (height - 4) * .5f / units, 0 };
		alignas(16) float transform[16] = { 1,0,0,0, 0,1,0,0, 0,0,1,0,
			ground.x / units, ground.y / units, (ground.z + (height + 4) * .5f) / units, 0 };
		FlightQuery::HkLinearCastInput input = {};
		input.to[0] = transform[12];
		input.to[1] = transform[13];
		input.to[2] = transform[14] + 1.0f / units;
		input.maxExtraPenetration = FLT_EPSILON;
		input.startPointTolerance = .01f;
		if (!std::isfinite(input.to[2]) || input.to[2] <= transform[14]) return false;

		alignas(16) UInt8 boxMemory[sizeof(hkpBoxShape)] = {};
		auto* box = reinterpret_cast<hkpBoxShape*>(boxMemory);
		//0xc9ddb0 constructs an unowned stack box; radius expands the clearance envelope
		ThisCall<void>(0xC9DDB0, box, half, LandingFootprint::kProbeRadiusHk);
		box->sizeAndFlags = 0;
		alignas(16) UInt8 collidable[0x50] = {};
		//0xcd2d80 leaves group zero; 0xc84740 admits every collision-enabled target
		ThisCall<void>(0xCD2D80, collidable, box, transform, static_cast<char>(0));
		FlightQuery::Params params;
		params.strictRecovery = true;
		params.excludeRefID[0] = player->refID;
		params.excludeRefID[1] = hopperID;
		FlightQuery::FixedCollector cast, start;
		cast.Prepare(FlightShell::kCastOverlapVerify, false, &params, collidable, 0, hopperID);
		start.Prepare(FlightShell::kCastOverlapVerify, true, &params, collidable, 0, hopperID);
		//0xc92430 consumes both collectors synchronously, ecx world, four stack args
		ThisCall<void>(0xC92430, world, collidable, &input, &cast, &start);
		constexpr UInt32 invalid = FlightShell::kReject_NonFinite | FlightShell::kReject_OutOfRange;
		return !cast.hasObstruction && !start.startOverlap && !cast.trafficVeto && !start.trafficVeto
			&& !((cast.rejectMask | start.rejectMask) & invalid);
	}
}
