#include "nvse/GameAPI.h"
#include "RideMixPage.h"
#include "FormName.h"
#include "RideShares.h"
#include "SceneApi.h"
#include "VehicleProfiles.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace Drivables::RideMixPage {
	using namespace NativeUI;
	static unsigned s_selected = 0;
	static int s_drag = -1;
	static bool s_saved = true, s_unsaved = false;
	constexpr unsigned kMaxGroups = 5;
	constexpr float kRowY = 306, kRowStep = 70, kSliderX = 164, kSliderW = 1272;

	static unsigned Groups() { return (unsigned)std::min<size_t>(RideShares::PlayerTable().groups.size(), kMaxGroups); }

	//the groups plus the reset row
	static unsigned Rows() { return Groups() + 1; }

	static RideShares::Rides CurrentRides() { return (RideShares::Rides)RideShares::CurrentRides(); }

	static void Apply(const RideShares::Table& table, bool save)
	{
		if (save) s_saved = RideShares::SetPlayerTable(table);
		else RideShares::SetPlayerTable(table, false);
		s_unsaved = !save;
	}

	static void SavePending()
	{
		if (s_unsaved) Apply(RideShares::PlayerTable(), true);
	}

	static void SetPercent(unsigned group, double percent, bool save)
	{
		const RideShares::Table& table = RideShares::PlayerTable();
		double shipped = RideShares::ShareOf(RideShares::ShippedTable(), table.groups[group].name);
		RideShares::Table next = RideShares::WithPercent(table, group, percent, CurrentRides(), shipped > 0 ? shipped : 1);
		if (RideShares::Format(next) != RideShares::Format(table)) Apply(next, save);
	}

	static void Toggle(unsigned group)
	{
		const RideShares::Table& table = RideShares::PlayerTable();
		RideShares::Rides rides = CurrentRides();
		if (RideShares::Percent(table, group, rides) > 0) return SetPercent(group, 0, true);
		const RideShares::Table& shipped = RideShares::ShippedTable();
		double percent = 0;
		for (size_t i = 0; i < shipped.groups.size(); ++i)
			if (RideShares::SameName(shipped.groups[i].name, table.groups[group].name)) percent = RideShares::Percent(shipped, i, rides);
		SetPercent(group, percent > 1 ? percent : 1, true);
	}

	static void Change(int step)
	{
		if (s_selected >= Groups()) {
			if (!step) Apply(RideShares::ShippedTable(), true);
			return;
		}
		if (!step) return Toggle(s_selected);
		double percent = std::round(RideShares::Percent(RideShares::PlayerTable(), s_selected, CurrentRides()));
		SetPercent(s_selected, percent + step, true);
	}

	void Reset()
	{
		SavePending();
		s_selected = 0;
		s_drag = -1;
	}

	void Input(int vertical, int horizontal, bool activate)
	{
		if (s_drag < 0) SavePending();
		unsigned rows = Rows();
		if (s_selected >= rows) s_selected = 0;
		if (vertical) s_selected = (s_selected + (vertical > 0 ? 1 : rows - 1)) % rows;
		if (horizontal) Change(horizontal > 0 ? 1 : -1);
		else if (activate) Change(0);
	}

	const char* ActionLabel() { return s_selected < Groups() ? "OFF / ON" : "RESET"; }

	static std::string Members(const std::string& group)
	{
		std::string out;
		for (const VehicleProfiles::Entry& entry : VehicleProfiles::Entries()) {
			if (!RideShares::SameName(entry.cfg.trafficGroup, group)) continue;
			const char* name = FormFullName(LookupForm(entry.formID));
			if (!name || !*name || out.find(name) != std::string::npos) continue;
			if (!out.empty()) out += ", ";
			out += name;
		}
		return out;
	}

	void Draw(ImDrawList* draw, const Canvas& canvas)
	{
		const RideShares::Table& table = RideShares::PlayerTable();
		RideShares::Rides rides = CurrentRides();
		const Pointer& pointer = CurrentPointer();
		unsigned groups = Groups(), rows = Rows();
		if (s_selected >= rows) s_selected = 0;
		if (s_drag >= 0 && !pointer.down) {
			s_drag = -1;
			SavePending();
		}
		Text(draw, canvas, GameFonts::kGlowLarge, 116, 220, 38, Hud(1), "RIDE MIX");
		Text(draw, canvas, GameFonts::kLarge, 116, 264, 23, Hud(0.7f),
			"Each slider is that ride's share of the riders on the roads. Raising one makes the others rarer.");
		for (unsigned i = 0; i < rows; ++i) {
			float y = kRowY + i * kRowStep;
			bool group = i < groups, selected = s_selected == i;
			float height = group ? kRowStep - 4 : 46;
			Rect row = canvas.Box(100, y, 1400, height);
			if (selected) Highlight(draw, canvas, 100, y, 1400, height);
			else if (Hovered(row)) MenuDraw::Filled(draw, row, Hud(0.06f));
			if (!group) {
				Text(draw, canvas, GameFonts::kLarge, 120, y + 10, 26, Hud(selected ? 1 : 0.75f), "Reset to the default mix");
				if (Clicked(row)) {
					s_selected = i;
					Change(0);
				}
				continue;
			}
			const std::string& name = table.groups[i].name;
			bool included = RideShares::Included(name, rides);
			double percent = RideShares::Percent(table, i, rides);
			bool on = percent > 0;
			float nameWidth = Text(draw, canvas, GameFonts::kLarge, 120, y + 4, 26, Hud(selected ? 1 : on ? 0.85f
																										  : 0.5f),
				name.c_str());
			std::string members = Members(name);
			if (!members.empty() && members != name)
				TextFit(draw, canvas, GameFonts::kLarge, 120 + nameWidth + 18, y + 10, 19, 1180 - nameWidth, Hud(on ? 0.55f : 0.35f), members.c_str());
			char value[32];
			if (!included) sprintf_s(value, "FILTERED");
			else if (!on) sprintf_s(value, "OFF");
			else if (percent < 0.5) sprintf_s(value, "<1%%");
			else sprintf_s(value, "%.0f%%", percent);
			Text(draw, canvas, GameFonts::kGlowLarge, 1480, y + 2, 28, Hud(on ? 1 : 0.45f), value, Align::Right);
			float sliderY = y + 36;
			Slider(draw, canvas, kSliderX, sliderY, kSliderW, (float)(percent / 100), selected && included);
			if (!included) continue;
			int step = SliderArrows(draw, canvas, kSliderX, sliderY, kSliderW, selected);
			if (step) {
				s_selected = i;
				Change(step);
				continue;
			}
			Rect bar = canvas.Box(kSliderX, sliderY - 8, kSliderW, 40);
			if (Clicked(bar)) {
				s_selected = i;
				s_drag = (int)i;
			} else if (Clicked(row)) s_selected = i;
			if (s_drag == (int)i) {
				double target = std::round(std::clamp((pointer.x - bar.x) / bar.w, 0.0f, 1.0f) * 100);
				if (target != std::round(percent)) SetPercent(i, target, false);
			}
		}
		float below = kRowY + groups * kRowStep + 46;
		Rule(draw, canvas, 100, below + 10, 1400, 0.35f);
		std::string note;
		if (s_selected < groups) {
			note = PadGlyphs() ? "Left and right change it by 1%." : "Left and right, or drag the slider, change it by 1%.";
			note += " Enter turns it off or back on, a ride turned off appears nowhere, gang riders and journeys included.";
		} else note = "Puts every ride back to the share the mod ships with.";
		if (rides != RideShares::kRidesAll)
			note += rides == RideShares::kRidesHorses ? " Traffic rides is set to HORSES, so only horses ride." : " Traffic rides is set to NO HORSES, so horses stay off.";
		if (RideShares::WorldTableActive()) note += " This worldspace has its own mix, your changes carry over to it.";
		TextWrapped(draw, canvas, GameFonts::kLarge, 116, below + 26, 22, 27, 1360, Hud(0.75f), note.c_str());
		if (!s_saved) TextFit(draw, canvas, GameFonts::kLarge, 116, 800, 20, 900, Hud(0.9f), "Could not save the mix, it holds for this session. See new_vegas_drivables.log.");
	}
}
