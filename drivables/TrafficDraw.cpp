#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "drivables/TrafficDraw.h"
#include "drivables/Log.h"
#include "drivables/MenuDraw.h"
#include "drivables/RideDetour.h"
#include "drivables/SceneApi.h"
#include "drivables/TextStack.h"
#include "drivables/ThermalView.h"
#include "src/LaneRoad.h"
#include <cmath>
#include <cstdarg>
#include <cstdio>

namespace Drivables::TrafficDraw {
	constexpr unsigned kRides = 24, kLines = 160, kMarks = 8, kText = 160, kName = 40;
	//overlay frames a picture is kept without its ride sending another
	constexpr unsigned kKeep = 90;
	//the road's centre line is drawn in legs this long, a way round's label stands this far over its first point
	constexpr float kLeg = 100, kOver = 160;
	//lines of text nearer than this down and across the screen would overlap
	constexpr float kTextRow = 18, kTextSpan = 900;

	struct Segment {
		float a[3], b[3];
		Tone tone;
	};

	struct Label {
		float at[3];
		Tone tone;
		char text[kName];
	};

	struct Picture {
		unsigned vehicle = 0, stamp = 0, lines = 0, marks = 0;
		Segment line[kLines];
		Label mark[kMarks];
		float sayAt[3] = {};
		char say[kText] = "";
	};

	static Picture s_pictures[kRides];
	static Picture* s_current = nullptr;
	static unsigned s_frame = 0;
	static bool s_enabled = false;
	static unsigned s_shown = 0;

	bool Enabled() { return s_enabled; }

	void Enable(bool on)
	{
		if (!on) Reset();
		s_enabled = on;
	}

	void Reset()
	{
		for (Picture& p : s_pictures) p.vehicle = p.lines = p.marks = 0;
		s_current = nullptr;
	}

	void Begin(unsigned vehicle)
	{
		s_current = nullptr;
		if (!s_enabled || !vehicle) return;
		Picture* oldest = s_pictures;
		for (Picture& p : s_pictures) {
			if (p.vehicle == vehicle) {
				oldest = &p;
				break;
			}
			if (!p.vehicle || s_frame - p.stamp > s_frame - oldest->stamp) oldest = &p;
		}
		s_current = oldest;
		s_current->vehicle = vehicle;
		s_current->stamp = s_frame;
		s_current->lines = s_current->marks = 0;
		s_current->say[0] = 0;
	}

	void Line(At a, At b, Tone tone)
	{
		if (!s_current || s_current->lines >= kLines) return;
		s_current->line[s_current->lines++] = {{a.x, a.y, a.z}, {b.x, b.y, b.z}, tone};
	}

	void Mark(At at, Tone tone, const char* text)
	{
		if (!s_current || s_current->marks >= kMarks) return;
		Label& label = s_current->mark[s_current->marks++];
		label = {{at.x, at.y, at.z}, tone, ""};
		snprintf(label.text, sizeof label.text, "%s", text ? text : "");
	}

	void Blocker(At at, unsigned ref)
	{
		if (!s_current || !ref) return;
		TESForm* form = LookupForm(ref);
		TESForm* base = form && form->GetIsReference() ? static_cast<TESObjectREFR*>(form)->baseForm : nullptr;
		const char* name = base ? base->GetEditorID() : nullptr;
		char text[kName];
		if (name && *name) snprintf(text, sizeof text, "%s", name);
		else snprintf(text, sizeof text, "%08X", ref);
		Mark(at, Tone::Blocked, text);
	}

	void Say(At at, const char* format, ...)
	{
		if (!s_current) return;
		s_current->sayAt[0] = at.x;
		s_current->sayAt[1] = at.y;
		s_current->sayAt[2] = at.z;
		va_list args;
		va_start(args, format);
		vsnprintf(s_current->say, sizeof s_current->say, format, args);
		va_end(args);
	}

	void Centre(const Lanes::Road& road, unsigned char direction, float own, float behind, float ahead)
	{
		if (!s_current || !road.ready) return;
		float from = (std::max)(0.0f, own - behind);
		const float to = (std::min)(road.length, own + ahead);
		Lanes::Point last = Lanes::Place(road, Lanes::Forward(road, direction, from), 0);
		while (from < to) {
			from = (std::min)(to, from + kLeg);
			const Lanes::Point next = Lanes::Place(road, Lanes::Forward(road, direction, from), 0);
			Line(last, next, Tone::Road);
			last = next;
		}
	}

	static ImU32 Colour(Tone tone)
	{
		switch (tone) {
			case Tone::Road: return IM_COL32(150, 150, 150, 150);
			case Tone::Aim: return IM_COL32(255, 220, 60, 255);
			case Tone::Chosen: return IM_COL32(70, 170, 255, 255);
			case Tone::Clear: return IM_COL32(70, 220, 110, 170);
			case Tone::Blocked: return IM_COL32(255, 70, 60, 230);
			case Tone::Untried: return IM_COL32(200, 200, 200, 70);
			default: return IM_COL32(255, 140, 230, 255);
		}
	}

	static bool Screen(const float* world, const ImVec2& display, ImVec2& out)
	{
		float x = 0, y = 0;
		if (!ThermalView::WorldToScreen(NiVector3(world[0], world[1], world[2]), &x, &y)) return false;
		out = ImVec2(x * display.x, y * display.y);
		return true;
	}

	static void Strip(ImDrawList* draw, const ImVec2& display, const float* a, const float* b, Tone tone)
	{
		ImVec2 from, to;
		if (!Screen(a, display, from) || !Screen(b, display, to)) return;
		++s_shown;
		draw->AddLine(from, to, Colour(tone), tone == Tone::Chosen || tone == Tone::Way ? 3.0f : tone == Tone::Road ? 1.0f
																													: 2.0f);
	}

	static void Text(ImDrawList* draw, const ImVec2& at, ImU32 colour, const char* text)
	{
		if (!text || !*text) return;
		draw->AddText(ImVec2(at.x + 1, at.y + 1), IM_COL32(0, 0, 0, 220), text);
		draw->AddText(at, colour, text);
	}

	void Draw(ImDrawList* draw, const ImVec2& display)
	{
		++s_frame;
		if (!s_enabled || !draw) return;
		if (s_frame % 300 == 0) {
			unsigned pictures = 0, lines = 0;
			for (const Picture& p : s_pictures)
				if (p.vehicle) {
					++pictures;
					lines += p.lines;
				}
			Log("traffic draw: %u pictures holding %u lines, %u lines put on screen over 300 frames, display %.0f by %.0f", pictures, lines, s_shown, display.x, display.y);
			s_shown = 0;
		}
		TextStack::Line lines[kRides];
		unsigned said = 0;
		for (Picture& p : s_pictures) {
			if (!p.vehicle) continue;
			if (s_frame - p.stamp > kKeep) {
				p.vehicle = 0;
				continue;
			}
			for (unsigned i = 0; i < p.lines; ++i) Strip(draw, display, p.line[i].a, p.line[i].b, p.line[i].tone);
			for (unsigned i = 0; i < p.marks; ++i) {
				ImVec2 at;
				if (!Screen(p.mark[i].at, display, at)) continue;
				draw->AddCircleFilled(at, 6, Colour(p.mark[i].tone));
				Text(draw, ImVec2(at.x + 9, at.y - 8), Colour(p.mark[i].tone), p.mark[i].text);
			}
			ImVec2 at;
			if (!p.say[0] || !Screen(p.sayAt, display, at)) continue;
			at.x -= 60;
			at.y = TextStack::Under(at.x, at.y, lines, said, kTextRow, kTextSpan);
			if (said < kRides) lines[said++] = {at.x, at.y};
			Text(draw, at, IM_COL32(255, 255, 255, 255), p.say);
		}
		//every way round the planner has a ride on, whoever asked for it
		const RideDetour::Detour* ways[RideDetour::kSlots];
		const unsigned count = RideDetour::Ways(ways, RideDetour::kSlots);
		for (unsigned w = 0; w < count; ++w) {
			const auto& nodes = ways[w]->route.nodes;
			for (size_t i = 0; i + 1 < nodes.size(); ++i) {
				const float a[3] = {nodes[i].point.x, nodes[i].point.y, nodes[i].point.z}, b[3] = {nodes[i + 1].point.x, nodes[i + 1].point.y, nodes[i + 1].point.z};
				Strip(draw, display, a, b, Tone::Way);
			}
			if (nodes.empty()) continue;
			const float over[3] = {nodes[0].point.x, nodes[0].point.y, nodes[0].point.z + kOver};
			char text[kName];
			snprintf(text, sizeof text, "%08X way round%s", ways[w]->vehicle, ways[w]->backing ? ", backing" : "");
			ImVec2 at;
			if (Screen(over, display, at)) Text(draw, at, Colour(Tone::Way), text);
		}
	}
}
