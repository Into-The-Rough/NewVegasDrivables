#include "../drivables/RecordsPolicy.h"

#include <cstdio>
#include <cstring>

using namespace Drivables::RecordsPolicy;

static int failures = 0;

static void Check(bool ok, const char* name)
{
	printf("%s %s\n", ok ? "PASS" : "FAIL", name);
	if (!ok) failures++;
}

int main()
{
	Book book;
	float previous = 0;
	//a fresh type is quiet for its settling time, the best it reaches sets the bar
	Check(Offer(book, Ride::Motorbike, Stat::Wheelie, 4.0f, previous) == Offered::First, "the first value is set quietly");
	Check(Offer(book, Ride::Motorbike, Stat::Wheelie, 9.0f, previous) == Offered::Improved, "a huge gain inside the settling time is no card");
	Check(book.sheets[(unsigned)Ride::Motorbike].baseline[(unsigned)Stat::Wheelie] == 9.0f, "the quiet best becomes the bar");
	Check(Offer(book, Ride::Motorbike, Stat::Wheelie, 9.2f, previous) == Offered::Improved, "still quiet before the type has settled");
	book.sheets[(unsigned)Ride::Motorbike].settled = kSettleSeconds;
	Check(Offer(book, Ride::Motorbike, Stat::Wheelie, 9.3f, previous) == Offered::Improved, "under the margin over the quiet best, no card");
	Check(Offer(book, Ride::Motorbike, Stat::Wheelie, 9.9f, previous) == Offered::Celebrated && previous == 9.3f,
		"the first card beats the whole quiet period by the margin");
	book = Book();
	for (auto& sheet : book.sheets) sheet.settled = kSettleSeconds;
	Check(Offer(book, Ride::Motorbike, Stat::Wheelie, 4.0f, previous) == Offered::First, "the first value is set quietly");
	Check(Offer(book, Ride::Motorbike, Stat::Wheelie, 3.0f, previous) == Offered::Ignored, "a worse value is ignored");
	Check(Offer(book, Ride::Motorbike, Stat::Wheelie, 4.1f, previous) == Offered::Improved, "a small gain is kept without a card");
	Check(book.sheets[(unsigned)Ride::Motorbike].value[(unsigned)Stat::Wheelie] == 4.1f, "the small gain is stored");
	Check(Offer(book, Ride::Motorbike, Stat::Wheelie, 4.4f, previous) == Offered::Celebrated && previous == 4.1f,
		"0.3 s on a timed record earns a card and reports the old value");
	Check(Offer(book, Ride::Car, Stat::Wheelie, 9.0f, previous) == Offered::Ignored, "a record that doesn't apply to the ride is ignored");

	Offer(book, Ride::Car, Stat::TopSpeed, 40.0f, previous);
	Check(Offer(book, Ride::Car, Stat::TopSpeed, 41.0f, previous) == Offered::Improved, "2.5% faster is not a card");
	Check(Offer(book, Ride::Car, Stat::TopSpeed, 42.5f, previous) == Offered::Celebrated && previous == 41.0f,
		"small gains add up to a card, which reports the previous best");
	Check(Offer(book, Ride::Car, Stat::TopSpeed, 44.0f, previous) == Offered::Improved, "the margin restarts from the last card");

	Check(Offer(book, Ride::Motorbike, Stat::TopSpeed, 0.4f, previous) == Offered::Ignored, "creeping is not a top speed");
	Check(Offer(book, Ride::Motorbike, Stat::TopSpeed, 5.0f, previous) == Offered::First, "the first real speed is set quietly");
	Check(Offer(book, Ride::Motorbike, Stat::TopSpeed, 6.0f, previous) == Offered::Improved, "20% of a slow speed is still under 5 mph, no card");
	Check(Offer(book, Ride::Motorbike, Stat::TopSpeed, 7.3f, previous) == Offered::Celebrated, "5 mph and 5% over the last card is a card");
	Check(Offer(book, Ride::Motorbike, Stat::TopSpeed, 20.0f, previous, false) == Offered::Improved
		&& book.sheets[(unsigned)Ride::Motorbike].value[(unsigned)Stat::TopSpeed] == 20.0f, "during the card gap the record is kept without a card");
	Check(Offer(book, Ride::Motorbike, Stat::TopSpeed, 20.5f, previous) == Offered::Celebrated, "the held back card comes once cards are allowed");

	Offer(book, Ride::Parachute, Stat::LowestPull, 60.0f, previous);
	Check(Offer(book, Ride::Parachute, Stat::LowestPull, 70.0f, previous) == Offered::Ignored, "a higher pull is not a record");
	Check(Offer(book, Ride::Parachute, Stat::LowestPull, 50.0f, previous) == Offered::Celebrated, "a clearly lower pull is a card");

	Offer(book, Ride::Hoverbike, Stat::Knockdowns, 2.0f, previous);
	Check(Offer(book, Ride::Hoverbike, Stat::Knockdowns, 3.0f, previous) == Offered::Celebrated, "one more knockdown is a card");

	Offer(book, Ride::Car, Stat::LongestRide, 1000.0f, previous);
	Check(Offer(book, Ride::Car, Stat::LongestRide, 5000.0f, previous) == Offered::Improved, "quiet stats never raise a card");

	Check(Offer(book, Ride::Car, Stat::Airtime, 0, previous) == Offered::Ignored, "zero is never a record");

	char text[32];
	Format(Stat::TopSpeed, 44.704f, true, Ride::Car, text, sizeof(text));
	Check(!strcmp(text, "100 mph"), "mph formatting");
	Format(Stat::TopSpeed, 27.7778f, false, Ride::Car, text, sizeof(text));
	Check(!strcmp(text, "100 km/h"), "km/h formatting");
	Format(Stat::JumpHeight, 3.048f, true, Ride::Car, text, sizeof(text));
	Check(!strcmp(text, "10 ft"), "feet formatting");
	Format(Stat::Distance, 1609.34f, true, Ride::Car, text, sizeof(text));
	Check(!strcmp(text, "1.0 mi"), "miles formatting");
	Check(!strcmp(Label(Stat::JumpHeight, Ride::Hopper), "Highest bounce") && !strcmp(Label(Stat::Airtime, Ride::Hoverbike), "Longest hop"),
		"ride-specific labels");

	Check((unsigned)Stat::Flips == 14 && (unsigned)Stat::RunOver == 16 && (unsigned)Stat::LongestJump == 17
			&& (unsigned)Stat::CrashRolls == 23 && (unsigned)Stat::PlaneRolls == 24 && (unsigned)Stat::HoopCourse == 27 && (unsigned)Stat::CrushLine == 31 && (unsigned)Stat::BalloonFlight == 35 && (unsigned)Stat::BestCombo == 40 && kStatCount == 41,
		"saved stat order keeps the old indices and appends the new");
	Format(Stat::Spin, 540.0f, true, Ride::Car, text, sizeof(text));
	Check(!strcmp(text, "540 deg"), "spin formatting");
	Format(Stat::CrashDamage, 37.4f, true, Ride::Car, text, sizeof(text));
	Check(!strcmp(text, "37%"), "crash damage formatting");
	Format(Stat::LongestJump, 45.0f, true, Ride::Car, text, sizeof(text));
	Check(!strcmp(text, "148 ft"), "jump distance in feet");
	Check(Applies(Stat::BarrelRolls, Ride::Car) && !Applies(Stat::BarrelRolls, Ride::Horse)
		&& Applies(Stat::CrashImpact, Ride::Horse) && !Applies(Stat::CrashImpact, Ride::Plane), "new stats apply to their rides");
	Line lines[kStatCount + (unsigned)Group::Count];
	unsigned count = Lines(Ride::Car, lines, sizeof(lines) / sizeof(lines[0]));
	bool ordered = true, headed = true;
	unsigned headers = 0;
	for (unsigned i = 0; i < count; i++) {
		if (lines[i].header) { headers++; continue; }
		if (i == 0 || (!lines[i - 1].header && lines[i - 1].group != lines[i].group)) headed = false;
		if (i && lines[i].group < lines[i - 1].group) ordered = false;
		if (!Applies(lines[i].stat, Ride::Car)) ordered = false;
	}
	Check(count == 25 && headers == 5 && ordered && headed, "a car's records sit under five group headings in order");
	unsigned vertibird = Lines(Ride::Vertibird, lines, sizeof(lines) / sizeof(lines[0]));
	bool noTricks = true;
	for (unsigned i = 0; i < vertibird; i++) if (lines[i].group == Group::Tricks || lines[i].group == Group::Crashes) noTricks = false;
	Check(vertibird > 0 && noTricks, "groups a ride has no records in are left out");
	unsigned plane = Lines(Ride::Plane, lines, sizeof(lines) / sizeof(lines[0]));
	unsigned stunts = 0;
	for (unsigned i = 0; i < plane; i++) if (!lines[i].header && lines[i].group == Group::Tricks) stunts++;
	Check(stunts == 3, "a plane lists its rolls, loops and inverted flight under tricks");
	Line few[3];
	Check(Lines(Ride::Car, few, 3) == 25, "the full count is returned even when the buffer is short");
	Check(Applies(Stat::CrushPit, Ride::Tank) && Applies(Stat::CarTower, Ride::Car) && !Applies(Stat::CrushLine, Ride::Plane)
		&& !Applies(Stat::CarsCrushed, Ride::Motorbike), "crush records belong to the rides that can crush");
	Format(Stat::HoopCourse, 83.46f, true, Ride::Plane, text, sizeof(text));
	Check(!strcmp(text, "1:23.5"), "lap time formatting");
	Format(Stat::PylonLap, 9.04f, true, Ride::Plane, text, sizeof(text));
	Check(!strcmp(text, "0:09.0"), "short lap time formatting");
	Format(Stat::SoftLanding, 0.6f, false, Ride::Balloon, text, sizeof(text));
	Check(!strcmp(text, "0.6 m/s"), "sink in metres per second");
	Format(Stat::SoftLanding, 0.6f, true, Ride::Balloon, text, sizeof(text));
	Check(!strcmp(text, "118 ft/min"), "sink in feet per minute");
	Check(Applies(Stat::KeyGrab, Ride::Balloon) && Applies(Stat::Altitude, Ride::Balloon) && !Applies(Stat::FlyIn, Ride::Plane)
			&& !Applies(Stat::BalloonFlight, Ride::Vertibird),
		"balloon records belong to the balloon");
	Book soft;
	soft.sheets[(unsigned)Ride::Balloon].settled = kSettleSeconds;
	float was = 0;
	Offer(soft, Ride::Balloon, Stat::SoftLanding, 1.2f, was);
	Check(Offer(soft, Ride::Balloon, Stat::SoftLanding, 0.6f, was) == Offered::Celebrated
			&& Offer(soft, Ride::Balloon, Stat::SoftLanding, 0.58f, was) == Offered::Improved,
		"a softer landing by a real margin earns a card");
	float before = 0;
	Book laps;
	laps.sheets[(unsigned)Ride::Plane].settled = kSettleSeconds;
	Offer(laps, Ride::Plane, Stat::PylonLap, 40, before);
	Check(Offer(laps, Ride::Plane, Stat::PylonLap, 41, before) == Offered::Ignored
		&& Offer(laps, Ride::Plane, Stat::PylonLap, 38, before) == Offered::Celebrated, "a lap record is a faster lap");

	printf("%s: %d failures\n", failures ? "FAILED" : "OK", failures);
	return failures ? 1 : 0;
}
