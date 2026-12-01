#include "../dynamics/BalloonCourse.h"
#include <cassert>
#include <cstdio>

using namespace BalloonCourse;

static const char* kText = "DRV_BALLOON 1\r\n"
						   "world New Vegas Drivables.esm 030801\n"
						   "# comments are skipped\n"
						   "name Key grab\n"
						   "cross 40500 15500 0 1400\n"
						   "key 28170 14500 1312 170\n"
						   "place New Vegas Drivables.esm 000DC6 40500 15500 0 0\n"
						   "place New Vegas Drivables.esm 000DC5 28000 14500 0 0\n";

static unsigned Tick(const Course& c, Run& run, Frame& f, float dt, Result* out)
{
	f.time += dt;
	return Step(c, run, f, out, 4);
}

int main()
{
	setvbuf(stdout, nullptr, _IONBF, 0);
	Course c;
	char error[96] = {};
	assert(Parse(kText, c, error, sizeof(error)));
	assert(c.world == 0x030801 && !strcmp(c.plugin, "New Vegas Drivables.esm") && !strcmp(c.name, "Key grab"));
	assert(c.placeCount == 2 && c.places[1].base == 0xDC5 && c.launch == 1400 && c.reach == 170);
	Course bad;
	assert(!Parse("DRV_BALLOON 1\nworld New Vegas Drivables.esm 030801\nname X\ncross 0 0 0 100\n", bad, error, sizeof(error)));
	std::printf("missing key: %s\n", error);
	assert(!Parse("DRV_BALLOON 2\n", bad, error, sizeof(error)));
	assert(!Parse("DRV_BALLOON 1\nwobble 1\n", bad, error, sizeof(error)));

	Run run;
	Frame f;
	Result r[4];
	//on the cross, lift off, fly to the key, grab, come back and land 8 m off
	f.balloon = true;
	f.at = {40600, 15500, 0};
	assert(Tick(c, run, f, 0.1f, r) == 1 && r[0].event == Event::Ready);
	f.grounded = false;
	f.at.z = 200;
	assert(Tick(c, run, f, 0.1f, r) == 1 && r[0].event == Event::Start);
	f.at = {28170, 14520, 1312 - 100};
	assert(Tick(c, run, f, 60, r) == 1 && r[0].event == Event::Grab && std::fabs(r[0].seconds - 60) < 0.01f);
	f.at = {40500 + 560, 15500, 0};
	f.grounded = true;
	f.sink = 0.8f;
	assert(Tick(c, run, f, 40, r) == 1 && r[0].event == Event::Land && std::fabs(r[0].distance - 8) < 0.01f && r[0].sink == 0.8f);
	std::printf("landed %.1f m off the cross, grab %.1f s\n", r[0].distance, r[0].seconds);
	//back on the cross the next run is ready again
	assert(Tick(c, run, f, 0.1f, r) == 1 && r[0].event == Event::Ready);

	//a hop on the cross keeps the run waiting, a landing short of the key voids it
	f.grounded = false;
	assert(Tick(c, run, f, 0.1f, r) == 1 && r[0].event == Event::Start);
	f.grounded = true;
	assert(Tick(c, run, f, 2, r) == 0 && run.phase == Phase::Ready);
	f.grounded = false;
	Tick(c, run, f, 0.1f, r);
	f.at = {35000, 15000, 0};
	f.grounded = true;
	assert(Tick(c, run, f, 30, r) == 1 && r[0].event == Event::Void && r[0].why == Why::Early);

	//lifting off elsewhere, the grab is explained once and never timed
	f.grounded = false;
	f.at = {28170, 14500, 1312 - 60};
	assert(Tick(c, run, f, 1, r) == 1 && r[0].event == Event::Untimed);
	assert(Tick(c, run, f, 1, r) == 0);
	//too high or too far is out of reach
	f.at.z = 1312 - 10;
	assert(!InReach(c, f.at));
	f.at = {28170 + 200, 14500, 1312 - 60};
	assert(!InReach(c, f.at));

	//leaving the balloon mid-run voids it, so does the clock
	Run left;
	Frame g;
	g.balloon = true;
	g.at = c.cross;
	Tick(c, left, g, 0.1f, r);
	g.grounded = false;
	Tick(c, left, g, 0.1f, r);
	g.balloon = false;
	assert(Tick(c, left, g, 0.1f, r) == 1 && r[0].event == Event::Void && r[0].why == Why::Left);
	g.balloon = true;
	g.grounded = true;
	Tick(c, left, g, 0.1f, r);
	g.grounded = false;
	Tick(c, left, g, 0.1f, r);
	assert(Tick(c, left, g, kTimeout + 1, r) == 1 && r[0].why == Why::Time);
	std::printf("ok\n");
	return 0;
}
