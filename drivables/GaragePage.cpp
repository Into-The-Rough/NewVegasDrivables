#include "nvse/GameAPI.h"
#include "GaragePage.h"
#include "Config.h"
#include "DashboardPolicy.h"
#include "Records.h"
#include "RideControls.h"
#include "Showroom.h"

#include <cstdio>
#include <cstring>

namespace Drivables::GaragePage
{
	using namespace NativeUI;
	using MenuDraw::Color;
	using MenuDraw::Filled;

	constexpr float kListX = 100, kListW = 440, kListY = 216, kRowStep = 44;
	constexpr float kHeroX = 590, kHeroY = 210, kHeroW = 910, kHeroH = 392;
	constexpr float kEdgeFade = 80;
	constexpr float kSearchX = 1180, kSearchY = 139, kSearchW = 310, kSearchH = 42;
	//background\large.dds is near black under the frame
	constexpr UInt8 kPanelShade = 9;

	static void Upper(char* out, size_t size, const char* text)
	{
		strncpy_s(out, size, text ? text : "", _TRUNCATE);
		for (char* c = out; *c; c++) if (*c >= 'a' && *c <= 'z') *c -= 32;
	}

	//the horse note ends in a link to the stable page
	static bool StableNote(ImDrawList* draw, const Canvas& canvas)
	{
		constexpr float kSize = 24;
		const char* lead = "YOUR MOUNTS ARE IN THE ";
		const char* link = "STABLE";
		float a = TextWidth(GameFonts::kLarge, kSize, lead), b = TextWidth(GameFonts::kLarge, kSize, link);
		float x = kHeroX + (kHeroW - a - b) * 0.5f, y = kHeroY + kHeroH * 0.5f - 12;
		Text(draw, canvas, GameFonts::kLarge, x, y, kSize, Hud(0.4f), lead);
		Rect hit = canvas.Box(x + a - 6, y - 8, b + 12, kSize + 16);
		bool hover = Hovered(hit);
		Text(draw, canvas, GameFonts::kLarge, x + a, y, kSize, Hud(hover ? 1.0f : 0.75f), link);
		Rule(draw, canvas, x + a, y + kSize + 3, b, hover ? 0.9f : 0.45f);
		return Clicked(hit);
	}

	static void Hero(ImDrawList* draw, const Canvas& canvas, const Ride& ride, bool& live, bool& stable)
	{
		Rect hero = canvas.Box(kHeroX, kHeroY, kHeroW, kHeroH);
		bool renderable = ride.config && !ride.config->livingMount;
		bool settled = Fade() > 0.95f;
		live = renderable && settled
			&& Showroom::Draw(draw, hero.x, hero.y, hero.x + hero.w, hero.y + hero.h, ride.formID);
		if (!live && (!renderable || settled)) {
			if (ride.config && ride.config->livingMount) { stable = StableNote(draw, canvas); return; }
			Text(draw, canvas, GameFonts::kLarge, kHeroX + kHeroW * 0.5f, kHeroY + kHeroH * 0.5f - 12, 24, Hud(0.4f),
				"NO PREVIEW FOR THIS RIDE", Align::Centre);
			return;
		}
		if (!live) return;
		//feather the render into the panel, drawn after the render callback so it lands on top
		ImU32 solid = Color(kPanelShade, kPanelShade, kPanelShade, (UInt8)(255 * Fade())), clear = Color(kPanelShade, kPanelShade, kPanelShade, 0);
		float e = kEdgeFade * canvas.scale;
		draw->AddRectFilledMultiColor(ImVec2(hero.x, hero.y), ImVec2(hero.x + e, hero.y + hero.h), solid, clear, clear, solid);
		draw->AddRectFilledMultiColor(ImVec2(hero.x + hero.w - e, hero.y), ImVec2(hero.x + hero.w, hero.y + hero.h), clear, solid, solid, clear);
		draw->AddRectFilledMultiColor(ImVec2(hero.x, hero.y), ImVec2(hero.x + hero.w, hero.y + e * 0.6f), solid, solid, clear, clear);
		draw->AddRectFilledMultiColor(ImVec2(hero.x, hero.y + hero.h - e * 0.6f), ImVec2(hero.x + hero.w, hero.y + hero.h), clear, clear, solid, solid);
	}

	static void Stats(ImDrawList* draw, const Canvas& canvas, const Ride& ride, UInt32 units)
	{
		if (!ride.config) return;
		const Config& config = *ride.config;
		char values[4][32];
		const char* labels[4];
		UInt32 count = 0;
		if (!config.livingMount) {
			labels[count] = "MASS";
			sprintf_s(values[count++], "%.0f KG", config.mass);
		}
		labels[count] = "TOP SPEED";
		sprintf_s(values[count++], "%.0f %s", DashboardPolicy::DisplaySpeed(config.topSpeed, units),
			DashboardPolicy::Units(units) == DashboardPolicy::kKmh ? "KM/H" : "MPH");
		labels[count] = "SEATS";
		sprintf_s(values[count++], "%u", 1 + config.numCompanions);
		float best = Records::VehicleBest(ride.formID);
		if (best > 0) {
			labels[count] = "YOUR BEST";
			RecordsPolicy::Format(RecordsPolicy::Stat::TopSpeed, best, Records::Imperial(),
				RideControls::RideFor(config), values[count], sizeof(values[count]));
			Upper(values[count], sizeof(values[count]), values[count]);
			count++;
		}
		float gap = 10, width = (kHeroW - gap * 3) / 4;
		for (UInt32 i = 0; i < count; i++) {
			float x = kHeroX + i * (width + gap), y = 732;
			Filled(draw, canvas.Box(x, y, width, 44), Hud(0.08f));
			Filled(draw, canvas.Box(x, y, width, 2), Hud(0.45f));
			Text(draw, canvas, GameFonts::kLarge, x + 10, y + 11, 19, Hud(0.6f), labels[i]);
			TextFit(draw, canvas, GameFonts::kGlowLarge, x + width - 10, y + 8, 25, width - 20
				- TextWidth(GameFonts::kLarge, 19, labels[i]) - 12, Hud(1), values[i], Align::Right);
		}
	}

	static void Search(ImDrawList* draw, const Canvas& canvas, const Model& model, bool searching, Result& result)
	{
		Rect box = canvas.Box(kSearchX, kSearchY, kSearchW, kSearchH);
		if (model.searchFocused) Highlight(draw, canvas, kSearchX, kSearchY, kSearchW, kSearchH);
		else MenuDraw::Outline(draw, box, Hud(Hovered(box) ? 0.75f : 0.4f), 0, canvas.scale);
		float textX = kSearchX + 12, textY = kSearchY + 9;
		float caret = textX;
		bool clearHit = false;
		if (searching) {
			caret += TextFit(draw, canvas, GameFonts::kGlowLarge, textX, textY, 24, kSearchW - 60, Hud(1), model.search) + 2;
			Rect clear = canvas.Box(kSearchX + kSearchW - 36, kSearchY + 7, 28, 28);
			ImU32 mark = Hud(Hovered(clear) ? 1.0f : 0.6f);
			draw->AddLine(canvas.Point(kSearchX + kSearchW - 29, kSearchY + 14), canvas.Point(kSearchX + kSearchW - 15, kSearchY + 28), mark, 2 * canvas.scale);
			draw->AddLine(canvas.Point(kSearchX + kSearchW - 15, kSearchY + 14), canvas.Point(kSearchX + kSearchW - 29, kSearchY + 28), mark, 2 * canvas.scale);
			clearHit = Clicked(clear);
			if (clearHit) result = { Action::ClearSearch, 0 };
		}
		else {
			if (!model.searchFocused) Text(draw, canvas, GameFonts::kLarge, textX, textY + 1, 21, Hud(0.45f), "SEARCH");
			if (!PadGlyphs()) KeyCap(draw, canvas, kSearchX + kSearchW - 40, kSearchY + 7, 28, 18, "/", model.searchFocused ? 1.0f : 0.6f);
		}
		if (model.searchFocused && (GetTickCount() / 500) % 2)
			MenuDraw::Filled(draw, canvas.Box(caret, kSearchY + 9, 2.5f, 24), Hud(1));
		if (!clearHit && !model.searchFocused && Clicked(box)) result = { Action::FocusSearch, 0 };
	}

	Result Draw(ImDrawList* draw, const Canvas& canvas, const Model& model, float wheel)
	{
		Result result;
		bool searching = model.search && model.search[0];
		int family = Tabs(draw, canvas, GameFonts::kLarge, 116, 148, 23, kSearchX - 30, model.families, model.familyCount,
			searching ? model.familyCount : model.family);
		if (family >= 0) result = { Action::Family, (UInt32)family };
		Search(draw, canvas, model, searching, result);
		Rule(draw, canvas, 100, 198, 1400);

		Rect list = canvas.Box(kListX, kListY, kListW + 30, kRowStep * kVisibleRows);
		if (wheel != 0 && Hovered(list) && model.count > kVisibleRows)
			result = { Action::Scroll, wheel < 0 ? model.scroll + 1 : model.scroll ? model.scroll - 1 : 0 };
		for (UInt32 slot = 0; slot < kVisibleRows; slot++) {
			UInt32 index = model.scroll + slot;
			if (index >= model.count) break;
			float y = kListY + slot * kRowStep;
			Rect row = canvas.Box(kListX, y - 6, kListW, kRowStep - 4);
			bool selected = index == model.selected;
			if (selected) Highlight(draw, canvas, kListX, y - 6, kListW, kRowStep - 4);
			else if (Hovered(row)) Filled(draw, row, Hud(0.06f));
			TextFit(draw, canvas, GameFonts::kGlowLarge, kListX + 16, y, 27, kListW - 28,
				Hud(selected ? 1.0f : 0.68f), model.rides[index].name);
			if (Clicked(row)) {
				bool spawn = selected && model.canSpawn && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
				result = { spawn ? Action::Spawn : Action::Select, index };
			}
		}
		Scrollbar(draw, canvas, kListX + kListW + 16, kListY - 4, kRowStep * kVisibleRows - 4,
			model.scroll, kVisibleRows, model.count);

		Prompt recovery = { "back", "R", "RECOVER CURRENT RIDE", model.canRecover };
		if (Prompts(draw, canvas, kListX + kListW, 752, &recovery, 1) == 0) result = { Action::Recover, 0 };

		if (model.selected < model.count) {
			const Ride& ride = model.rides[model.selected];
			bool live = false, stable = false;
			Hero(draw, canvas, ride, live, stable);
			if (live && Clicked(canvas.Box(kHeroX, kHeroY, kHeroW, kHeroH))) result = { Action::Showroom, 0 };
			if (stable) result = { Action::Stable, 0 };
			if (ride.config) {
				char line[128];
				Upper(line, sizeof(line), ride.config->rideClass[0] ? ride.config->rideClass
					: RideControls::kRideLabels[(unsigned)RideControls::RideFor(*ride.config)]);
				Text(draw, canvas, GameFonts::kLarge, kHeroX + 4, 612, 20, Hud(0.6f), line);
				Upper(line, sizeof(line), ride.name);
				TextFit(draw, canvas, GameFonts::kGlowLarge, kHeroX + 2, 636, 40, kHeroW, Hud(1), line);
				if (ride.config->tagline[0])
					TextFit(draw, canvas, GameFonts::kLarge, kHeroX + 4, 686, 23, kHeroW, Hud(0.8f), ride.config->tagline);
				Stats(draw, canvas, ride, model.speedUnits);
			}

			char range[64];
			if (model.status && *model.status) TextFit(draw, canvas, GameFonts::kLarge, 116, 800, 20, 520, Hud(0.85f), model.status);
			else if (searching) {
				sprintf_s(range, "%u %s", model.count, model.count == 1 ? "MATCH" : "MATCHES");
				Text(draw, canvas, GameFonts::kLarge, 116, 800, 20, Hud(0.5f), range);
			}
			else {
				sprintf_s(range, "%s  %u OF %u", model.familyCount ? model.families[model.family] : "", model.count, model.totalRides);
				Text(draw, canvas, GameFonts::kLarge, 116, 800, 20, Hud(0.5f), range);
			}

			Prompt prompts[6];
			UInt32 count = 0;
			Action actions[6];
			prompts[count] = { "a", "ENTER", model.spawnLabel, model.canSpawn };
			actions[count++] = Action::Spawn;
			prompts[count] = { "x", "T", "TUNING" };
			actions[count++] = Action::Tuning;
			prompts[count] = { "y", "V", "SHOWROOM", live };
			actions[count++] = Action::Showroom;
			if (model.canKit) {
				prompts[count] = {"ls", "C", "CUSTOMISE"};
				actions[count++] = Action::Kit;
			}
			if (model.canManage) {
				prompts[count] = {"rs", "G", "MANAGE"};
				actions[count++] = Action::Manage;
			}
			prompts[count] = { "b", "ESC", "CLOSE" };
			actions[count++] = Action::Close;
			int clicked = Prompts(draw, canvas, 1496, 796, prompts, count);
			if (clicked >= 0) result = { actions[clicked], 0 };
		}
		else Text(draw, canvas, GameFonts::kLarge, kListX + 16, kListY, 24, Hud(0.5f), searching ? "NO MATCHES" : "NOTHING HERE YET");
		return result;
	}
}
