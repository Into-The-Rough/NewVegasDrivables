#include "../dynamics/CrushCourse.h"
#include <cstdio>

using namespace CrushCourse;

static int s_failures = 0;
static void Check(bool ok, const char* what)
{
	std::printf("%s %s\n", ok ? "PASS" : "FAIL", what);
	if (!ok) s_failures++;
}

static const char* kText =
	"DRV_CRUSH 1\n"
	"world New Vegas Drivables.esm 030801\n"
	"# a line of two, a pit of two, a tower of two\n"
	"piece line Crush line\n"
	"start 0 0 0 0 1 300\n"
	"finish 0 2000 0\n"
	"car FalloutNV.esm 014E78 0 700 55 1.5708 235 100\n"
	"car FalloutNV.esm 015608 0 1300 59 1.5708 252 93\n"
	"clear FalloutNV.esm 0F1059 -430 1000 89 0\n"
	"clear FalloutNV.esm 0F1059 430 1000 89 0\n"
	"piece pit Crush pit\n"
	"start 5000 -1500 0 0 1 400\n"
	"arena 5000 0 1300 60\n"
	"car FalloutNV.esm 014E78 5000 0 55 0 235 100\n"
	"car FalloutNV.esm 014E78 5600 400 55 1 235 100\n"
	"piece tower Car tower\n"
	"start 10000 -800 0 0 1 400\n"
	"top 10000 130 190 235 210 1.5708\n"
	"car FalloutNV.esm 014E78 10000 0 55 1.5708 235 100\n"
	"car FalloutNV.esm 014E78 10000 130 161 1.5708 235 100\n";

constexpr unsigned kColumns = 17, kRows = 9;

//a car lying along x on a grid the size of its footprint
struct Grid
{
	Vec minimum{ -235, -100, 0 }, maximum{ 235, 100, 100 };
	float amount[kColumns * kRows] = {};
	bool covered[kColumns * kRows] = {};
	Grid() { for (bool& c : covered) c = true; }
	void Press(unsigned column, unsigned row) { amount[row * kColumns + column] = 0.06f; }
};

static unsigned Drive(const Course& course, unsigned piece, Run& run, Frame frame, Event want, Result* found = nullptr)
{
	Result results[24];
	unsigned count = Step(course, piece, run, frame, results, 24), hits = 0;
	for (unsigned i = 0; i < count; i++)
		if (results[i].event == want) { hits++; if (found) *found = results[i]; }
	return hits;
}

int main()
{
	Course course;
	char error[96] = {};
	Check(Parse(kText, course, error, sizeof(error)), "the course parses");
	Check(course.pieceCount == 3 && course.carCount == 6 && course.world == 0x030801, "pieces, cars and world");
	Check(course.pieces[1].firstCar == 2 && course.pieces[2].carCount == 2 && course.cars[1].base == 0x015608, "cars belong to their piece");
	Check(course.clearCount == 2 && course.pieces[0].clearCount == 2 && course.pieces[1].firstClear == 2 && course.clears[1].at.x == 430,
		"clears belong to their piece");
	Check(!Parse("DRV_CRUSH 1\nworld X.esp 1\npiece line L\nstart 0 0 0 0 1 300\ncar A.esm 1 0 0 0 0 1 1\n", course, error, sizeof(error)),
		"a line without a finish is rejected");
	Check(!Parse("DRV_CRUSH 1\nworld X.esp 1\npiece pit P\nfinish 0 0 0\n", course, error, sizeof(error)), "a pit with a finish is rejected");
	Check(!Parse("DRV_CRUSH 1\nworld X.esp 1\ncar A.esm 1 0 0 0 0 1 1\n", course, error, sizeof(error)), "a car before any piece is rejected");
	Parse(kText, course, error, sizeof(error));

	{
		Grid along;
		for (unsigned c = 0; c < kColumns; c++) { along.Press(c, 2); along.Press(c, 3); }
		Check(TrackSpan(along, kColumns, 1, 0) >= kTrackSpan, "a tyre track down the car's length counts");
		Check(TrackSpan(along, kColumns, 0, 1) >= kTrackSpan, "and still counts read with the car turned a quarter");
		Grid across;
		for (unsigned r = 0; r < kRows; r++) { across.Press(8, r); across.Press(9, r); }
		Check(TrackSpan(across, kColumns, 1, 0) >= kTrackSpan, "a track across the middle counts");
		Grid end;
		for (unsigned r = 0; r < kRows; r++) { end.Press(0, r); end.Press(1, r); }
		Check(TrackSpan(end, kColumns, 1, 0) < kTrackSpan, "a wheel across the bumper does not");
		Grid corner;
		for (unsigned c = 0; c < 4; c++) for (unsigned r = 0; r < 3; r++) corner.Press(c, r);
		Check(TrackSpan(corner, kColumns, 1, 0) < kTrackSpan, "a clipped corner does not");
		Grid shallow;
		for (unsigned c = 0; c < kColumns; c++) shallow.amount[2 * kColumns + c] = 0.01f;
		Check(TrackSpan(shallow, kColumns, 1, 0) == 0, "a track barely touched does not");
		Check(TrackSpan(along, kColumns, 0, 0) == 0, "no length axis reads nothing");
	}

	float flat[kMaxPieceCars] = {};
	Frame frame;
	frame.riding = true;
	frame.crusher = true;
	frame.speed = 5;
	frame.flat = flat;
	{
		Run run;
		frame.position = { 0, -100, 0 }; frame.time = 0;
		Drive(course, 0, run, frame, Event::Start);
		frame.position = { 0, 50, 0 }; frame.time = 0.1f;
		Check(Drive(course, 0, run, frame, Event::Start) == 1 && run.active, "crossing the start starts a line run");
		flat[0] = 0.9f;
		frame.position = { 0, 800, 0 }; frame.time = 5;
		Check(Drive(course, 0, run, frame, Event::Crushed) == 1 && run.crushed == 1, "a flat car counts once");
		Check(Drive(course, 0, run, frame, Event::Crushed) == 0, "and only once");
		flat[1] = 0.75f;
		frame.position = { 0, 1900, 0 }; frame.time = 9;
		Drive(course, 0, run, frame, Event::Crushed);
		Result r;
		frame.position = { 0, 2100, 0 }; frame.time = 10;
		Check(Drive(course, 0, run, frame, Event::Finish, &r) == 1 && r.crushed == 2 && r.cars == 2 && r.seconds > 9.8f,
			"crossing the finish ends the run with its count and time");
		frame.position = { 0, -100, 0 }; frame.time = 20;
		Drive(course, 0, run, frame, Event::Start);
		frame.position = { 0, 50, 0 }; frame.time = 20.1f;
		Check(Drive(course, 0, run, frame, Event::Start) == 0, "an ended run waits for fresh cars");
		flat[0] = flat[1] = 0;
	}
	{
		Run run;
		frame.position = { 0, -100, 0 }; frame.time = 0;
		Drive(course, 0, run, frame, Event::Start);
		frame.position = { 0, 50, 0 }; frame.time = 0.1f;
		Drive(course, 0, run, frame, Event::Start);
		Result r;
		frame.position = { 400, 600, 0 }; frame.time = 1;
		Check(Drive(course, 0, run, frame, Event::Void, &r) == 1 && r.why == Why::Lane, "leaving the lane voids the run");
	}
	{
		Run run;
		frame.position = { 0, -100, 0 }; frame.time = 0;
		Drive(course, 0, run, frame, Event::Start);
		frame.position = { 0, 50, 0 }; frame.time = 0.1f;
		Drive(course, 0, run, frame, Event::Start);
		frame.speed = 0.2f;
		unsigned stalls = 0;
		Result r;
		for (int i = 1; i <= 60; i++) {
			frame.time = 0.1f + i * 0.1f;
			stalls += Drive(course, 0, run, frame, Event::Void, &r);
		}
		Check(stalls == 1 && r.why == Why::Stall && r.seconds > kStallSeconds, "sitting still stalls the run");
		frame.speed = 5;
	}
	{
		Run run;
		frame.position = { 0, -100, 0 }; frame.time = 0;
		Drive(course, 0, run, frame, Event::Start);
		frame.position = { 0, 50, 0 }; frame.time = 0.1f;
		Drive(course, 0, run, frame, Event::Start);
		frame.speed = 0.2f;
		frame.position = { 0, 520, 60 };
		unsigned voids = 0;
		for (int i = 1; i <= 100; i++) { frame.time = 0.1f + i * 0.1f; voids += Drive(course, 0, run, frame, Event::Void); }
		Check(voids == 0 && run.active, "crawling on a car never stalls");
		frame.speed = 5;
	}
	{
		Run run;
		frame.crusher = false;
		frame.position = { 0, -100, 0 }; frame.time = 0;
		Drive(course, 0, run, frame, Event::Refused);
		frame.position = { 0, 50, 0 }; frame.time = 0.1f;
		Check(Drive(course, 0, run, frame, Event::Refused) == 1 && !run.active, "a ride that cannot crush is turned away");
		frame.position = { 0, -100, 0 }; frame.time = 1;
		Drive(course, 0, run, frame, Event::Refused);
		frame.position = { 0, 50, 0 }; frame.time = 1.1f;
		Check(Drive(course, 0, run, frame, Event::Refused) == 0, "and told once");
		frame.crusher = true;
		frame.position = { 0, -100, 0 }; frame.time = 2;
		Drive(course, 0, run, frame, Event::Start);
		frame.position = { 0, 50, 0 }; frame.time = 2.1f;
		Check(Drive(course, 0, run, frame, Event::Start) == 1, "a crusher can still run it");
	}
	{
		Run run;
		frame.position = { 5000, -1500, 0 }; frame.time = 0;
		Drive(course, 1, run, frame, Event::Start);
		frame.position = { 5000, -1200, 0 }; frame.time = 0.1f;
		Check(Drive(course, 1, run, frame, Event::Start) == 1, "driving into the pit starts the clock");
		frame.airborne = true;
		for (int i = 0; i < 6; i++) { frame.time = 1 + i * 0.1f; frame.position = { 5000, -300.0f + i * 50, 0 }; Drive(course, 1, run, frame, Event::JumpOn); }
		frame.airborne = false;
		frame.position = { 5050, 10, 150 }; frame.time = 1.7f;
		Check(Drive(course, 1, run, frame, Event::JumpOn) == 1 && run.bonus == 1, "landing a jump on a car scores");
		frame.airborne = true; frame.time = 1.8f; Drive(course, 1, run, frame, Event::JumpOn);
		frame.time = 2.4f; Drive(course, 1, run, frame, Event::JumpOn);
		frame.airborne = false; frame.time = 2.5f;
		Check(Drive(course, 1, run, frame, Event::JumpOn) == 0, "the same car scores one landing");
		flat[0] = 0.9f;
		frame.time = 3;
		Drive(course, 1, run, frame, Event::Crushed);
		Result r;
		frame.time = 61;
		Check(Drive(course, 1, run, frame, Event::Finish, &r) == 1 && r.crushed == 1 && r.bonus == 1 && r.why == Why::Time,
			"the clock ends the pit with crushes and landings");
		flat[0] = 0;
	}
	{
		Run run;
		frame.position = { 5000, -1200, 0 }; frame.time = 0;
		Drive(course, 1, run, frame, Event::Start);
		frame.position = { 5000, 1290, 0 }; frame.time = 0.1f;
		Check(Drive(course, 1, run, frame, Event::Start) == 0, "already in the pit is no start");
	}
	{
		Run run;
		frame.position = { 10000, -900, 0 }; frame.time = 0;
		Drive(course, 2, run, frame, Event::Start);
		frame.position = { 10000, -700, 0 }; frame.time = 0.1f;
		Check(Drive(course, 2, run, frame, Event::Start) == 1, "crossing the tower start starts the climb");
		frame.position = { 10000, 0, 160 }; frame.time = 10;
		Check(Drive(course, 2, run, frame, Event::Finish) == 0, "the lower layer is not the top");
		unsigned finished = 0;
		Result r;
		for (int i = 0; i < 12; i++) {
			frame.position = { 10000, 140, 200 }; frame.time = 20 + i * 0.1f;
			finished += Drive(course, 2, run, frame, Event::Finish, &r);
		}
		Check(finished == 1 && r.seconds > 20 && r.seconds < 21, "sitting on the top layer finishes the climb");
	}
	{
		Run run;
		frame.position = { 10000, -900, 0 }; frame.time = 0;
		Drive(course, 2, run, frame, Event::Start);
		frame.position = { 10000, -700, 0 }; frame.time = 0.1f;
		Drive(course, 2, run, frame, Event::Start);
		Result r;
		frame.riding = false; frame.time = 1;
		Check(Drive(course, 2, run, frame, Event::Void, &r) == 1 && r.why == Why::Dismount, "getting off voids the climb");
		frame.riding = true;
	}
	Check(InBox({ 0, 200, 0 }, { 0, 0, 0 }, 1.5707964f, 235, 100) && !InBox({ 200, 0, 0 }, { 0, 0, 0 }, 1.5707964f, 235, 100),
		"a car turned a quarter runs along y");
	std::printf(s_failures ? "FAILED: %d\n" : "OK: 0 failures\n", s_failures);
	return s_failures ? 1 : 0;
}
