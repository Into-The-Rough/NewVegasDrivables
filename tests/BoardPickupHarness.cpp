#include <cassert>
#include <cstdint>
#include <cstdio>
#include <initializer_list>
#include "../drivables/BoardPickup.h"

using UInt32 = std::uint32_t;
using UInt8 = std::uint8_t;

struct TESForm { UInt32 refID; };

struct TESObjectREFR : TESForm {
	TESForm* baseForm;
	TESForm* parentCell;
	bool deleted = false;
	bool disabled = false;

	bool IsDeleted() const { return deleted; }

	bool GetDisabled() const { return disabled; }
};

struct PlayerCharacter : TESObjectREFR {
	static PlayerCharacter* GetSingleton();

	unsigned sitting = 0;
	bool knocked = false;
	bool GetDead() const { return false; }
	unsigned GetSitSleepState() const { return sitting; }
	bool GetHasKnockedState() const { return knocked; }
};

struct InterfaceManager {
	unsigned currentMode = 1;
	bool pipBoyMode = false;
	static InterfaceManager* GetSingleton();
};

struct MessageMenu {
	static MessageMenu* Get() { return nullptr; }
};

struct NiAVObject {};

struct hkpMotion {
	enum {
		kMotionType_Dynamic,
		kMotionType_KeyframedRigid
	};

	int type = kMotionType_KeyframedRigid;

	struct { float x = 0, y = 0, z = 0; } linVelocity, angVelocity;
};

struct hkpRigidBody { hkpMotion motion; };

namespace Fixture {
	TESForm cell{12}, neighboringCell{13}, skateboard{0x2B000AEF};
	TESObjectREFR board{{17}, &skateboard, &cell};
	PlayerCharacter player{{{20}, nullptr, &cell}};
	TESObjectREFR* target = &board;
	InterfaceManager ui;
	hkpRigidBody body;
	bool unavailable, coasting, bumped, occupied, busy, raceLoan, arenaLoan, riding, race, locked, fault;
	bool saving, ownedByNpc, water, service, held, menu, noBody, retired, inRange = true, configured = true;
	float health = 100;
	UInt32 now, world = 1, packs, mounts;
}

using namespace Fixture;

PlayerCharacter* PlayerCharacter::GetSingleton() { return &player; }

InterfaceManager* InterfaceManager::GetSingleton() { return &ui; }

UInt32 GetTickCount() { return now; }

TESForm* LookupForm(UInt32 id) { return !retired && id == board.refID ? &board : nullptr; }

enum {
	eCtrlID_Activate = 5
};

namespace Drivables {
	struct Config {};

	struct VehicleServicePolicy {
		enum {
			kMount,
			kService,
			kDirectHullFrame
		};
	};

	bool ConsoleIsOpen() { return false; }

	namespace ConfigMenu {
		bool IsOpen() { return menu; }
	}

	unsigned BuiltinVehicleLow(unsigned form) { return form >> 24 == 0x2B ? form & 0xFFFFFF : 0; }

	bool SaveLoadWindowOpen() { return saving; }

	unsigned SpawnedActorWorld() { return world; }

	namespace VehicleInteractionAccess {
		bool PlayerRideBlocksPrompt() { return riding; }
	}

	namespace Racing {
		bool Active() { return race; }

		bool IsLoanVehicle(UInt32) { return raceLoan; }
	}

	namespace ArenaVehicleAccess {
		bool IsLoan(UInt32) { return arenaLoan; }
	}

	bool VehicleBusy(UInt32) { return busy; }

	namespace SeatOccupancy {
		UInt32 Count(UInt32) { return occupied; }
	}

	bool IsUnoccupiedCoasting(UInt32) { return coasting; }

	namespace OneBody {
		bool IsBumped(UInt32) { return bumped; }

		bool ReadyForParkedAction(UInt32) { return configured; }

		float Health(UInt32) { return health; }

		bool BeginMount(TESObjectREFR* ref, TESObjectREFR* activator, UInt8, TESForm*, UInt32)
		{
			assert(ref == &board && activator == &player);
			assert(!BoardPickup::Begin(ref));
			++mounts;
			return true;
		}
	}

	bool IsVehicleLocked(UInt32) { return locked; }

	namespace VehicleAccess {
		const char* MountRefusal(UInt32) { return fault ? "fault" : nullptr; }

		const char* Prompt(TESObjectREFR*, const char* normal) { return ownedByNpc ? "Steal" : normal; }
	}

	UInt8* HkResolveBody(TESObjectREFR*, UInt8**, NiAVObject**) { return noBody ? nullptr : reinterpret_cast<UInt8*>(&body); }

	namespace RideTransitionAccess {
		TESObjectREFR* CrosshairRef() { return target; }
	}

	namespace RideControls {
		bool ControlHeld(unsigned control)
		{
			assert(control == eCtrlID_Activate);
			return held;
		}
	}

	bool ServiceContextMatches(TESObjectREFR* ref, unsigned pcCell, unsigned boardCell)
	{
		return inRange && pcCell == player.parentCell->refID && boardCell == ref->parentCell->refID;
	}

	Config* ProfileForVehicle(TESObjectREFR*)
	{
		static Config profile;
		return &profile;
	}

	bool MountWaterBlocked(TESObjectREFR*, const Config&, PlayerCharacter*) { return water; }

	int ClassifyVehicleInteraction(TESObjectREFR*, const Config&, TESObjectREFR*, int, bool immediate)
	{
		assert(immediate);
		return service ? VehicleServicePolicy::kService : VehicleServicePolicy::kMount;
	}

	namespace CarriedBoard {
		bool Ready() { return !unavailable; }

		bool Pack(TESObjectREFR* ref)
		{
			assert(ref == &board && BoardPickup::Available(ref));
			assert(BoardPickup::Begin(ref));
			BoardPickup::Update();
			++packs;
			return true;
		}
	}
}

#define BOARD_PICKUP_TEST
#include "../drivables/BoardPickup.cpp"

int main()
{
	namespace Pickup = Drivables::BoardPickup;
	assert(Pickup::Available(&board));
	assert(!Pickup::Begin(&board));
	held = true;
	for (bool* veto : {&unavailable, &coasting, &bumped, &occupied, &busy, &raceLoan, &arenaLoan, &riding,
			 &race, &locked, &fault, &saving, &ownedByNpc, &noBody, &board.deleted, &board.disabled}) {
		*veto = true;
		assert(!Pickup::Available(&board) && !Pickup::Begin(&board));
		*veto = false;
	}
	configured = false;
	assert(!Pickup::Available(&board));
	configured = true;
	health = 0;
	assert(!Pickup::Available(&board));
	health = 100;
	body.motion.type = hkpMotion::kMotionType_Dynamic;
	assert(!Pickup::Available(&board));
	body.motion.type = hkpMotion::kMotionType_KeyframedRigid;
	body.motion.angVelocity.y = 0.01f;
	assert(!Pickup::Available(&board));
	body.motion.angVelocity.y = 0;
	body.motion.linVelocity.x = 0.01f;
	assert(!Pickup::Available(&board));
	body.motion.linVelocity.x = 0;
	skateboard.refID = 0x20000AEF;
	assert(!Pickup::Available(&board));
	skateboard.refID = 0x2B000AEF;

	assert(Pickup::Begin(&board));
	now += 200;
	assert(Pickup::Begin(&board));
	held = false;
	Pickup::Update();
	assert(mounts == 1 && packs == 0);

	now = UINT32_MAX - 20;
	held = true;
	assert(Pickup::Begin(&board));
	now += 349;
	Pickup::Update();
	assert(packs == 0);
	++now;
	Pickup::Update();
	assert(packs == 1 && mounts == 1);
	assert(Pickup::Begin(&board));
	Pickup::Update();
	held = false;
	Pickup::Update();

	for (int cancel = 0; cancel < 10; ++cancel) {
		held = true;
		assert(Pickup::Begin(&board));
		if (cancel == 0) bumped = true;
		if (cancel == 1) target = nullptr;
		if (cancel == 2) menu = true;
		if (cancel == 3) player.parentCell = &neighboringCell;
		if (cancel == 4) ++world;
		if (cancel == 5) inRange = false;
		if (cancel == 6) water = true;
		if (cancel == 7) service = true;
		if (cancel == 8) Pickup::Reset();
		if (cancel == 9) retired = true;
		now += 400;
		Pickup::Update();
		bumped = menu = water = service = retired = false;
		target = &board;
		player.parentCell = &cell;
		inRange = true;
		held = false;
		Pickup::Update();
		assert(packs == 1 && mounts == 1);
	}

	Pickup::Reset();
	riding = false;
	ui.currentMode = 1;
	ui.pipBoyMode = false;
	menu = false;
	player.sitting = 1;
	assert(!Pickup::CanUseShortcut());
	player.sitting = 0;
	player.knocked = true;
	assert(!Pickup::CanUseShortcut());
	player.knocked = false;
	riding = true;
	assert(!Pickup::CanUseShortcut());
	riding = false;
	menu = true;
	assert(!Pickup::CanUseShortcut());
	menu = false;
	assert(Pickup::CanUseShortcut());
	target = &board;
	assert(Pickup::ShortcutTarget() == &board);
	service = true;
	assert(!Pickup::ShortcutTarget());
	service = false;
	target = nullptr;
	assert(!Pickup::ShortcutTarget());

	std::puts("BoardPickupHarness passed");
}
