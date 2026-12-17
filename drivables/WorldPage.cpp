#include "nvse/GameAPI.h"
#include "WorldPage.h"
#include "JourneyContent.h"
#include "RideMixPage.h"
#include "RideShares.h"
#include "Traffic.h"
#if DRIVABLES_RAIL
#include "RailNetwork.h"
#include "TrainPage.h"
#include "TrainRuntime.h"
#endif
#include "TravellerPage.h"
#include "TravellerSettings.h"
#include "WorldPresetPolicy.h"
#include "UserSettings.h"
#include <cstdio>
#include <cstring>

namespace Drivables::WorldPage {
	using namespace NativeUI;
	using namespace WorldPresetPolicy;

	enum Row : unsigned {
		kPotatoMode,
		kPreset,
		kTraffic,
		kRides,
		kJourneys,
#if DRIVABLES_RAIL
		kTrains,
#endif
		kTravellers,
		kWildHorses,
		kCarts,
		kFinds,
		kSites,
		kHostile,
		kFuel,
		kFeed,
		kInsaneMode,
		kDeliveries,
		kRowCount
	};

	enum View : unsigned {
		kMain,
		kList,
		kRiders,
		kMix,
#if DRIVABLES_RAIL
		kTrainView
#endif
	};

	constexpr const char* kFuelKeys[] = {"bVendorJerryCans", "bVendorCoolant", "bCoolantLoot", "bJerrycanLoot"};
	constexpr unsigned kFuelCount = sizeof kFuelKeys / sizeof *kFuelKeys;

	constexpr float kLeft = 100, kWidth = 1400, kTop = 196, kRowStep = 28, kHeadStep = 24, kNoteY = 758;
	constexpr float kListTop = 258, kListStep = 38, kPromptY = 796;
	constexpr unsigned kListVisible = 11;

	static unsigned s_row = kPreset, s_view = kMain, s_list = 0, s_listRow = 0, s_listFirst = 0, s_choice = kCustom;
	static bool s_saved = true;

	void Reset()
	{
		RideMixPage::Reset();
		s_row = kPreset;
		s_view = kMain;
		s_choice = kCustom;
	}

	bool Back()
	{
		if (s_view == kMain) return false;
		if (s_view == kMix) RideMixPage::Reset();
		s_view = kMain;
		return true;
	}

	static_assert(kDeliveries + 1 == kRowCount);

	static unsigned Rows(const Host& host) { return host.debugSpawning ? kRowCount : kDeliveries; }

	static int Find(const Host& host, unsigned list, const char* key)
	{
		for (unsigned row = 0, count = host.count(list); row < count; ++row)
			if (!_stricmp(host.key(list, row), key)) return (int)row;
		return -1;
	}

	static bool On(const Host& host, unsigned list, const char* key)
	{
		int row = Find(host, list, key);
		return row >= 0 && host.value(list, (unsigned)row) >= 0.5f;
	}

	static void Turn(const Host& host, unsigned list, const char* key, bool on)
	{
		int row = Find(host, list, key);
		if (row >= 0) host.set(list, (unsigned)row, on ? 1.0f : 0.0f);
	}

	//the list's toggles that are on, of how many
	static unsigned Count(const Host& host, unsigned list, unsigned& of)
	{
		unsigned on = 0;
		of = 0;
		for (unsigned row = 0, count = host.count(list); row < count; ++row) {
			if (!host.toggle(list, row)) continue;
			++of;
			if (host.value(list, row) >= 0.5f) ++on;
		}
		return on;
	}

	static void TurnAll(const Host& host, unsigned list, bool on)
	{
		for (unsigned row = 0, count = host.count(list); row < count; ++row)
			if (host.toggle(list, row)) host.set(list, row, on ? 1.0f : 0.0f);
	}

	static unsigned FuelOn(const Host& host)
	{
		unsigned on = 0;
		for (const char* key : kFuelKeys)
			if (On(host, Supplies, key)) ++on;
		return on;
	}

	static unsigned TrafficLevel()
	{
		if (!Traffic::Enabled()) return kTrafficOff;
		UInt32 density = Traffic::Density();
		return kTrafficQuiet + (density < 3 ? density : 1);
	}

	static void SetTraffic(unsigned level)
	{
		if (level == TrafficLevel()) return;
		if (level == kTrafficOff) {
			s_saved = Traffic::SetEnabled(false);
			return;
		}
		if (!Traffic::Enabled()) s_saved = Traffic::SetEnabled(true);
		if (Traffic::Density() != level - kTrafficQuiet) s_saved = Traffic::SetDensity(level - kTrafficQuiet) && s_saved;
	}

	static void SetRides(unsigned rides)
	{
		if (rides != Traffic::Rides()) s_saved = Traffic::SetRides(rides);
	}

	static void SetJourneys(bool on)
	{
		if (on != JourneyContent::Enabled()) s_saved = JourneyContent::SetEnabled(on);
	}

	static void SetTravellers(bool on)
	{
		auto values = TravellerSettings::Requested();
		if (values.enabled == on) return;
		values.enabled = on;
		TravellerSettings::Queue(values);
	}

	static void SetHostile(const Host& host, Hostile hostile)
	{
		TurnAll(host, Encounters, hostile == kHostileAll);
	}

	static Hostile HostileNow(const Host& host)
	{
		unsigned of = 0, on = Count(host, Encounters, of);
		if (!on) return kHostileNone;
		return on == of ? kHostileAll : kHostileOther;
	}

	static Content Read(const Host& host)
	{
		Content content;
		content.traffic = TrafficLevel();
		content.rides = Traffic::Rides();
		content.journeys = JourneyContent::Enabled();
		content.travellers = TravellerSettings::Requested().enabled;
		content.wildHorses = On(host, Switches, "bWildHorses");
		content.finds = On(host, Switches, "bWorldPlacements");
		content.mountsOnly = On(host, Switches, "bWorldMountsOnly");
		content.sites = On(host, Switches, "bWorldSites");
		content.deliveries = On(host, Switches, "bWorldVehicleSpawning");
		content.feed = On(host, Supplies, "bHorseFeedDrops");
		content.cartsOn = Count(host, Carts, content.carts);
		content.findsOn = Count(host, Finds, content.findsOf);
		content.fuelOn = FuelOn(host);
		content.fuelOf = kFuelCount;
		content.hostile = HostileNow(host);
		return content;
	}

	static unsigned Current(const Host& host) { return WorldPresetPolicy::Current(Read(host)); }

	static void Apply(const Host& host, const Preset& preset)
	{
		SetTraffic(preset.traffic);
		if (preset.traffic != kTrafficOff) SetRides(preset.rides);
		SetJourneys(preset.journeys);
		SetTravellers(preset.travellers);
		Turn(host, Switches, "bWildHorses", preset.wildHorses);
		Turn(host, Switches, "bWorldPlacements", preset.finds);
		Turn(host, Switches, "bWorldMountsOnly", !preset.finds);
		Turn(host, Switches, "bWorldSites", preset.sites);
		Turn(host, Switches, "bWorldVehicleSpawning", preset.deliveries);
		Turn(host, Supplies, "bHorseFeedDrops", preset.feed);
		TurnAll(host, Carts, preset.carts);
		if (preset.finds) TurnAll(host, Finds, true);
		for (const char* key : kFuelKeys) Turn(host, Supplies, key, preset.fuel);
		SetHostile(host, preset.hostile);
	}

	static void Open(unsigned list)
	{
		s_view = kList;
		s_list = list;
		s_listRow = s_listFirst = 0;
	}

	static void Flip(const Host& host, unsigned list, const char* key)
	{
		int row = Find(host, list, key);
		if (row >= 0) host.step(list, (unsigned)row, 1);
	}

	//step is an arrow's -1 or +1, 0 for the row activated
	static void Change(const Host& host, int step)
	{
		switch (s_row) {
			case kPotatoMode:
				s_saved = UserSettings::SetPotatoMode(step ? step > 0 : !UserSettings::PotatoMode());
				break;
			case kPreset: {
				unsigned shown = s_choice < kPresetCount ? s_choice : Current(host);
				if (!step) {
					if (shown < kPresetCount) Apply(host, kPresets[shown]);
					s_choice = kCustom;
				} else s_choice = shown >= kPresetCount ? (step > 0 ? 0 : kPresetCount - 1) : (shown + kPresetCount + step) % kPresetCount;
				break;
			}
			case kTraffic: {
				unsigned level = TrafficLevel();
				if (!step) level = (level + 1) % kTrafficLevels;
				else if (step > 0 && level + 1 < kTrafficLevels) ++level;
				else if (step < 0 && level) --level;
				SetTraffic(level);
				break;
			}
			case kRides:
				if (step) SetRides((Traffic::Rides() + kRidesCount + step) % kRidesCount);
				else {
					s_view = kMix;
					RideMixPage::Reset();
				}
				break;
			case kJourneys: SetJourneys(!JourneyContent::Enabled()); break;
#if DRIVABLES_RAIL
			case kTrains:
				if (step) {
					auto cfg = RailNetwork::Config();
					cfg.enabled = step > 0;
					s_saved = RailNetwork::SaveSettings(cfg);
					TrainRuntime::ApplySettings();
				} else {
					s_view = kTrainView;
					TrainPage::Reset();
				}
				break;
#endif
			case kTravellers:
				if (step) SetTravellers(step > 0);
				else {
					s_view = kRiders;
					TravellerPage::Reset();
				}
				break;
			case kWildHorses: Flip(host, Switches, "bWildHorses"); break;
			case kCarts:
				if (step) TurnAll(host, Carts, step > 0);
				else Open(Carts);
				break;
			case kFinds:
				if (step) {
					Turn(host, Switches, "bWorldMountsOnly", false);
					Turn(host, Switches, "bWorldPlacements", step > 0);
				} else Open(Finds);
				break;
			case kSites: Flip(host, Switches, "bWorldSites"); break;
			case kHostile:
				if (step) SetHostile(host, step > 0 ? kHostileAll : kHostileNone);
				else Open(Encounters);
				break;
			case kFuel:
				if (step)
					for (const char* key : kFuelKeys) Turn(host, Supplies, key, step > 0);
				else Open(Supplies);
				break;
			case kFeed: Flip(host, Supplies, "bHorseFeedDrops"); break;
			case kInsaneMode:
				if (host.requestInsane) host.requestInsane(!host.insaneActive);
				break;
			case kDeliveries: Flip(host, Switches, "bWorldVehicleSpawning"); break;
		}
	}

	void Input(const Host& host, int vertical, int horizontal, bool activate)
	{
		if (s_view == kRiders) {
			TravellerPage::Input(vertical, horizontal, activate);
			return;
		}
		if (s_view == kMix) {
			RideMixPage::Input(vertical, horizontal, activate);
			return;
		}
#if DRIVABLES_RAIL
		if (s_view == kTrainView) {
			TrainPage::Input(vertical, horizontal, activate);
			return;
		}
#endif
		if (s_view == kList) {
			unsigned count = host.count(s_list);
			if (!count) return;
			if (vertical) s_listRow = (s_listRow + (vertical > 0 ? 1 : count - 1)) % count;
			if (horizontal) host.step(s_list, s_listRow, horizontal > 0 ? 1 : -1);
			else if (activate) host.step(s_list, s_listRow, 1);
			return;
		}
		unsigned rows = Rows(host);
		if (s_row >= rows) s_row = 0;
		if (vertical) {
			s_row = (s_row + (vertical > 0 ? 1 : rows - 1)) % rows;
			s_choice = kCustom;
		}
		if (horizontal) Change(host, horizontal > 0 ? 1 : -1);
		else if (activate) Change(host, 0);
	}

	static void Share(char* text, size_t size, unsigned on, unsigned of, const char* none, const char* all)
	{
		if (!on) snprintf(text, size, "%s", none);
		else if (on == of) snprintf(text, size, "%s", all);
		else snprintf(text, size, "%u OF %u", on, of);
	}

	static void Value(const Host& host, unsigned row, char* text, size_t size)
	{
		static const char* const kTrafficNames[] = {"OFF", "QUIET", "NORMAL", "BUSY"};
		static const char* const kRideNames[] = {"EVERYTHING", "HORSES", "NO HORSES"};
		unsigned of = 0, on = 0;
		auto onOff = [&](bool value) {
			snprintf(text, size, "%s", value ? "ON" : "OFF");
		};
		switch (row) {
			case kPotatoMode: onOff(UserSettings::PotatoMode()); break;
			case kPreset: {
				unsigned shown = s_choice < kPresetCount ? s_choice : Current(host);
				snprintf(text, size, "%s", shown < kPresetCount ? kPresets[shown].name : "CUSTOM");
				break;
			}
			case kTraffic: snprintf(text, size, "%s", kTrafficNames[TrafficLevel()]); break;
			case kRides: {
				bool mixed = RideShares::Format(RideShares::PlayerTable()) != RideShares::Format(RideShares::ShippedTable());
				snprintf(text, size, "%s", Traffic::Rides() == RideShares::kRidesAll && mixed ? "CUSTOM MIX" : kRideNames[Traffic::Rides() < kRidesCount ? Traffic::Rides() : 0]);
				break;
			}
			case kJourneys: onOff(JourneyContent::Enabled()); break;
#if DRIVABLES_RAIL
			case kTrains: onOff(RailNetwork::Config().enabled); break;
#endif
			case kTravellers: onOff(TravellerSettings::Requested().enabled); break;
			case kWildHorses: onOff(On(host, Switches, "bWildHorses")); break;
			case kCarts:
				on = Count(host, Carts, of);
				Share(text, size, on, of, "NONE", "BOTH");
				break;
			case kFinds:
				on = On(host, Switches, "bWorldPlacements") ? Count(host, Finds, of) : 0;
				Share(text, size, on, of, "NONE", "ALL");
				break;
			case kSites: onOff(On(host, Switches, "bWorldSites")); break;
			case kHostile:
				on = Count(host, Encounters, of);
				Share(text, size, on, of, "NONE", "ALL");
				break;
			case kFuel: Share(text, size, FuelOn(host), kFuelCount, "OFF", "ON"); break;
			case kFeed: onOff(On(host, Supplies, "bHorseFeedDrops")); break;
			case kInsaneMode:
				if (host.insaneActive) snprintf(text, size, "ON (%u)", host.insaneCount);
				else snprintf(text, size, "OFF");
				break;
			case kDeliveries: onOff(On(host, Switches, "bWorldVehicleSpawning")); break;
		}
	}

	static const char* Note(const Host& host, unsigned row)
	{
		bool quiet = !Traffic::Enabled();
		switch (row) {
			case kPotatoMode: return "Skips tyre smoke and dust, skid marks, wheel spray, hoof particles, windscreen rain and race floodlights. Off restores your usual effects.";
			case kPreset:
				return s_choice < kPresetCount && s_choice != Current(host) ? "Enter sets every row below to this choice."
																			: "Mounts Only keeps horses, Brahmin, Bighorners, carts and feed. Roads stay quiet.";
			case kTraffic: return quiet ? "Off. Nobody rides the roads, mounted travellers and hostile encounters stay away too." : "How many riders use the roads near you. Your level sets the number, this scales it.";
			case kRides: return "What road riders and squads ride. Enter sets the mix. Horses leaves out every vehicle, a squad or boss that needs one stays away.";
			case kJourneys: return "Bicycle riders who follow the roads between settlements, stop, and ride on.";
#if DRIVABLES_RAIL
			case kTrains: return "Mojave Express automated/drivable train (Freeside & Boulder City branches), J15 switchboard, and handcars. Enter opens rail settings.";
#endif
			case kTravellers: return quiet ? "Needs road traffic. Enter lists who may ride." : "Some travelling groups have a horse. Enter lists who may ride and how often.";
			case kWildHorses: return "Five wild herds to find and tame. A horse you have tamed stays yours when this is off.";
			case kCarts: return "Horse-drawn wooden carts at the 188 Trading Post and Grub n' Gulp. Enter lists them.";
			case kFinds: return "Vehicles, aerial gear and saddled mounts. Claimed rides stay yours. Enter lists the vehicles.";
			case kSites: return "Tale of Two Wastelands only. Bicycles, skateboards and other small rides waiting in Capital Wasteland towns.";
			case kHostile: return quiet ? "Needs road traffic. Enter lists the squads and bosses." : "Hit squads and bosses that come for you on wheels, on horseback or by air. Enter lists them.";
			case kFuel: return "Jerry cans and reactor coolant at vendors and in clutter. Enter lists them.";
			case kFeed: return "One to three bags of Livestock Feed beside each hitching post.";
			case kInsaneMode: return "Unofficial chaos cheat. Spawns disposable hostile maniacs in armed vehicles who attack everyone. Will kill quest NPCs.";
			case kDeliveries: return "Debug only. With bSpawnDebug on, lets the garage's SPAWN action work outside the Thunderdome.";
		}
		return "";
	}

	static void DrawList(ImDrawList* draw, const Canvas& canvas, const Host& host)
	{
		static const char* const kTitles[] = {"", "VEHICLES TO FIND", "HORSE CARTS", "HOSTILE ENCOUNTERS", "SUPPLIES"};
		unsigned count = host.count(s_list);
		if (s_listRow >= count) s_listRow = 0;
		Text(draw, canvas, GameFonts::kGlowLarge, kLeft + 16, kTop, 34, Hud(1), kTitles[s_list < ListCount ? s_list : 0]);
		if (s_list == Finds && !On(host, Switches, "bWorldPlacements"))
			Text(draw, canvas, GameFonts::kLarge, kLeft + kWidth - 16, kTop + 8, 22, Hud(0.7f), "VEHICLES TO FIND IS OFF, THESE WAIT UNTIL IT IS ON", Align::Right);
		unsigned last = count > kListVisible ? count - kListVisible : 0;
		if (s_listRow < s_listFirst) s_listFirst = s_listRow;
		if (s_listRow >= s_listFirst + kListVisible) s_listFirst = s_listRow + 1 - kListVisible;
		Rect area = canvas.Box(kLeft, kListTop, kWidth, kListStep * kListVisible);
		if (host.wheel != 0 && Hovered(area)) {
			if (host.wheel < 0 && s_listFirst < last) ++s_listFirst;
			else if (host.wheel > 0 && s_listFirst) --s_listFirst;
		}
		if (s_listFirst > last) s_listFirst = last;
		for (unsigned slot = 0; slot < kListVisible && s_listFirst + slot < count; ++slot) {
			unsigned i = s_listFirst + slot;
			float y = kListTop + slot * kListStep;
			Rect row = canvas.Box(kLeft, y, kWidth - 24, kListStep - 2);
			bool selected = i == s_listRow;
			if (selected) Highlight(draw, canvas, kLeft, y, kWidth - 24, kListStep - 2);
			else if (Hovered(row)) MenuDraw::Filled(draw, row, Hud(0.06f));
			Text(draw, canvas, GameFonts::kLarge, kLeft + 20, y + 7, 24, Hud(selected ? 1 : 0.75f), host.label(s_list, i));
			char value[32];
			host.print(s_list, i, value, sizeof value);
			Text(draw, canvas, GameFonts::kGlowLarge, kLeft + kWidth - 104, y + 6, 25, Hud(1), value, Align::Centre);
			int step = SliderArrows(draw, canvas, kLeft + kWidth - 180, y + 10, 152, selected);
			if (step) {
				s_listRow = i;
				host.step(s_list, i, step);
			} else if (Clicked(row)) {
				bool was = selected;
				s_listRow = i;
				if (was || host.toggle(s_list, i)) host.step(s_list, i, 1);
			}
		}
		Scrollbar(draw, canvas, kLeft + kWidth - 14, kListTop, kListStep * kListVisible, s_listFirst, kListVisible, count);
		float below = kListTop + kListStep * kListVisible;
		Rule(draw, canvas, kLeft, below + 8, kWidth, 0.35f);
		if (count) TextWrapped(draw, canvas, GameFonts::kLarge, kLeft + 16, below + 20, 22, 27, kWidth - 32, Hud(0.75f), host.note(s_list, s_listRow));
	}

	void Draw(ImDrawList* draw, const Canvas& canvas, const Host& host)
	{
		if (s_view == kMix) {
			RideMixPage::Draw(draw, canvas);
			Prompt prompts[] = {{"a", "ENTER", RideMixPage::ActionLabel()}, host.back};
			int clicked = Prompts(draw, canvas, 1496, kPromptY, prompts, 2);
			if (clicked == 0) RideMixPage::Input(0, 0, true);
			else if (clicked == 1) {
				RideMixPage::Reset();
				s_view = kMain;
			}
			return;
		}
		if (s_view == kRiders) {
			TravellerPage::Draw(draw, canvas);
			Prompt prompts[] = {host.back};
			if (Prompts(draw, canvas, 1496, kPromptY, prompts, 1) == 0) s_view = kMain;
			return;
		}
#if DRIVABLES_RAIL
		if (s_view == kTrainView) {
			TrainPage::Draw(draw, canvas);
			const char* st = TrainPage::Status();
			const char* msg = (st && *st) ? st : (TrainPage::Saved() ? "CHANGES APPLY AT ONCE" : "COULD NOT SAVE WASTELANDNV_TRAINS.INI");
			TextFit(draw, canvas, GameFonts::kLarge, kLeft + 16, kPromptY + 4, 20, 760, Hud(0.65f), msg);
			Prompt prompts[] = {{"a", "ENTER", "CHANGE"}, host.back};
			int clicked = Prompts(draw, canvas, 1496, kPromptY, prompts, 2);
			if (clicked == 0) TrainPage::Input(0, 0, true);
			else if (clicked == 1) s_view = kMain;
			return;
		}
#endif
		if (s_view == kList) {
			DrawList(draw, canvas, host);
			if (host.status && *host.status) TextFit(draw, canvas, GameFonts::kLarge, kLeft + 16, kPromptY + 4, 20, 560, Hud(0.9f), host.status);
			Prompt prompts[] = {{"a", "ENTER", "CHANGE"}, host.back};
			int clicked = Prompts(draw, canvas, 1496, kPromptY, prompts, 2);
			if (clicked == 0 && host.count(s_list)) host.step(s_list, s_listRow, 1);
			else if (clicked == 1) s_view = kMain;
			return;
		}
#if DRIVABLES_RAIL
		static const char* const kLabels[kRowCount] = {"Potato mode", "Mod content", "Road traffic", "Traffic rides", "Bicycle journeys", "Mojave Rail", "Mounted travellers",
#else
		static const char* const kLabels[kRowCount] = {"Potato mode", "Mod content", "Road traffic", "Traffic rides", "Bicycle journeys", "Mounted travellers",
#endif
			"Wild horses", "Horse carts", "Vehicles to find", "Capital Wasteland finds", "Hostile encounters", "Fuel and coolant",
			"Livestock feed at hitching posts", "Insane mode (cheat)", "Debug spawning in the world"};
		auto heading = [](unsigned row) -> const char* {
			return row == kTraffic ? "ON THE ROADS" : row == kWildHorses ? "TO FIND"
				: row == kHostile                                        ? "HOSTILE"
				: row == kFuel                                           ? "SUPPLIES AND DEBUG"
																		 : nullptr;
		};
		auto opens = [](unsigned row) {
#if DRIVABLES_RAIL
			return row == kRides || row == kTrains || row == kTravellers || row == kCarts || row == kFinds || row == kHostile || row == kFuel;
#else
			return row == kRides || row == kTravellers || row == kCarts || row == kFinds || row == kHostile || row == kFuel;
#endif
		};
		float y = kTop;
		unsigned rows = Rows(host);
		if (s_row >= rows) s_row = 0;
		for (unsigned i = 0; i < rows; ++i) {
			if (const char* head = heading(i)) {
				Text(draw, canvas, GameFonts::kLarge, kLeft + 20, y + 6, 17, Hud(0.5f), head);
				y += kHeadStep;
			}
			Rect row = canvas.Box(kLeft, y, kWidth, kRowStep - 2);
			bool selected = s_row == i;
			if (selected) Highlight(draw, canvas, kLeft, y, kWidth, kRowStep - 2);
			else if (Hovered(row)) MenuDraw::Filled(draw, row, Hud(0.06f));
			Text(draw, canvas, GameFonts::kLarge, kLeft + 20, y + 5, 24, Hud(selected ? 1 : 0.75f), kLabels[i]);
			if (opens(i)) Text(draw, canvas, GameFonts::kLarge, kLeft + kWidth - 300, y + 8, 18, Hud(0.45f), "ENTER: LIST", Align::Right);
			char value[32] = {};
			Value(host, i, value, sizeof value);
			Text(draw, canvas, GameFonts::kGlowLarge, kLeft + kWidth - 140, y + 4, 25, Hud(1), value, Align::Centre);
			int step = SliderArrows(draw, canvas, kLeft + kWidth - 270, y + 8, 260, selected);
			if (step) {
				if (s_row != i) s_choice = kCustom;
				s_row = i;
				Change(host, step);
			} else if (Clicked(row)) {
				bool was = selected;
				if (!was) s_choice = kCustom;
				s_row = i;
				if (was || !opens(i) && i != kPreset) Change(host, 0);
			}
			y += kRowStep;
		}
		Rule(draw, canvas, kLeft, kNoteY - 8, kWidth, 0.35f);
		TextFit(draw, canvas, GameFonts::kLarge, kLeft + 16, kNoteY, 22, kWidth - 32, Hud(0.75f), Note(host, s_row));
		const char* status = host.status && *host.status ? host.status
			: TravellerSettings::Pending()               ? "APPLYING..."
			: s_saved && TravellerSettings::Saved()      ? "CHANGES APPLY AT ONCE"
														 : "CHANGES WORK FOR THIS SESSION BUT COULD NOT BE SAVED, SEE NEW_VEGAS_DRIVABLES.LOG";
		TextFit(draw, canvas, GameFonts::kLarge, kLeft + 16, kPromptY + 4, 20, 760, Hud(0.6f), status);
		bool pick = s_row == kPreset;
		Prompt prompts[] = {{"a", "ENTER", pick ? "APPLY PRESET" : opens(s_row) ? "OPEN LIST"
																				: "CHANGE"}};
		if (Prompts(draw, canvas, 1496, kPromptY, prompts, 1) == 0) Change(host, 0);
	}
}
