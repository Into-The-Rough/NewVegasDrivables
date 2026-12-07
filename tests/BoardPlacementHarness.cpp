#include <cassert>
#include <cstdint>
#include <initializer_list>
#include <limits>
#include "dynamics/RecoveryPlacement.h"

using UInt32 = std::uint32_t;
using UInt8 = std::uint8_t;
using SInt32 = int;
using UInt16 = std::uint16_t;

struct hkMatrix3x4 { float cr[3][4]; };

struct NiVector3 {
	float x, y, z;

	NiVector3(float x = 0, float y = 0, float z = 0) : x(x), y(y), z(z) {}

	const NiVector3& PS() const { return *this; }
};
struct TESObjectCELL;

struct World {
	TESObjectCELL* cell;

	TESObjectCELL* GetCellAtPos(const NiVector3&) { return cell; }
};

struct TESObjectCELL {
	World* worldSpace = nullptr;
	UInt32 refID = 2;

	bool IsAttached() { return true; }
} cell;

struct TESForm {
	bool GetIsReference() { return true; }
};

class TESObjectREFR : public TESForm {
public:
	UInt32 refID = 77;
	TESObjectCELL* parentCell = &cell;
	NiVector3 position{}, rotation{};
	bool node = true;

	bool IsDeleted() { return false; }

	bool GetDisabled() { return false; }

	bool GetRefNiNode() { return node; }
} board;

class PlayerCharacter : public TESObjectREFR {
public:
	bool GetDead() { return false; }

	static PlayerCharacter* GetSingleton();
} player;

PlayerCharacter* PlayerCharacter::GetSingleton() { return &player; }

struct InterfaceManager {
	unsigned currentMode = 1;
	bool pipBoyMode = false;
	static InterfaceManager* GetSingleton();
} ui;

InterfaceManager* InterfaceManager::GetSingleton() { return &ui; }

#include "drivables/SceneQueries.h"

static unsigned probes, casts, failProbe, blockedCast, mounted, epoch = 1;
static bool water, submerged, resetInIntro;
static float ground[4];
constexpr unsigned LAYER_CAMERAPICK = 1, eCtrlID_Forward = 0;

namespace FlightQuery {
	struct Params {
		bool characterController{}, driveSurface{}, strictRecovery{};
		const hkMatrix3x4* rotation{};
		FlightShell::Vec3 driveMin, driveMax;
		unsigned excludeRefID[2]{};
	};

	bool Execute(TESObjectREFR* ref, const FlightShell::CastRequest& req, FlightShell::CastResult& out, const Params& params)
	{
		assert(ref == &player && params.characterController && params.driveSurface && params.strictRecovery);
		assert(req.shape == FlightShell::kShapeDriveEnvelope && req.kind == FlightShell::kCastOverlapVerify);
		assert(params.rotation && !req.useLiveOrientation && params.excludeRefID[0] == player.refID);
		out.valid = true;
		out.hasObstruction = ++casts == blockedCast;
		return true;
	}
}

void Log(const char*, ...) {}

namespace Drivables {
	struct Config {};

	Config* ProfileForVehicle(TESObjectREFR*)
	{
		static Config config;
		return &config;
	}

	bool MountWaterBlocked(TESObjectREFR*, const Config&, PlayerCharacter*) { return submerged; }

	UInt32 VehicleFilterInfo(TESObjectREFR*, unsigned) { return 1; }

	namespace RideNavigationAccess {
		SceneQueries::Context GroundContext() { return {}; }
	}

	namespace SceneQueries {
		bool ProbeWaterHeight(const NiVector3&, TESObjectCELL*, float& z)
		{
			z = 100;
			return water;
		}

		bool ProbeGroundSelected(const Context&, const GroundRequest& req, const GroundOutputs& out)
		{
			assert(req.policy->parkedSupport && req.policy->ignoreWater && req.ignoreA == &player);
			assert(probes < 4);
			*out.height = ground[probes];
			out.normal->z = 1;
			return ++probes != failProbe;
		}
	}

	namespace OneBody {
		constexpr float kRestClearance = 3;

		bool ReadyForDrive(UInt32) { return true; }
	}

	namespace RideControls {
		bool ControlHeld(unsigned ctrl) { return ctrl == eCtrlID_Forward; }
	}

	namespace ConfigMenu {
		bool IsOpen() { return false; }
	}

	namespace BoardPickup {
		bool Available(TESObjectREFR* ref) { return ref == &board; }
	}

	bool ConsoleIsOpen() { return false; }

	UInt32 SpawnedActorWorld() { return epoch; }

	TESForm* LookupForm(UInt32 id) { return id == board.refID ? &board : nullptr; }

	namespace VehicleIntroduction {
		enum class Action {
			Board
		};

		bool Defer(TESObjectREFR*, Action)
		{
			if (resetInIntro) ++epoch;
			return false;
		}
	}

	void ServiceBeginMount(TESObjectREFR* ref)
	{
		assert(ref == &board);
		++mounted;
	}
}

#define BOARD_PLACEMENT_TEST
#include "drivables/BoardPlacement.cpp"

int main()
{
	using namespace Drivables::BoardPlacement;
	NiVector3 point{};
	float yaw = -1;
	player.refID = 20;
	auto find = [&] {
		probes = casts = 0;
		return Find(&player, point, yaw, &board);
	};
	assert(find() && probes == 4 && casts == 2 && point.y == 72 && point.z == 3 && yaw == 0);
	player.rotation.z = 1.57079633f;
	assert(find() && std::fabs(point.x - 72) < 0.001f && yaw == player.rotation.z);
	failProbe = 3;
	assert(!find() && casts == 0);
	failProbe = 0;
	ground[0] = 25;
	assert(!find() && casts == 0);
	ground[0] = 0;
	water = true;
	assert(!find() && casts == 0);
	water = false;
	for (unsigned block : {1u, 2u}) {
		blockedCast = block;
		assert(!find());
	}
	blockedCast = 0;
	assert(find());
	board.position = point;
	QueueRide(&board, &player);
	ui.pipBoyMode = true;
	for (int i = 0; i < 300; ++i) Update();
	assert(mounted == 0);
	ui.pipBoyMode = false;
	board.node = false;
	Update();
	assert(mounted == 0);
	board.node = true;
	Update();
	Update();
	assert(mounted == 1);
	QueueRide(&board, &player);
	blockedCast = casts + 1;
	Update();
	assert(mounted == 1);
	QueueRide(&board, &player);
	++epoch;
	Update();
	assert(mounted == 1);
	QueueRide(&board, &player);
	submerged = true;
	Update();
	assert(mounted == 1);
	submerged = false;
	QueueRide(&board, &player);
	resetInIntro = true;
	Update();
	assert(mounted == 1);
}
