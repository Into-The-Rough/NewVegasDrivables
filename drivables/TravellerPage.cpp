#include "nvse/GameAPI.h"
#include "TravellerPage.h"
#include "TravellerSettings.h"
#include "Traffic.h"
#include <cstdio>

namespace Drivables::TravellerPage
{
	using namespace NativeUI;
	static unsigned s_selected = 0;
	static bool s_tld = false, s_available = false;
	constexpr unsigned kRows = 5;
	constexpr float kRowY = 316, kRowStep = 56;

	void SetStatus(bool tldDetected, bool sourceAvailable)
	{
		s_tld = tldDetected;
		s_available = sourceAvailable;
	}

	void Reset() { s_selected = 0; }

	static void Change(int step)
	{
		auto values = TravellerSettings::Requested();
		switch (s_selected) {
		case 0: values.enabled = !values.enabled; break;
		case 1: values.civilian = !values.civilian; break;
		case 2: values.ncr = !values.ncr; break;
		case 3: values.legion = !values.legion; break;
		case 4: values.chance += (float)step; break;
		}
		TravellerSettings::Queue(values);
	}

	void Input(int vertical, int horizontal, bool activate)
	{
		if (vertical) s_selected = (s_selected + (vertical > 0 ? 1 : kRows - 1)) % kRows;
		if (horizontal) Change(horizontal > 0 ? 1 : -1);
		else if (activate) Change(5);
	}

	void Draw(ImDrawList* draw, const Canvas& canvas)
	{
		Text(draw, canvas, GameFonts::kGlowLarge, 116, 220, 38, Hud(1), "TRAVELLING RIDERS");
		Text(draw, canvas, GameFonts::kLarge, 116, 270, 23, Hud(0.7f),
			s_tld ? "The Living Desert: detected" : "The Living Desert: not detected");
		const char* labels[] = {"Mounted travellers", "Civilian horses", "NCR horses", "Legion horses", "Chance per group"};
		auto values = TravellerSettings::Requested();
		bool toggles[] = { values.enabled, values.civilian, values.ncr, values.legion };
		for (unsigned i = 0; i < kRows; ++i) {
			float y = kRowY + i * kRowStep;
			Rect row = canvas.Box(100, y, 1400, 56);
			bool selected = s_selected == i;
			if (selected) Highlight(draw, canvas, 100, y, 1400, 56);
			else if (Hovered(row)) MenuDraw::Filled(draw, row, Hud(0.06f));
			Text(draw, canvas, GameFonts::kLarge, 120, y + 15, 26, Hud(selected ? 1 : 0.75f), labels[i]);
			char value[32];
			if (i == 4) sprintf_s(value, "%g%%", values.chance);
			else sprintf_s(value, "%s", toggles[i] ? "ON" : "OFF");
			Text(draw, canvas, GameFonts::kGlowLarge, 1376, y + 13, 28, Hud(1), value, Align::Centre);
			int step = SliderArrows(draw, canvas, 1320, y + 18, 112, selected);
			if (step) { s_selected = i; Change(step); }
			else if (Clicked(row)) { s_selected = i; Change(5); }
		}
		constexpr float kBelow = kRowY + kRows * kRowStep;
		Rule(draw, canvas, 100, kBelow + 12, 1400, 0.35f);
		const char* status = !Traffic::Enabled() ? "Road traffic is off, which keeps mounted travellers away too."
			: !values.enabled                    ? "Off. Current riders will return to walking when it is safe."
			: !s_available                       ? "Waiting for a mod or faction listed in DrivablesTraffic.ini."
												 : "On. Some travelling groups will have a horse. Most people still walk.";
		TextWrapped(draw, canvas, GameFonts::kLarge, 116, kBelow + 36, 23, 29, 1360, Hud(0.75f), status);
		Text(draw, canvas, GameFonts::kLarge, 116, kBelow + 94, 21, Hud(0.6f),
			TravellerSettings::Pending()     ? "Applying changes..."
				: TravellerSettings::Saved() ? "Settings saved."
											 : "Changes work for this session, but could not be saved. See new_vegas_drivables.log.");
		Text(draw, canvas, GameFonts::kLarge, 116, kBelow + 144, 21, Hud(0.6f), PadGlyphs() ? "D-pad: select / change" : "Arrow keys: select / change");
		Prompt prompts[] = { { "a", "ENTER", "TOGGLE / +5%" } };
		if (Prompts(draw, canvas, 1496, kBelow + 144, prompts, 1) == 0) Change(5);
	}
}
