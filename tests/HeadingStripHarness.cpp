#include "../drivables/HeadingStripPolicy.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>

using namespace HeadingStrip;

static int failures = 0;

static void Check(bool ok, const char* name)
{
	printf("%s %s\n", ok ? "PASS" : "FAIL", name);
	if (!ok) failures++;
}

static bool Near(float a, float b, float tolerance = 0.01f) { return std::fabs(a - b) <= tolerance; }

static const Mark* FindLabel(const View& view, const char* text)
{
	for (unsigned i = 0; i < kLabels; i++)
		if (view.label[i].alpha > 0 && !std::strcmp(LabelText(view.label[i].label), text)) return &view.label[i];
	return nullptr;
}

static unsigned Visible(const Mark* marks, unsigned count)
{
	unsigned visible = 0;
	for (unsigned i = 0; i < count; i++) visible += marks[i].alpha > 0;
	return visible;
}

int main()
{
	const float scale = kWidth / kSpanDegrees, deg = kPi / 180.0f;
	{
		View north = Layout(Degrees(0));
		const Mark* n = FindLabel(north, "N");
		const Mark* ne = FindLabel(north, "NE");
		const Mark* nw = FindLabel(north, "NW");
		Check(n && Near(n->x, kWidth * 0.5f) && n->alpha == 1, "north heading puts N on the centre line");
		Check(ne && nw && Near(ne->x, kWidth * 0.5f + 45 * scale) && Near(nw->x, kWidth * 0.5f - 45 * scale),
			"NE sits right and NW left of north");
		Check(!FindLabel(north, "E") && !FindLabel(north, "W"), "east and west fall outside a 120 degree window");
		Check(Visible(north.tick, kTicks) == 7 && Visible(north.label, kLabels) == 3,
			"seven ticks and three letters show at a cardinal, the window edges fade to nothing");
	}
	{
		View east = Layout(Degrees(90 * deg));
		const Mark* e = FindLabel(east, "E");
		Check(e && Near(e->x, kWidth * 0.5f), "a quarter turn clockwise reads east");
		View west = Layout(Degrees(-90 * deg));
		const Mark* w = FindLabel(west, "W");
		Check(w && Near(w->x, kWidth * 0.5f), "negative radians wrap to west");
	}
	{
		View view = Layout(Degrees(350 * deg));
		const Mark* n = FindLabel(view, "N");
		Check(n && Near(n->x, kWidth * 0.5f + 10 * scale, 0.7f), "north scrolls in from the right across the wrap");
		Check(Near(Degrees(359.99f * deg), 0) && Degrees(720.5f * deg) >= 0 && Degrees(720.5f * deg) < 360,
			"degrees stay inside one turn");
	}
	{
		bool ordered = true, bounded = true, majors = true;
		for (float heading = 0; heading < 360; heading += 0.75f) {
			View view = Layout(heading);
			for (unsigned i = 0; i < kTicks; i++) {
				const Mark& tick = view.tick[i];
				if (tick.alpha <= 0) continue;
				if (tick.x < 0 || tick.x > kWidth) bounded = false;
				if (i && view.tick[i - 1].alpha > 0 && view.tick[i - 1].x >= tick.x) ordered = false;
			}
			for (unsigned i = 0; i < kLabels; i++)
				if (view.label[i].alpha > 0 && !view.label[i].major) majors = false;
		}
		Check(ordered && bounded && majors, "every heading keeps marks ordered, inside the strip and letters on major ticks");
	}
	{
		Check(Near(EdgeAlpha(0), 1) && Near(EdgeAlpha(kSpanDegrees * 0.5f), 0)
			&& Near(EdgeAlpha(kSpanDegrees * 0.5f - kFadeDegrees * 0.5f), 0.5f), "marks fade over the last stretch to each edge");
		View broken = Layout(Degrees(NAN));
		Check(Visible(broken.tick, kTicks) == 0 && Visible(broken.label, kLabels) == 0, "a non-finite heading draws nothing");
	}
	{
		std::ifstream file("mod/menus/prefabs/Drivables/DrivablesHeadingStrip.xml");
		std::stringstream text;
		text << file.rdbuf();
		std::string xml = text.str();
		unsigned ticks = 0, labels = 0;
		for (unsigned i = 0; i < 16; i++) {
			ticks += xml.find("name=\"hdgTick" + std::to_string(i) + "\"") != std::string::npos;
			labels += xml.find("name=\"hdgLabel" + std::to_string(i) + "\"") != std::string::npos;
		}
		char width[32];
		std::snprintf(width, sizeof(width), "<width>%.0f</width>", kWidth);
		Check(!xml.empty() && ticks == kTicks && labels == kLabels && xml.find(width) != std::string::npos,
			"the prefab carries one tile per policy slot at the policy width");
	}
	printf("%d failure(s)\n", failures);
	return failures ? 1 : 0;
}
