#include "../dynamics/RaceAnnouncerCore.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <set>
#include <string>
#include <vector>

using namespace RaceAnnouncerCore;

constexpr float RaceFlyby_kSeconds = 5.5f;
static int s_failures = 0;

static void Check(bool pass, const char* name)
{
	std::printf("%s %s\n", pass ? "PASS" : "FAIL", name);
	if (!pass) ++s_failures;
}

struct TableClips : Clips {
	std::map<std::string, float> seconds;
	float fixed = 0;

	bool Find(const char* name, float& out) const override
	{
		auto found = seconds.find(name);
		if (found == seconds.end()) return false;
		out = fixed > 0 ? fixed : found->second;
		return true;
	}
};

static TableClips s_all;
static std::vector<std::pair<std::string, std::string>> s_rides;
static const char* kDrivers[] = {"Easy Pete", "Sunny Smiles", "Chet", "Trudy", "Doc Mitchell", "Boone", "Cass"};
static std::vector<std::string> s_courses;

static void Load(const char* clips, const char* rides, const char* courses)
{
	std::ifstream in(clips);
	std::string line;
	while (std::getline(in, line)) {
		if (!line.empty() && line.back() == '\r') line.pop_back();
		size_t a = line.find('\t'), b = line.find('\t', a + 1);
		if (a == std::string::npos) continue;
		s_all.seconds[line.substr(0, a)] = std::stof(line.substr(a + 1, b - a - 1));
	}
	std::ifstream ride(rides);
	while (std::getline(ride, line)) {
		if (!line.empty() && line.back() == '\r') line.pop_back();
		size_t a = line.find('\t');
		if (a != std::string::npos) s_rides.push_back({line.substr(0, a), line.substr(a + 1)});
	}
	std::ifstream course(courses);
	while (std::getline(course, line))
		if (!line.empty()) s_courses.push_back(line);
}

static std::string RideSlug(const char* display)
{
	for (auto& ride : s_rides)
		if (!strcasecmp(ride.second.c_str(), display)) return ride.first;
	return "the_challenger";
}

struct Said {
	float at, seconds;
	std::string clip;
	Id line;
};

struct Sim {
	Director d;
	TableClips clips = s_all;
	Facts f;
	RaceCore::Track track;
	float speed[RaceCore::kRacers] = {};
	std::vector<Said> said;
	std::vector<std::string> missing;
	float t = 0;
	std::string names[RaceCore::kRacers];

	Sim(unsigned entrants, unsigned level = 2, float fixed = 0, const char* ride = "Hotrod", unsigned laps = 3)
	{
		clips.fixed = fixed;
		track.count = 64;
		track.length = 64000;
		for (unsigned i = 0; i < track.count; ++i) {
			float a = 2 * RaceCore::kPi * i / track.count, r = track.length / (2 * RaceCore::kPi);
			track.points[i] = {r * std::sin(a), r * std::cos(a), 0};
		}
		f.track = &track;
		f.entrants = entrants;
		f.laps = laps;
		f.course = "Mojave Oval";
		f.ride = ride;
		f.kind = kCars;
		f.raiders = 2;
		names[0] = "You";
		for (unsigned i = 1; i < entrants; ++i) names[i] = kDrivers[(i - 1) % 7];
		d.SetLevel(level);
		for (unsigned i = 0; i < entrants; ++i) {
			f.racers[i].score = -500.0 * i;
			f.racers[i].present = true;
		}
	}

	void Begin()
	{
		f.gridOpen = true;
		Names n;
		CourseSlug(f.course, n.course, sizeof n.course);
		Copy(n.ride, sizeof n.ride, RideSlug(f.ride).c_str());
		for (unsigned i = 1; i < f.entrants; ++i) {
			f.racers[i].name = names[i].c_str();
			Slug(names[i].c_str(), n.drivers[i], sizeof n.drivers[i]);
		}
		d.Begin(n, &clips, 7);
	}

	void Go()
	{
		f.phase = Phase::Running;
		f.time = 0;
		for (unsigned i = 0; i < f.entrants; ++i) {
			f.racers[i].started = true;
			if (!speed[i]) speed[i] = 2000;
		}
	}

	template<class Each> void Run(float seconds, Each each)
	{
		const float dt = 1.0f / 60;
		for (float end = t + seconds; t < end - 1e-4f; t += dt) {
			each(t);
			if (f.phase == Phase::Running) {
				f.time += dt;
				for (unsigned i = 0; i < f.entrants; ++i) {
					RacerFacts& r = f.racers[i];
					if (r.finished || r.dnf) continue;
					r.score += speed[i] * dt;
					r.distance = (float)r.score;
					r.laps = r.score > 0 ? (unsigned)(r.score / track.length) : 0;
					RaceCore::Sample at = RaceCore::At(track, r.distance);
					r.x = at.p.x;
					r.y = at.p.y;
					r.heading = std::atan2(at.forward.x, at.forward.y);
					r.speed = speed[i] / RaceCore::kUnits;
				}
			}
			Output out;
			d.Update(f, dt, true, out);
			f.momentCount = 0;
			if (out.speak) said.push_back({t, out.speech.seconds, out.speech.clip, out.speech.line});
			for (unsigned k = 0; k < out.missingCount; ++k) missing.push_back(out.missing[k]);
		}
	}

	void Run(float seconds)
	{
		Run(seconds, [](float) {});
	}

	void Moment(RaceAnnouncerCore::Moment kind, unsigned racer)
	{
		f.moments[f.momentCount].kind = kind;
		f.moments[f.momentCount++].racer = racer;
	}

	unsigned Count(Id line) const
	{
		unsigned n = 0;
		for (auto& s : said) n += s.line == line;
		return n;
	}

	const Said* First(Id line) const
	{
		for (auto& s : said)
			if (s.line == line) return &s;
		return nullptr;
	}
};

//one voice, the quiet gap after every line, a chained line straight after its parent
static bool Spaced(const std::vector<Said>& said)
{
	for (size_t k = 1; k < said.size(); ++k) {
		float end = said[k - 1].at + said[k - 1].seconds, gap = said[k].line == Nose || said[k].line == Away ? 0 : kQuietGap;
		if (said[k].at < end + gap - .02f) {
			std::printf("  %s at %.2f after %s ending %.2f\n", said[k].clip.c_str(), said[k].at, said[k - 1].clip.c_str(), end);
			return false;
		}
	}
	return true;
}

static void Dump(const char* title, const std::vector<Said>& said)
{
	if (!getenv("ANNOUNCER_DUMP")) return;
	std::printf("  %s\n", title);
	for (auto& s : said) std::printf("    %7.2f %5.2f %s\n", s.at, s.seconds, s.clip.c_str());
}

static unsigned PeakMinute(const std::vector<Said>& said)
{
	unsigned peak = 0;
	for (size_t k = 0; k < said.size(); ++k) {
		unsigned n = 0;
		for (size_t j = k; j < said.size() && said[j].at < said[k].at + 60; ++j) n += kLines[said[j].line].prio > 1;
		if (n > peak) peak = n;
	}
	return peak;
}

static void FormableNames()
{
	Director d;
	TableClips clips = s_all;
	unsigned formed = 0, missing = 0, outside = 0;
	std::set<std::string> reached;
	std::vector<std::string> rides;
	for (auto& ride : s_rides) rides.push_back(ride.first);
	rides.push_back("the_challenger");
	for (unsigned line = 0; line < LineCount; ++line) {
		const Line& def = kLines[line];
		std::vector<unsigned> numbers = {0}, places = {0};
		if (def.axes & kNumber) {
			numbers.clear();
			for (unsigned n = line == LapsN ? 2 : 2; n <= (line == LapsN ? 10u : 9u); ++n) numbers.push_back(n);
		}
		if (def.axes & kPlace) {
			places.clear();
			unsigned lo = line == MidR ? 4 : 2, hi = line == RunningR ? 8 : 7;
			for (unsigned p = lo; p <= hi; ++p) places.push_back(p);
		}
		std::vector<std::string> courses = (def.axes & kCourse) ? s_courses : std::vector<std::string>{""};
		std::vector<std::string> rideSet = (def.axes & kRide) ? rides : std::vector<std::string>{""};
		unsigned driverCount = (def.axes & (kDriver | kPair)) ? 7 : 1;
		for (auto& course : courses)
			for (auto& ride : rideSet)
				for (unsigned a = 0; a < driverCount; ++a)
					for (unsigned b = (def.axes & kPair) ? a + 1 : 0; b < ((def.axes & kPair) ? 7u : 1u); ++b)
						for (unsigned number : numbers)
							for (unsigned place : places) {
								Names n;
								CourseSlug(course.c_str(), n.course, sizeof n.course);
								Copy(n.ride, sizeof n.ride, ride.c_str());
								for (unsigned i = 0; i < 7; ++i) Slug(kDrivers[i], n.drivers[i + 1], sizeof n.drivers[i + 1]);
								d.Begin(n, &clips, 1);
								Candidate c;
								c.line = Id(line);
								c.a = a + 1;
								c.b = b + 1;
								c.number = number;
								c.place = place;
								for (unsigned v = 0; v < def.variants; ++v) {
									char name[96];
									float seconds = 0;
									++formed;
									if (d.ClipName(Id(line), v, c, name, sizeof name, seconds)) reached.insert(name);
									else {
										//a ride outside the line's kinds has no clip at all for that line
										std::printf("NAME %s %s %s\n", def.id, ride.empty() ? "-" : ride.c_str(), name);
										if (ride.empty()) ++missing;
										else ++outside;
									}
								}
							}
	}
	std::printf("formed %u names, %zu reached, %u rides outside a line's kinds\n", formed, reached.size(), outside);
	Check(!missing && formed, "every name formed for the seven drivers, the courses and the counts is in clips.txt");
	Check(reached.size() == s_all.seconds.size(), "every clip in clips.txt is reachable by the name builder");
}

static void Slugs()
{
	char out[48];
	Slug("Easy Pete", out, sizeof out);
	bool ok = !strcmp(out, "easy_pete");
	Slug("  the Nuka-Cola truck!! ", out, sizeof out);
	ok &= !strcmp(out, "the_nuka_cola_truck");
	CourseSlug("The Repconn Arena", out, sizeof out);
	ok &= !strcmp(out, "the_repconn_arena");
	CourseSlug("Nuka-Cola Speedway", out, sizeof out);
	ok &= !strcmp(out, "the_nuka_cola_speedway");
	Check(ok, "slugs follow the script: lower case, runs of other characters become one underscore, courses keep their article");
	Check(RideSlug("go-kart - red") == "the_red_kart" && RideSlug("Rocket Sled") == "the_challenger", "rides map by display name, an unknown ride is the challenger");
}

static void GridLines()
{
	Sim s(8, 3, 1);
	s.Begin();
	s.f.phase = Phase::Grid;
	s.f.dark = true;
	s.Run(40);
	std::vector<Id> grid;
	for (auto& said : s.said) grid.push_back(said.line);
	bool ordered = grid.size() == 3;
	for (size_t k = 1; k < grid.size(); ++k) ordered &= grid[k] > grid[k - 1];
	Check(ordered && grid[0] == Welcome && grid[1] == LapsN && grid[2] == GridFull, "three grid lines at most, in script order");
	Check(s.said[1].clip == "laps_n_3" && s.said[0].clip.rfind("welcome_the_mojave_oval_", 0) == 0, "grid lines carry the course and the lap count");
	s.f.phase = Phase::Countdown;
	size_t before = s.said.size();
	s.Moment(Moment::Record, 0);
	s.Run(3);
	Check(s.said.size() == before, "nothing is said over the 3-2-1");
	s.Go();
	s.Run(2);
	const Said* away = s.First(Away);
	Dump("grid", s.said);
	Check(away && std::fabs(away->at - (s.t - 2 + kAwayDelay)) < .05f, "away comes half a second after GO");

	Sim real(5, 2);
	real.Begin();
	real.f.phase = Phase::Grid;
	real.f.gridOpen = false;
	real.Run(20);
	Check(real.said.empty(), "the grid stays quiet until the fly-by begins");
	real.f.gridOpen = true;
	float opened = real.t;
	real.Run(RaceFlyby_kSeconds);
	real.f.phase = Phase::Countdown;
	real.Run(3);
	real.Go();
	real.Run(6);
	const Said* welcome = real.First(Welcome);
	const Said* off = real.First(Away);
	Dump("fly-by", real.said);
	Check(welcome && welcome->at - opened < .1f && welcome->at + welcome->seconds - opened > RaceFlyby_kSeconds, "the welcome starts with the fly-by and runs on into the count");
	Check(welcome && off && std::fabs(off->at - (opened + RaceFlyby_kSeconds + 3 + kAwayDelay)) < .05f && off->at < welcome->at + welcome->seconds + kQuietGap,
		"away still comes half a second after GO, with no quiet gap owed to the grid line before it");
}

static void Hold()
{
	Sim s(4, 3, 1);
	s.Begin();
	s.Go();
	s.f.racers[0].score = 2000;
	s.f.racers[1].score = 6000;
	s.f.racers[2].score = 2500;
	s.f.racers[3].score = 0;
	for (unsigned i = 0; i < 4; ++i) s.speed[i] = 2000;
	s.Run(10);
	size_t calm = s.said.size();
	bool flip = false;
	s.Run(8, [&](float t) {
		bool ahead = std::fmod(t, 2.0f) < 1.0f;
		if (ahead != flip) {
			flip = ahead;
			s.f.racers[0].score = s.f.racers[2].score + (ahead ? 100 : -100);
		}
	});
	bool quiet = true;
	for (size_t k = calm; k < s.said.size(); ++k) quiet &= s.said[k].line != UpR && s.said[k].line != PassR && s.said[k].line != LoseR;
	Check(quiet, "places swapping every second are never called");
	s.f.racers[0].score = s.f.racers[2].score + 300;
	s.Run(6);
	bool called = false;
	for (size_t k = calm; k < s.said.size(); ++k) called |= s.said[k].line == UpR || s.said[k].line == PassR;
	Check(called, "a place held for two seconds is called");
}

static void Priorities()
{
	Sim s(3, 3, 1);
	s.Begin();
	s.Go();
	s.Run(1);
	size_t base = s.said.size();
	s.Run(5);
	s.Moment(Moment::Fence, 0);
	s.Run(2.5f);
	s.Moment(Moment::Kick, 1);
	s.Run(.5f);
	s.Moment(Moment::Record, 0);
	s.Run(6);
	bool record = s.Count(Record) == 1 && !s.Count(KickD);
	Check(record && s.d.Totals().outranked >= 1 && s.said.size() == base + 2, "a higher priority arrival takes the waiting slot");
	Check(Spaced(s.said), "the record waited out the quiet gap");

	Sim t(3, 3, 1);
	t.f.racers[1].score = -20000;
	t.f.racers[2].score = -40000;
	t.Begin();
	t.Go();
	t.Run(6);
	t.Moment(Moment::Fence, 0);
	t.Run(1.5f);
	t.Moment(Moment::Kick, 1);
	t.Run(6);
	Dump("stale", t.said);
	Check(!t.Count(KickD) && t.d.Totals().stale == 1, "a line that waited more than three seconds is dropped as stale");

	Sim u(3, 3, 1);
	u.Begin();
	u.Go();
	u.Run(6);
	u.Moment(Moment::Fence, 0);
	u.Run(2.0f);
	u.f.racers[1].score = u.f.racers[0].score + 200;
	u.f.racers[1].lateral = kOffTrackUnits + 200;
	u.Run(1.3f);
	u.f.racers[1].lateral = 0;
	u.Run(6);
	Check(!u.Count(OffD) && u.d.Totals().stale == 1, "a waiting line that stopped being true is dropped");
}

static void Limits()
{
	Sim s(3, 3, 1);
	s.Begin();
	s.Go();
	s.Run(6);
	s.Moment(Moment::Fence, 0);
	s.Run(15);
	s.Moment(Moment::Fence, 0);
	s.Run(10);
	s.Moment(Moment::Fence, 0);
	s.Run(6);
	Check(s.Count(Fence) == 2, "seconds between uses: a second fence call waits 20 s");
	s.Moment(Moment::Record, 0);
	s.Run(10);
	s.Moment(Moment::Record, 0);
	s.Run(10);
	Check(s.Count(Record) == 1, "once a race");

	Sim lead(4, 3, 1);
	lead.Begin();
	lead.Go();
	lead.f.racers[1].score = 9000;
	lead.Run(10);
	unsigned before = lead.Count(LeadD) + lead.Count(LeadR);
	lead.f.racers[2].score = lead.f.racers[1].score + 2000;
	lead.Run(10);
	lead.f.racers[3].score = lead.f.racers[2].score + 2000;
	lead.Run(10);
	unsigned mid = lead.Count(LeadD) + lead.Count(LeadR);
	lead.Run(10);
	lead.f.racers[1].score = lead.f.racers[3].score + 2000;
	lead.Run(10);
	unsigned after = lead.Count(LeadD) + lead.Count(LeadR);
	Dump("lead", lead.said);
	Check(mid - before == 1 && after - mid == 1, "lead calls share 25 s between them");

	Sim off(4, 3, 1);
	off.Begin();
	off.Go();
	off.Run(6);
	auto excursion = [&](unsigned i) {
		off.f.racers[i].score = off.f.racers[0].score + 300;
		off.f.racers[i].lateral = kOffTrackUnits + 300;
		off.Run(2);
		off.f.racers[i].lateral = 0;
		off.Run(1);
	};
	excursion(1);
	off.Run(32);
	excursion(1);
	off.Run(5);
	unsigned same = off.Count(OffD);
	off.Run(30);
	excursion(2);
	off.Run(8);
	Check(same == 1 && off.Count(OffD) == 2, "off-track: 60 s for the same driver, 30 s for anyone");
	Check(off.Count(BackOn) >= 1, "back on the road follows an off-track call");

	Sim follow(3, 3, 1);
	follow.Begin();
	follow.Go();
	follow.Run(6);
	follow.Moment(Moment::Fence, 0);
	follow.Run(.5f);
	follow.f.racers[0].lateral = kOffTrackUnits + 300;
	follow.Run(2);
	follow.f.racers[0].lateral = 0;
	follow.Run(8);
	Check(!follow.Count(OffR) && !follow.Count(BackOn), "back on the road is said only after an off-track call");

	Sim quiet(5, 3, 1, "Hotrod", 9);
	quiet.Begin();
	quiet.Go();
	//a fence now and then breaks the quiet, a quiet-spell line never follows another
	quiet.Run(600, [&](float t) {
		if (std::fmod(t, 45.0f) < 1.0f / 60 && t > 1) quiet.Moment(Moment::Fence, 0);
	});
	std::set<unsigned> taunted;
	unsigned taunts = 0;
	for (auto& said : quiet.said)
		if (said.line == TauntD) ++taunts, taunted.insert(said.clip.size());
	Check(taunts <= 2 && quiet.Count(Colour) <= 2, "taunts and colour twice a race at most");
	std::map<unsigned, unsigned> perLap;
	bool lapOnce = true;
	for (auto& said : quiet.said)
		if (said.line == LapsLeft) lapOnce &= ++perLap[std::stoi(said.clip.substr(10))] == 1;
	Dump("quiet", quiet.said);
	Check(lapOnce && quiet.Count(LapsLeft) >= 1, "laps to go once a leader lap");
	bool alternate = true;
	for (size_t k = 1; k < quiet.said.size(); ++k)
		alternate &= !(kLines[quiet.said[k].line].quiet > 0 && kLines[quiet.said[k - 1].line].quiet > 0);
	Check(alternate, "never two quiet-spell lines in a row");
	bool waited = true;
	for (size_t k = 1; k < quiet.said.size(); ++k)
		if (kLines[quiet.said[k].line].quiet > 0)
			waited &= quiet.said[k].at - (quiet.said[k - 1].at + quiet.said[k - 1].seconds) >= kLines[quiet.said[k].line].quiet - .05f;
	Check(waited, "quiet-spell lines wait out 20 s, taunts and colour 30 s");
}

static void Budget()
{
	for (unsigned level = 1; level < kLevels; ++level) {
		Sim s(3, level, 1);
		s.Begin();
		s.Go();
		s.f.racers[1].score = -200;
		s.speed[1] = s.speed[0];
		s.Run(240, [&](float t) {
			if (std::fmod(t, 2.0f) < 1.0f / 60) {
				s.Moment(Moment::Fence, 0);
				s.Moment(Moment::Dynamite, 0);
				s.Moment(Moment::Kick, 1);
			}
			s.f.racers[0].lateral = std::fmod(t, 15.0f) < 1.5f ? kOffTrackUnits + 100 : 0;
		});
		unsigned peak = PeakMinute(s.said);
		char name[96];
		snprintf(name, sizeof name, "ceiling for level %u: %u calls in the busiest minute", level, peak);
		Check(peak == kBudget[level] && s.d.Totals().budget > 0 && Spaced(s.said), name);
	}
	Sim off(3, 0, 1);
	off.Begin();
	off.Go();
	off.Moment(Moment::Record, 0);
	off.Run(30);
	Check(off.said.empty(), "Off says nothing");
}

static void Nameless()
{
	Sim s(3, 3, 1, "Rocket Sled");
	s.names[1] = "Custom Joe";
	s.Begin();
	Check(!s.d.Known(1) && s.d.Known(2), "a driver with no clips of their own is nameless");
	s.Go();
	s.Run(6);
	s.f.racers[1].score = s.f.racers[0].score + 4000;
	s.Run(8);
	const Said* lead = s.First(LeadD);
	Check(lead && lead->clip == "anon_lead", "a nameless leader gets the stand-in line");
	s.Run(26);
	s.f.racers[0].score = s.f.racers[1].score + 4000;
	s.Run(8);
	const Said* mine = s.First(LeadR);
	Check(mine && mine->clip.rfind("lead_r_the_challenger_", 0) == 0, "a ride without clips is the challenger");

	Sim m(3, 3, 1);
	m.clips.seconds.erase("record");
	m.Begin();
	m.Go();
	m.Run(6);
	m.Moment(Moment::Record, 0);
	m.Run(10);
	Check(!m.Count(Record) && m.missing.size() == 1 && m.missing[0] == "record" && m.d.Totals().missing == 1, "a missing clip says nothing and is reported");
}

static void Variants()
{
	Sim s(3, 3, 1);
	s.Begin();
	s.Go();
	s.Run(6);
	for (unsigned k = 0; k < 6; ++k) {
		unsigned leader = 1 + k % 2;
		double best = s.f.racers[0].score;
		for (unsigned i = 1; i < 3; ++i) best = std::max(best, s.f.racers[i].score);
		s.f.racers[leader].score = best + 3000;
		s.Run(70);
	}
	std::vector<std::string> leads;
	for (auto& said : s.said)
		if (said.line == LeadD) leads.push_back(said.clip);
	bool rotate = leads.size() >= 4;
	for (size_t k = 1; k < leads.size(); ++k) rotate &= leads[k].back() != leads[k - 1].back();
	Check(rotate, "a line with two texts never repeats its last variant");
}

static void SameRacer()
{
	Sim s(3, 3, 1);
	s.Begin();
	s.Go();
	s.f.racers[1].score = -300;
	s.speed[1] = s.speed[0];
	s.Run(6);
	s.f.racers[1].lateral = kOffTrackUnits + 300;
	s.Run(2);
	s.f.racers[1].lateral = 0;
	s.Run(30);
	s.Moment(Moment::Kick, 1);
	s.Run(8);
	Check(s.Count(OffD) == 1 && !s.Count(KickD), "nothing about the same driver twice inside 60 s");
	s.f.racers[1].score = s.f.racers[0].score + 4000;
	s.Run(8);
	Check(s.Count(LeadD) == 1, "priority 1 is exempt from the 60 s rule");
	s.Run(62);
	s.Moment(Moment::Kick, 1);
	s.Run(8);
	Check(s.Count(KickD) == 1, "after 60 s the driver is news again");

	Sim far(7, 3, 1);
	far.Begin();
	far.Go();
	for (unsigned i = 1; i < 7; ++i) far.f.racers[i].score = 3000.0 * i;
	far.f.racers[1].score = -20000;
	far.Run(6);
	far.f.racers[1].lateral = kOffTrackUnits + 300;
	far.Run(3);
	far.f.racers[1].lateral = 0;
	far.Run(6);
	Check(!far.Count(OffD), "a driver outside the top three and away from the player is not called");
	far.f.racers[1].score = far.f.racers[0].score - 400;
	far.Run(3);
	far.f.racers[1].lateral = kOffTrackUnits + 300;
	far.Run(3);
	Check(far.Count(OffD) == 1, "a driver near the player is called");
}

static void Endings()
{
	Sim s(4, 3, 0, "Hotrod", 1);
	s.Begin();
	s.Go();
	s.Run(6);
	s.f.racers[2].dnf = true;
	s.f.racers[2].dnfReason = "Out of fuel";
	s.Run(12);
	s.f.racers[3].dnf = true;
	s.f.racers[3].dnfReason = "Race stopped";
	s.Run(12);
	Dump("dry", s.said);
	Check(s.Count(DryD) == 1 && !s.Count(OutD), "running dry is its own call, a stopped race is not news");
	s.f.racers[1].finished = true;
	s.f.racers[1].finishTime = s.f.time;
	s.Run(.2f);
	s.f.racers[0].finished = true;
	s.f.racers[0].finishTime = s.f.time;
	s.Run(20);
	const Said* win = s.First(WinD);
	const Said* nose = s.First(Nose);
	Check(win && nose && nose->at >= win->at + win->seconds - .02f && nose->at < win->at + win->seconds + .1f, "by a nose follows the win straight away");
	Check(Spaced(s.said), "endings keep one voice at a time");

	Sim e(3, 3, 1, "Hotrod", 1);
	e.Begin();
	e.Go();
	e.Run(6);
	e.f.racers[0].finished = true;
	e.f.racers[0].finishTime = e.f.time;
	e.Run(12);
	Check(e.Count(WinR) == 1 && e.Count(Easy) == 1, "a win with nobody home for 8 s is commanding");
	e.f.phase = Phase::Results;
	e.f.racers[1].dnf = true;
	e.f.racers[1].dnfReason = "Time limit";
	e.Run(10);
	Check(!e.Count(OutD), "the field's time limit at the results is not news");
}

static void Busy()
{
	Sim s(8, 2, 0, "Hotrod", 3);
	s.Begin();
	s.f.phase = Phase::Grid;
	s.Run(5.5f);
	s.f.phase = Phase::Countdown;
	s.Run(3);
	s.Go();
	for (unsigned i = 0; i < 8; ++i) s.speed[i] = 1900 + 37.0f * ((i * 5) % 8);
	s.Run(200, [&](float t) {
		int second = (int)(t * 60) % 600;
		if (second == 100) s.Moment(Moment::Fence, 2);
		if (second == 250) s.Moment(Moment::Dynamite, 0);
		if (second == 400) s.Moment(Moment::Kick, 3);
		s.f.racers[4].lateral = std::fmod(t, 47.0f) < 2 ? kOffTrackUnits + 50 : 0;
		s.speed[0] = 1950 + 300 * std::sin(t * .05f);
	});
	std::printf("busy race: %zu lines, stale %u budget %u outranked %u\n", s.said.size(), s.d.Totals().stale, s.d.Totals().budget, s.d.Totals().outranked);
	for (auto& said : s.said) std::printf("  %7.2f %5.2f %s\n", said.at, said.seconds, said.clip.c_str());
	Check(s.said.size() >= 8 && Spaced(s.said), "a busy race: one voice, the quiet gap kept");
	Check(PeakMinute(s.said) <= kBudget[2], "Normal keeps to five calls a minute");
}

int main(int argc, char** argv)
{
	if (argc < 4) return 2;
	Load(argv[1], argv[2], argv[3]);
	Check(s_all.seconds.size() > 3000 && s_rides.size() > 40 && s_courses.size() == 6, "clip, ride and course tables read");
	Slugs();
	FormableNames();
	GridLines();
	Hold();
	Priorities();
	Limits();
	Budget();
	Nameless();
	Variants();
	SameRacer();
	Endings();
	Busy();
	return s_failures ? 1 : 0;
}
