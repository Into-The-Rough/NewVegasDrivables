#include "../dynamics/DeckGrind.h"
#include <cstdio>
#include <string>

static int s_failures = 0;

static void Check(bool ok, const char* what)
{
	std::printf("%s %s\n", ok ? "PASS" : "FAIL", what);
	if (!ok) s_failures++;
}

using namespace DeckGrind;

static RailSet Rails(std::initializer_list<std::pair<Vec, Vec>> lines)
{
	RailSet set;
	set.world = 0x030801;
	for (const auto& line : lines) {
		if (MakeRail("test", line.first, line.second, set.rails[set.count])) continue;
		set.count++;
	}
	return set;
}

//a level board measured where its wheels stand, its hull with no clearance to sit down by
static Entry Enter(const RailSet& set, const State& s, Vec contact, Vec velocity, Vec nose, float dt)
{
	return FindEntry(set, s, contact, velocity, nose, {0, 0, 1}, 0, dt);
}

//a frame of the level body following the hold's velocity exactly, the grind measured from where its seat is
static Exit Ride(const RailSet& set, State& s, Vec& contact, float dt, float clearance = 0)
{
	Frame(s, dt, true);
	const Rail& rail = set.rails[s.grind.rail];
	Probe at = Measure(rail, Seat(contact, {0, 0, 1}, s.grind.kind, clearance));
	s.grind.along = at.along;
	Exit exit = Advance(set, s, dt);
	if (exit != Exit::None) return exit;
	const Rail& now = set.rails[s.grind.rail];
	Vec velocity = HoldVelocity(now, s.grind, Measure(now, Seat(contact, {0, 0, 1}, s.grind.kind, clearance)), dt);
	velocity.z -= kGravity * dt * 0.5f;
	contact = Add(contact, Scale(velocity, kUnitsPerMetre * dt));
	return Exit::None;
}

static Exit RideFor(const RailSet& set, State& s, Vec& contact, float hz, float seconds, float* when = nullptr)
{
	float dt = 1.0f / hz;
	int frames = (int)(seconds * hz + 0.5f);
	for (int i = 0; i < frames; i++) {
		Exit exit = Ride(set, s, contact, dt);
		if (exit != Exit::None) {
			if (when) *when = (i + 1) * dt;
			return exit;
		}
	}
	return Exit::None;
}

struct Body {
	float r[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
	Vec spin;
};

static Vec Column(const Body& b, int c) { return {b.r[0][c], b.r[1][c], b.r[2][c]}; }

static void Turn(Body& b, float dt)
{
	float w[3] = {b.spin.x * dt, b.spin.y * dt, b.spin.z * dt};
	for (int c = 0; c < 3; c++) {
		float v[3] = {b.r[0][c], b.r[1][c], b.r[2][c]};
		b.r[0][c] = v[0] + w[1] * v[2] - w[2] * v[1];
		b.r[1][c] = v[1] + w[2] * v[0] - w[0] * v[2];
		b.r[2][c] = v[2] + w[0] * v[1] - w[1] * v[0];
	}
	for (int c = 0; c < 3; c++) {
		for (int p = 0; p < c; p++) {
			float dot = b.r[0][c] * b.r[0][p] + b.r[1][c] * b.r[1][p] + b.r[2][c] * b.r[2][p];
			for (int i = 0; i < 3; i++) b.r[i][c] -= dot * b.r[i][p];
		}
		float length = std::sqrt(b.r[0][c] * b.r[0][c] + b.r[1][c] * b.r[1][c] + b.r[2][c] * b.r[2][c]);
		for (int i = 0; i < 3; i++) b.r[i][c] /= length;
	}
}

static Body Yawed(float degrees)
{
	Body b;
	float a = degrees * 0.0174533f, c = std::cos(a), s = std::sin(a);
	b.r[0][0] = c;
	b.r[1][0] = s;
	b.r[0][1] = -s;
	b.r[1][1] = c;
	return b;
}

static void Hold(Body& b, const Rail& rail, Kind kind, float seconds)
{
	const float dt = 1.0f / 120.0f;
	for (float t = 0; t < seconds; t += dt) {
		b.spin = HoldSpin(rail, kind, Column(b, 0), Column(b, 1), Column(b, 2), b.spin, dt);
		Turn(b, dt);
	}
}

int main()
{
	{
		const char* sample = "DRV_GRIND 1\r\nworld New Vegas Drivables.esm 030801\r\n"
							 "rail sample_flat 27000 17600 60 27400 17600 60\r\n"
							 "rail sample_down 27500 17900 180 27500 17500 90\r\n";
		RailSet set;
		char error[96] = {};
		unsigned rejects = 0;
		bool ok = Parse(sample, set, error, sizeof(error), [&](unsigned, const char*) { rejects++; });
		Check(ok && set.count == 2 && set.world == 0x030801 && !std::strcmp(set.plugin, "New Vegas Drivables.esm") && !rejects,
			"the sample file loads two rails in the Thunderdome");
		Check(!std::strcmp(set.rails[0].name, "sample_flat") && std::fabs(set.rails[0].length - 400) < 0.01f
				&& std::fabs(set.rails[1].dir.z + 90.0f / std::sqrt(400.0f * 400 + 90 * 90)) < 1e-4f,
			"each rail keeps its name, length and slope");
	}
	{
		const char* text = "# grinds\nDRV_GRIND 1\nworld New Vegas Drivables.esm 030801\n"
						   "rail short 0 0 0 5 0 0\n"
						   "rail wall 0 0 0 10 0 200\n"
						   "rail nan 0 0 nan 100 0 0\n"
						   "rail missing 0 0 0 100 0\n"
						   "rail extra 0 0 0 100 0 0 7\n"
						   "ledge l 0 0 0 100 0 0\n"
						   "rail good 0 0 0 100 0 0\n";
		RailSet set;
		char error[96] = {};
		std::string why;
		unsigned rejects = 0, lastLine = 0;
		bool ok = Parse(text, set, error, sizeof(error), [&](unsigned line, const char* reason) {
			rejects++;
			lastLine = line;
			why += reason;
			why += ";";
		});
		Check(ok && set.count == 1 && rejects == 6 && lastLine == 9, "a degenerate, steep, broken or unknown line is rejected and the good rail kept");
		Check(why.find("too short") != std::string::npos && why.find("too steep") != std::string::npos
				&& why.find("not a number") != std::string::npos && why.find("unknown key") != std::string::npos,
			"each rejected line says why");
	}
	{
		RailSet set;
		char error[96] = {};
		auto none = [](unsigned, const char*) {
		};
		Check(!Parse("DRV_STUNTS 1\nworld A.esm 1\n", set, error, sizeof(error), none) && std::strstr(error, "DRV_GRIND"),
			"another file's header fails the whole file");
		Check(!Parse("DRV_GRIND 1\nrail a 0 0 0 100 0 0\n", set, error, sizeof(error), none) && std::strstr(error, "no world"),
			"a file without a world fails");
		Check(!Parse("DRV_GRIND 1\nworld A.esm zz\n", set, error, sizeof(error), none), "a bad world fails");
		Check(!Parse("", set, error, sizeof(error), none) && !Parse(nullptr, set, error, sizeof(error), none), "an empty file fails");
		std::string many = "DRV_GRIND 1\nworld A.esm 800\n";
		for (unsigned i = 0; i < kMaxRails + 3; i++) many += "rail r 0 " + std::to_string(i * 10) + " 0 100 " + std::to_string(i * 10) + " 0\n";
		unsigned rejects = 0;
		Check(Parse(many.c_str(), set, error, sizeof(error), [&](unsigned, const char*) { rejects++; }) && set.count == kMaxRails && rejects == 3,
			"rails past the limit are rejected, the rest load");
	}

	RailSet flat = Rails({{{0, 0, 60}, {400, 0, 60}}});
	{
		State s;
		Entry e = Enter(flat, s, {200, 5, 70}, {4, 0, -3}, {1, 0, 0}, 1.0f / 60);
		Check(e.ok && e.kind == Kind::FiftyFifty && std::fabs(e.speed - 4) < 1e-4f && std::fabs(e.along - 200) < 0.01f,
			"a board coming down onto the rail along it locks on as a 50-50");
		Check(std::fabs(e.miss - std::sqrt(125.0f)) < 0.01f && e.angle < 0.01f, "the entry reports its miss and angle");
		Check(!Enter(flat, s, {200, 5, 50}, {4, 0, -3}, {1, 0, 0}, 1.0f / 60).ok, "a board passing under the rail is not caught");
		Check(!Enter(flat, s, {200, 5, 50}, {4, 0, 2}, {1, 0, 0}, 1.0f / 60).ok, "nor one rising up past it from below");
		Check(Enter(flat, s, {200, 30, 65}, {4, 0, -3}, {1, 0, 0}, 1.0f / 60).ok
				&& Enter(flat, s, {200, 5, 98}, {4, 0, -3}, {1, 0, 0}, 1.0f / 60).ok,
			"a board falling half a metre to the side of the rail or over it is taken");
		Check(!Enter(flat, s, {200, 45, 65}, {4, 0, -3}, {1, 0, 0}, 1.0f / 60).ok, "a board too far to the side is not caught");
		Check(!Enter(flat, s, {200, 5, 110}, {4, 0, -3}, {1, 0, 0}, 1.0f / 60).ok, "nor one still well above it");
		{
			//a board taken from the edge of the reach is drawn onto the rail and stays held on the way
			State far;
			Frame(far, 1.0f / 60, true);
			Vec contact{20, 34, 100};
			Entry entry = Enter(flat, far, contact, {4, 0, -3}, {1, 0, 0}, 1.0f / 60);
			Begin(far, entry);
			bool held = entry.ok;
			float worst = 0;
			for (int i = 0; i < 60 && held; i++) {
				held = Ride(flat, far, contact, 1.0f / 60) == Exit::None;
				Probe at = Measure(flat.rails[0], contact);
				if (at.offset > kLostDistance || std::fabs(at.height) > kLostDistance) held = false;
				if (i == 59) worst = std::sqrt(at.offset * at.offset + at.height * at.height);
			}
			Check(held && worst < 1.0f, "a board taken from the edge of the reach is on the rail within a second");
		}
		{
			State gate;
			Frame(gate, 1.0f / 60, false);
			Check(!InReach(gate), "a board that has not left the ground takes no rail");
			Frame(gate, 1.0f / 60, true);
			for (int i = 0; i < 10; i++) Frame(gate, 1.0f / 60, false);
			Check(InReach(gate), "one whose wheels found the bar a moment ago still does");
			for (int i = 0; i < 10; i++) Frame(gate, 1.0f / 60, false);
			Check(!InReach(gate), "one rolling on the ground a third of a second later does not");
			Check(!Clear(3.0f, 3.0f) && !Clear(5.0f, 3.0f) && Clear(40.0f, 3.0f), "a low ollie is in the air by the gap under its wheels, a bump is not");
			Check(!Clear(50.0f, 48.8f) && !Clear(0.0f / 0.0f, 3.0f), "a board down on a bar is not, nor a bad reading");
		}
		Check(!Enter(flat, s, {200, 5, 70}, {1.0f, 0, -3}, {1, 0, 0}, 1.0f / 60).ok, "a slow board is not caught");
		Check(!Enter(flat, s, {200, 5, 70}, {4, 0, 2}, {1, 0, 0}, 1.0f / 60).ok, "a board still rising is not caught");
		Check(!Enter(flat, s, {420, 0, 65}, {4, 0, -3}, {1, 0, 0}, 1.0f / 60).ok, "a board past the rail's end is not caught");
		Check(Enter(flat, s, {200, 5, 52}, {4, 0, -18}, {1, 0, 0}, 1.0f / 30).ok, "a fast drop that crossed the top within the frame is caught");
		Entry back = Enter(flat, s, {200, 0, 64}, {-3, 0, -1}, {-1, 0, 0}, 1.0f / 60);
		Check(back.ok && back.speed < 0 && back.kind == Kind::FiftyFifty, "a board running the other way locks on with its speed reversed");
		Check(Enter(flat, s, {200, 0, 64}, {3, 0, -1}, {-1, 0, 0}, 1.0f / 60).kind == Kind::FiftyFifty, "a board tail first is still a 50-50");
		Check(Enter(flat, s, {200, 0, 64}, {3, 3, -1}, {0.5f, 0.866f, 0}, 1.0f / 60).kind == Kind::Boardslide,
			"a board 60 degrees across the rail is a boardslide");
		Check(Enter(flat, s, {200, 0, 64}, {3, 1, -1}, {0.866f, 0.5f, 0}, 1.0f / 60).kind == Kind::FiftyFifty, "30 degrees is a 50-50");
		Entry side = Enter(flat, s, {200, 0, 64}, {3, 3, -1}, {0.5f, 0.866f, 0}, 1.0f / 60);
		Check(std::fabs(side.speed - 3) < 1e-4f && std::fabs(side.angle - 0.785398f) < 0.001f, "only the speed along the rail is kept");
	}
	{
		RailSet two = Rails({{{0, 0, 60}, {400, 0, 60}}, {{0, 10, 60}, {400, 10, 60}}});
		State s;
		Entry e = Enter(two, s, {200, 8, 65}, {4, 0, -1}, {1, 0, 0}, 1.0f / 60);
		Check(e.ok && e.rail == 1, "of two rails the nearer is taken");
	}
	{
		State s;
		Begin(s, Enter(flat, s, {100, 0, 60}, {4, 0, -1}, {1, 0, 0}, 1.0f / 60));
		Vec contact = {100, 0, 60};
		float when = 0;
		Exit exit = RideFor(flat, s, contact, 60, 3, &when);
		float expect = 300.0f / kUnitsPerMetre / 4;
		Check(exit == Exit::End && !s.grind.active, "a 50-50 rides off the rail's end");
		Check(when > expect * 0.98f && when < expect * 1.25f && s.grind.speed > 2.5f && s.grind.speed < 4, "carrying its speed less a little friction");
		Check(std::fabs(contact.y) < 0.01f && std::fabs(contact.z - 60) < 0.5f, "held on the line at the rail's height");
		Check(!Enter(flat, s, {390, 0, 62}, {4, 0, -1}, {1, 0, 0}, 1.0f / 60).ok, "the rail just left is locked out");
		for (int i = 0; i < 40; i++) Frame(s, 1.0f / 60, true);
		Check(Enter(flat, s, {390, 0, 62}, {4, 0, -1}, {1, 0, 0}, 1.0f / 60).ok, "and open again after the lockout");
	}
	{
		State s;
		Begin(s, Enter(flat, s, {300, 0, 60}, {-4, 0, -1}, {-1, 0, 0}, 1.0f / 60));
		Vec contact = {300, 0, 60};
		Exit exit = RideFor(flat, s, contact, 60, 3);
		Check(exit == Exit::End && contact.x < 10, "a board running the other way leaves by the rail's first end");
	}
	{
		State s;
		Begin(s, Enter(flat, s, {10, 0, 60}, {2, 0, -1}, {1, 0, 0}, 1.0f / 60));
		Vec contact = {10, 0, 60};
		float when = 0;
		Exit exit = RideFor(flat, s, contact, 60, 5, &when);
		float expect = (2.0f - kDropSpeed) / kFiftyFiftyFriction;
		Check(exit == Exit::Slow && std::fabs(when - expect) < 0.05f, "friction drops a slow 50-50 off the rail once under the drop speed");
		State b;
		Begin(b, Enter(flat, b, {10, 0, 60}, {2, 2, -1}, {0, 1, 0}, 1.0f / 60));
		Vec slide = {10, 0, 60};
		float slideWhen = 0;
		Check(b.grind.kind == Kind::Boardslide && RideFor(flat, b, slide, 60, 5, &slideWhen) == Exit::Slow && slideWhen < when,
			"a boardslide drags to a stop sooner");
	}
	RailSet down = Rails({{{0, 0, 300}, {600, 0, 0}}});
	{
		State s;
		Begin(s, Enter(down, s, {50, 0, 275}, {3, 0, -3}, {1, 0, 0}, 1.0f / 60));
		float start = s.grind.speed;
		Vec contact = {50, 0, 275};
		RideFor(down, s, contact, 60, 0.5f);
		Check(s.grind.active && s.grind.speed > start + 1.0f, "a board grinding down a handrail gains speed");
		State up;
		Begin(up, Enter(down, up, {550, 0, 25}, {-5, 0, 1}, {-1, 0, 0}, 1.0f / 60));
		float upStart = up.grind.speed;
		Vec climb = {550, 0, 25};
		float when = 0;
		Exit exit = RideFor(down, up, climb, 60, 3, &when);
		Check(upStart < -4 && exit == Exit::Slow && when < 1.5f, "one grinding up it loses speed and drops off");
	}
	{
		float speed[2], along[2];
		float rates[2] = {30, 144};
		for (int i = 0; i < 2; i++) {
			State s;
			Begin(s, Enter(down, s, {50, 0, 275}, {3, 0, -3}, {1, 0, 0}, 1.0f / 60));
			s.grind.along = 50 * std::sqrt(1 + 0.25f);
			float dt = 1.0f / rates[i];
			for (int f = 0; f < (int)rates[i]; f++) {
				Frame(s, dt, true);
				Advance(down, s, dt);
			}
			speed[i] = s.grind.speed;
			along[i] = s.grind.along;
		}
		Check(std::fabs(speed[0] - speed[1]) < 0.01f && std::fabs(along[0] - along[1]) < 0.5f, "30 and 144 Hz agree after a second on a sloped rail");
		float flatSpeed[2];
		for (int i = 0; i < 2; i++) {
			State s;
			Begin(s, Enter(flat, s, {10, 0, 60}, {3, 3, -1}, {0, 1, 0}, 1.0f / 60));
			float dt = 1.0f / rates[i];
			for (int f = 0; f < (int)rates[i]; f++) {
				Frame(s, dt, true);
				Advance(flat, s, dt);
			}
			flatSpeed[i] = s.grind.speed;
		}
		Check(std::fabs(flatSpeed[0] - flatSpeed[1]) < 0.01f, "and on a level rail");
	}
	{
		RailSet chain = Rails({{{0, 0, 60}, {200, 0, 60}}, {{203, 1, 60}, {500, 1, 60}}, {{200, 0, 60}, {200, 300, 60}}});
		State s;
		Begin(s, Enter(chain, s, {150, 0, 60}, {5, 0, -1}, {1, 0, 0}, 1.0f / 60));
		Vec contact = {150, 0, 60};
		Exit exit = RideFor(chain, s, contact, 60, 0.6f);
		Check(exit == Exit::None && s.grind.active && s.grind.rail == 1 && s.grind.handovers == 1, "a rail starting in line at the end takes the board on");
		Check(s.grind.speed > 4.2f && contact.x > 210, "with its speed, onto the next rail");
		RailSet gap = Rails({{{0, 0, 60}, {200, 0, 60}}, {{205, 0, 60}, {500, 0, 60}}});
		State slow;
		Begin(slow, Enter(gap, slow, {150, 0, 60}, {2.5f, 0, -1}, {1, 0, 0}, 1.0f / 144));
		Vec crawl = {150, 0, 60};
		Exit across = RideFor(gap, slow, crawl, 144, 0.6f);
		Check(across == Exit::None && slow.grind.active && slow.grind.rail == 1 && crawl.x > 210,
			"a board handed on across a gap rides the frames short of the next rail's start");
		RailSet stairs = Rails({{{0, 0, 120}, {200, 0, 120}}, {{200, 0, 120}, {390, 0, 37}}});
		State flight;
		Begin(flight, Enter(stairs, flight, {120, 0, 120}, {4, 0, -1}, {1, 0, 0}, 1.0f / 60));
		Vec down = {120, 0, 120};
		RideFor(stairs, flight, down, 60, 0.5f);
		Check(flight.grind.active && flight.grind.rail == 1 && flight.grind.speed > 4, "a handrail's kink from its landing down the flight hands the board on");
		RailSet corner = Rails({{{0, 0, 60}, {200, 0, 60}}, {{200, 0, 60}, {200, 300, 60}}});
		State c;
		Begin(c, Enter(corner, c, {150, 0, 60}, {5, 0, -1}, {1, 0, 0}, 1.0f / 60));
		Vec turn = {150, 0, 60};
		Check(RideFor(corner, c, turn, 60, 1) == Exit::End, "a rail meeting at a corner does not");
		RailSet reversed = Rails({{{0, 0, 60}, {200, 0, 60}}, {{500, 0, 60}, {202, 0, 60}}});
		State r;
		Begin(r, Enter(reversed, r, {150, 0, 60}, {5, 0, -1}, {1, 0, 0}, 1.0f / 60));
		Vec on = {150, 0, 60};
		RideFor(reversed, r, on, 60, 0.6f);
		Check(r.grind.active && r.grind.rail == 1 && r.grind.speed < -4.2f, "a next rail drawn the other way round is ridden backwards along its direction");
	}
	{
		Check(Sink(Kind::FiftyFifty, 10) == kTruckDepth && Sink(Kind::Boardslide, 10) == kDeckDepth && kTruckDepth > 0 && kTruckDepth < kDeckDepth,
			"a 50-50 sits down onto its trucks, a boardslide deeper onto its deck");
		Check(Sink(Kind::FiftyFifty, 1.2f) == 1.2f && Sink(Kind::Boardslide, 1.4f) == 1.4f, "the hull's floor goes no deeper than the rail's top");
		Check(Sink(Kind::Boardslide, 0) == 0 && Sink(Kind::Boardslide, -3) == 0 && Sink(Kind::Boardslide, NAN) == 0,
			"a hull with no clearance, or a bad one, rides on its wheels");
		Vec seat = Seat({200, 0, 60}, {0, 0, 1}, Kind::FiftyFifty, 10);
		Vec tilted = Seat({200, 0, 60}, {0.6f, 0, 0.8f}, Kind::Boardslide, 10);
		Check(seat.x == 200 && seat.y == 0 && std::fabs(seat.z - (60 + kTruckDepth)) < 1e-4f
				&& std::fabs(tilted.x - (200 + 0.6f * kDeckDepth)) < 1e-4f && std::fabs(tilted.z - (60 + 0.8f * kDeckDepth)) < 1e-4f,
			"the seat is up the deck's own up from the wheels");
		State s;
		Check(FindEntry(flat, s, {200, 0, 53}, {3, 3, -1}, {0, 1, 0}, {0, 0, 1}, 10, 1.0f / 60).ok
				&& !FindEntry(flat, s, {200, 0, 53}, {4, 0, -1}, {1, 0, 0}, {0, 0, 1}, 10, 1.0f / 60).ok,
			"wheels 7 units under the top leave the deck of a board across the rail in reach, not the trucks of one along it");
		Check(!FindEntry(flat, s, {200, 0, 60}, {4, 0, -1}, {1, 0, 0}, {NAN, 0, 1}, 10, 1.0f / 60).ok, "a bad deck axis finds no rail");
		for (int kind = 0; kind < 2; kind++) {
			bool slide = kind == 1;
			float clearance = slide ? 1.3f : 10.0f;
			State on;
			Frame(on, 1.0f / 60, true);
			Vec contact{20, 6, 66};
			Entry entry = FindEntry(flat, on, contact, slide ? Vec{3, 3, -1} : Vec{4, 0, -1}, slide ? Vec{0, 1, 0} : Vec{1, 0, 0}, {0, 0, 1},
				clearance, 1.0f / 60);
			Begin(on, entry);
			bool held = entry.ok && entry.kind == (slide ? Kind::Boardslide : Kind::FiftyFifty);
			for (int i = 0; i < 60 && held; i++) held = Ride(flat, on, contact, 1.0f / 60, clearance) == Exit::None;
			float under = 60 - contact.z;
			Check(held && std::fabs(contact.y) < 0.1f && std::fabs(under - (slide ? 1.3f : kTruckDepth)) < 0.1f,
				slide ? "a boardslide is held down to its hull's floor, short of its deck" : "a 50-50 is held with its wheels hanging the trucks' depth under the top");
		}
	}
	{
		Probe on = Measure(flat.rails[0], {200, 0, 60});
		Grind g;
		g.speed = 4;
		Vec v = HoldVelocity(flat.rails[0], g, on, 1.0f / 60);
		Check(std::fabs(v.x - 4) < 1e-4f && std::fabs(v.y) < 1e-4f && std::fabs(v.z - 0.5f * kGravity / 60) < 1e-4f,
			"on the line the hold is the rail speed and the frame's gravity");
		Vec off = HoldVelocity(flat.rails[0], g, Measure(flat.rails[0], {200, 20, 80}), 1.0f / 60);
		Check(off.y < 0 && off.z < 0 && std::fabs(std::sqrt(off.y * off.y + (off.z - 0.5f * kGravity / 60) * (off.z - 0.5f * kGravity / 60)) - kHoldMostCorrection) < 0.01f,
			"off the line it pulls back onto it, capped");
		Probe bad;
		bad.height = NAN;
		Vec safe = HoldVelocity(flat.rails[0], g, bad, 1.0f / 60);
		Check(Finite(safe), "a bad measurement leaves the rail speed");
	}
	{
		Body b = Yawed(30);
		b.spin = {1, -1, 2};
		Hold(b, flat.rails[0], Kind::FiftyFifty, 1);
		Check(Column(b, 0).x > 0.995f && Column(b, 2).z > 0.995f, "a 50-50 turns the nose onto the rail and the deck level");
		Body t = Yawed(160);
		Hold(t, flat.rails[0], Kind::FiftyFifty, 1);
		Check(Column(t, 0).x < -0.995f, "a board tail first keeps its tail to the line");
		Body s = Yawed(70);
		Hold(s, flat.rails[0], Kind::Boardslide, 1);
		Check(Column(s, 0).y > 0.995f && Column(s, 2).z > 0.995f, "a boardslide squares across the rail");
		Body d;
		Hold(d, down.rails[0], Kind::FiftyFifty, 1.5f);
		Check(std::fabs(Dot(Column(d, 0), down.rails[0].dir) - 1) < 0.005f && std::fabs(Column(d, 1).z) < 0.01f,
			"on a handrail the nose follows its slope and the deck stays level across");
		Body ds = Yawed(90);
		Hold(ds, down.rails[0], Kind::Boardslide, 1.5f);
		Check(std::fabs(Column(ds, 0).z) < 0.01f && std::fabs(Dot(Column(ds, 2), RailUp(down.rails[0])) - 1) < 0.005f,
			"a boardslide down it lies level across and square to the slope");
		Vec spin = {1, 2, 3};
		Vec same = HoldSpin(flat.rails[0], Kind::FiftyFifty, {NAN, 0, 0}, {0, 1, 0}, {0, 0, 1}, spin, 1.0f / 60);
		Check(same.x == 1 && same.y == 2 && same.z == 3, "a bad body leaves the spin alone");
		same = HoldSpin(flat.rails[0], Kind::FiftyFifty, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, spin, 0);
		Check(same.x == 1 && same.y == 2 && same.z == 3, "a bad frame time leaves the spin alone");
		Body far = Yawed(44);
		Vec first = HoldSpin(flat.rails[0], Kind::FiftyFifty, Column(far, 0), Column(far, 1), Column(far, 2), Vec(), 1);
		Check(Length(first) <= kMaxSpin + 1e-4f, "the hold never spins past its cap");
	}
	{
		State s;
		Check(!Enter(flat, s, {NAN, 0, 60}, {4, 0, -1}, {1, 0, 0}, 1.0f / 60).ok, "a bad position finds no rail");
		Check(!Enter(flat, s, {200, 0, 60}, {4, NAN, -1}, {1, 0, 0}, 1.0f / 60).ok, "nor a bad velocity");
		Check(!Enter(flat, s, {200, 0, 60}, {4, 0, -1}, {1, 0, 0}, 0).ok && !Enter(flat, s, {200, 0, 60}, {4, 0, -1}, {1, 0, 0}, 1).ok,
			"nor a bad frame time");
		RailSet none;
		Check(!Enter(none, s, {200, 0, 60}, {4, 0, -1}, {1, 0, 0}, 1.0f / 60).ok, "an empty set finds nothing");
		Begin(s, Enter(flat, s, {200, 0, 60}, {4, 0, -1}, {1, 0, 0}, 1.0f / 60));
		float along = s.grind.along;
		Check(Advance(flat, s, 0) == Exit::None && Advance(flat, s, NAN) == Exit::None && s.grind.along == along && s.grind.active,
			"a bad frame time leaves the grind as it was");
		s.grind.speed = NAN;
		Check(Advance(flat, s, 1.0f / 60) == Exit::Lost && !s.grind.active, "a broken grind ends as lost");
		Frame(s, 1, true);
		Begin(s, Enter(flat, s, {100, 0, 60}, {4, 0, -1}, {1, 0, 0}, 1.0f / 60));
		s.grind.rail = 9;
		Check(Advance(flat, s, 1.0f / 60) == Exit::Lost && !s.grind.active, "so does one on a rail that is not loaded");
		State idle;
		Check(Advance(flat, idle, 1.0f / 60) == Exit::None, "no grind, nothing to advance");
		Begin(idle, Entry());
		Check(!idle.grind.active, "a failed entry begins nothing");
	}
	{
		Rail east;
		Check(!MakeRail("east", {0, 0, 50}, {400, 0, 50}, east), "a rail running east");
		Grind slide;
		slide.active = true;
		slide.kind = Kind::Boardslide;
		slide.speed = 5;
		Check(Leading(east, slide, {1, 0, 0}) == -1, "a board sliding east with its left side east leads with its left");
		Check(Leading(east, slide, {-1, 0, 0}) == 1, "turned the other way it leads with its right");
		slide.speed = -5;
		Check(Leading(east, slide, {1, 0, 0}) == 1 && Leading(east, slide, {-1, 0, 0}) == -1, "sliding back along the rail swaps the side that leads");
		slide.kind = Kind::FiftyFifty;
		Check(Leading(east, slide, {1, 0, 0}) == 0, "a board along its rail leads with neither side");
		slide.kind = Kind::Boardslide;
		slide.active = false;
		Check(Leading(east, slide, {1, 0, 0}) == 0, "a board on no rail leads with neither side");
		slide.active = true;
		Check(Leading(east, slide, {0.0f / 0.0f, 0, 0}) == 0, "a broken axis leads with neither side");
		Check(std::fabs(Drawn(Kind::Boardslide, 1.3f) - (kDeckDepth - 1.3f)) < 1e-5f && Drawn(Kind::FiftyFifty, 1.3f) == 0 && Drawn(Kind::Boardslide, 10) == 0,
			"the drawing sinks what the hull could not, nothing when the hull went all the way");
		float slow = 0, fast = 0;
		for (int i = 0; i < 15; i++) slow = SettleDrawn(slow, 3.35f, 1.0f / 30);
		for (int i = 0; i < 72; i++) fast = SettleDrawn(fast, 3.35f, 1.0f / 144);
		Check(slow == 3.35f && fast == 3.35f, "it is down on the rail in half a second at any frame rate");
		for (int i = 0; i < 30; i++) slow = SettleDrawn(slow, 0, 1.0f / 60);
		Check(slow == 0 && SettleDrawn(2, 0, 0) == 2 && SettleDrawn(2, 0.0f / 0.0f, 0.016f) == 2, "and rises off it again, a frozen frame or a broken target holds");
		RailSet one;
		one.rails[one.count++] = east;
		Check(Near(one, {200, 1500, 0}, 2000) && !Near(one, {200, 2100, 0}, 2000), "a board beside a rail is near it, one far to its side is not");
		Check(Near(one, {1800, 0, 0}, 2000) && !Near(one, {2500, 0, 0}, 2000) && Near(one, {-1900, 0, 300}, 2000),
			"past a rail's end the distance is to that end, on the ground plan");
		Check(!Near(RailSet(), {0, 0, 0}, 2000) && !Near(one, {0.0f / 0.0f, 0, 0}, 2000) && !Near(one, {0, 0, 0}, 0),
			"no rails, a broken point or no reach is not near");
	}
	if (s_failures) {
		std::printf("%d failures\n", s_failures);
		return 1;
	}
	std::puts("deck grind passed");
	return 0;
}
