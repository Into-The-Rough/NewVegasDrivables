#include "../dynamics/StuntGates.h"
#include <cassert>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

using namespace StuntGates;

static const char* kCourse =
	"DRV_STUNTS 1\n"
	"world TheThunderdome.esm 000801\n"
	"# three hoops in a row along +x\n"
	"piece hoops air Hoop course\n"
	"gate disc 1000 0 500 1 0 0 0 0 1 300 300\n"
	"gate disc 3000 0 500 1 0 0 0 0 1 300 300\n"
	"gate disc 5000 0 500 1 0 0 0 0 1 300 300\n"
	"piece pylons air Pylon race\n"
	"gate rect 0 -2000 500 1 0 0 0 0 1 3000 5000\n"
	"cut rect 0 2000 500 1 0 0 0 0 1 1000 5000\n"
	"gate rect 9000 0 500 0 1 0 0 0 1 3000 5000\n"
	"piece under any Under the bridge\n"
	"gate rect 0 20000 500 1 0 0 0 0 1 600 500\n"
	"piece knife_edge air Knife edge\n"
	"gate rect 0 30000 500 1 0 0 0 0 1 200 1000\n"
	"piece through air Through the hangar\n"
	"gate rect 0 40000 500 1 0 0 0 0 1 1000 500\n"
	"gate rect 3000 40000 500 1 0 0 0 0 1 1000 500\n"
	"piece ring ground Ring of fire\n"
	"gate disc 0 50000 1000 1 0 0 0 0 1 300 300\n"
	"piece trucks ground Truck line\n"
	"gate rect 1000 60000 0 1 0 0 0 0 1 600 2000\n"
	"gate rect 1300 60000 0 1 0 0 0 0 1 600 2000\n"
	"gate rect 1600 60000 0 1 0 0 0 0 1 600 2000\n";

struct Run
{
	Course course;
	State state;
	float time = 0;
	std::vector<Result> events;
	void Fly(Vec from, Vec to, float seconds, bool aircraft, bool airborne = true, Vec up = { 0, 0, 1 })
	{
		int steps = (int)(seconds * 60);
		for (int i = 0; i <= steps; i++) {
			Frame f;
			f.position = Add(from, Scale(Sub(to, from), steps ? (float)i / steps : 1));
			f.up = up;
			f.aircraft = aircraft;
			f.airborne = airborne;
			f.time = time;
			Result out[8];
			unsigned n = Advance(course, state, f, out, 8);
			for (unsigned k = 0; k < n; k++) events.push_back(out[k]);
			time += 1.0f / 60;
		}
	}
	unsigned Count(Event e, unsigned piece) const
	{
		unsigned n = 0;
		for (const Result& r : events) n += r.event == e && r.piece == piece;
		return n;
	}
};

static void Expect(const char* text, const char* fragment)
{
	Course course;
	char error[96] = {};
	assert(!Parse(text, course, error, sizeof(error)));
	if (!std::strstr(error, fragment)) { std::printf("expected '%s' got '%s'\n", fragment, error); assert(false); }
}

int main(int argc, char** argv)
{
	std::setvbuf(stdout, nullptr, _IONBF, 0);
	Run run;
	char error[96] = {};
	if (!Parse(kCourse, run.course, error, sizeof(error))) { std::printf("%s\n", error); assert(false); }
	assert(run.course.world == 0x801 && run.course.pieceCount == 7 && run.course.gateCount == 14);
	assert(run.course.pieces[1].steps == 2 && run.course.pieces[1].count == 3);
	{
		//through all three hoops in order, timed from the first
		run.Fly({ 0, 0, 500 }, { 6000, 0, 500 }, 6, true);
		assert(run.Count(Event::CourseStart, 0) == 1 && run.Count(Event::CourseFinish, 0) == 1);
		const Result* finish = nullptr;
		for (const Result& r : run.events) if (r.event == Event::CourseFinish && r.piece == 0) finish = &r;
		assert(finish->seconds > 3.9f && finish->seconds < 4.1f && finish->step == 3);
		//a hoop missed by passing beside it holds the course on that hoop
		run.events.clear();
		run.Fly({ 0, 0, 500 }, { 2000, 0, 500 }, 2, true);
		run.Fly({ 2000, 0, 500 }, { 4000, 0, 2000 }, 2, true);
		run.Fly({ 4000, 0, 500 }, { 6000, 0, 500 }, 2, true);
		assert(run.Count(Event::CourseStart, 0) == 1 && run.Count(Event::CourseFinish, 0) == 0 && run.Count(Event::CourseStep, 0) == 0);
		//still on the second hoop, the aim is its centre whichever way the ride is off it
		unsigned piece = 99, step = 0;
		Vec aim;
		assert(NextAim(run.course, run.state, { 6000, 400, 900 }, piece, step, aim));
		assert(piece == 0 && step == 2 && aim.x == 3000 && aim.y == 0 && aim.z == 500);
		//a ground ride never counts the air course
		run.events.clear();
		Reset(run.state);
		run.Fly({ 0, 0, 500 }, { 6000, 0, 500 }, 6, false);
		assert(run.events.empty());
		unsigned none = 0;
		Vec unused;
		assert(!NextAim(run.course, run.state, { 0, 0, 500 }, none, none, unused));
	}
	{
		//the pylon race: through the start line, round the far pylon, back through the start
		Run race = Run();
		Parse(kCourse, race.course, error, sizeof(error));
		race.Fly({ -500, -2000, 500 }, { 500, -2000, 500 }, 0.5f, true);
		assert(race.Count(Event::CourseStart, 1) == 1);
		race.Fly({ 500, -2000, 500 }, { 9000, -1000, 500 }, 10, true);
		unsigned piece = 99, step = 0;
		Vec aim;
		//the far pylon's gate is taller than wide, the aim holds the ride's height on its centre line
		assert(NextAim(race.course, race.state, { 5000, -1000, 1500 }, piece, step, aim));
		assert(piece == 1 && step == 2 && aim.x == 9000 && aim.y == 0 && aim.z == 1500);
		assert(NextAim(race.course, race.state, { 5000, -1000, 9000 }, piece, step, aim) && aim.z == 2500);
		race.Fly({ 9000, -1000, 500 }, { 9000, 1000, 500 }, 1, true);
		assert(race.Count(Event::CourseStep, 1) == 1);
		//round the far pylon the lap wants the start line again
		assert(NextAim(race.course, race.state, { 9000, 1000, 500 }, piece, step, aim) && step == 1 && aim.y == -2000);
		race.Fly({ 9000, 1000, 500 }, { 500, -1500, 500 }, 10, true);
		//crossing the start line the wrong way does nothing
		race.Fly({ 500, -1500, 500 }, { -500, -1500, 500 }, 0.5f, true);
		race.Fly({ -500, -1500, 500 }, { -500, -2500, 500 }, 0.5f, true);
		race.Fly({ -500, -2500, 500 }, { 500, -2500, 500 }, 0.5f, true);
		assert(race.Count(Event::CourseFinish, 1) == 1 && race.Count(Event::CourseStart, 1) == 2);
		float lap = 0;
		for (const Result& r : race.events) if (r.event == Event::CourseFinish) lap = r.seconds;
		assert(lap > 21 && lap < 23);
		//inside the pylon voids the lap
		race.Fly({ 500, -2500, 500 }, { -500, 2000, 500 }, 3, true);
		race.Fly({ -500, 2000, 500 }, { 500, 2000, 500 }, 0.5f, true);
		bool voided = false;
		for (const Result& r : race.events) voided |= r.event == Event::CourseVoid && r.cutPylon == 1;
		assert(voided);
		//a lap left alone times out
		race.events.clear();
		race.Fly({ 500, -2000, 500 }, { -500, -2000, 500 }, 0.5f, true);
		race.Fly({ -500, -2000, 500 }, { 500, -2000, 500 }, 0.5f, true);
		race.Fly({ 500, -2000, 3000 }, { 500, -2000, 3000 }, kCourseTimeout + 1, true);
		assert(race.Count(Event::CourseVoid, 1) == 1);
	}
	{
		Run run2;
		Parse(kCourse, run2.course, error, sizeof(error));
		//under the bridge counts for any ride, over it does not
		run2.Fly({ -500, 20000, 300 }, { 500, 20000, 300 }, 1, false, false);
		run2.Fly({ 500, 20000, 2000 }, { -500, 20000, 2000 }, 1, true);
		assert(run2.Count(Event::Pass, 2) == 1);
		//the knife edge wants the wings on edge
		run2.Fly({ -500, 30000, 500 }, { 500, 30000, 500 }, 1, true);
		run2.Fly({ 500, 30000, 500 }, { -500, 30000, 500 }, 1, true, true, { 0, 0.9f, 0.44f });
		assert(run2.Count(Event::Pass, 3) == 1);
		//through the hangar needs both ends in quick succession
		run2.Fly({ -500, 40000, 500 }, { 3500, 40000, 500 }, 2, true);
		run2.Fly({ 3500, 40000, 500 }, { 2500, 40000, 500 }, 1, true);
		run2.Fly({ 2500, 40000, 500 }, { 2500, 40000, 500 }, kThroughSeconds + 1, true);
		run2.Fly({ 2500, 40000, 500 }, { -500, 40000, 500 }, 1, true);
		assert(run2.Count(Event::Pass, 4) == 1);
		//the ring of fire counts a ride in the air, not one rolling through
		run2.Fly({ -500, 50000, 1000 }, { 500, 50000, 1000 }, 1, false, false);
		run2.Fly({ 500, 50000, 1000 }, { -500, 50000, 1000 }, 1, false, true);
		assert(run2.Count(Event::Pass, 5) == 1);
		//trucks cleared in one flight are counted when it lands
		run2.Fly({ 800, 60000, 800 }, { 1450, 60000, 800 }, 1, false, true);
		assert(run2.Count(Event::Trucks, 6) == 0);
		run2.Fly({ 1450, 60000, 800 }, { 1500, 60000, 0 }, 0.2f, false, false);
		unsigned trucks = 0;
		for (const Result& r : run2.events) if (r.event == Event::Trucks) trucks = r.step;
		assert(trucks == 2);
		//a teleport across a gate is not a pass
		run2.events.clear();
		run2.Fly({ -3000, 20000, 300 }, { -3000, 20000, 300 }, 0, true);
		run2.Fly({ 3000, 20000, 300 }, { 3000, 20000, 300 }, 0, true);
		assert(run2.events.empty());
	}
	Expect("DRV_STUNTS 2\n", "DRV_STUNTS 1");
	Expect("DRV_STUNTS 1\nworld A.esm 801\npiece hoops air X\ngate disc 0 0 0 1 0 0 1 0 0 5 5\ngate disc 0 0 0 1 0 0 0 0 1 5 5\n", "square");
	Expect("DRV_STUNTS 1\nworld A.esm 801\npiece hoops air X\ngate disc 0 0 0 1 0 0 0 0 1 5 5\n", "two gates");
	Expect("DRV_STUNTS 1\nworld A.esm 801\npiece under air X\ncut rect 0 0 0 1 0 0 0 0 1 5 5\n", "cut");
	Expect("DRV_STUNTS 1\nworld A.esm 801\npiece slalom air X\n", "kind");
	Expect("DRV_STUNTS 1\npiece under air X\ngate rect 0 0 0 1 0 0 0 0 1 5 5\n", "no world");
	//a shipped course given on the command line has to parse and keep every gate inside its world
	if (argc > 1) {
		std::ifstream file(argv[1], std::ios::binary);
		std::stringstream text;
		text << file.rdbuf();
		Course shipped;
		if (!file || !Parse(text.str().c_str(), shipped, error, sizeof(error))) { std::printf("%s: %s\n", argv[1], error); return 1; }
		for (unsigned g = 0; g < shipped.gateCount; g++) {
			const Gate& gate = shipped.gates[g];
			assert(gate.centre.x > 0 && gate.centre.x < 65536 && gate.centre.y > 0 && gate.centre.y < 65536);
		}
		std::printf("%s: %u pieces, %u gates\n", argv[1], shipped.pieceCount, shipped.gateCount);
	}
	std::puts("PASS stunt gates: hoop course order and timing, pylon laps with cuts and timeouts, under, knife edge, fly-through, ring of fire, truck count, teleports, parse errors");
	return 0;
}
