#include "../drivables/DashboardPolicy.h"

#include <cstdio>

static int failures = 0;

static void Check(bool ok, const char* name)
{
	printf("%s %s\n", ok ? "PASS" : "FAIL", name);
	if (!ok) failures++;
}

static bool Near(float a, float b, float tolerance = 0.0001f)
{
	float difference = a - b;
	return (difference < 0 ? -difference : difference) <= tolerance;
}

int main()
{
	Check(DashboardPolicy::Units(0) == DashboardPolicy::kMph,
		"mph is the default unit");
	Check(DashboardPolicy::Units(1) == DashboardPolicy::kKmh,
		"metric units are selected");
	Check(DashboardPolicy::Units(8) == DashboardPolicy::kMph,
		"invalid units fall back to mph");
	Check(Near(DashboardPolicy::DisplaySpeed(70.0f, DashboardPolicy::kMph),
		2.23693629f), "one metre per second converts to mph");
	Check(Near(DashboardPolicy::DisplaySpeed(-70.0f, DashboardPolicy::kKmh), 3.6f),
		"reverse speed is displayed positively in km/h");
	Check(Near(DashboardPolicy::DialMaximum(DashboardPolicy::kMph), 80.0f)
		&& Near(DashboardPolicy::DialMaximum(DashboardPolicy::kKmh), 130.0f),
		"each face has its authored dial maximum");
	Check(Near(DashboardPolicy::DialFraction(40.0f, DashboardPolicy::kMph), 0.5f),
		"dial position follows the selected face");
	Check(Near(DashboardPolicy::DialFraction(200.0f, DashboardPolicy::kKmh), 1.0f),
		"dial position clamps above the face maximum");
	Check(DashboardPolicy::RoadVisible(DashboardPolicy::kFull)
		&& DashboardPolicy::RoadVisible(DashboardPolicy::kCompact)
		&& !DashboardPolicy::RoadVisible(DashboardPolicy::kOff),
		"full compact and off visibility is explicit");
	Check(Near(DashboardPolicy::RoadScale(DashboardPolicy::kFull), 1.0f)
		&& Near(DashboardPolicy::RoadScale(DashboardPolicy::kCompact), 0.75f),
		"compact mode uses the restrained scale");
	Check(DashboardPolicy::Mode(9) == DashboardPolicy::kFull,
		"invalid road mode falls back to full");

	DashboardPolicy::BootState boot;
	DashboardPolicy::BeginBoot(boot, true);
	DashboardPolicy::BootFrame waiting = DashboardPolicy::AdvanceBoot(boot, 0.5f, false);
	Check(waiting.active && Near(waiting.alpha, 0) && Near(boot.elapsed, 0),
		"dashboard stays dark until camera ownership");
	DashboardPolicy::BootFrame fade = DashboardPolicy::AdvanceBoot(boot, 0.08f, true);
	Check(fade.active && fade.alpha > 0 && fade.alpha < 1 && fade.lampTest,
		"dashboard fades in with the warning-lamp test");
	DashboardPolicy::AdvanceBoot(boot, 0.10f, true);
	DashboardPolicy::BootFrame peak = DashboardPolicy::AdvanceBoot(boot, 0.07f, true);
	Check(peak.active && Near(peak.sweep, 1.0f),
		"needles reach the authored sweep peak");
	DashboardPolicy::AdvanceBoot(boot, 0.10f, true);
	DashboardPolicy::AdvanceBoot(boot, 0.10f, true);
	DashboardPolicy::BootFrame returning = DashboardPolicy::AdvanceBoot(boot, 0.05f, true);
	Check(returning.active && returning.sweep < 0.1f && !returning.lampTest,
		"needles return before warning lamps resolve");
	DashboardPolicy::AdvanceBoot(boot, 0.10f, true);
	DashboardPolicy::BootFrame live = DashboardPolicy::AdvanceBoot(boot, 0.02f, true);
	Check(!live.active && Near(live.alpha, 1) && Near(live.sweep, 0) && !boot.active,
		"dashboard hands off to live instruments");

	DashboardPolicy::BeginBoot(boot, false);
	DashboardPolicy::BootFrame disabled = DashboardPolicy::AdvanceBoot(boot, 0.1f, false);
	Check(!disabled.active && Near(disabled.alpha, 1),
		"disabled boot starts directly in the live state");
	DashboardPolicy::BeginBoot(boot, true);
	DashboardPolicy::AdvanceBoot(boot, NAN, true);
	Check(Near(boot.elapsed, 0), "invalid frame time cannot advance the boot");

	return failures ? 1 : 0;
}
