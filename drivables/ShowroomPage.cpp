#include "nvse/GameAPI.h"
#include "ShowroomPage.h"
#include "NativeUI.h"
#include "Showroom.h"
#include "RecordsView.h"
#include "Records.h"
#include "RideControls.h"
#include "Config.h"

#include <cmath>
#include <cstdio>

namespace Drivables::ShowroomPage
{
	using namespace NativeUI;
	using GameFonts::kGlowLarge;
	using GameFonts::kLarge;
	using GameFonts::kGlowFutura;

	constexpr float kDragTurn = 0.012f, kStickTurn = 2.2f, kStickDead = 0.2f;
	constexpr unsigned kRecordRows = 8;

	static bool s_open = false;
	static UInt32 s_view = 0;
	const char* const kViews[] = { "RECORDS", "LOGBOOK" };
	const char* const kMonths[] = { "January", "February", "March", "April", "May", "June", "July", "August",
		"September", "October", "November", "December" };
	static bool s_dragging = false;
	static float s_lastX = 0;

	void Open() { s_open = true; s_dragging = false; }
	void Close() { s_open = false; s_dragging = false; }
	bool IsOpen() { return s_open; }
	void CycleView(int direction) { s_view = (s_view + 2 + direction) % 2; }

	static void Logbook(ImDrawList* draw, const Canvas& canvas, float x, float y, float right, UInt32 formID,
		RideControls::Ride ride)
	{
		const Records::Logbook* log = Records::VehicleLog(formID);
		const RecordsPolicy::Sheet* sheet = Records::VehicleSheet(formID);
		if (!log || !log->rides) {
			Text(draw, canvas, kLarge, x, y + 4, 21, Hud(0.5f), "NOT RIDDEN YET");
			return;
		}
		char values[7][48];
		const char* labels[7];
		UInt32 count = 0;
		labels[count] = "First ridden";
		if (log->firstYear && log->firstMonth < 12)
			sprintf_s(values[count++], "%u %s %u", log->firstDay, kMonths[log->firstMonth], log->firstYear);
		else strcpy_s(values[count++], "before the logbook");
		labels[count] = "Rides";
		sprintf_s(values[count++], "%u", log->rides);
		labels[count] = ride == RideControls::Ride::Horse ? "Time in the saddle" : "Time at the controls";
		UInt32 minutes = (UInt32)(log->seconds / 60);
		if (minutes >= 60) sprintf_s(values[count++], "%u h %02u min", minutes / 60, minutes % 60);
		else sprintf_s(values[count++], "%u min", minutes);
		unsigned distance = (unsigned)RecordsPolicy::Stat::Distance;
		labels[count] = "Distance";
		RecordsPolicy::Format(RecordsPolicy::Stat::Distance, sheet && sheet->set[distance] ? sheet->value[distance] : 0,
			Records::Imperial(), ride, values[count++], sizeof(values[0]));
		labels[count] = "Jumps";
		sprintf_s(values[count++], "%u", log->jumps);
		if (ride != RideControls::Ride::Horse) {
			labels[count] = "Crashes";
			sprintf_s(values[count++], "%u", log->crashes);
		}
		labels[count] = ride == RideControls::Ride::Horse ? "Trampled" : "Run over";
		sprintf_s(values[count++], "%u", log->runOver);
		for (UInt32 i = 0; i < count; i++) {
			float rowY = y + i * 34.0f;
			float w = Text(draw, canvas, kGlowLarge, right, rowY + 2, 22, Hud(1), values[i], Align::Right);
			TextFit(draw, canvas, kLarge, x, rowY + 4, 20, right - x - w - 20, Hud(0.75f), labels[i]);
		}
	}

	static void Steer(const Rect& view, const Input& input)
	{
		bool inside = view.Contains(input.mouseX, input.mouseY);
		if (input.mousePressed && inside) { s_dragging = true; s_lastX = input.mouseX; }
		if (!input.mouseDown) s_dragging = false;
		if (s_dragging) {
			Showroom::Turn((input.mouseX - s_lastX) * kDragTurn);
			s_lastX = input.mouseX;
		}
		if (std::fabs(input.stickX) > kStickDead) Showroom::Turn(input.stickX * kStickTurn * input.dt);
		if (inside && input.wheel != 0) Showroom::Zoom(input.wheel);
		if (std::fabs(input.stickY) > kStickDead) Showroom::Zoom(input.stickY * 6 * input.dt);
	}

	static void Upper(char* out, size_t size, const char* text)
	{
		strncpy_s(out, size, text ? text : "", _TRUNCATE);
		for (char* c = out; *c; c++) if (*c >= 'a' && *c <= 'z') *c -= 32;
	}

	Action Draw(ImDrawList* draw, const Canvas& canvas, const ImVec2& display, float fade,
		const Vehicle& vehicle, const Input& input)
	{
		if (!s_open || !vehicle.formID || !vehicle.config) return Action::None;
		const Config& config = *vehicle.config;
		Backdrop(draw, display, 0.6f);
		Panel(draw, canvas, 70, 56, 1460, 790);
		Text(draw, canvas, kGlowFutura, 106, 70, 54, Hud(1), "SHOWROOM");
		Text(draw, canvas, kLarge, 1494, 92, 20, Hud(0.5f),
			PadGlyphs() ? "RIGHT STICK TO TURN AND ZOOM" : "DRAG TO TURN, WHEEL TO ZOOM", Align::Right);
		Rule(draw, canvas, 100, 146, 1400);

		Rect view = canvas.Box(100, 166, 960, 600);
		bool live = !config.livingMount && fade > 0.95f
			&& Showroom::Draw(draw, view.x, view.y, view.x + view.w, view.y + view.h, vehicle.formID);
		if (!live)
			Text(draw, canvas, kLarge, 580, 450, 24, Hud(0.4f),
				config.livingMount ? "YOUR HORSES ARE IN THE STABLE" : "NO PREVIEW FOR THIS RIDE", Align::Centre);
		else Steer(view, input);

		float x = 1100, right = 1490;
		RuleVertical(draw, canvas, x - 20, 166, 600);
		RideControls::Ride ride = RideControls::RideFor(config);
		char line[128];
		Upper(line, sizeof(line), config.rideClass[0] ? config.rideClass : RideControls::kRideLabels[(unsigned)ride]);
		TextFit(draw, canvas, kLarge, x, 170, 20, right - x, Hud(0.6f), line);
		Upper(line, sizeof(line), vehicle.name);
		TextFit(draw, canvas, kGlowLarge, x, 194, 36, right - x, Hud(1), line);
		unsigned lines = config.tagline[0]
			? TextWrapped(draw, canvas, kLarge, x, 240, 21, 27, right - x, Hud(0.8f), config.tagline) : 0;

		char value[48];
		float y = 256 + lines * 27.0f + 10;
		auto stat = [&](const char* label, const char* text) {
			Text(draw, canvas, kLarge, x, y, 20, Hud(0.6f), label);
			Text(draw, canvas, kGlowLarge, right, y - 2, 24, Hud(1), text, Align::Right);
			y += 36;
		};
		if (!config.livingMount) {
			snprintf(value, sizeof(value), "%.0f KG", config.mass);
			stat("MASS", value);
		}
		snprintf(value, sizeof(value), "%u", 1 + config.numCompanions);
		stat("SEATS", value);
		Rule(draw, canvas, x - 8, y + 6, right - x + 8, 0.35f);
		int tab = Tabs(draw, canvas, kLarge, x, y + 20, 22, right, kViews, 2, s_view);
		if (tab >= 0) s_view = (UInt32)tab;
		Upper(line, sizeof(line), RideControls::kRideLabels[(unsigned)ride]);
		char heading[64];
		sprintf_s(heading, "THIS %s", line);
		Text(draw, canvas, kLarge, right, y + 22, 19, Hud(0.5f), heading, Align::Right);
		if (s_view == 0) {
			//this vehicle's own sheet, an untried one shows every record as not set rather than the ride type's
			static const RecordsPolicy::Sheet kUntried;
			const RecordsPolicy::Sheet* own = Records::VehicleSheet(vehicle.formID);
			RecordsView::Draw(draw, canvas, x, y + 62, right, 34, kRecordRows, ride, 255, own ? own : &kUntried);
		}
		else Logbook(draw, canvas, x, y + 62, right, vehicle.formID, ride);

		Action action = Action::None;
		Prompt prompts[2] = {
			{ "a", "ENTER", "SPAWN", vehicle.canSpawn },
			{ "b", "ESC", "CLOSE" },
		};
		int clicked = Prompts(draw, canvas, 1496, 796, prompts, 2);
		if (clicked == 0) action = Action::Spawn;
		else if (clicked == 1) action = Action::Close;
		if (action != Action::None) Close();
		return action;
	}
}
