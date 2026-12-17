#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "KitPage.h"
#include "HungParts.h"
#include "KitFits.h"
#include "KitHorn.h"
#include "KitShop.h"
#include "VehicleGarage.h"
#include "VehicleAccess.h"
#include "HorseWhistle.h"
#include "RideApi.h"
#include "SceneApi.h"
#include "Showroom.h"
#include "Log.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

namespace Drivables::KitPage {
	using namespace NativeUI;
	using HungParts::Fitting;
	using HungParts::Option;
	using MenuDraw::Filled;

	constexpr float kListX = 100, kListW = 450, kListY = 216, kRowStep = 44;
	constexpr float kViewX = 590, kViewY = 210, kViewW = 910, kViewH = 440;
	constexpr float kDragTurn = 0.012f, kStickTurn = 2.2f, kStickDead = 0.2f;
	constexpr unsigned kQueue = 8;
	constexpr unsigned kVisibleRows = 12;
	constexpr float kPickX = kViewX, kPickY = kViewY, kPickW = 400, kPickH = 428, kPickStep = 34;
	constexpr unsigned kPickRows = 11;

	enum class Ask : UInt8 {
		Fit,
		Standard,
		Boost,
		Plate,
		Horn,
	};

	struct Request {
		Ask ask;
		bool on;
		UInt8 slot;
		char part[24];
		char text[KitFits::kPlateChars + 1];
	};

	static bool s_open = false, s_dressed = false, s_dragging = false, s_horn = false, s_picking = false;
	static UInt32 s_vehicle = 0, s_base = 0, s_row = 0, s_scroll = 0, s_pick = 0, s_pickScroll = 0;
	static Option s_options[HungParts::kOptions];
	static UInt8 s_order[HungParts::kOptions];
	static unsigned s_count = 0;
	static Request s_queue[kQueue];
	static unsigned s_queued = 0;
	static float s_lastX = 0;
	static Option s_original[HungParts::kOptions];
	static bool s_owned[HungParts::kOptions];
	static KitShop::Cost s_prices[HungParts::kOptions], s_hornPrice;
	static std::vector<UInt8> s_voiceOwned;
	static unsigned s_voice = 0, s_originalVoice = 0;
	static char s_plate[KitFits::kPlateChars + 1], s_originalPlate[KitFits::kPlateChars + 1];
	static char s_list[KitFits::kListChars];
	static KitShop::Basket s_basket;
	static KitShop::Cost s_balance;
	static bool s_dirty = false, s_review = false, s_confirm = false, s_refresh = false, s_applying = false;
	static const char* s_message = nullptr;
	static UInt32 s_session = 0, s_checkout = 0, s_revision = 0;
	static uintptr_t s_identity = 0;

	static const struct {
		const char* part;
		const char* label;
	} kLabels[] = {
		{"ram", "RAM"},
		{"pushbar", "PUSH BAR"},
		{"plough", "PLOUGH"},
		{"teeth", "TEETH"},
		{"grinder", "GRINDER"},
		{"saws", "SAW BLADES"},
		{"horns", "BULL HORNS"},
		{"finspikes", "FIN SPIKES"},
		{"roofspikes", "ROOF SPIKES"},
		{"cagespikes", "CAGE SPIKES"},
		{"hubspikes", "HUB SPIKES"},
		{"scythes", "WHEEL SCYTHES"},
		{"mooncaps", "MOON CAPS"},
		{"whitewalls", "WHITEWALL TYRES"},
		{"sidepipes", "SIDE PIPES"},
		{"stacks", "EXHAUST STACKS"},
		{"gun", "MACHINE GUN"},
		{"guns", "WING GUNS"},
		{"cannon", "CANNON"},
		{"flamers", "FLAME THROWERS"},
		{"flameturret", "FLAME TURRET"},
		{"sideflames", "SIDE FLAMERS"},
		{"afterburner", "AFTERBURNER"},
		{"tint", "TINTED GLASS"},
		{"glass", "WINDOW GLASS"},
		{"plate", "NUMBER PLATE"},
		{"skulls", "SKULLS"},
		{"trophies", "TROPHY PIKES"},
		{"meathooks", "MEAT HOOKS"},
		{"martyr", "THE MARTYR"},
		{"cage", "PRISONER CAGE"},
		{"slats", "WINDOW SLATS"},
		{"tailrake", "TAIL RAKE"},
	};

	static const char* const kKinds[] = {"WEAPON", "WHEELS", "SPIKES", "BODY", "GLASS", "GLASS", "PLATE"};
	static_assert(_countof(kKinds) == (unsigned)Fitting::Plate + 1, "a name for every kind of part");

	static void Label(const Option& option, char* out, size_t size)
	{
		for (const auto& known : kLabels)
			if (!strcmp(known.part, option.name)) {
				strncpy_s(out, size, known.label, _TRUNCATE);
				return;
			}
		strncpy_s(out, size, option.name, _TRUNCATE);
		for (char* c = out; *c; ++c)
			if (*c >= 'a' && *c <= 'z') *c -= 32;
	}

	static const char* Effect(const Option& option)
	{
		if (!strcmp(option.name, "slats")) return "Window slats reduce direct hull damage by 10%.";
		if (!strcmp(option.name, "pushbar") || !strcmp(option.name, "plough") || !strcmp(option.name, "ram"))
			return "Reinforced front. Ramming protection reduces direct hull damage by 5%.";
		switch (option.kind) {
			case Fitting::Weapon:
				if (option.weapon == 1) return option.onBoost ? "Flame throwers. They burn while you boost." : "Flame throwers. They burn while you hold fire.";
				if (option.weapon == 2) return option.onBoost ? "A cannon. It fires while you boost." : "A cannon. It fires on the fire button.";
				return option.onBoost ? "Machine guns. They fire while you boost." : "Machine guns. They fire while you hold fire.";
			case Fitting::Wheels:
				return option.ends & HungParts::kSide ? "Blades at the hubs. At speed they cut down whoever the wheels pass." : "Dresses the wheels. Looks only.";
			case Fitting::Spikes:
				if (option.ends & HungParts::kGrind) return "A grinder on the nose. Whoever it rams is torn apart.";
				if (option.ends & HungParts::kFront) return "Spikes on the nose. Whoever it rams is gored.";
				if (option.ends & HungParts::kRear) return "Spikes at the tail. Whoever it backs into is gored.";
				return "Blades at the sides. At speed they cut down whoever the car passes.";
			case Fitting::Glass: return "Dark film on the glass. Looks only.";
			case Fitting::Windows: return "Glass for the empty windows. It breaks like the rest, a repair puts it back.";
			case Fitting::Plate: return "The number plate. Up to 12 characters, leave it empty for no plate.";
			default: return option.trophies ? "Pikes for heads. One fills for every kill the spikes make." : "Looks only.";
		}
	}

	static const Option* Focused()
	{
		return s_row < s_count ? &s_options[s_order[s_row]] : nullptr;
	}

	//the horn has the row after the last part
	static unsigned Rows() { return s_count + (s_horn ? 1 : 0); }

	static bool OnHorn() { return s_horn && s_row == s_count; }

	static void Queue(Ask ask, bool on, const char* part = "", const char* text = "", unsigned slot = 0)
	{
		if (s_queued >= kQueue) return;
		Request& request = s_queue[s_queued++];
		request.ask = ask;
		request.on = on;
		request.slot = (UInt8)slot;
		strncpy_s(request.part, part, _TRUNCATE);
		strncpy_s(request.text, text, _TRUNCATE);
	}

	static void ShowPick()
	{
		if (s_pick < s_pickScroll) s_pickScroll = s_pick;
		else if (s_pick >= s_pickScroll + kPickRows) s_pickScroll = s_pick - kPickRows + 1;
	}

	static void FitHorn(unsigned slot) { Queue(Ask::Horn, true, "", "", slot); }

	//the plate is fitted and taken off through its lettering box, the horn is chosen from its list
	static Action Toggle()
	{
		if (OnHorn()) {
			s_picking = true;
			s_pick = s_voice;
			s_pickScroll = 0;
			ShowPick();
		}
		const Option* option = Focused();
		if (!option) return Action::None;
		if (option->kind == Fitting::Plate) return Action::Plate;
		Queue(Ask::Fit, !option->fitted, option->name);
		return Action::None;
	}

	static void Alter()
	{
		const Option* option = Focused();
		if (option && option->fitted && option->kind == Fitting::Weapon) Queue(Ask::Boost, !option->onBoost, option->name);
	}

	void PlateText(char* text, unsigned size)
	{
		strncpy_s(text, size, s_plate, _TRUNCATE);
	}

	void Letter(const char* text)
	{
		for (unsigned i = 0; i < s_count; ++i)
			if (s_options[i].kind == Fitting::Plate) {
				Queue(Ask::Plate, text[0] != 0, s_options[i].name, text);
				return;
			}
	}

	static bool OffersHorn(UInt32 vehicle)
	{
		TESForm* form = vehicle ? LookupForm(vehicle) : nullptr;
		return form && form->GetIsReference() && KitHorn::Offered((TESObjectREFR*)form);
	}

	static bool Reachable(UInt32 vehicle)
	{
		if (!vehicle || VehicleWrecked(vehicle)) return false;
		if (UInt32 ridden = GetPlayerVehicle()) return ridden == vehicle;
		auto* player = PlayerCharacter::GetSingleton();
		auto* form = LookupForm(vehicle);
		auto* ref = form && form->GetIsReference() ? static_cast<TESObjectREFR*>(form) : nullptr;
		constexpr float kReach = 360.0f;
		return ref && !ref->IsDeleted() && !ref->GetDisabled() && HorseWhistleSameSpace(player, ref)
			&& ref->parentCell->IsAttached() && ref->GetRefNiNode() && HorseWhistleDistance(player, ref) <= kReach
			&& VehicleAccess::IsRetained(vehicle) && !VehicleAccess::StolenFrom(vehicle) && !VehicleGarage::SendRefusal(vehicle);
	}

	bool Offered(UInt32 vehicle)
	{
		return vehicle && !VehicleWrecked(vehicle) && (HungParts::Options(vehicle, nullptr, 0) || OffersHorn(vehicle));
	}

	bool Available(UInt32 vehicle)
	{
		return Reachable(vehicle) && Offered(vehicle);
	}

	static void Read()
	{
		s_count = HungParts::Options(s_vehicle, s_options, HungParts::kOptions);
		if (s_count > HungParts::kOptions) s_count = HungParts::kOptions;
		unsigned placed = 0;
		for (unsigned kind = 0; kind < _countof(kKinds); ++kind)
			for (unsigned i = 0; i < s_count; ++i)
				if ((unsigned)s_options[i].kind == kind) s_order[placed++] = (UInt8)i;
		s_horn = OffersHorn(s_vehicle);
		if (!s_horn) s_picking = false;
		if (s_row >= Rows()) s_row = Rows() ? Rows() - 1 : 0;
		if (s_row < s_scroll) s_scroll = s_row;
		else if (s_row >= s_scroll + kVisibleRows) s_scroll = s_row - kVisibleRows + 1;
	}

	void Open(UInt32 vehicle)
	{
		TESForm* form = vehicle ? LookupForm(vehicle) : nullptr;
		TESForm* base = form && form->GetIsReference() ? ((TESObjectREFR*)form)->baseForm : nullptr;
		if (!base || !Available(vehicle)) return;
		++s_session;
		s_identity = (uintptr_t)form;
		s_review = s_confirm = s_dirty = false;
		s_message = nullptr;
		s_vehicle = vehicle;
		s_base = base->refID;
		s_row = s_scroll = 0;
		s_queued = 0;
		s_dragging = s_picking = false;
		s_count = 0;
		s_horn = false;
		s_open = true;
	}

	//the display car is undressed here, while its model is still the showroom's
	void Close()
	{
		++s_session;
		s_open = s_confirm = s_review = false;
		s_dragging = s_picking = false;
		s_queued = 0;
		if (s_dressed) HungParts::Preview(nullptr, 0);
		s_dressed = false;
	}

	void Back()
	{
		if (s_review) s_review = s_confirm = false;
		else if (s_picking) s_picking = false;
		else Close();
	}

	bool IsOpen() { return s_open; }

	UInt32 Vehicle() { return s_vehicle; }

	UInt32 Base() { return s_base; }

	Action Step(const Keys& keys)
	{
		if (!s_open || !Rows() || s_applying) return Action::None;
		if (s_review) {
			if (keys.accept && !s_refresh && !KitShop::Shortage(s_basket.total, s_balance)) s_confirm = true;
			return Action::None;
		}
		if (!s_picking && keys.review && s_dirty && !s_queued) {
			s_review = s_refresh = true;
			return Action::None;
		}
		if (s_picking) {
			const unsigned voices = KitHorn::Voices();
			if (keys.vertical) {
				s_pick = (s_pick + voices + (keys.vertical > 0 ? 1 : -1)) % voices;
				ShowPick();
				Play(Sound::Focus);
			}
			if (keys.accept) {
				FitHorn(s_pick);
				Play(Sound::Ok);
			}
			return Action::None;
		}
		if (keys.vertical) {
			s_row = (s_row + Rows() + (keys.vertical > 0 ? 1 : -1)) % Rows();
			Play(Sound::Focus);
		}
		if (keys.accept) {
			Play(Sound::Ok);
			return Toggle();
		} else if (keys.alter) {
			Alter();
			Play(Sound::Ok);
		} else if (keys.standard) {
			Queue(Ask::Standard, false);
			Play(Sound::Cancel);
		}
		return Action::None;
	}

	static KitFits::Purchase HornKey(unsigned slot)
	{
		KitFits::Purchase key{"@"};
		if (const char* voice = KitHorn::Key(slot)) strcat_s(key.key, voice);
		return key;
	}

	static void Quote()
	{
		s_basket = {};
		s_list[0] = 0;
		s_dirty = s_voice != s_originalVoice || strcmp(s_plate, s_originalPlate);
		for (unsigned i = 0; i < s_count; ++i) {
			const Option& option = s_options[i];
			if (option.fitted != s_original[i].fitted || option.onBoost != s_original[i].onBoost) s_dirty = true;
			if (!option.fitted) continue;
			if (strlen(s_list) + strlen(option.name) + 2 > sizeof(s_list)) {
				s_message = "TOO MANY PARTS";
				s_dirty = false;
				return;
			}
			if (s_list[0]) strcat_s(s_list, ",");
			strcat_s(s_list, option.name);
			if (!s_owned[i]) s_basket.Add(option.name, s_prices[i]);
		}
		if (s_horn && !s_voiceOwned[s_voice]) s_basket.Add(HornKey(s_voice).key, s_hornPrice);
	}

	static void StartDraft()
	{
		Read();
		for (unsigned i = 0; i < s_count; ++i) {
			s_original[i] = s_options[i];
			s_owned[i] = KitFits::Owned(s_vehicle, s_options[i].name);
			s_prices[i] = KitShop::Price(s_options[i].name);
		}
		HungParts::Registration(s_vehicle, s_plate, sizeof(s_plate));
		strcpy_s(s_originalPlate, s_plate);
		s_voice = s_originalVoice = s_horn ? KitHorn::Slot(s_vehicle) : 0;
		if (s_horn) {
			s_hornPrice = KitShop::Price("@");
			s_voiceOwned.resize(KitHorn::Voices());
			s_voiceOwned[0] = true;
			for (unsigned slot = 1; slot < s_voiceOwned.size(); ++slot)
				s_voiceOwned[slot] = KitFits::Owned(s_vehicle, HornKey(slot).key);
		}
		s_balance = KitShop::Balance();
		Quote();
	}

	static void Edit(const Request& request)
	{
		s_message = nullptr;
		if (request.ask == Ask::Standard) {
			for (unsigned i = 0; i < s_count; ++i) s_options[i].fitted = false;
			s_plate[0] = 0;
			s_voice = 0;
		} else if (request.ask == Ask::Horn) {
			if (!s_horn || request.slot >= s_voiceOwned.size()) return;
			s_voice = request.slot;
			KitHorn::Preview(s_vehicle, s_voice);
		} else if (request.ask == Ask::Boost) {
			for (unsigned i = 0; i < s_count; ++i)
				if (!strcmp(request.part, s_options[i].name)) s_options[i].onBoost = request.on;
		} else {
			if (request.ask == Ask::Plate) strcpy_s(s_plate, request.text);
			HungParts::Select(s_vehicle, s_options, s_count, request.part, request.on);
		}
	}

	static bool Current()
	{
		return s_open && s_session == s_checkout && s_revision == HungParts::CatalogueRevision() && Reachable(s_vehicle);
	}

	static void Checkout(TESObjectREFR* ref)
	{
		s_confirm = s_review = false;
		if (!s_dirty) return;
		if (!HungParts::CanFit(s_vehicle, s_options, s_count) || (s_voice && !OffersHorn(s_vehicle))) {
			s_message = "PARTS UNAVAILABLE";
			return;
		}
		s_checkout = s_session;
		const char* failure = KitShop::Buy(ref, s_basket, Current);
		if (!Current()) return;
		if (failure) {
			s_message = failure;
			s_balance = KitShop::Balance();
			return;
		}
		if (s_count) {
			KitFits::SetParts(s_vehicle, s_list[0] ? s_list : nullptr);
			if (strcmp(s_originalPlate, s_plate)) KitFits::SetPlate(s_vehicle, s_plate[0] ? s_plate : nullptr);
			for (unsigned i = 0; i < s_count; ++i) {
				const Option& option = s_options[i];
				if (option.onBoost != s_original[i].onBoost)
					KitFits::SetOnBoost(s_vehicle, option.name, option.onBoost == option.defaultBoost ? -1 : option.onBoost);
			}
		}
		if (s_horn) KitFits::SetHorn(s_vehicle, KitHorn::Key(s_voice));
		if (s_count) HungParts::Refit(s_vehicle);
		if (!Current()) return;
		StartDraft();
		s_message = "CHANGES FITTED";
		Play(Sound::Ok);
	}

	static void UpdateDraft()
	{
		TESForm* form = LookupForm(s_vehicle);
		auto* ref = form && form->GetIsReference() ? (TESObjectREFR*)form : nullptr;
		if (!Reachable(s_vehicle) || !ref || (uintptr_t)ref != s_identity || ref->IsDeleted() || !ref->baseForm || ref->baseForm->refID != s_base) {
			Close();
			return;
		}
		if (Rows() && s_revision != HungParts::CatalogueRevision()) {
			UInt32 vehicle = s_vehicle;
			Close();
			Open(vehicle);
			if (!s_open) return;
		}
		UInt32 session = s_session;
		if (!Rows()) {
			s_revision = HungParts::CatalogueRevision();
			KitShop::Configure(HungParts::ConfigPath());
			HungParts::PrepareOptions(s_vehicle);
			if (session != s_session) return;
			StartDraft();
			if (!Rows()) {
				Close();
				return;
			}
		}
		if (s_queued) {
			for (unsigned i = 0; i < s_queued; ++i) {
				Edit(s_queue[i]);
				if (session != s_session) return;
			}
			s_queued = 0;
			s_confirm = s_review = false;
			Quote();
		} else if (s_review && s_refresh) {
			s_refresh = false;
			s_balance = KitShop::Balance();
		} else if (s_confirm && s_review) Checkout(ref);
		if (session != s_session || !s_count) return;
		HungParts::Preview(Showroom::Model(s_base), s_vehicle, s_list, s_plate);
		s_dressed = true;
	}

	void Apply()
	{
		if (!s_open || s_applying) return;
		s_applying = true;
		UpdateDraft();
		s_applying = false;
	}

	static void Steer(const Rect& rect, const View& view)
	{
		bool inside = rect.Contains(view.mouseX, view.mouseY);
		if (view.mousePressed && inside) {
			s_dragging = true;
			s_lastX = view.mouseX;
		}
		if (!view.mouseDown) s_dragging = false;
		if (s_dragging) {
			Showroom::Turn((view.mouseX - s_lastX) * kDragTurn);
			s_lastX = view.mouseX;
		}
		if (std::fabs(view.stickX) > kStickDead) Showroom::Turn(view.stickX * kStickTurn * view.dt);
		if (inside && view.wheel != 0) Showroom::Zoom(view.wheel);
		if (std::fabs(view.stickY) > kStickDead) Showroom::Zoom(view.stickY * 6 * view.dt);
	}

	static void DrawPicker(ImDrawList* draw, const Canvas& canvas, const View& view, bool over)
	{
		const unsigned voices = KitHorn::Voices(), fitted = s_voice;
		Panel(draw, canvas, kPickX, kPickY, kPickW, kPickH);
		Text(draw, canvas, GameFonts::kLarge, kPickX + 18, kPickY + 10, 20, Hud(0.6f), "CHOOSE A HORN");
		Rule(draw, canvas, kPickX, kPickY + 40, kPickW, 0.3f);
		if (view.wheel != 0 && over && voices > kPickRows) {
			unsigned last = voices - kPickRows;
			if (view.wheel < 0) s_pickScroll = s_pickScroll < last ? s_pickScroll + 1 : last;
			else if (s_pickScroll) --s_pickScroll;
			//the focused horn stays among the horns shown
			if (s_pick < s_pickScroll) s_pick = s_pickScroll;
			else if (s_pick >= s_pickScroll + kPickRows) s_pick = s_pickScroll + kPickRows - 1;
		}
		for (unsigned shown = 0; shown < kPickRows; ++shown) {
			unsigned slot = s_pickScroll + shown;
			if (slot >= voices) break;
			float y = kPickY + 48 + shown * kPickStep;
			Rect row = canvas.Box(kPickX + 8, y, kPickW - 44, kPickStep - 2);
			if (slot == s_pick) Highlight(draw, canvas, kPickX + 8, y, kPickW - 44, kPickStep - 2);
			else if (Hovered(row)) Filled(draw, row, Hud(0.06f));
			char price[32];
			sprintf_s(price, "%d CAPS", s_hornPrice.caps);
			const char* state = slot == fitted ? "SELECTED" : s_voiceOwned[slot] ? "OWNED"
																				 : price;
			float taken = Text(draw, canvas, GameFonts::kLarge, kPickX + kPickW - 48, y + 7, 18, Hud(0.9f), state, Align::Right);
			float shade = slot == s_pick ? 1.0f : slot == fitted ? 0.85f
																 : 0.6f;
			TextFit(draw, canvas, GameFonts::kGlowLarge, kPickX + 22, y + 3, 23, kPickW - 92 - taken, Hud(shade), KitHorn::Name(slot));
			if (Clicked(row)) {
				s_pick = slot;
				FitHorn(slot);
				Play(Sound::Ok);
			}
		}
		Scrollbar(draw, canvas, kPickX + kPickW - 18, kPickY + 50, kPickStep * kPickRows - 6, s_pickScroll, kPickRows, voices);
	}

	Action Draw(ImDrawList* draw, const Canvas& canvas, const View& view, const char* status)
	{
		if (!Rows()) return Action::None;
		Action result = Action::None;
		//the parts list and the car wait while the horn list is out
		const bool picking = s_picking;
		const auto total = s_basket.total;
		const char* shortage = KitShop::Shortage(total, s_balance);
		char bill[160];
		sprintf_s(bill, "%s    %d CAPS    %d SCRAP METAL    REPAIR %d", s_review ? "CONFIRM" : "TOTAL", total.caps, total.scrap, total.repair);
		const bool overPicker = picking && !PadGlyphs() && canvas.Box(kPickX, kPickY, kPickW, kPickH).Contains(view.mouseX, view.mouseY);
		TextFit(draw, canvas, GameFonts::kGlowLarge, 108, 148, 26, 795, Hud(1), bill);
		sprintf_s(bill, "YOU HAVE    %d CAPS    %d SCRAP METAL    REPAIR %d", s_balance.caps, s_balance.scrap, s_balance.repair);
		TextFit(draw, canvas, GameFonts::kLarge, 921, 152, 20, 575, Hud(0.7f), bill);
		Rule(draw, canvas, 100, 198, 1400);

		char line[96];
		Rect list = canvas.Box(kListX, kListY - 6, kListW + 30, kRowStep * kVisibleRows);
		const unsigned rows = Rows();
		const char* voice = s_voice ? KitHorn::Name(s_voice) : nullptr;
		if (!s_review && !picking && view.wheel != 0 && Hovered(list) && rows > kVisibleRows) {
			unsigned last = rows - kVisibleRows;
			s_scroll = view.wheel < 0 ? (s_scroll < last ? s_scroll + 1 : last) : s_scroll ? s_scroll - 1
																						   : 0;
			//the focused row stays among the rows shown
			if (s_row < s_scroll) s_row = s_scroll;
			else if (s_row >= s_scroll + kVisibleRows) s_row = s_scroll + kVisibleRows - 1;
		}
		for (unsigned shown = 0; shown < kVisibleRows; ++shown) {
			unsigned slot = s_scroll + shown;
			if (slot >= rows) break;
			bool horn = slot == s_count;
			const Option& option = s_options[s_order[horn ? 0 : slot]];
			float y = kListY + shown * kRowStep;
			Rect row = canvas.Box(kListX, y - 6, kListW, kRowStep - 4);
			bool selected = slot == s_row;
			if (shown && (horn || option.kind != s_options[s_order[slot - 1]].kind)) Rule(draw, canvas, kListX, y - 9, kListW, 0.2f);
			if (selected) Highlight(draw, canvas, kListX, y - 6, kListW, kRowStep - 4);
			else if (Hovered(row)) Filled(draw, row, Hud(0.06f));
			bool on = horn ? voice != nullptr : option.fitted;
			const char* state = "FITTED";
			char price[32];
			if (horn) state = voice ? voice : "STANDARD";
			else if (!s_owned[s_order[slot]]) {
				sprintf_s(price, "%s%d CAPS", on ? "+ " : "", s_prices[s_order[slot]].caps);
				state = price;
			} else if (!on) state = "OWNED";
			else if (option.kind == Fitting::Plate && s_plate[0]) state = s_plate;
			float taken = Text(draw, canvas, GameFonts::kLarge, kListX + kListW - 14, y + 4, 20, Hud(on ? 0.9f : 0.35f), state, Align::Right);
			if (horn) strcpy_s(line, "HORN");
			else Label(option, line, sizeof(line));
			float shade = selected ? 1.0f : on ? 0.8f
											   : 0.5f;
			TextFit(draw, canvas, GameFonts::kGlowLarge, kListX + 16, y, 27, kListW - 44 - taken, Hud(shade), line);
			if (Clicked(row) && !picking && !s_review) {
				if (selected) result = Toggle();
				s_row = slot;
				Play(selected ? Sound::Ok : Sound::Focus);
			}
		}
		Scrollbar(draw, canvas, kListX + kListW + 16, kListY - 4, kRowStep * kVisibleRows - 4, s_scroll, kVisibleRows, rows);

		Rect rect = canvas.Box(kViewX, kViewY, kViewW, kViewH);
		bool live = Fade() > 0.95f && Showroom::Draw(draw, rect.x, rect.y, rect.x + rect.w, rect.y + rect.h, s_base);
		if (live && !overPicker) Steer(rect, view);
		else Text(draw, canvas, GameFonts::kLarge, kViewX + kViewW * 0.5f, kViewY + kViewH * 0.5f - 12, 24, Hud(0.4f), "THE CAR IS BEING WHEELED IN", Align::Centre);

		const Option* focused = Focused();
		if (s_review) {
			sprintf_s(line, "BUY AND FIT %u NEW %s?", s_basket.count, s_basket.count == 1 ? "PART" : "PARTS");
			Text(draw, canvas, GameFonts::kGlowLarge, kViewX + 2, 666, 32, Hud(1), shortage ? shortage : total.caps ? line
																													: "APPLY THESE CHANGES?");
			TextFit(draw, canvas, GameFonts::kLarge, kViewX + 4, 708, 22, kViewW, Hud(0.9f), "Refitting is free on this car. Removing parts gives no refund. Destroying the car loses the kit.");
			TextFit(draw, canvas, GameFonts::kLarge, kViewX + 4, 738, 22, kViewW, Hud(0.9f), "Scrapping returns 25% of what you paid for the parts still fitted.");
			Prompt choices[] = {{"a", "ENTER", total.caps ? "BUY AND FIT" : "APPLY", !shortage && !s_refresh}, {"b", "ESC", "BACK"}};
			int clicked = Prompts(draw, canvas, 1496, 796, choices, 2);
			if (clicked == 0) s_confirm = true;
			else if (clicked == 1) Back();
			return result;
		}
		if (focused) {
			auto price = s_prices[s_order[s_row]];
			sprintf_s(line, "%d CAPS    %d SCRAP METAL    REPAIR %d", price.caps, price.scrap, price.repair);
			Text(draw, canvas, GameFonts::kLarge, 1494, 664, 20, Hud(0.85f), s_owned[s_order[s_row]] ? "OWNED   /   FREE REFIT" : line, Align::Right);
			Text(draw, canvas, GameFonts::kLarge, kViewX + 4, 664, 20, Hud(0.6f), kKinds[(unsigned)focused->kind]);
			if (focused->kind == Fitting::Plate && s_plate[0]) sprintf_s(line, "NUMBER PLATE    %s", s_plate);
			else Label(*focused, line, sizeof(line));
			TextFit(draw, canvas, GameFonts::kGlowLarge, kViewX + 2, 688, 38, kViewW, Hud(1), line);
			TextFit(draw, canvas, GameFonts::kLarge, kViewX + 4, 738, 23, kViewW, Hud(0.8f), Effect(*focused));
		} else if (OnHorn()) {
			Text(draw, canvas, GameFonts::kLarge, kViewX + 4, 664, 20, Hud(0.6f), "HORN");
			TextFit(draw, canvas, GameFonts::kGlowLarge, kViewX + 2, 688, 38, kViewW, Hud(1), voice ? voice : "STANDARD HORN");
			TextFit(draw, canvas, GameFonts::kLarge, kViewX + 4, 738, 23, kViewW, Hud(0.8f), "What this car sounds when you hit the horn. Standard is the one it came with.");
		}

		const char* message = s_message ? s_message : shortage ? shortage
			: s_dirty                                          ? "PREVIEW ONLY"
			: status && *status                                ? status
															   : "PREVIEW PARTS FOR FREE";
		TextFit(draw, canvas, GameFonts::kLarge, 108, 800, 20, 290, Hud(0.85f), message);

		if (picking) {
			DrawPicker(draw, canvas, view, overPicker);
			Prompt choices[] = {{"a", "ENTER", "TRY HORN"}, {"b", "ESC", "BACK"}};
			int clicked = Prompts(draw, canvas, 1496, 796, choices, 2);
			if (clicked == 0) FitHorn(s_pick);
			else if (clicked == 1 || (view.mousePressed && !overPicker)) s_picking = false;
			return result;
		}

		Prompt prompts[5];
		UInt32 count = 0;
		bool lettering = focused && focused->kind == Fitting::Plate, honking = OnHorn();
		const char* accept = honking ? "CHOOSE HORN" : lettering ? "LETTER IT"
			: focused && focused->fitted                         ? "TAKE OFF"
																 : "TRY ON";
		prompts[count++] = {"a", "ENTER", accept, focused != nullptr || honking};
		bool weapon = focused && focused->fitted && focused->kind == Fitting::Weapon;
		UInt32 alter = count;
		if (weapon) prompts[count++] = {"x", "T", focused->onBoost ? "FIRE BY BUTTON" : "FIRE WITH BOOST"};
		UInt32 standard = count;
		prompts[count++] = {"y", "R", "STANDARD"};
		prompts[count++] = {"ls", "SPACE", "REVIEW", s_dirty && !s_queued};
		prompts[count++] = {"b", "ESC", s_dirty ? "DISCARD" : "BACK"};
		int clicked = Prompts(draw, canvas, 1496, 796, prompts, count);
		if (clicked == 0) result = Toggle();
		else if (clicked >= 0 && (UInt32)clicked == alter && weapon) Alter();
		else if (clicked >= 0 && (UInt32)clicked == standard) Queue(Ask::Standard, false);
		else if (clicked >= 0 && (UInt32)clicked == standard + 1) s_review = s_refresh = true;
		else if (clicked >= 0 && (UInt32)clicked == standard + 2) result = Action::Close;
		return result;
	}
}
