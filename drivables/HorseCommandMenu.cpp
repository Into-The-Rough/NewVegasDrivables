#include "nvse/GameAPI.h"
#include "nvse/GameOSDepend.h"
#include "nvse/GameTiles.h"
#include "nvse/GameUI.h"
#include "nvse/nvse/SafeWrite.h"
#include "HorseCommandMenu.h"
#include "NativeUI.h"

#include <cstddef>
#include <cmath>
#include <cstdio>
#include <cstring>

void Log(const char* fmt, ...);

namespace Drivables::HorseCommandMenu
{
	constexpr UInt32 kMenuID = 1073;
	constexpr UInt32 kMenuFactoryCaseTable = 0x71F1EC;
	constexpr UInt32 kMenuFactoryJumpTable = 0x71F154;
	constexpr UInt32 kSharedFactoryCase = 30;
	constexpr UInt8 kDefaultFactoryCase = 37;
	constexpr UInt32 kGameHeapSingleton = 0x11F6238;
	constexpr UInt32 kGameControllerCurrent = 0x11F35A8;
	constexpr UInt32 kGameControllerPrevious = 0x11F35B8;
	constexpr UInt32 kInvalidTrait = 0x80000000;
	constexpr UInt32 kMenuStackPop = 0x714FD0;
	constexpr int kCharacterTab = 9;
	constexpr float kStickDeadzone = 7849.0f;
	constexpr float kStatusBarWidth = 170.0f;
	constexpr float kInspectionWheelOffset = 205.0f;
	constexpr UInt32 kAttachedTileCapacity = 29;
	constexpr char kTraitName[] = "&DrivablesHorseCommandMenu;";
	constexpr char kXmlPath[] = "Data\\Menus\\Drivables\\HorseCommandWheel.xml";

	//the sdk menu virtual bodies are not linked by this build
	class HorseMenuBase
	{
	public:
		virtual void Destructor(bool) {}
		virtual void SetTile(UInt32, Tile*) {}
		virtual void DoDownClick(UInt32, Tile*) {}
		virtual void DoClick(SInt32, Tile*) {}
		virtual void DoEnter(UInt32, Tile*) {}
		virtual void DoLeave(UInt32, Tile*) {}
		virtual void Fn06(UInt32, Tile*, Tile*) {}
		virtual void Fn07(UInt32, Tile*, Tile*) {}
		virtual void Fn08(UInt32, Tile*) {}
		virtual void Fn09(UInt32, Tile*) {}
		virtual void DoMousewheel(UInt32, Tile*) {}
		virtual void DoIdle() {}
		virtual bool DoKey(int) { return false; }
		virtual UInt32 GetClass() { return 0; }
		virtual bool DoGamepad(int, float) { return false; }
		virtual bool DoGamepadUpEvent(int, float) { return false; }
		virtual void Fn16(int) {}
		virtual void HandleControllerConnectOrDisconnect(bool) {}

		Tile* tile;
		UInt32 unk08[3];
		UInt32 idMirror;
		UInt32 unk18[2];
		UInt32 id;
		UInt32 visibilityState;
	};

	static_assert(sizeof(HorseMenuBase) == 0x28, "HorseMenuBase");
	static_assert(offsetof(HorseMenuBase, tile) == 0x04, "HorseMenuBase::tile");
	static_assert(offsetof(HorseMenuBase, idMirror) == 0x14, "HorseMenuBase::idMirror");
	static_assert(offsetof(HorseMenuBase, id) == 0x20, "HorseMenuBase::id");
	static_assert(offsetof(HorseMenuBase, visibilityState) == 0x24,
		"HorseMenuBase::visibilityState");

	class HorseCommandWheel : public HorseMenuBase
	{
	public:
		HorseCommandWheel();

		virtual void Destructor(bool doFree);
		virtual void SetTile(UInt32 tileID, Tile* value);
		virtual void DoClick(SInt32 tileID, Tile* clickedTile);
		virtual void DoEnter(UInt32 tileID, Tile* activeTile);
		virtual void DoIdle();
		virtual bool DoKey(int inputChar);
		virtual UInt32 GetClass() { return kMenuID; }
		virtual bool DoGamepad(int input, float magnitude);
		virtual bool DoGamepadUpEvent(int input, float magnitude);

		static HorseCommandWheel* __cdecl Create();
		void* operator new(size_t size);
		void operator delete(void* ptr);

		void Populate(const View& source);
		void CloseWith(Action action);
		UInt32 AttachedTileCount() const;

	private:
		bool SlotUsed(UInt32 slot) const;
		bool SlotEnabled(UInt32 slot) const;
		bool HorseNeedsFeed() const;
		Action SlotAction(UInt32 slot) const;
		const char* SlotLabel(UInt32 slot) const;
		const char* SlotContext(UInt32 slot) const;
		void Select(UInt32 slot);
		void StepSelection(int direction);
		void RefreshSelection();
		void SelectFromController();

		Tile* tiles[kAttachedTileCapacity];
		View view;
		SInt32 selected;
		bool controllerArmed;
		bool mouseArmed;
		bool closing;
		bool covered;
	};

	static HorseCommandWheel* s_menu = nullptr;
	static Action s_pendingAction = kActionNone;
	static UInt32 s_pendingRefID = 0;
	static UInt32 s_originalFactoryCase = 0;
	static bool s_hooksInstalled = false;

	//the sdk tile wrappers are not linked by this build
	static void TileFloat(Tile* tile, UInt32 trait, float value)
	{
		if (tile) ThisCall<void>(0xA012D0, tile, trait, value, true);
	}

	static float TileFloat(Tile* tile, UInt32 trait)
	{
		return tile ? ThisCall<float>(0xA011B0, tile, trait) : 0.0f;
	}

	static void TileString(Tile* tile, UInt32 trait, const char* value)
	{
		if (tile) ThisCall<void>(0xA01350, tile, trait, value ? value : "", true);
	}

	static UInt32 Trait(const char* name)
	{
		return CdeclCall<UInt32>(0xA01860, name);
	}

	__declspec(naked) static void FactoryHook()
	{
		__asm
		{
			mov ecx, [ebp + 8]
			cmp ecx, 1073
			jne notOurs
			push 0x71F142
			jmp HorseCommandWheel::Create
		notOurs:
			jmp dword ptr [s_originalFactoryCase]
		}
	}

	void* HorseCommandWheel::operator new(size_t size)
	{
		return ThisCall<void*>(0xAA3E40, (void*)kGameHeapSingleton, size);
	}

	void HorseCommandWheel::operator delete(void* ptr)
	{
		ThisCall<void>(0xAA4060, (void*)kGameHeapSingleton, ptr);
	}

	HorseCommandWheel::HorseCommandWheel()
	{
		std::memset((UInt8*)this + sizeof(void*), 0,
			sizeof(HorseCommandWheel) - sizeof(void*));
		id = kMenuID;
		idMirror = kMenuID;
		selected = 3;
	}

	HorseCommandWheel* HorseCommandWheel::Create()
	{
		return new HorseCommandWheel();
	}

	void HorseCommandWheel::Destructor(bool doFree)
	{
		if (s_menu == this) s_menu = nullptr;
		if (doFree) operator delete(this);
	}

	void HorseCommandWheel::SetTile(UInt32 tileID, Tile* value)
	{
		if (tileID < kAttachedTileCapacity) tiles[tileID] = value;
	}

	bool HorseCommandWheel::HorseNeedsFeed() const
	{
		bool healthMissing = std::isfinite(view.health)
			&& std::isfinite(view.maximumHealth) && view.maximumHealth > 0
			&& view.health < view.maximumHealth - 0.5f;
		bool staminaMissing = view.staminaEnabled
			&& std::isfinite(view.staminaFraction) && view.staminaFraction < 0.995f;
		return healthMissing || staminaMissing;
	}

	bool HorseCommandWheel::SlotUsed(UInt32 slot) const
	{
		if (view.vehicle)
			return slot <= 3 || (slot == 4 && view.restoreAvailable) || (slot == 5 && (view.rampAvailable || view.trailerHitched))
				|| (slot == 6 && view.washAvailable) || slot == 7;
		bool leadSlot = !view.mounted && !view.trailerHitched && !view.tethered && !view.leading;
		return slot <= 7 && (slot != 5 || view.care) && (slot != 4 || view.lead || !leadSlot);
	}

	bool HorseCommandWheel::SlotEnabled(UInt32 slot) const
	{
		if (view.vehicle) {
			switch (slot) {
			case 0: return view.canRepair;
			case 1: return view.canRefuel;
			case 2: return view.storageAvailable;
			case 3: return view.canDrive;
			case 4: return view.canRestore;
			case 5: return view.rampAvailable || view.trailerHitched;
			case 6: return view.canWash;
			case 7: return true;
			default: return false;
			}
		}
		if (!view.stabled) {
			switch (slot) {
				case 0: return view.canClaim;
				case 3: return true;
				case 5: return view.mounted && view.canPet;
				default: return false;
			}
		}
		if (view.mounted) {
			switch (slot) {
				case 0: return !view.active || !view.stolen;
				case 1: return view.canFeed && view.feedCount > 0 && HorseNeedsFeed();
				case 2: return false;
				case 3: return true;
				case 4: return view.trailerHitched || view.canHitch;
				case 5: return view.canPet;
				case 6: return view.canInventory;
				case 7: return view.canStimpak && view.stimpakCount > 0 && view.needsStimpak;
				default: return false;
			}
		}
		switch (slot) {
			case 0: return !view.active || !view.stolen;
			case 1: return view.canFeed && view.feedCount > 0 && HorseNeedsFeed();
			case 2: return true;
			case 3: return true;
			case 4: return view.trailerHitched || view.tethered || view.leading || view.canLead;
			case 5: return view.canPet;
			case 6: return view.canInventory;
			case 7: return view.canStimpak && view.stimpakCount > 0 && view.needsStimpak;
			default: return false;
		}
	}

	Action HorseCommandWheel::SlotAction(UInt32 slot) const
	{
		if (view.vehicle) {
			switch (slot) {
			case 0: return kActionRepair;
			case 1: return kActionRefuel;
			case 2: return kActionStorage;
			case 3: return kActionDrive;
			case 4: return kActionRestore;
			case 5: return view.rampAvailable ? kActionRamp : kActionUnhitch;
			case 6: return kActionWash;
			case 7: return kActionOpenMenu;
			default: return kActionNone;
			}
		}
		if (!view.stabled) {
			switch (slot) {
				case 0: return kActionClaim;
				case 3: return view.mounted ? kActionDismount : kActionRide;
				case 5: return view.mounted ? kActionPet : kActionNone;
				default: return kActionNone;
			}
		}
		if (view.mounted) {
			switch (slot) {
				case 0: return view.active ? kActionRename : kActionMakeActive;
				case 1: return kActionFeed;
				case 2: return kActionNone;
				case 3: return kActionDismount;
				case 4: return view.trailerHitched ? kActionUnhitch : kActionHitch;
				case 5: return kActionPet;
				case 6: return kActionInventory;
				case 7: return kActionStimpak;
				default: return kActionNone;
			}
		}
		switch (slot) {
			case 0: return view.active ? kActionRename : kActionMakeActive;
			case 1: return kActionFeed;
			case 2: return view.following ? kActionWait : kActionFollow;
			case 3: return kActionRide;
			case 4: return view.trailerHitched ? kActionUnhitch
				: view.tethered                ? kActionUntether
				: view.leading                 ? kActionReleaseLead
											   : kActionLead;
			case 5: return kActionPet;
			case 6: return kActionInventory;
			case 7: return kActionStimpak;
			default: return kActionNone;
		}
	}

	const char* HorseCommandWheel::SlotLabel(UInt32 slot) const
	{
		static char s_label[48];
		if (view.vehicle) {
			switch (slot) {
			case 0: return "Repair";
			case 1: return view.reactorCoolant ? "Top up coolant" : view.fuelCells ? "Recharge" : "Refuel";
			case 2: return "Storage";
			case 3: return view.driveLabel[0] ? view.driveLabel : "Drive";
			case 4: return view.restoreWithoutPart ? "Restore Engine" : "Install Part";
			case 5: return !view.rampAvailable ? "Unhitch Trailer" : view.rampOpen ? "Close Rear Ramp" : "Open Rear Ramp";
			case 6: return "Wash";
			case 7: return "Drivables Menu";
			default: return "";
			}
		}
		if (!view.stabled) {
			switch (slot) {
				case 0: return view.requiresTheft ? "Steal & Claim" : MountNoun::Expand("Claim {Mount}", view.noun, s_label);
				case 1: return "Feed";
				case 2: return "Follow Me";
				case 3: return view.mounted ? "Dismount" : view.requiresTheft ? "Steal"
																			  : "Ride";
				case 4: return view.mounted ? "Hitch at Rail" : "Lead";
				case 5: return view.mounted ? "Pat / Calm" : "Pet";
				case 6: return "Saddlebags";
				case 7: return "Stimpak";
				default: return "";
			}
		}
		if (view.mounted) {
			switch (slot) {
				case 0: return view.active ? "Rename" : "Make Active";
				case 1: return "Feed";
				case 2: return view.following ? "Wait Here" : "Follow Me";
				case 3: return "Dismount";
				case 4: return view.trailerHitched ? "Unharness Cart" : "Hitch at Rail";
				case 5: return "Pat / Calm";
				case 6: return "Saddlebags";
				case 7: return "Stimpak";
				default: return "";
			}
		}
		switch (slot) {
			case 0: return view.active ? "Rename" : "Make Active";
			case 1: return "Feed";
			case 2: return view.following ? "Wait Here" : "Follow Me";
			case 3: return "Ride";
			case 4: return view.trailerHitched ? "Unharness Cart"
				: view.tethered                ? "Untether"
				: view.leading                 ? "Release Lead"
											   : "Lead";
			case 5: return view.brushing ? "Brush" : "Pet";
			case 6: return "Saddlebags";
			case 7: return "Stimpak";
			default: return "";
		}
	}

	const char* HorseCommandWheel::SlotContext(UInt32 slot) const
	{
		static char s_context[160];
		auto noun = [this](const char* text) {
			return MountNoun::Expand(text, view.noun, s_context);
		};
		if (view.vehicle) {
			switch (slot) {
			case 0: return view.repairContext;
			case 1: return view.refuelContext;
			case 2: return view.storageContext;
			case 3: return view.driveContext;
			case 4: return view.restoreContext;
			case 5: return !view.rampAvailable ? "Drop the trailer where it stands."
				: view.rampOpen ? "Clear the interior and ramp before closing."
				: "Lower the ramp while parked. Crouch through the rear doorway.";
			case 6: return view.canWash ? "Wash the dust off." : "Already clean.";
			case 7: return "Open the full Drivables menu.";
			default: return "";
			}
		}
		if (!view.stabled) {
			switch (slot) {
				case 0: return !view.canClaim ? noun("This {mount} cannot be claimed right now.")
					: view.requiresTheft      ? noun("Steal this {mount} and add it to your stable.")
											  : noun("Add this {mount} to your stable.");
				case 3: return view.mounted ? "Step down from the saddle."
					: view.requiresTheft    ? noun("Steal and mount this {mount}.")
											: noun("Mount this {mount}.");
				case 5: return view.mounted ? view.petContext : noun("Claim this {mount} to unlock commands and care.");
				default: return noun("Claim this {mount} to unlock commands and care.");
			}
		}
		if (slot == 6 && view.canInventory && view.inventoryContext[0]) return view.inventoryContext;
		if (view.mounted) {
			switch (slot) {
				case 0: return !view.active
					? noun("Make this the {mount} that answers your whistle.")
					: view.stolen     ? noun("A stolen {mount} cannot be renamed.")
					: view.awaitsName ? noun("Your {mount} trusts you enough to earn a name.")
									  : noun("Give this {mount} a custom name.");
				case 1:
					if (!view.canFeed) return view.feedContext[0] ? view.feedContext : "Slow to a trot or stop first.";
					if (view.feedCount <= 0) return "No Livestock Feed in your pack or saddlebags.";
					if (!HorseNeedsFeed()) return "Health and stamina are already full.";
					return "One bag restores 70 health and 35 stamina.";
				case 2: return "Dismount to give follow or wait orders.";
				case 3: return "Step down from the saddle.";
				case 4: return view.trailerHitched
					? "Slip the shafts and leave the cart where it stands."
					: view.canHitch ? noun("Dismount and tie this {mount} to the nearby hitching rail.")
									: "Ride near a hitching rail to hitch.";
				case 5: return view.petContext;
				case 6: return view.canInventory
					? noun("Open this {mount}'s saddlebags from the saddle.")
					: view.inventoryContext[0] ? view.inventoryContext
											   : "Slow to a walk or stop to reach the saddlebags.";
				case 7:
					if (!view.canStimpak) return view.stimpakContext[0] ? view.stimpakContext : "Slow to a trot or stop first.";
					if (view.stimpakCount <= 0) return "No stimpaks in your pack or saddlebags.";
					if (!view.needsStimpak) return "Health is full and no legs are crippled.";
					return noun("Use one stimpak: heals the {mount} and mends crippled legs.");
				default: return "";
			}
		}
		switch (slot) {
			case 0: return !view.active
				? noun("Make this the {mount} that answers your whistle.")
				: view.stolen     ? noun("A stolen {mount} cannot be renamed.")
				: view.awaitsName ? noun("Your {mount} trusts you enough to earn a name.")
								  : noun("Give this {mount} a custom name.");
			case 1:
				if (!view.canFeed) return noun("This {mount} cannot be fed right now.");
				if (view.feedCount <= 0) return "No Livestock Feed in your pack or saddlebags.";
				if (!HorseNeedsFeed()) return "Health and stamina are already full.";
				return "One bag restores 70 health and 35 stamina.";
			case 2: return view.following
				? noun("Leave this {mount} waiting here.")
				: noun("Have this {mount} follow you outdoors.");
			case 3: return noun("Mount this {mount}.");
			case 4: return view.trailerHitched
				? "Slip the shafts and leave the cart where it stands."
				: view.tethered
				? noun("Release this {mount} from the hitching post.")
				: view.leading
				? "Let go of the lead rope."
				: view.leadContext[0] ? view.leadContext
									  : noun("Walk this {mount} on foot by the reins.");
			case 5: return view.petContext;
			case 6: return view.canInventory
				? noun("Open this {mount}'s saddlebags.")
				: "The saddlebags are unavailable right now.";
			case 7:
				if (!view.canStimpak) return noun("This {mount} cannot be treated right now.");
				if (view.stimpakCount <= 0) return "No stimpaks in your pack or saddlebags.";
				if (!view.needsStimpak) return "Health is full and no legs are crippled.";
				return noun("Use one stimpak: heals the {mount} and mends crippled legs.");
			default: return "";
		}
	}

	void HorseCommandWheel::RefreshSelection()
	{
		for (UInt32 slot = 0; slot < 8; slot++)
			TileFloat(tiles[slot], kTileValue_user10,
				slot == (UInt32)selected && SlotUsed(slot) ? 1.0f : 0.0f);
		UInt32 slot = selected >= 0 ? (UInt32)selected : 3;
		bool enabled = SlotEnabled(slot);
		TileString(tiles[9], kTileValue_string, SlotLabel(slot));
		TileFloat(tiles[9], kTileValue_alpha, enabled ? 255.0f : 115.0f);
		TileFloat(tiles[10], kTileValue_alpha, enabled ? 255.0f : 230.0f);
		if (!view.vehicle && slot == 1 && SlotEnabled(slot)) {
			char context[128];
			sprintf_s(context, "Livestock Feed: %d  |  +70 health  |  +35 stamina",
				view.feedCount);
			TileString(tiles[10], kTileValue_string, context);
		}
		else if (!view.vehicle && slot == 7 && SlotEnabled(slot)) {
			char context[128];
			sprintf_s(context, "Stimpaks: %d  |  heals  |  mends crippled legs",
				view.stimpakCount);
			TileString(tiles[10], kTileValue_string, context);
		}
		else TileString(tiles[10], kTileValue_string, SlotContext(slot));
	}

	void HorseCommandWheel::Select(UInt32 slot)
	{
		if (closing || slot >= 8 || !SlotUsed(slot) || selected == (SInt32)slot) return;
		selected = (SInt32)slot;
		RefreshSelection();
		NativeUI::Play(NativeUI::Sound::Focus);
	}

	void HorseCommandWheel::StepSelection(int direction)
	{
		SInt32 next = selected;
		for (UInt32 step = 0; step < 8; step++) {
			next = (next + direction + 8) % 8;
			if (SlotUsed((UInt32)next)) {
				Select((UInt32)next);
				return;
			}
		}
	}

	void HorseCommandWheel::SelectFromController()
	{
		const volatile XINPUT_GAMEPAD_EX* pad =
			(const volatile XINPUT_GAMEPAD_EX*)kGameControllerCurrent;
		float x = (float)pad->sThumbLX;
		float y = -(float)pad->sThumbLY;
		float lengthSq = x * x + y * y;
		if (lengthSq < kStickDeadzone * kStickDeadzone) return;
		float length = sqrtf(lengthSq);
		x /= length;
		y /= length;
		constexpr float d = 0.70710678f;
		const float directions[8][2] = {
			{ d, -d }, { 1, 0 }, { d, d }, { 0, 1 },
			{ -d, d }, { -1, 0 }, { -d, -d }, { 0, -1 }
		};
		SInt32 best = -1;
		float bestDot = -2.0f;
		for (UInt32 slot = 0; slot < 8; slot++) {
			if (!SlotUsed(slot)) continue;
			float dot = x * directions[slot][0] + y * directions[slot][1];
			if (dot > bestDot) {
				bestDot = dot;
				best = (SInt32)slot;
			}
		}
		if (best >= 0 && best != selected) Select((UInt32)best);
	}

	void HorseCommandWheel::Populate(const View& source)
	{
		view = source;
		selected = 3;
		if (view.vehicle && view.inspectionGuide) {
			if (view.inspection.highlightRestore) selected = 4;
			else if (view.inspection.highlightRefuel) selected = 1;
			else if (view.inspection.highlightRepair) selected = 0;
		}
		controllerArmed = false;
		mouseArmed = false;
		closing = false;
		UInt32 enabledTrait = Trait("_enabled");
		static const char* vehicleOff[8] = {
			"Interface\\Drivables\\VehicleWheel\\repair_off.dds",
			"Interface\\Drivables\\VehicleWheel\\refuel_off.dds",
			"Interface\\Drivables\\VehicleWheel\\storage_off.dds",
			"Interface\\Drivables\\VehicleWheel\\drive_off.dds",
			"Interface\\Drivables\\VehicleWheel\\restore_off.dds",
			"Interface\\Drivables\\VehicleWheel\\ramp_off.dds",
			"Interface\\Drivables\\VehicleWheel\\wash_off.dds",
			"Interface\\Drivables\\VehicleWheel\\menu_off.dds",
		};
		static const char* vehicleOn[8] = {
			"Interface\\Drivables\\VehicleWheel\\repair_on.dds",
			"Interface\\Drivables\\VehicleWheel\\refuel_on.dds",
			"Interface\\Drivables\\VehicleWheel\\storage_on.dds",
			"Interface\\Drivables\\VehicleWheel\\drive_on.dds",
			"Interface\\Drivables\\VehicleWheel\\restore_on.dds",
			"Interface\\Drivables\\VehicleWheel\\ramp_on.dds",
			"Interface\\Drivables\\VehicleWheel\\wash_on.dds",
			"Interface\\Drivables\\VehicleWheel\\menu_on.dds",
		};
		for (UInt32 slot = 0; slot < 8; slot++) {
			bool used = SlotUsed(slot);
			if (view.vehicle && vehicleOff[slot]) {
				TileString(tiles[slot], kTileValue_user8, vehicleOff[slot]);
				TileString(tiles[slot], kTileValue_user9, vehicleOn[slot]);
				TileFloat(tiles[slot], kTileValue_user11, 0.0f);
			}
			TileFloat(tiles[slot], kTileValue_visible, used ? 1.0f : 0.0f);
			TileFloat(tiles[slot], kTileValue_user14, SlotEnabled(slot) ? 1.0f : 0.28f);
			if (enabledTrait != kInvalidTrait)
				TileFloat(tiles[slot], enabledTrait, used ? 1.0f : 0.0f);
		}
		if (!view.vehicle) {
			TileFloat(tiles[2], kTileValue_user11, view.following ? 1.0f : 0.0f);
			bool slot4Lead = !view.mounted && !view.trailerHitched && !view.tethered;
			TileString(tiles[4], kTileValue_user8, slot4Lead ? "Interface\\Drivables\\HorseWheel\\follow_off.dds" : "Interface\\Drivables\\HorseWheel\\untether_off.dds");
			TileString(tiles[4], kTileValue_user9, slot4Lead ? "Interface\\Drivables\\HorseWheel\\follow_on.dds" : "Interface\\Drivables\\HorseWheel\\untether_on.dds");
		}
		char title[48];
		TileString(tiles[8], kTileValue_string, view.name[0] ? view.name : view.vehicle ? "Vehicle"
																						: MountNoun::Expand("{Mount} Commands", view.noun, title));
		float healthFraction = view.maximumHealth > 0 && std::isfinite(view.health)
			&& std::isfinite(view.maximumHealth)
			? view.health / view.maximumHealth : 0;
		if (healthFraction < 0) healthFraction = 0;
		if (healthFraction > 1) healthFraction = 1;
		char value[64];
		if (view.vehicle && view.maximumHealth > 0)
			sprintf_s(value, "CONDITION  %.0f%%", healthFraction * 100.0f);
		else if (view.maximumHealth > 0)
			sprintf_s(value, "HEALTH  %.0f / %.0f", view.health, view.maximumHealth);
		else strcpy_s(value, view.vehicle ? "CONDITION  ---" : "HEALTH  ---");
		TileString(tiles[13], kTileValue_string, value);
		TileFloat(tiles[15], kTileValue_width, kStatusBarWidth * healthFraction);
		TileFloat(tiles[15], kTileValue_red,
			healthFraction <= 0.25f ? 255.0f : healthFraction <= 0.5f ? 255.0f : 64.0f);
		TileFloat(tiles[15], kTileValue_green,
			healthFraction <= 0.25f ? 48.0f : healthFraction <= 0.5f ? 176.0f : 255.0f);
		TileFloat(tiles[15], kTileValue_blue, healthFraction <= 0.5f ? 32.0f : 96.0f);
		float staminaFraction = std::isfinite(view.staminaFraction)
			? view.staminaFraction : 0;
		if (staminaFraction < 0) staminaFraction = 0;
		if (staminaFraction > 1) staminaFraction = 1;
		if (view.vehicle && view.fuelAvailable && (view.fuelCells || view.reactorCoolant || view.flamerFuel))
			sprintf_s(value, "%s  %.1f%%", view.reactorCoolant ? "COOLANT" : view.flamerFuel ? "FUEL"
																							 : "CHARGE",
				staminaFraction * 100.0f);
		else if (view.vehicle && view.fuelAvailable)
			sprintf_s(value, "FUEL  %.1f / %.1f GAL", view.fuelGallons,
				view.fuelCapacityGallons);
		else if (view.vehicle)
			strcpy_s(value, "FUEL  N/A");
		else if (view.staminaEnabled)
			sprintf_s(value, "STAMINA  %.0f%%", staminaFraction * 100.0f);
		else strcpy_s(value, "STAMINA  OFF");
		TileString(tiles[16], kTileValue_string, value);
		bool secondBar = view.vehicle ? view.fuelAvailable : view.staminaEnabled;
		TileFloat(tiles[17], kTileValue_visible, secondBar ? 1.0f : 0.0f);
		TileFloat(tiles[18], kTileValue_visible, secondBar ? 1.0f : 0.0f);
		TileFloat(tiles[18], kTileValue_width, kStatusBarWidth * staminaFraction);
		char state[128] = {};
		TileFloat(tiles[26], kTileValue_user0, view.vehicle ? kInspectionWheelOffset : 0.0f);
		TileFloat(tiles[27], kTileValue_visible, view.vehicle ? 1.0f : 0.0f);
		TileString(tiles[28], kTileValue_string, view.inspection.title);
		for (UInt32 i = 13; i <= 18; ++i)
			TileFloat(tiles[i], kTileValue_visible, !view.vehicle && (i < 17 || secondBar) ? 1.0f : 0.0f);
		TileFloat(tiles[19], kTileValue_visible, view.vehicle ? 0.0f : 1.0f);
		TileFloat(tiles[20], kTileValue_visible, view.vehicle ? 0.0f : 1.0f);
		TileFloat(tiles[21], kTileValue_visible, view.vehicle ? 0.0f : 1.0f);
		for (UInt32 i = 0; i < 3; ++i) {
			TileFloat(tiles[22 + i], kTileValue_visible, view.vehicle ? 1.0f : 0.0f);
			TileString(tiles[22 + i], kTileValue_string, view.inspection.rows[i]);
		}
		TileFloat(tiles[25], kTileValue_visible, view.vehicle && view.inspectionGuide ? 1.0f : 0.0f);
		if (view.vehicle) {
			strcpy_s(state, "VEHICLE CONTROLS");
			TileString(tiles[12], kTileValue_string, state);
			RefreshSelection();
			return;
		}
		if (!view.stabled) {
			strncpy_s(state, view.requiresTheft ? "Unclaimed | Owned" : "Unclaimed", _TRUNCATE);
		} else {
			const char* command = view.mounted ? "Mounted"
				: view.leading                 ? "Leading"
				: view.following               ? "Following"
				: view.waiting                 ? "Waiting"
											   : "Free";
			if (view.active && view.tethered)
				sprintf_s(state, "%s | Active | Tethered", command);
			else if (view.active)
				sprintf_s(state, "%s | Active", command);
			else if (view.tethered)
				sprintf_s(state, "%s | Tethered", command);
			else strncpy_s(state, command, _TRUNCATE);
		}
		if (view.wellRested) strncat_s(state, " | Well Rested", _TRUNCATE);
		char detail[300];
		sprintf_s(detail, "%s\n%s", state, view.traits);
		TileString(tiles[12], kTileValue_string, detail);
		const char* affinity = view.bond ? view.affinity.text : "";
		if (view.lame[0])
			sprintf_s(detail, view.bond ? "%s\nLame in %s" : "%sLame in %s", affinity, view.lame);
		else strcpy_s(detail, affinity);
		TileString(tiles[19], kTileValue_string, detail);
		TileString(tiles[20], kTileValue_string, view.companion.personality);
		TileString(tiles[21], kTileValue_string, view.companion.condition);
		RefreshSelection();
	}

	UInt32 HorseCommandWheel::AttachedTileCount() const
	{
		UInt32 count = 0;
		for (UInt32 i = 0; i < kAttachedTileCapacity; i++) if (tiles[i]) count++;
		return count;
	}

	void HorseCommandWheel::CloseWith(Action action)
	{
		if (closing) return;
		closing = true;
		auto sound = action == kActionNone ? NativeUI::Sound::Cancel : NativeUI::Sound::Ok;
		if (view.vehicle && action == kActionNone) action = kActionVehicleClose;
		if (action != kActionNone && s_pendingAction == kActionNone) {
			s_pendingAction = action;
			s_pendingRefID = view.refID;
		}
		if (s_menu == this) s_menu = nullptr;
		//0xA1D910 does nothing for a menu whose tile is hidden
		if (covered) TileFloat(tile, kTileValue_visible, 1.0f);
		ThisCall<void>(0xA1D910, this);
		InterfaceManager* manager = InterfaceManager::GetSingleton();
		//the unforced pop returns -2 and leaves the id under a menu stacked above it
		if (manager && ThisCall<int>(kMenuStackPop, manager, (int)kMenuID, (char)0) == -2)
			ThisCall<int>(kMenuStackPop, manager, (int)kMenuID, (char)1);
		NativeUI::Play(sound);
	}

	void HorseCommandWheel::DoClick(SInt32 tileID, Tile*)
	{
		if (!mouseArmed || closing) return;
		if (tileID == 11) {
			CloseWith(kActionNone);
			return;
		}
		if (tileID >= 0 && tileID < 8 && SlotUsed((UInt32)tileID)) {
			Select((UInt32)tileID);
			if (SlotEnabled((UInt32)tileID))
				CloseWith(SlotAction((UInt32)tileID));
			else NativeUI::Play(NativeUI::Sound::Cancel);
		}
	}

	void HorseCommandWheel::DoEnter(UInt32 tileID, Tile*)
	{
		if (tileID < 8) Select(tileID);
	}

	void HorseCommandWheel::DoIdle()
	{
		if (closing) return;
		//idle runs for every open menu, 0x714F00 names the one on top of the stack
		InterfaceManager* manager = InterfaceManager::GetSingleton();
		UInt32 top = manager ? ThisCall<UInt32>(0x714F00, manager) : 0;
		//a full menu above draws its backdrop under the wheel, the console and message box ids sit below that range
		bool under = top > kMenuType_Message && top != kMenuID;
		if (under != covered) {
			covered = under;
			TileFloat(tile, kTileValue_visible, covered ? 0.0f : 1.0f);
		}
		if (top != kMenuID) return;
		OSInputGlobals* input = OSInputGlobals::GetSingleton();
		if (input) {
			bool mouseDown = false;
			for (UInt32 i = 0; i < 8; i++)
				mouseDown |= input->currButtonStates[i] != 0;
			if (!mouseDown) mouseArmed = true;
		}
		const volatile XINPUT_GAMEPAD_EX* pad =
			(const volatile XINPUT_GAMEPAD_EX*)kGameControllerCurrent;
		const volatile XINPUT_GAMEPAD_EX* previous =
			(const volatile XINPUT_GAMEPAD_EX*)kGameControllerPrevious;
		if (!(pad->wButtons & kXboxMask_BUTTON_A)) controllerArmed = true;
		if (controllerArmed && (pad->wButtons & kXboxMask_BUTTON_A)
			&& !(previous->wButtons & kXboxMask_BUTTON_A)) {
			controllerArmed = false;
			if (selected >= 0 && SlotEnabled((UInt32)selected))
				CloseWith(SlotAction((UInt32)selected));
			else NativeUI::Play(NativeUI::Sound::Cancel);
			return;
		}
		if ((pad->wButtons & kXboxMask_BUTTON_B)
			&& !(previous->wButtons & kXboxMask_BUTTON_B)) {
			CloseWith(kActionNone);
			return;
		}
		SelectFromController();
	}

	bool HorseCommandWheel::DoKey(int inputChar)
	{
		if (inputChar == kCharacterTab) {
			CloseWith(kActionNone);
			return true;
		}
		return false;
	}

	bool HorseCommandWheel::DoGamepad(int code, float)
	{
		switch (code) {
		case kXboxCtrl_BUTTON_A:
			if (!controllerArmed || closing) return true;
			controllerArmed = false;
			if (selected >= 0 && SlotEnabled((UInt32)selected))
				CloseWith(SlotAction((UInt32)selected));
			else NativeUI::Play(NativeUI::Sound::Cancel);
			return true;
		case kXboxCtrl_DPAD_LEFT:
			StepSelection(-1);
			return true;
		case kXboxCtrl_DPAD_RIGHT:
			StepSelection(1);
			return true;
		case kXboxCtrl_BUTTON_B:
			CloseWith(kActionNone);
			return true;
		default:
			return false;
		}
	}

	bool HorseCommandWheel::DoGamepadUpEvent(int input, float)
	{
		if (input == kXboxCtrl_BUTTON_A || input == kXboxCtrl_BUTTON_B) return true;
		return false;
	}

	void InitHooks()
	{
		if (s_hooksInstalled) return;
		UInt32 caseAddress = kMenuFactoryCaseTable + (kMenuID - 1001);
		UInt32 jumpAddress = kMenuFactoryJumpTable + 4 * kSharedFactoryCase;
		if (*(UInt8*)caseAddress != kDefaultFactoryCase) {
			Log("horse wheel: menu id %u already claimed, case %u", kMenuID,
				(UInt32)*(UInt8*)caseAddress);
			return;
		}
		s_originalFactoryCase = *(UInt32*)jumpAddress;
		if (!s_originalFactoryCase) {
			Log("horse wheel: shared factory case unavailable");
			return;
		}
		CdeclCall<void>(0x9FF8A0, kTraitName, kMenuID);
		SafeWrite8(caseAddress, kSharedFactoryCase);
		SafeWrite32(jumpAddress, (UInt32)FactoryHook);
		if (*(UInt8*)caseAddress != kSharedFactoryCase
			|| *(UInt32*)jumpAddress != (UInt32)FactoryHook) {
			SafeWrite8(caseAddress, kDefaultFactoryCase);
			SafeWrite32(jumpAddress, s_originalFactoryCase);
			Log("horse wheel: factory hook install failed");
			return;
		}
		s_hooksInstalled = true;
		Log("horse wheel: menu %u installed, factory chain %08X",
			kMenuID, s_originalFactoryCase);
	}

	bool Available()
	{
		return s_hooksInstalled;
	}

	bool IsOpen()
	{
		return s_menu != nullptr;
	}

	bool Show(const View& view)
	{
		if (!s_hooksInstalled || s_menu || s_pendingAction != kActionNone
			|| !view.refID) return false;
		InterfaceManager* manager = InterfaceManager::GetSingleton();
		if (!manager || !manager->menuRoot) return false;
		float depth = StdCall<float>(0xA1DFB0);
		Tile* root = manager->menuRoot->ReadXML(kXmlPath);
		if (!root) {
			Log("horse wheel: failed to read %s", kXmlPath);
			return false;
		}
		HorseCommandWheel* menu = ThisCall<HorseCommandWheel*>(
			0xA03C90, root);
		if (!menu || menu->GetClass() != kMenuID) {
			Log("horse wheel: xml built class %u", menu ? menu->GetClass() : 0);
			if (menu) menu->Destructor(true);
			return false;
		}
		s_menu = menu;
		ThisCall<void>(0xA1DC70, menu, root, false);
		TileFloat(root, kTileValue_visible, 1.0f);
		menu->visibilityState = 1;
		float stacking = TileFloat(root, kTileValue_stackingtype);
		if (stacking == 6006.0f || stacking == 102.0f)
			TileFloat(root, kTileValue_depth, depth);
		menu->Populate(view);
		Log("%s wheel: opened for %08X %s, %u tiles",
			view.vehicle ? "vehicle" : "horse", view.refID,
			view.name, menu->AttachedTileCount());
		return true;
	}

	bool TakeAction(Action& action, UInt32& refID)
	{
		if (s_pendingAction == kActionNone) return false;
		action = s_pendingAction;
		refID = s_pendingRefID;
		s_pendingAction = kActionNone;
		s_pendingRefID = 0;
		return true;
	}

	bool PendingActionFor(UInt32 refID)
	{
		return refID && s_pendingAction != kActionNone && s_pendingRefID == refID;
	}

	void Reset()
	{
		HorseCommandWheel* menu = s_menu;
		if (menu) menu->CloseWith(kActionNone);
		s_pendingAction = kActionNone;
		s_pendingRefID = 0;
	}
}
