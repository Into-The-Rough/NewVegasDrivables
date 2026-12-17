#include "audio/ContextActionAudio.h"
#include "nvse/GameAPI.h"
#include "Hints.h"
#include "KitPage.h"
#include "RideControls.h"
#include "nvse/GameObjects.h"
#include "nvse/GameUI.h"
#include "VehicleServiceRuntime.h"
#include "VehicleIntroduction.h"
#include "VehicleInspectionSummary.h"
#include "VehicleRepairTools.h"
#include "APCRearRamp.h"
#include "Trailer.h"
#include "VehicleDirt.h"
#include "VehicleDirtPolicy.h"
#include "VehicleServiceAccess.h"
#include "VehicleServiceQuery.h"
#include "VehicleProfiles.h"
#include "VehiclePersistence.h"
#include "VehicleServicePolicy.h"
#include "Config.h"
#include "ConfigMenu.h"
#include "HudApi.h"
#include "SceneApi.h"
#include "VehicleAccess.h"
#include "VehicleCargo.h"
#include "WorldDistribution.h"
#include "Racing.h"
#include "Log.h"
#include <cmath>
#include <cstdint>
#include <cstdio>

namespace Drivables
{
	constexpr UInt32 kAddr_ShowMessageBox = 0x703E80;			//varargs, buttons then NULL
	constexpr UInt32 kAddr_MsgBoxCallback = 0x5B4A70;
	constexpr UInt32 kAddr_MsgBoxScriptRefID = 0x11CAC64;
	constexpr UInt32 kAddr_MsgBoxButton = 0x118C684;			//pressed index, 0-based; 0xFF pending

	enum VehicleServiceMenuPhase : UInt8
	{
		kVehicleServiceClosed,
		kVehicleServiceOpening,
		kVehicleServiceOverview,
		kVehicleServiceConfirmRefuel,
		kVehicleServiceConfirmRepair,
		kVehicleServiceWheel,
		kVehicleServiceClosing
	};

	struct VehicleServiceSession
	{
		UInt32 refID = 0;
		UInt32 playerCellID = 0;
		UInt32 vehicleCellID = 0;
		VehicleServiceMenuPhase phase = kVehicleServiceClosed;
		VehicleServiceMenuPhase requestedPhase = kVehicleServiceClosed;
		VehicleServicePolicy::ServiceMenuAction pendingAction =
			VehicleServicePolicy::kServiceClose;
		VehicleServicePolicy::ServiceMenuAction actions[
			VehicleServicePolicy::kServiceButtonCapacity] = {};
		UInt8 actionCount = 0;
		UInt8 button = VehicleServicePolicy::kPendingMenuButton;
		UInt32 requestedGeneration = 0;
		UInt32 observedGeneration = 0;
		UInt32 callbackGeneration = 0;
		UInt32 observedMenuIdentity = 0;
		UInt32 observedRootIdentity = 0;
		UInt32 waitFrames = 0;
		float nativeMessageAlpha = 255.0f;
		bool cardBound = false;
		bool nativeMessageHidden = false;
		bool inspectionGuide = false;
		VehicleServicePolicy::ServiceSnapshot snapshot;
		VehicleServicePolicy::RefuelQuote refuelQuote;
		VehicleServicePolicy::RepairQuote repairQuote;
		char message[768] = {};
		char labels[VehicleServicePolicy::kServiceButtonCapacity][16] = {};
	};

	static VehicleServiceSession s_vehicleService;
	static std::uint64_t s_serviceLifetimeGeneration = 0;

	VehicleServiceQuery::Token VehicleServiceQuery::Capture(TESObjectREFR* vehicle)
	{
		return { vehicle, vehicle ? vehicle->refID : 0,
			VehicleProfiles::LifetimeGeneration(), s_serviceLifetimeGeneration };
	}

	bool VehicleServiceQuery::SameSession(const Token& token)
	{
		return token.session == s_serviceLifetimeGeneration;
	}

	bool VehicleServiceQuery::Current(const Token& token)
	{
		if (!SameSession(token) || token.profiles != VehicleProfiles::LifetimeGeneration())
			return false;
		//lookup identity precedes flag/disabled reads; these queries do not dispatch
		return token.refID && LookupForm(token.refID) == token.vehicle
			&& !token.vehicle->IsDeleted() && !token.vehicle->GetDisabled();
	}
	void ClearVehicleServiceSession(const char* reason);

	bool VehicleMenuOpenFor(UInt32 refID)
	{
		return refID && s_vehicleService.refID == refID
			&& s_vehicleService.phase != kVehicleServiceClosed;
	}
	static const char* VehicleServicePhaseName(VehicleServiceMenuPhase phase)
	{
		switch (phase) {
			case kVehicleServiceOpening: return "opening";
			case kVehicleServiceOverview: return "overview";
			case kVehicleServiceConfirmRefuel: return "confirm-refuel";
			case kVehicleServiceConfirmRepair: return "confirm-repair";
			case kVehicleServiceWheel: return "wheel";
			case kVehicleServiceClosing: return "closing";
			default: return "closed";
		}
	}

	static MessageMenu* VisibleVehicleMessageMenu()
	{
		MessageMenu* menu = MessageMenu::Get();
		return menu && MENU_VISIBILITY[kMenuType_Message] ? menu : nullptr;
	}

	static UInt32 VehicleMessageMenuIdentity(MessageMenu* menu)
	{
		return (UInt32)(std::uintptr_t)menu;
	}

	static UInt32 VehicleMessageMenuRootIdentity(MessageMenu* menu)
	{
		return menu ? (UInt32)(std::uintptr_t)menu->tile : 0;
	}

	static UInt8* VehicleServiceCardRoot(MessageMenu* menu)
	{
		return menu && menu->tile
			? HudTileChild((UInt8*)menu->tile, "vehServiceCard") : nullptr;
	}

	static bool VehicleServiceCardComplete(UInt8* card)
	{
		if (!card) return false;
		static const char* required[] = {
			"vehServiceProof", "vehServiceAccent", "vehServiceStyleBakelite",
			"vehServiceStyleChrome", "vehServiceStyleUtility", "vehServiceStyleHolo",
			"vehServiceEyebrow", "vehServiceName", "vehServiceClass",
			"vehServiceRow0", "vehServiceRow1", "vehServiceRow2",
			"vehServiceRow3", "vehServiceRow4", "vehServiceRow5",
			"vehServiceFooter", "vehServiceStyleMark"
		};
		for (const char* name : required)
			if (!HudTileChild(card, name)) return false;
		for (UInt8 i = 0; i < VehicleServicePolicy::kServiceCardRowCount; i++) {
			char tileName[32];
			sprintf_s(tileName, "vehServiceRow%u", (unsigned)i);
			UInt8* row = HudTileChild(card, tileName);
			if (!HudTileChild(row, "CI_TitleText")
				|| !HudTileChild(row, "CI_ValueText")) return false;
		}
		return true;
	}

	static bool LayoutVehicleServiceCard(MessageMenu* menu, UInt8* card,
		UInt8 rowCount)
	{
		constexpr float kHeaderHeight = 52.0f;
		constexpr float kRowHeight = 44.0f;
		constexpr float kFooterHeight = 68.0f;
		constexpr float kButtonGap = 12.0f;
		constexpr float kHorizontalPadding = 14.0f;
		if (!menu || !menu->tile28 || !menu->tile34 || !menu->tile38 || !card)
			return false;
		if (!rowCount || rowCount > VehicleServicePolicy::kServiceCardRowCount)
			return false;
		float mainX = menu->tile28->GetLocusAdjustedPosX();
		float messageY = menu->tile34->GetLocusAdjustedPosY();
		float buttonY = menu->tile38->GetLocusAdjustedPosY();
		float mainWidth = ((float(__thiscall*)(Tile*, UInt32))kAddr_TileGetFloat)(
			menu->tile28, kTileValue_width);
		float availableHeight = buttonY - messageY - kButtonGap;
		float height = kHeaderHeight + kFooterHeight + rowCount * kRowHeight;
		if (!std::isfinite(mainX) || !std::isfinite(messageY)
			|| !std::isfinite(mainWidth) || !std::isfinite(availableHeight)
			|| mainWidth < 430.0f || mainWidth > 900.0f
			|| availableHeight < height || availableHeight > 800.0f)
			return false;
		float y = messageY + (availableHeight - height) * 0.5f;
		TileFloat(card, "x", mainX + kHorizontalPadding);
		TileFloat(card, "y", y);
		TileFloat(card, "width", mainWidth - kHorizontalPadding * 2.0f);
		TileFloat(card, "height", height);
		Log("service: card layout x/y %.1f/%.1f size %.1f/%.1f available %.1f rows %u",
			mainX + kHorizontalPadding, y,
			mainWidth - kHorizontalPadding * 2.0f, height, availableHeight,
			(unsigned)rowCount);
		return true;
	}

	struct VehicleServiceCardStyle
	{
		float panel[3];
		float accent[3];
		float text[3];
		float muted[3];
		const char* mark;
	};

	static void ApplyVehicleServiceCardStyle(UInt8* card,
		VehicleServicePolicy::ServiceVisualFamily family)
	{
		static const VehicleServiceCardStyle styles[] = {
			{ { 12, 10, 8 }, { 232, 174, 78 }, { 255, 240, 205 },
				{ 211, 180, 123 }, "BK-01" },
			{ { 11, 14, 17 }, { 197, 224, 238 }, { 245, 251, 255 },
				{ 172, 194, 204 }, "CHR-02" },
			{ { 10, 16, 12 }, { 150, 205, 102 }, { 232, 247, 213 },
				{ 164, 191, 139 }, "UTL-03" },
			{ { 5, 15, 22 }, { 65, 222, 245 }, { 188, 247, 255 },
				{ 99, 194, 211 }, "HLO-04" }
		};
		UInt8 index = family <= VehicleServicePolicy::kServiceHolo
			? (UInt8)family : 0;
		const VehicleServiceCardStyle& style = styles[index];
		const char* groups[] = { "_panel", "_accent", "_text", "_muted" };
		const float* values[] = { style.panel, style.accent, style.text, style.muted };
		const char channels[] = { 'r', 'g', 'b' };
		char trait[16];
		for (UInt8 group = 0; group < 4; group++) {
			for (UInt8 channel = 0; channel < 3; channel++) {
				sprintf_s(trait, "%s_%c", groups[group], channels[channel]);
				TileFloat(card, trait, values[group][channel]);
			}
		}
		const char* familyTiles[] = {
			"vehServiceStyleBakelite", "vehServiceStyleChrome",
			"vehServiceStyleUtility", "vehServiceStyleHolo"
		};
		for (UInt8 i = 0; i < 4; i++)
			TileFloat(HudTileChild(card, familyTiles[i]), "visible", i == index ? 1.0f : 0);
		TileString(HudTileChild(card, "vehServiceStyleMark"), "string", style.mark);
		const char* colourTraits[] = { "red", "green", "blue" };
		for (UInt8 i = 0; i < VehicleServicePolicy::kServiceCardRowCount; i++) {
			char tileName[32];
			sprintf_s(tileName, "vehServiceRow%u", (unsigned)i);
			UInt8* row = HudTileChild(card, tileName);
			UInt8* title = HudTileChild(row, "CI_TitleText");
			UInt8* value = HudTileChild(row, "CI_ValueText");
			UInt8* topLine = HudTileChild(row, "CI_TopLine");
			UInt8* rightLine = HudTileChild(row, "CI_RightVert");
			TileFloat(title, "systemcolor", 0);
			TileFloat(value, "systemcolor", 0);
			TileFloat(topLine, "systemcolor", 0);
			TileFloat(rightLine, "systemcolor", 0);
			for (UInt8 channel = 0; channel < 3; channel++) {
				TileFloat(title, colourTraits[channel], style.muted[channel]);
				TileFloat(value, colourTraits[channel], style.text[channel]);
				TileFloat(topLine, colourTraits[channel], style.accent[channel]);
				TileFloat(rightLine, colourTraits[channel], style.accent[channel]);
			}
			TileFloat(title, "alpha", 255);
			TileFloat(value, "alpha", 255);
			TileFloat(title, "brightness", 255);
			TileFloat(value, "brightness", 255);
		}
	}

	static void BindVehicleServiceCardRow(UInt8* card, UInt8 index,
		const char* label, const char* value)
	{
		char tileName[32];
		sprintf_s(tileName, "vehServiceRow%u", (unsigned)index);
		UInt8* tile = HudTileChild(card, tileName);
		bool visible = label && label[0] && value && value[0];
		TileString(tile, "_title", visible ? label : "");
		TileString(tile, "_value", visible ? value : "");
		TileFloat(tile, "visible", visible ? 1.0f : 0);
	}

	static UInt8 VehicleServiceCardRowCount(
		const VehicleServicePolicy::ServiceCardContent& content)
	{
		UInt8 count = 0;
		for (UInt8 i = 0; i < VehicleServicePolicy::kServiceCardRowCount; i++)
			if (content.rowLabel[i][0] && content.rowValue[i][0]) count = i + 1;
		return count;
	}

	static VehicleServicePolicy::ServiceCardContent BuildVehicleServiceCardContent()
	{
		VehicleServicePolicy::ServiceCardContent content;
		if (s_vehicleService.phase == kVehicleServiceConfirmRefuel)
			VehicleServicePolicy::BuildRefuelCardContent(content,
				s_vehicleService.snapshot, s_vehicleService.refuelQuote);
		else if (s_vehicleService.phase == kVehicleServiceConfirmRepair)
			VehicleServicePolicy::BuildRepairCardContent(content,
				s_vehicleService.snapshot, s_vehicleService.repairQuote);
		else VehicleServicePolicy::BuildServiceCardOverview(content,
			s_vehicleService.snapshot, s_vehicleService.refuelQuote,
			s_vehicleService.repairQuote);
		return content;
	}

	static bool ShowVehicleServiceCard(MessageMenu* menu)
	{
		UInt8* card = VehicleServiceCardRoot(menu);
		if (!VehicleServiceCardComplete(card)) {
			if (card) TileFloat(card, "visible", 0);
			Log("service: card fallback %08X gen %u (missing prefab or field)",
				 s_vehicleService.refID, s_vehicleService.requestedGeneration);
			return false;
		}
		VehicleServicePolicy::ServiceCardContent content =
			BuildVehicleServiceCardContent();
		if (!LayoutVehicleServiceCard(menu, card,
				VehicleServiceCardRowCount(content))) {
			TileFloat(card, "visible", 0);
			Log("service: card fallback %08X gen %u (unsupported menu geometry)",
				s_vehicleService.refID, s_vehicleService.requestedGeneration);
			return false;
		}
		ApplyVehicleServiceCardStyle(card, s_vehicleService.snapshot.visualFamily);
		TileString(HudTileChild(card, "vehServiceEyebrow"), "string", content.eyebrow);
		TileString(HudTileChild(card, "vehServiceName"), "string", content.name);
		TileString(HudTileChild(card, "vehServiceClass"), "string", content.classLabel);
		for (UInt8 i = 0; i < VehicleServicePolicy::kServiceCardRowCount; i++)
			BindVehicleServiceCardRow(card, i, content.rowLabel[i], content.rowValue[i]);
		TileString(HudTileChild(card, "vehServiceFooter"), "string", content.footer);
		TileFloat(HudTileChild(card, "vehServiceProof"), "visible", 1.0f);
		if (menu && menu->tile34) {
			float alpha = ((float(__thiscall*)(Tile*, UInt32))kAddr_TileGetFloat)(
				menu->tile34, kTileValue_alpha);
			s_vehicleService.nativeMessageAlpha = std::isfinite(alpha) ? alpha : 255.0f;
			TileFloat((UInt8*)menu->tile34, "alpha", 0);
			s_vehicleService.nativeMessageHidden = true;
		}
		TileFloat(card, "visible", 1.0f);
		s_vehicleService.cardBound = true;
		Log("service: card bound %08X gen %u phase %s family %u",
			s_vehicleService.refID, s_vehicleService.requestedGeneration,
			VehicleServicePhaseName(s_vehicleService.phase),
			(UInt32)s_vehicleService.snapshot.visualFamily);
		return true;
	}

	static void HideVehicleServiceCard()
	{
		if (!s_vehicleService.cardBound && !s_vehicleService.nativeMessageHidden) return;
		MessageMenu* menu = MessageMenu::Get();
		if (!menu || (s_vehicleService.observedMenuIdentity
			&& VehicleMessageMenuIdentity(menu) != s_vehicleService.observedMenuIdentity)
			|| (s_vehicleService.observedRootIdentity
				&& VehicleMessageMenuRootIdentity(menu)
					!= s_vehicleService.observedRootIdentity)) return;
		UInt8* card = VehicleServiceCardRoot(menu);
		if (card) TileFloat(card, "visible", 0);
		if (s_vehicleService.nativeMessageHidden && menu->tile34)
			TileFloat((UInt8*)menu->tile34, "alpha",
				s_vehicleService.nativeMessageAlpha);
	}

	bool ServiceContextMatches(TESObjectREFR* vehicle, UInt32 playerCellID, UInt32 vehicleCellID)
	{
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		if (!vehicle || !vehicle->parentCell || !player || !player->parentCell
			|| vehicle->parentCell->refID != vehicleCellID
			|| player->parentCell->refID != playerCellID)
			return false;
		float dx = player->position.x - vehicle->position.x;
		float dy = player->position.y - vehicle->position.y;
		float dz = player->position.z - vehicle->position.z;
		constexpr float kServiceRangeSq = 512.0f * 512.0f;
		return std::isfinite(dx) && std::isfinite(dy) && std::isfinite(dz)
			&& dx * dx + dy * dy + dz * dz <= kServiceRangeSq;
	}

	static bool VehicleServiceContextMatches(TESObjectREFR* vehicle)
	{
		return ServiceContextMatches(vehicle, s_vehicleService.playerCellID, s_vehicleService.vehicleCellID);
	}

	void ClearVehicleServiceSession(const char* reason)
	{
		++s_serviceLifetimeGeneration;
		HideVehicleServiceCard();
		if (s_vehicleService.phase != kVehicleServiceClosed)
			Log("service: session %08X gen %u closed (%s)", s_vehicleService.refID,
				s_vehicleService.requestedGeneration, reason ? reason : "complete");
		s_vehicleService = VehicleServiceSession();
	}

	bool ServiceContextMatches(TESObjectREFR* vehicle)
	{
		return VehicleServiceContextMatches(vehicle);
	}

	static int __cdecl VehicleServiceMessageCallback()
	{
		int result = ((int(__cdecl*)())kAddr_MsgBoxCallback)();
		if (s_vehicleService.phase != kVehicleServiceClosed) {
			s_vehicleService.button = *(UInt8*)kAddr_MsgBoxButton;
			s_vehicleService.callbackGeneration =
				s_vehicleService.requestedGeneration;
		}
		return result;
	}

	typedef bool(__cdecl* ShowMessageBoxFn)(const char*, UInt32, UInt32, void*,
		UInt32, UInt32, float, float, ...);

	static bool ShowVehicleMessageBox(const char* message,
		const char* const* buttons, UInt8 count)
	{
		ShowMessageBoxFn show = (ShowMessageBoxFn)kAddr_ShowMessageBox;
		void* callback = (void*)VehicleServiceMessageCallback;
		switch (count) {
			case 1:
				return show(message, 0, 0, callback, 0, 0x17,
					0.0f, 0.0f, buttons[0], nullptr);
			case 2:
				return show(message, 0, 0, callback, 0, 0x17,
					0.0f, 0.0f, buttons[0], buttons[1], nullptr);
			case 3:
				return show(message, 0, 0, callback, 0, 0x17,
					0.0f, 0.0f, buttons[0], buttons[1], buttons[2], nullptr);
			case 4:
				return show(message, 0, 0, callback, 0, 0x17,
					0.0f, 0.0f, buttons[0], buttons[1], buttons[2], buttons[3], nullptr);
			case 5:
				return show(message, 0, 0, callback, 0, 0x17,
					0.0f, 0.0f, buttons[0], buttons[1], buttons[2], buttons[3],
					buttons[4], nullptr);
			case 6:
				return show(message, 0, 0, callback, 0, 0x17,
					0.0f, 0.0f, buttons[0], buttons[1], buttons[2], buttons[3],
					buttons[4], buttons[5], nullptr);
			default:
				return false;
		}
	}

	static bool RequestVehicleServiceMessage(VehicleServiceMenuPhase phase)
	{
		if (!s_vehicleService.refID || !s_vehicleService.actionCount
			|| s_vehicleService.actionCount > VehicleServicePolicy::kServiceButtonCapacity
			|| MessageMenu::Get()) return false;
		const char* buttons[VehicleServicePolicy::kServiceButtonCapacity] = {};
		for (UInt8 i = 0; i < s_vehicleService.actionCount; i++)
			buttons[i] = s_vehicleService.labels[i];
		s_vehicleService.requestedPhase = phase;
		s_vehicleService.phase = kVehicleServiceOpening;
		s_vehicleService.button = VehicleServicePolicy::kPendingMenuButton;
		s_vehicleService.callbackGeneration = 0;
		s_vehicleService.observedMenuIdentity = 0;
		s_vehicleService.observedRootIdentity = 0;
		s_vehicleService.cardBound = false;
		s_vehicleService.nativeMessageHidden = false;
		s_vehicleService.nativeMessageAlpha = 255.0f;
		s_vehicleService.waitFrames = 0;
		if (++s_vehicleService.requestedGeneration == 0)
			s_vehicleService.requestedGeneration = 1;
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		*(UInt32*)kAddr_MsgBoxScriptRefID = player ? player->refID : 0x14;
		*(UInt8*)kAddr_MsgBoxButton = VehicleServicePolicy::kPendingMenuButton;
		bool opened = ShowVehicleMessageBox(s_vehicleService.message, buttons,
			s_vehicleService.actionCount);
		Log("service: request %08X gen %u phase %s actions %u result %u",
			s_vehicleService.refID, s_vehicleService.requestedGeneration,
			VehicleServicePhaseName(phase), s_vehicleService.actionCount, opened ? 1 : 0);
		return opened;
	}

	static bool QueueVehicleServiceOverview(TESObjectREFR* vehicle,
		const Config& config)
	{
		auto query = VehicleServiceQuery::Capture(vehicle);
		VehicleServicePolicy::ServiceSnapshot snapshot;
		if (!BuildVehicleServiceSnapshot(vehicle, config, snapshot)
			|| !VehicleServiceQuery::Current(query)) {
			if (VehicleServiceQuery::SameSession(query))
				ClearVehicleServiceSession("snapshot-context-invalid");
			return false;
		}
		s_vehicleService.snapshot = snapshot;
		auto refuel = BuildVehicleRefuelQuote(vehicle, config);
		if (!VehicleServiceQuery::Current(query)) return false;
		s_vehicleService.refuelQuote = refuel;
		s_vehicleService.repairQuote =
			VehicleServicePolicy::BuildRepairQuote(s_vehicleService.snapshot);
		HorseCommandMenu::View view;
		view.refID = vehicle->refID;
		view.vehicle = true;
		view.rampAvailable = APCRearRamp::Supports(vehicle);
		view.rampOpen = APCRearRamp::IsOpen(vehicle->refID);
		view.trailerHitched = Trailer::IsHitched(vehicle->refID);
		Config global;
		view.washAvailable = ConfigMenu::GetGlobalConfig(global) && global.vehicleDust
			&& VehicleDirt::Supports(vehicle);
		view.canWash = view.washAvailable && VehicleDirtPolicy::Washable(VehicleDirt::Amount(vehicle->refID));
		strncpy_s(view.name, s_vehicleService.snapshot.name, _TRUNCATE);
		VehicleServicePolicy::BuildActionVerb(view.driveLabel,
			sizeof(view.driveLabel), config.promptText);
		view.canDrive = !s_vehicleService.snapshot.fault[0];
		if (!view.canDrive) strcpy_s(view.driveContext, "Install the required component before driving.");
		else if (KitPage::Available(view.refID) || (VehicleAccess::StolenFrom(view.refID) && KitPage::Offered(view.refID))) {
			char menu[48];
			Hints::MenuLabel(menu, RideControls::PadUsedLast());
			if (!VehicleAccess::StolenFrom(view.refID))
				sprintf_s(view.driveContext, "Customise in or beside your parked car. Open %s and select Garage.", menu);
			else
				sprintf_s(view.driveContext, "Take the driver's seat to customise this car. Open %s and select Garage.", menu);
		} else strcpy_s(view.driveContext, "Take the driver's seat.");
		if (s_vehicleService.snapshot.conditionPercent >= 0) {
			view.health = (float)s_vehicleService.snapshot.conditionPercent;
			view.maximumHealth = 100.0f;
		}
		view.fuelAvailable = s_vehicleService.snapshot.fuelAvailable;
		view.fuelCells = s_vehicleService.snapshot.fuelCells;
		view.reactorCoolant = s_vehicleService.snapshot.reactorCoolant;
		view.flamerFuel = s_vehicleService.snapshot.flamerFuel;
		view.fuelGallons = s_vehicleService.snapshot.fuelGallons;
		view.fuelCapacityGallons = s_vehicleService.snapshot.fuelCapacityGallons;
		view.staminaFraction = view.fuelCapacityGallons > 0
			? view.fuelGallons / view.fuelCapacityGallons : 0;
		view.canRepair = s_vehicleService.repairQuote.actionable
			&& s_vehicleService.repairQuote.toolsUsed > 0;
		VehicleServicePolicy::BuildRepairContext(view.repairContext, sizeof(view.repairContext),
			s_vehicleService.repairQuote);
		view.canRefuel = VehicleServicePolicy::CanRefuel(s_vehicleService.refuelQuote);
		if (!s_vehicleService.refuelQuote.systemAvailable)
			strcpy_s(view.refuelContext, "This vehicle does not use fuel.");
		else if (s_vehicleService.refuelQuote.tankFull)
			strcpy_s(view.refuelContext, VehicleFuelPolicy::FullMessage(view.fuelCells, view.reactorCoolant, view.flamerFuel));
		else if (!view.canRefuel)
			strcpy_s(view.refuelContext, VehicleFuelPolicy::MissingMessage(view.fuelCells, view.reactorCoolant, view.flamerFuel));
		else if (view.fuelCells || view.reactorCoolant || view.flamerFuel) {
			const auto& quote = s_vehicleService.refuelQuote;
			sprintf_s(view.refuelContext, "Use %d %s from %s: %.1f%% to %.1f%%.%s",
				quote.count, VehicleFuelPolicy::ItemName(quote),
				quote.source == VehicleServicePolicy::kRefuelFromCargo ? "storage" : "your inventory",
				VehicleFuelPolicy::Percent(quote.currentLitres, quote.capacityLitres),
				VehicleFuelPolicy::Percent(quote.resultLitres, quote.capacityLitres),
				view.reactorCoolant ? " Excess coolant is lost." : "");
		} else sprintf_s(view.refuelContext,
			"Use %d %s from %s: %.1f to %.1f gal. Excess fuel is lost.",
			s_vehicleService.refuelQuote.count,
			VehicleFuelPolicy::ItemName(s_vehicleService.refuelQuote),
			VehicleFuelPolicy::SourceName(s_vehicleService.refuelQuote),
			s_vehicleService.refuelQuote.currentLitres / 3.785f,
			s_vehicleService.refuelQuote.resultLitres / 3.785f);
		view.storageAvailable = s_vehicleService.snapshot.storageAvailable;
		if (!view.storageAvailable)
			strcpy_s(view.storageContext, "This vehicle has no storage.");
		else if (!s_vehicleService.snapshot.cargoWeightAvailable)
			strcpy_s(view.storageContext, "Open this vehicle's storage.");
		else if (config.cargoLimit > 0)
			sprintf_s(view.storageContext, "Open storage. Cargo: %.0f / %.0f lb.",
				s_vehicleService.snapshot.cargoWeight, config.cargoLimit);
		else sprintf_s(view.storageContext, "Open storage. Cargo: %.0f lb.",
			s_vehicleService.snapshot.cargoWeight);
		view.restoreAvailable = s_vehicleService.snapshot.restoration[0] != 0;
		view.canRestore = s_vehicleService.snapshot.canRestore;
		view.restoreWithoutPart = view.restoreAvailable && !s_vehicleService.snapshot.restorationPart;
		if (view.restoreAvailable) {
			strncpy_s(view.restoreContext, s_vehicleService.snapshot.restoration, _TRUNCATE);
			strncpy_s(view.driveContext, s_vehicleService.snapshot.restoration, _TRUNCATE);
		}
		view.inspection = VehicleInspectionSummary::Build(snapshot, s_vehicleService.refuelQuote,
			s_vehicleService.repairQuote, IsVehicleLocked(vehicle->refID));
		view.inspectionGuide = Hints::InspectionGuidePending();
		s_vehicleService.inspectionGuide = view.inspectionGuide;
		s_vehicleService.phase = kVehicleServiceWheel;
		bool opened = HorseCommandMenu::Show(view);
		if (!opened) ClearVehicleServiceSession("overview-open-failed");
		else Log("service: wheel %08X condition %d fuel %.1f/%.1f cargo %s%.0f",
			vehicle->refID, s_vehicleService.snapshot.conditionPercent,
			s_vehicleService.snapshot.fuelGallons,
			s_vehicleService.snapshot.fuelCapacityGallons,
			s_vehicleService.snapshot.cargoWeightAvailable ? "" : "n/a ",
			s_vehicleService.snapshot.cargoWeight);
		return opened;
	}

	static bool QueueVehicleRefuelConfirmation(TESObjectREFR* vehicle,
		const Config& config)
	{
		s_vehicleService.refuelQuote = BuildVehicleRefuelQuote(vehicle, config);
		if (!VehicleServicePolicy::CanRefuel(s_vehicleService.refuelQuote))
			return false;
		VehicleServicePolicy::BuildRefuelConfirmation(s_vehicleService.message,
			sizeof(s_vehicleService.message), vehicle->GetName(),
			s_vehicleService.refuelQuote);
		s_vehicleService.actionCount = 2;
		s_vehicleService.actions[0] = VehicleServicePolicy::kServiceConfirmRefuel;
		s_vehicleService.actions[1] = VehicleServicePolicy::kServiceBack;
		strcpy_s(s_vehicleService.labels[0], VehicleFuelPolicy::ActionName(config.fuelCells != 0, config.reactorCoolant != 0));
		strcpy_s(s_vehicleService.labels[1], "Back");
		return RequestVehicleServiceMessage(kVehicleServiceConfirmRefuel);
	}

	static bool QueueVehicleRepairConfirmation(TESObjectREFR* vehicle,
		const Config& config)
	{
		auto query = VehicleServiceQuery::Capture(vehicle);
		VehicleServicePolicy::ServiceSnapshot snapshot;
		if (!BuildVehicleServiceSnapshot(vehicle, config, snapshot)
			|| !VehicleServiceQuery::Current(query)) {
			if (VehicleServiceQuery::SameSession(query))
				ClearVehicleServiceSession("snapshot-context-invalid");
			return false;
		}
		s_vehicleService.snapshot = snapshot;
		s_vehicleService.repairQuote =
			VehicleServicePolicy::BuildRepairQuote(s_vehicleService.snapshot);
		if (!s_vehicleService.repairQuote.actionable) return false;
		VehicleServicePolicy::BuildRepairConfirmation(s_vehicleService.message,
			sizeof(s_vehicleService.message), vehicle->GetName(),
			s_vehicleService.repairQuote);
		s_vehicleService.actionCount = 2;
		s_vehicleService.actions[0] = VehicleServicePolicy::kServiceConfirmRepair;
		s_vehicleService.actions[1] = VehicleServicePolicy::kServiceBack;
		strcpy_s(s_vehicleService.labels[0], "Repair");
		strcpy_s(s_vehicleService.labels[1], "Back");
		return RequestVehicleServiceMessage(kVehicleServiceConfirmRepair);
	}

	bool OpenVehicleServiceOverview(TESObjectREFR* vehicle,
		const Config& config)
	{
		if (Racing::Active()) { CornerMessage("Vehicle servicing is unavailable during a race."); return false; }
		if (!vehicle || s_vehicleService.phase != kVehicleServiceClosed
			|| MessageMenu::Get() || HorseCommandMenu::IsOpen()) return false;
		Config* resolvedConfig = nullptr;
		TESObjectREFR* resolved = ResolveVehicleServiceRef(vehicle->refID,
			resolvedConfig);
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		if (resolved != vehicle || !resolvedConfig || !player
			|| !player->parentCell || !vehicle->parentCell) return false;
		if (VehicleIntroduction::Defer(vehicle, VehicleIntroduction::Action::Inspect)) return true;
		++s_serviceLifetimeGeneration;
		s_vehicleService = VehicleServiceSession();
		s_vehicleService.refID = vehicle->refID;
		Hints::Used("car.service");
		s_vehicleService.playerCellID = player->parentCell->refID;
		s_vehicleService.vehicleCellID = vehicle->parentCell->refID;
		if (!VehicleServiceContextMatches(vehicle)) {
			ClearVehicleServiceSession("initial-context-invalid");
			return false;
		}
		return QueueVehicleServiceOverview(vehicle, config);
	}

	static bool RefreshVehicleServiceOverview()
	{
		Config* config = nullptr;
		TESObjectREFR* vehicle = ResolveVehicleServiceRef(s_vehicleService.refID,
			config);
		if (!vehicle || !config || !VehicleServiceContextMatches(vehicle)) {
			ClearVehicleServiceSession("refresh-context-invalid");
			return false;
		}
		return QueueVehicleServiceOverview(vehicle, *config);
	}

	static void FinishVehicleServiceAction(TESObjectREFR* vehicle,
		const Config& config, bool directWheelAction, const char* reason)
	{
		if (directWheelAction) ClearVehicleServiceSession(reason);
		else QueueVehicleServiceOverview(vehicle, config);
	}

	static bool VehicleServiceMessage(TESObjectREFR* vehicle, const char* message)
	{
		auto query = VehicleServiceQuery::Capture(vehicle);
		//showoff dispatches onqueuecornermessage before the native call returns
		CornerMessage(message);
		if (VehicleServiceQuery::Current(query)) return true;
		if (VehicleServiceQuery::SameSession(query))
			ClearVehicleServiceSession("message-context-invalid");
		return false;
	}

	bool OpenVehicleStorage(TESObjectREFR* vehicle, const Config& config)
	{
		if (!vehicle) return false;
		if (config.cargoLimit > 0 && !VehicleCargo::Ready()) {
			CornerMessage("Vehicle storage is unavailable.");
			return false;
		}
		UInt32 refID = vehicle->refID;
		WorldDistribution::Claim(refID);
		auto query = VehicleServiceQuery::Capture(vehicle);
		((void(__cdecl*)(UInt32, TESObjectREFR*, UInt32, UInt32, UInt32))0x709470)(1, vehicle, 0, 0, 1);
		auto* menu = ContainerMenu::Get();
		if (VehicleServiceQuery::Current(query) && menu && menu->containerRef == vehicle)
			ContextActionAudio::Play(refID, ContextActionAudio::Cue::Storage);
		return true;
	}

	static void HandleVehicleServiceAction(
		VehicleServicePolicy::ServiceMenuAction action)
	{
		static bool executing = false;
		if (executing) return;
		struct ActionGuard {
			bool& busy;
			ActionGuard(bool& value) : busy(value) { busy = true; }
			~ActionGuard() { busy = false; }
		} guard(executing);
		if (action == VehicleServicePolicy::kServiceClose) {
			ClearVehicleServiceSession("close");
			return;
		}
		if (Racing::Active()) {
			ClearVehicleServiceSession("race-active");
			CornerMessage("Vehicle servicing is unavailable during a race."); return;
		}
		bool directWheelAction = s_vehicleService.phase == kVehicleServiceWheel;
		UInt32 refID = s_vehicleService.refID;
		Config* config = nullptr;
		TESObjectREFR* vehicle = ResolveVehicleServiceRef(refID, config);
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		if (!vehicle || !config || !player || !VehicleServiceContextMatches(vehicle)) {
			ClearVehicleServiceSession("action-context-invalid");
			CornerMessage("Vehicle service cancelled.");
			return;
		}
		if (!InteractionKeyPresent(vehicle, *config, player, true)) {
			ClearVehicleServiceSession("key-lost");
			CornerMessage("The vehicle is locked. You need its key.");
			return;
		}

		if (action == VehicleServicePolicy::kServiceRamp) {
			const char* error = nullptr;
			bool toggled = APCRearRamp::Toggle(vehicle, &error);
			ClearVehicleServiceSession("rear-ramp");
			if (toggled) ContextActionAudio::Play(refID, ContextActionAudio::Cue::Ramp);
			else if (error) CornerMessage(error);
			return;
		}
		if (action == VehicleServicePolicy::kServiceRestore) {
			UInt32 repair = 0;
			UInt32 part = VehicleAccess::RestorationPart(refID, repair);
			if (UInt32 skillOnly = WorldDistribution::RepairRequirement(refID)) repair = skillOnly;
			if (part != s_vehicleService.snapshot.restorationPart
				|| repair != s_vehicleService.snapshot.restorationRepair
				|| (part && WorldDistribution::RestorationCount(refID, part) != s_vehicleService.snapshot.restorationCount)) {
				if (!VehicleServiceMessage(vehicle, "Installation conditions changed.")) return;
				FinishVehicleServiceAction(vehicle, *config, directWheelAction,
					"restore-conditions-changed");
				return;
			}
			ClearVehicleServiceSession("restore");
			auto query = VehicleServiceQuery::Capture(vehicle);
			if (!RestoreVehiclePart(refID)) CornerMessage("Restoration failed. Check the requirements and Repair skill.");
			else if (VehicleServiceQuery::Current(query))
				ContextActionAudio::Play(refID, part ? ContextActionAudio::Cue::Install : ContextActionAudio::Cue::Restore);
			return;
		}
		if (action == VehicleServicePolicy::kServiceMount) {
			if (MountWaterBlocked(vehicle, *config, player)) {
				ClearVehicleServiceSession("mount-submerged");
				CornerMessage(IsPedalBike(*config)
					? "You cannot ride while submerged." : "The engine is flooded.");
				return;
			}
			ClearVehicleServiceSession("mount");
			ServiceBeginMount(vehicle);
			return;
		}
		if (action == VehicleServicePolicy::kServiceStorage) {
			if (!HasVehicleStorage(*config)) {
				if (!VehicleServiceMessage(vehicle, "This vehicle has no storage.")) return;
				FinishVehicleServiceAction(vehicle, *config, directWheelAction,
					"storage-unavailable");
				return;
			}
			ClearVehicleServiceSession("storage");
			OpenVehicleStorage(vehicle, *config);
			return;
		}
		if (action == VehicleServicePolicy::kServiceRefuel) {
			if (!QueueVehicleRefuelConfirmation(vehicle, *config)) {
				if (VehicleServicePolicy::CanRefuel(s_vehicleService.refuelQuote)) {
					ClearVehicleServiceSession("refuel-confirm-open-failed");
					return;
				}
				if (!VehicleServiceMessage(vehicle, s_vehicleService.refuelQuote.tankFull ? VehicleFuelPolicy::FullMessage(config->fuelCells != 0, config->reactorCoolant != 0, config->flamerFuel != 0) : VehicleFuelPolicy::MissingMessage(config->fuelCells != 0, config->reactorCoolant != 0, config->flamerFuel != 0))) return;
				QueueVehicleServiceOverview(vehicle, *config);
			}
			return;
		}
		if (action == VehicleServicePolicy::kServiceRepair) {
			auto query = VehicleServiceQuery::Capture(vehicle);
			if (!QueueVehicleRepairConfirmation(vehicle, *config)) {
				if (!VehicleServiceQuery::Current(query)) return;
				if (s_vehicleService.repairQuote.actionable) {
					ClearVehicleServiceSession("repair-confirm-open-failed");
					return;
				}
				if (!VehicleServiceMessage(vehicle, "No repairs needed.")) return;
				QueueVehicleServiceOverview(vehicle, *config);
			}
			return;
		}
		if (action == VehicleServicePolicy::kServiceBack) {
			QueueVehicleServiceOverview(vehicle, *config);
			return;
		}
		if (action == VehicleServicePolicy::kServiceConfirmRefuel) {
			VehicleServicePolicy::RefuelQuote current =
				BuildVehicleRefuelQuote(vehicle, *config);
			if (!VehicleServicePolicy::CanRefuel(current)
				|| !VehicleServicePolicy::SameRefuelQuote(
					s_vehicleService.refuelQuote, current)) {
				if (!VehicleServiceMessage(vehicle, "Refuel conditions changed.")) return;
				FinishVehicleServiceAction(vehicle, *config, directWheelAction,
					"refuel-conditions-changed");
				return;
			}
			TESForm* can = LookupForm(current.item);
			TESObjectREFR* source = current.source == VehicleServicePolicy::kRefuelFromCargo
				? vehicle : (TESObjectREFR*)player;
			if (!can || RefItemCount(source, can) < current.count) {
				if (!VehicleServiceMessage(vehicle, "Refuel conditions changed.")) return;
				FinishVehicleServiceAction(vehicle, *config, directWheelAction,
					"refuel-source-changed");
				return;
			}
			float before = current.currentLitres;
			float after = current.resultLitres;
			VehicleServicePolicy::RefuelSource sourceType = current.source;
			auto query = VehicleServiceQuery::Capture(vehicle);
			RefRemoveItem(source, can, current.count);
			//xnvse dispatches ondropitem before removeitem returns
			if (!VehicleServiceQuery::Current(query)) {
				if (VehicleServiceQuery::SameSession(query))
					ClearVehicleServiceSession("refuel-context-invalid");
				return;
			}
			if (Racing::Active() || std::fabs(Persist(refID, *config).fuel - before) >= 0.0001f) {
				ClearVehicleServiceSession("refuel-state-changed-during-removal");
				return;
			}
			ServiceSetFuel(refID, *config, after);
			WorldDistribution::Claim(refID);
			char message[96];
			if (current.cells || current.coolant || current.flamer) sprintf_s(message, "%s with %d %s: %.1f%%",
				current.coolant ? "Coolant topped up" : current.flamer ? "Burner tanks filled"
																	   : "Recharged",
				current.count, VehicleFuelPolicy::ItemName(current),
				VehicleFuelPolicy::Percent(after, current.capacityLitres));
			else sprintf_s(message, "Refuelled with %d %s: %.1f / %.1f gal", current.count,
				VehicleFuelPolicy::ItemName(current), after / 3.785f, current.capacityLitres / 3.785f);
			if (!VehicleServiceMessage(vehicle, message)) return;
			Log("service: refuel %08X %s %.1f -> %.1f %s item %08X count %d", refID,
				sourceType == VehicleServicePolicy::kRefuelFromCargo ? "cargo" : "player",
				before, after, current.coolant ? "coolant" : current.cells ? "charge"
					: current.flamer                                       ? "rounds"
																		   : "litres",
				current.item, current.count);
			ContextActionAudio::Play(refID, current.coolant ? ContextActionAudio::Cue::Coolant : current.cells ? ContextActionAudio::Cue::Cells
					: current.flamer                                                                           ? ContextActionAudio::Cue::Burner
																											   : ContextActionAudio::Cue::Petrol);
			if (!VehicleServiceQuery::Current(query)) return;
			FinishVehicleServiceAction(vehicle, *config, directWheelAction,
				"refuel-complete");
			return;
		}
		if (action == VehicleServicePolicy::kServiceConfirmRepair) {
			auto query = VehicleServiceQuery::Capture(vehicle);
			VehicleServicePolicy::ServiceSnapshot currentSnapshot;
			if (!BuildVehicleServiceSnapshot(vehicle, *config, currentSnapshot)
				|| !VehicleServiceQuery::Current(query)) {
				if (VehicleServiceQuery::SameSession(query))
					ClearVehicleServiceSession("snapshot-context-invalid");
				return;
			}
			VehicleServicePolicy::RepairQuote current =
				VehicleServicePolicy::BuildRepairQuote(currentSnapshot);
			if (!current.actionable || !VehicleServicePolicy::SameRepairQuote(
					s_vehicleService.repairQuote, current)) {
				if (!VehicleServiceMessage(vehicle, "Repair conditions changed.")) return;
				FinishVehicleServiceAction(vehicle, *config, directWheelAction,
					"repair-conditions-changed");
				return;
			}
			if (!current.toolsUsed) {
				if (!VehicleServiceMessage(vehicle, "Requires Car Repair Tools in cargo or your inventory.")) return;
				FinishVehicleServiceAction(vehicle, *config, directWheelAction,
					"repair-tools-missing");
				return;
			}
			bool repaired = VehicleRepairTools::Repair(vehicle, *config, current);
			if (!VehicleServiceQuery::Current(query)) {
				if (VehicleServiceQuery::SameSession(query))
					ClearVehicleServiceSession("repair-context-invalid");
				return;
			}
			if (!repaired) {
				ClearVehicleServiceSession("repair-apply-failed");
				CornerMessage("The vehicle could not be repaired.");
				return;
			}
			char message[160];
			sprintf_s(message, "%s Used %d Car Repair Tools. Condition: %d%%.",
				current.toolsUsed < current.toolsRequired ? "Partially repaired." : "Vehicle repaired.",
				current.toolsUsed, current.resultPercent);
			if (!VehicleServiceMessage(vehicle, message)) return;
			Log("service: repair %08X tools %d health %.1f tyres %X doors %X glass %u hood %u",
				refID, current.toolsUsed, current.healthRestored, current.flatTyres,
				current.missingDoors, current.glassShattered ? 1 : 0, current.hoodState);
			ContextActionAudio::Play(refID, ContextActionAudio::Cue::Repair);
			if (!VehicleServiceQuery::Current(query)) return;
			FinishVehicleServiceAction(vehicle, *config, directWheelAction,
				"repair-complete");
			return;
		}
		ClearVehicleServiceSession("unknown-action");
	}

	void HandleVehicleCommandAction(HorseCommandMenu::Action action,
		UInt32 refID)
	{
		if (s_vehicleService.phase != kVehicleServiceWheel
			|| !refID || refID != s_vehicleService.refID) {
			Log("service: discarded wheel action %u for %08X", (UInt32)action,
				refID);
			return;
		}
		if (s_vehicleService.inspectionGuide) {
			s_vehicleService.inspectionGuide = false;
			Hints::InspectionGuideShown();
		}
		switch (action) {
			case HorseCommandMenu::kActionVehicleClose:
				ClearVehicleServiceSession("wheel-close");
				return;
			case HorseCommandMenu::kActionDrive:
				HandleVehicleServiceAction(VehicleServicePolicy::kServiceMount);
				return;
			case HorseCommandMenu::kActionRepair:
				HandleVehicleServiceAction(VehicleServicePolicy::kServiceConfirmRepair);
				return;
			case HorseCommandMenu::kActionRefuel:
				HandleVehicleServiceAction(VehicleServicePolicy::kServiceConfirmRefuel);
				return;
			case HorseCommandMenu::kActionStorage:
				HandleVehicleServiceAction(VehicleServicePolicy::kServiceStorage);
				return;
			case HorseCommandMenu::kActionRamp:
				HandleVehicleServiceAction(VehicleServicePolicy::kServiceRamp);
				return;
			case HorseCommandMenu::kActionWash: {
				bool washed = VehicleDirt::Wash(refID);
				ClearVehicleServiceSession("wheel-wash");
				if (washed) {
					ContextActionAudio::Play(refID, ContextActionAudio::Cue::Wash);
					CornerMessage("Washed the dust off.");
				}
				return;
			}
			case HorseCommandMenu::kActionUnhitch:
				Trailer::Unhitch(refID);
				ClearVehicleServiceSession("wheel-unhitch");
				return;
			case HorseCommandMenu::kActionRestore:
				HandleVehicleServiceAction(VehicleServicePolicy::kServiceRestore);
				return;
			case HorseCommandMenu::kActionOpenMenu:
				ClearVehicleServiceSession("wheel-drivables-menu");
				ConfigMenu::RequestOpen();
				return;
			default:
				ClearVehicleServiceSession("wheel-unknown-action");
		}
	}

	void UpdateVehicleServiceMenu()
	{
		if (s_vehicleService.phase == kVehicleServiceClosed) return;
		Config* config = nullptr;
		TESObjectREFR* vehicle = ResolveVehicleServiceRef(s_vehicleService.refID,
			config);
		if (!vehicle || !config || !VehicleServiceContextMatches(vehicle)) {
			ClearVehicleServiceSession("lifecycle-invalid");
			return;
		}
		if (s_vehicleService.phase == kVehicleServiceWheel) {
			if (HorseCommandMenu::IsOpen()
				|| HorseCommandMenu::PendingActionFor(s_vehicleService.refID)) return;
			if (s_vehicleService.inspectionGuide) Hints::InspectionGuideShown();
			ClearVehicleServiceSession("wheel-dismissed");
			return;
		}

		MessageMenu* menu = MessageMenu::Get();
		MessageMenu* visible = VisibleVehicleMessageMenu();
		UInt32 identity = VehicleMessageMenuIdentity(menu);
		if (s_vehicleService.phase == kVehicleServiceOpening) {
			if (visible) {
				s_vehicleService.observedGeneration =
					s_vehicleService.requestedGeneration;
				s_vehicleService.observedMenuIdentity = identity;
				s_vehicleService.observedRootIdentity =
					VehicleMessageMenuRootIdentity(menu);
				s_vehicleService.phase = s_vehicleService.requestedPhase;
				ShowVehicleServiceCard(menu);
				Log("service: observed %08X gen %u phase %s", s_vehicleService.refID,
					s_vehicleService.observedGeneration,
					VehicleServicePhaseName(s_vehicleService.phase));
				return;
			}
			if (s_vehicleService.callbackGeneration
				== s_vehicleService.requestedGeneration) {
				ClearVehicleServiceSession("result-before-observation");
				return;
			}
			if (++s_vehicleService.waitFrames > 900)
				ClearVehicleServiceSession("open-timeout");
			return;
		}

		if (menu && s_vehicleService.observedMenuIdentity
			&& identity != s_vehicleService.observedMenuIdentity) {
			ClearVehicleServiceSession("message-menu-replaced");
			return;
		}
		if (menu && s_vehicleService.observedRootIdentity
			&& VehicleMessageMenuRootIdentity(menu)
				!= s_vehicleService.observedRootIdentity) {
			ClearVehicleServiceSession("message-root-replaced");
			return;
		}
		if (s_vehicleService.phase == kVehicleServiceClosing) {
			if (menu) return;
			VehicleServicePolicy::ServiceMenuAction action =
				s_vehicleService.pendingAction;
			HandleVehicleServiceAction(action);
			return;
		}

		if (s_vehicleService.callbackGeneration
			== s_vehicleService.observedGeneration
			&& s_vehicleService.button != VehicleServicePolicy::kPendingMenuButton) {
			VehicleServicePolicy::ServiceMenuAction action;
			UInt8 button = s_vehicleService.button;
			if (!VehicleServicePolicy::ResolveServiceAction(s_vehicleService.actions,
					s_vehicleService.actionCount, button, action)) {
				ClearVehicleServiceSession("invalid-button");
				return;
			}
			*(UInt8*)kAddr_MsgBoxButton = VehicleServicePolicy::kPendingMenuButton;
			s_vehicleService.pendingAction = action;
			s_vehicleService.phase = kVehicleServiceClosing;
			s_vehicleService.waitFrames = 0;
			Log("service: result %08X gen %u button %u action %u", s_vehicleService.refID,
				s_vehicleService.observedGeneration, button, (UInt32)action);
			if (!menu) HandleVehicleServiceAction(action);
			return;
		}
		if (!menu) ClearVehicleServiceSession("escape");
	}

	void ForgetVehicleService(UInt32 refID)
	{
		if (s_vehicleService.refID == refID)
			ClearVehicleServiceSession("vehicle-forgotten");
	}
}
