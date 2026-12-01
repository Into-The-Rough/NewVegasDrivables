#include "nvse/GameAPI.h"
#include "RecordsView.h"
#include "NativeUI.h"
#include "Records.h"

#include <cstring>

namespace Drivables::RecordsView
{
	using namespace NativeUI;

	unsigned LineCount(RideControls::Ride ride)
	{
		RecordsPolicy::Line lines[RecordsPolicy::kStatCount + (unsigned)RecordsPolicy::Group::Count];
		return RecordsPolicy::Lines(ride, lines, sizeof(lines) / sizeof(lines[0]));
	}

	unsigned Draw(ImDrawList* draw, const Canvas& canvas, float x, float y, float right,
		float rowHeight, unsigned maxRows, RideControls::Ride ride, UInt8 alpha, const RecordsPolicy::Sheet* own,
		unsigned first)
	{
		float strength = alpha / 255.0f;
		if ((unsigned)ride >= RecordsPolicy::kRideCount) return 0;
		const RecordsPolicy::Sheet& sheet = own ? *own : Records::Sheets().sheets[(unsigned)ride];
		float size = rowHeight > 36 ? 22.0f : 20.0f;
		RecordsPolicy::Line lines[RecordsPolicy::kStatCount + (unsigned)RecordsPolicy::Group::Count];
		unsigned count = RecordsPolicy::Lines(ride, lines, sizeof(lines) / sizeof(lines[0]));
		unsigned slot = 0;
		for (unsigned i = first; i < count && slot < maxRows; i++, slot++) {
			float rowY = y + slot * rowHeight;
			const RecordsPolicy::Line& line = lines[i];
			if (line.header) {
				Text(draw, canvas, GameFonts::kLarge, x, rowY + 6, size - 2, Hud(0.45f * strength),
					RecordsPolicy::kGroupLabels[(unsigned)line.group]);
				continue;
			}
			unsigned s = (unsigned)line.stat;
			char value[32];
			if (sheet.set[s]) RecordsPolicy::Format(line.stat, sheet.value[s], Records::Imperial(), ride, value, sizeof(value));
			else strcpy_s(value, "not set yet");
			float valueWidth = Text(draw, canvas, GameFonts::kGlowLarge, right, rowY + 2, size + 2,
				Hud((sheet.set[s] ? 1.0f : 0.4f) * strength), value, Align::Right);
			TextFit(draw, canvas, GameFonts::kLarge, x + 16, rowY + 4, size, right - x - valueWidth - 36,
				Hud(0.75f * strength), RecordsPolicy::Label(line.stat, ride));
		}
		if (!count) Text(draw, canvas, GameFonts::kLarge, x, y + 4, size, Hud(0.5f * strength), "NO RECORDS FOR THIS RIDE");
		return slot;
	}
}
