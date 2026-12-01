#pragma once
#include "RaceCore.h"
#include "RaceAnnouncerLines.h"
#include <cmath>
#include <cstdint>
#include <cstring>

//the race announcer's director: what the race is doing, and who gets to speak
namespace RaceAnnouncerCore {
	constexpr float kQuietGap = 4, kMaxWait = 3, kPlaceHold = 2, kAwayDelay = .5f;
	//the player is covered by the per-line limits, set to kRepeatDriverSeconds to hold them to the same rule
	constexpr float kRepeatDriverSeconds = 60, kRepeatPlayerSeconds = 0;
	constexpr unsigned kGridMost = 3;
	//calls a minute for Off, Sparse, Normal, Chatty
	inline constexpr unsigned kBudget[] = {0, 3, 5, 7};
	constexpr unsigned kLevels = sizeof kBudget / sizeof *kBudget;
	constexpr float kStep = .1f, kSampleStep = .25f;
	constexpr unsigned kSamples = 160;
	//1600 is the off-track error the race recovers ai cars from
	constexpr float kOffTrackUnits = 1600, kOffTrackSeconds = 1, kRejoinSeconds = 10;
	constexpr float kStallSeconds = 2, kStillSeconds = 4, kStillSpeed = 1;
	constexpr float kAirSeconds = 1, kTowDraft = .3f, kTowSeconds = 2;
	//1.8 is the hud's WRONG WAY angle
	constexpr float kWrongWayAngle = 1.8f, kWrongWaySeconds = 1;
	//a lead is growing when the gap has opened by kStreakGrowth over kStreakWindow
	constexpr float kStreakGrowth = .2f, kStreakWindow = 2;
	constexpr float kStreakGap = 4, kReelFrom = 4, kReelTo = 1.5f, kBattleGap = .5f, kBattleSeconds = 8, kThreeWayGap = 1;
	constexpr float kRearSeconds = 10, kHeldSeconds = 30, kLappedSeconds = 3, kNoseGap = .3f, kEasyGap = 8;
	constexpr unsigned kChargePlaces = 3, kHalfMinimumLaps = 4;
	constexpr float kNearUnits = 3500, kWetRoad = .5f;
	constexpr unsigned kNone = ~0u;
	constexpr unsigned kCars = 1, kBicycles = 2, kHorses = 3;

	inline void Slug(const char* text, char* out, unsigned size)
	{
		unsigned n = 0;
		bool gap = false;
		for (const char* p = text ? text : ""; *p && n + 1 < size; ++p) {
			char c = *p >= 'A' && *p <= 'Z' ? char(*p - 'A' + 'a') : *p;
			if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) {
				if (gap && n && n + 2 < size) out[n++] = '_';
				out[n++] = c;
				gap = false;
			} else gap = true;
		}
		out[n] = 0;
	}

	enum class Phase : std::uint8_t {
		Idle,
		Grid,
		Countdown,
		Running,
		Results
	};
	enum class Moment : std::uint8_t {
		Kick,
		Fence,
		Dynamite,
		Record
	};

	struct RacerFacts {
		double score = 0;
		float distance = 0, x = 0, y = 0, heading = 0, lateral = 0, draft = 0, stalled = 0, speed = 0, finishTime = 0;
		unsigned laps = 0;
		bool started = false, finished = false, dnf = false, estimated = false, present = false, knockedOff = false, airborne = false;
		const char *dnfReason = "", *name = "";
	};

	struct Facts {
		Phase phase = Phase::Idle;
		//seconds since GO
		float time = 0;
		const RaceCore::Track* track = nullptr;
		const char *course = "", *ride = "";
		unsigned entrants = 0, laps = 0, raiders = 0, kind = 0;
		//gridOpen: the fly-by has begun, or the count has with no fly-by before it
		bool buggy = false, kart = false, wet = false, dark = false, gridOpen = false;
		float wetness = 0;
		RacerFacts racers[RaceCore::kRacers];

		struct {
			Moment kind;
			unsigned racer;
		} moments[8];

		unsigned momentCount = 0;
	};

	struct Clips {
		virtual bool Find(const char* name, float& seconds) const = 0;
	};

	struct Names {
		char course[48] = {}, ride[48] = {}, drivers[RaceCore::kRacers][48] = {};
	};

	struct Speech {
		char clip[96] = {};
		float seconds = 0;
		Id line = NoLine;
	};

	struct Output {
		Speech speech;
		bool speak = false;
		char missing[4][96] = {};
		unsigned missingCount = 0;
	};

	struct Stats { unsigned spoken = 0, stale = 0, budget = 0, outranked = 0, missing = 0; };

	struct Candidate {
		Id line = NoLine;
		unsigned a = kNone, b = kNone, place = 0, number = 0;
		float since = 0;
		//featured: the subject was in the top three or near the player when the line arrived
		bool chained = false, featured = false;
	};

	inline void Copy(char* out, unsigned size, const char* text)
	{
		unsigned n = 0;
		for (; text && text[n] && n + 1 < size; ++n) out[n] = text[n];
		out[n] = 0;
	}

	//the script names every course with its article, "the_mojave_oval"
	inline void CourseSlug(const char* course, char* out, unsigned size)
	{
		char slug[64];
		Slug(course, slug, sizeof slug);
		unsigned skip = std::strncmp(slug, "the_", 4) ? 0 : 4;
		Copy(out, size, "the_");
		Copy(out + 4, size > 4 ? size - 4 : 0, slug + skip);
	}

	class Director {
		struct Racer {
			unsigned raw = 0, place = 0, pending = 0, lapsSeen = 0, worstThisLap = 0, chargeLap = ~0u;
			float pendingFor = 0, placeSince = 0, lapStart = 0;
			float off = 0, offCalled = -1, still = 0, air = 0, tow = 0, wrong = 0, battle[RaceCore::kRacers] = {};
			bool offLatched = false, stopLatched = false, airLatched = false, towLatched = false, wrongLatched = false;
			bool down = false, fallCalled = false, dnfSeen = false, finishSeen = false, reelArmed = false, lappedLatched = false;
			float lastAbout = -1e9f;
			double samples[kSamples] = {};
			float times[kSamples] = {};
			unsigned head = 0, count = 0;
		};

		struct Use {
			float last = -1e9f, racerLast[RaceCore::kRacers] = {};
			unsigned count = 0, racers = 0, lap = ~0u, variant = ~0u;
			bool considered = false;
		};

		const Clips* m_clips = nullptr;
		Names m_names;
		bool m_known[RaceCore::kRacers] = {};
		unsigned m_level = 2;
		std::uint32_t m_rng = 1;
		float m_clock = 0, m_speakEnd = -1e9f, m_lastEnd = -1e9f, m_analysed = 0, m_sampled = -1e9f, m_step = 0;
		float m_starts[8] = {}, m_cooldown[CooldownCount] = {};
		unsigned m_startHead = 0;
		Phase m_phase = Phase::Idle;
		Racer m_racers[RaceCore::kRacers];
		Use m_use[LineCount];
		Candidate m_waiting;
		bool m_waits = false, m_lastQuiet = false, m_awayDone = false, m_halfDone = false, m_finalDone = false;
		bool m_threeLatched = false, m_easyDone = false, m_wetAtStart = false, m_spellCalled = false;
		Id m_speaking = NoLine;
		unsigned m_grid = 0, m_leader = kNone, m_pole = kNone, m_finishers = 0, m_winner = kNone;
		float m_leaderSince = 0, m_winnerTime = 0, m_winnerClock = 0, m_raceBest = 0, m_streakWas = 0, m_go = 0, m_gapThen = -1, m_gapAt = 0;
		bool m_streaking = false;
		Candidate m_found[24];
		unsigned m_foundCount = 0;
		Stats m_stats;

		void Clear()
		{
			for (auto& use : m_use)
				for (float& t : use.racerLast) t = -1e9f;
			for (float& t : m_cooldown) t = -1e9f;
			for (float& t : m_starts) t = -1e9f;
		}

		float Ago(float then) const { return m_clock - then; }

		bool Named(Id line) const { return kLines[line].axes & (kDriver | kPair); }

		Id Clip(Id line, unsigned a) const
		{
			bool driver = kLines[line].axes & kDriver;
			return driver && a && a < RaceCore::kRacers && !m_known[a] ? kLines[line].anon : line;
		}

		bool Name(Id line, unsigned variant, const Candidate& c, char* out, unsigned size, float& seconds) const
		{
			const Line& def = kLines[line];
			auto build = [&](unsigned first, unsigned second) {
				unsigned n = 0;
				auto put = [&](const char* text) {
					if (n && n + 1 < size) out[n++] = '_';
					while (*text && n + 1 < size) out[n++] = *text++;
					out[n] = 0;
				};
				out[0] = 0;
				put(def.id);
				if (def.axes & kCourse) put(m_names.course);
				if (def.axes & kNumber) {
					char digits[12];
					unsigned count = 0, value = c.number;
					char reverse[12];
					do reverse[count++] = char('0' + value % 10), value /= 10;
					while (value && count < 10);
					for (unsigned i = 0; i < count; ++i) digits[i] = reverse[count - 1 - i];
					digits[count] = 0;
					put(digits);
				}
				if (def.axes & (kDriver | kPair)) put(m_names.drivers[first]);
				if (def.axes & kPair) put(m_names.drivers[second]);
				if (def.axes & kRide) put(m_names.ride);
				if (def.axes & kPlace) {
					static constexpr const char* kOrdinals[] = {"", "first", "second", "third", "fourth", "fifth", "sixth", "seventh", "eighth"};
					put(c.place < 9 ? kOrdinals[c.place] : "");
				}
				if (def.variants > 1) {
					char number[2] = {char('1' + variant), 0};
					put(number);
				}
				return m_clips && m_clips->Find(out, seconds);
			};
			unsigned first = c.a < RaceCore::kRacers ? c.a : 0, second = c.b < RaceCore::kRacers ? c.b : 0;
			if (build(first, second)) return true;
			//a pair clip is named in the script's driver order, which the other order finds
			if ((def.axes & kPair) && build(second, first)) return true;
			if (def.axes & kPair) build(first, second);
			return false;
		}

		std::uint32_t Next()
		{
			m_rng ^= m_rng << 13;
			m_rng ^= m_rng >> 17;
			m_rng ^= m_rng << 5;
			return m_rng;
		}

		void Sample(unsigned i, double score)
		{
			Racer& r = m_racers[i];
			r.samples[r.head] = score;
			r.times[r.head] = m_clock;
			r.head = (r.head + 1) % kSamples;
			if (r.count < kSamples) ++r.count;
		}

		//seconds since racer a was where racer b is now. below zero when b is ahead or the record does not
		//reach back that far yet, huge when a full record does not
		float Behind(const Facts& f, unsigned a, unsigned b) const
		{
			const Racer& r = m_racers[a];
			double target = f.racers[b].score, later = f.racers[a].score;
			if (later < target) return -1;
			float laterTime = m_clock;
			for (unsigned n = 0; n < r.count; ++n) {
				unsigned k = (r.head + kSamples - 1 - n) % kSamples;
				double earlier = r.samples[k];
				if (earlier <= target) {
					double span = later - earlier;
					float t = span > 0 ? float((target - earlier) / span) : 1;
					return m_clock - (r.times[k] + (laterTime - r.times[k]) * t);
				}
				later = earlier;
				laterTime = r.times[k];
			}
			return r.count < kSamples ? -1 : 1e9f;
		}

		bool Close(const Facts& f, unsigned a, unsigned b, float gap) const
		{
			float ab = Behind(f, a, b), ba = Behind(f, b, a);
			return (ab >= 0 && ab < gap) || (ba >= 0 && ba < gap);
		}

		//course units a second over the last two seconds of the record
		float Pace(const Facts& f, unsigned i) const
		{
			const Racer& r = m_racers[i];
			for (unsigned n = 0; n < r.count; ++n) {
				unsigned k = (r.head + kSamples - 1 - n) % kSamples;
				float span = m_clock - r.times[k];
				if (span >= 2) return float((f.racers[i].score - r.samples[k]) / span);
			}
			return 0;
		}

		static bool Running(const RacerFacts& r) { return r.started && !r.finished && !r.dnf; }

		unsigned AtPlace(const Facts& f, unsigned place) const
		{
			for (unsigned i = 0; i < f.entrants; ++i)
				if (m_racers[i].place == place && !f.racers[i].dnf) return i;
			return kNone;
		}

		bool Near(const Facts& f, unsigned i) const
		{
			float dx = f.racers[i].x - f.racers[0].x, dy = f.racers[i].y - f.racers[0].y;
			return dx * dx + dy * dy < kNearUnits * kNearUnits;
		}

		//lines about a driver are for the top three and the cars around the player, the player is always news
		bool Featured(const Facts& f, unsigned i) const
		{
			if (i >= f.entrants || !i) return true;
			unsigned place = m_racers[i].raw < m_racers[i].place ? m_racers[i].raw : m_racers[i].place;
			return place <= 3 || Near(f, i);
		}

		unsigned LastRunning(const Facts& f) const
		{
			unsigned last = kNone, place = 0;
			for (unsigned i = 0; i < f.entrants; ++i)
				if (!f.racers[i].dnf && m_racers[i].place > place) place = m_racers[i].place, last = i;
			return last;
		}

		void Add(Id line, unsigned a = kNone, unsigned b = kNone, unsigned place = 0, unsigned number = 0)
		{
			if (m_foundCount >= sizeof m_found / sizeof *m_found || line == NoLine) return;
			Candidate& c = m_found[m_foundCount++];
			c = Candidate();
			c.line = line;
			c.a = a;
			c.b = b;
			c.place = place;
			c.number = number;
			c.since = m_clock;
		}

		void AddAbout(Id driverLine, Id playerLine, unsigned i, unsigned place = 0)
		{
			if (i) Add(driverLine, i, kNone, place);
			else Add(playerLine, 0, kNone, place);
		}

		static bool GridOpen(const Facts& f) { return f.gridOpen && (f.phase == Phase::Grid || f.phase == Phase::Countdown); }

		bool Allowed(const Facts& f, const Candidate& c, bool& budget) const
		{
			budget = false;
			if (!m_level || c.line >= LineCount) return false;
			const Line& def = kLines[c.line];
			const Use& use = m_use[c.line];
			if (def.group == Anon || (f.phase == Phase::Countdown && def.group != Grid)) return false;
			if (def.gap > 0 && Ago(use.last) < def.gap) return false;
			if (def.cooldown && Ago(m_cooldown[def.cooldown]) < kCooldownSeconds[def.cooldown]) return false;
			if (c.a < RaceCore::kRacers && def.racerGap > 0 && Ago(use.racerLast[c.a]) < def.racerGap) return false;
			if (def.most && use.count >= def.most) return false;
			if (def.per == PerRace && use.count) return false;
			if (def.per == PerRacer && c.a < RaceCore::kRacers && (use.racers >> c.a & 1)) return false;
			if (def.per == PerLap && use.lap == f.racers[0].laps) return false;
			if (def.per == PerLeaderLap && m_leader != kNone && use.lap == f.racers[m_leader].laps) return false;
			if (def.per == PerSpell && m_spellCalled) return false;
			if (def.group == Grid && c.line != Away && (!GridOpen(f) || m_grid >= kGridMost)) return false;
			if ((def.axes & kDriver) && Clip(c.line, c.a) == NoLine) return false;
			if ((def.axes & kPair) && (c.a >= RaceCore::kRacers || c.b >= RaceCore::kRacers || !m_known[c.a] || !m_known[c.b])) return false;
			if (!c.featured && (!Featured(f, c.a) || ((def.axes & kPair) && !Featured(f, c.b)))) return false;
			if (c.line == BattleDD && (m_racers[c.a].place > 3 || m_racers[c.b].place > 3)) return false;
			if (c.line == BackOn && (c.a >= RaceCore::kRacers || m_racers[c.a].offCalled < 0)) return false;
			if (c.line == Saddle && (c.a >= RaceCore::kRacers || !m_racers[c.a].fallCalled)) return false;
			if (c.line == Nose && !c.chained && m_speaking != WinD && m_speaking != WinR) return false;
			if (def.prio > 1) {
				auto recent = [&](unsigned i, float gap) {
					return gap > 0 && i < RaceCore::kRacers && Ago(m_racers[i].lastAbout) < gap;
				};
				if (Named(c.line) && (recent(c.a, kRepeatDriverSeconds) || recent(c.b, kRepeatDriverSeconds))) return false;
				if ((def.axes & kRide) && recent(0, kRepeatPlayerSeconds)) return false;
				unsigned starts = 0;
				for (float start : m_starts)
					if (Ago(start) < 60) ++starts;
				if (starts >= kBudget[m_level]) {
					budget = true;
					return false;
				}
			}
			return true;
		}

		//a waiting line is said only while what it reports still holds
		bool StillTrue(const Facts& f, const Candidate& c) const
		{
			const RacerFacts* r = c.a < f.entrants ? &f.racers[c.a] : nullptr;
			switch (c.line) {
				case LeadD:
				case LeadR: return c.a == m_leader;
				case UpR:
				case LoseR:
				case PassR:
				case ChargeR: return m_racers[0].place == c.place && Running(f.racers[0]);
				case StreakD:
				case StreakR: return c.a == m_leader && m_streakWas > kStreakGap;
				case ReelD:
				case ReelR: return m_leader != kNone && AtPlace(f, 2) == c.a && Close(f, m_leader, c.a, kReelTo);
				case BattleDD:
				case BattleDR: return Close(f, c.a, c.line == BattleDD ? c.b : 0, kBattleGap);
				case ThreeWay: return m_threeLatched;
				case LappedD:
				case LappedR: return r && Running(*r) && m_racers[c.a].lappedLatched;
				case TowD:
				case TowR: return r && r->draft > kTowDraft;
				case OffD:
				case OffR: return r && std::fabs(r->lateral) > kOffTrackUnits;
				case WrongWay: return m_racers[0].wrongLatched;
				case StopD:
				case StopR: return r && m_racers[c.a].stopLatched;
				case DownD:
				case DownR: return r && r->knockedOff;
				case LapsLeft: return m_leader != kNone && f.laps - f.racers[m_leader].laps == c.number;
				default: return true;
			}
		}

		float Longest(const Candidate& c) const
		{
			Id clip = Clip(c.line, c.a);
			float longest = -1;
			for (unsigned v = 0; clip != NoLine && v < kLines[clip].variants; ++v) {
				char name[96];
				float seconds = 0;
				if (Name(clip, v, c, name, sizeof name, seconds) && seconds > longest) longest = seconds;
			}
			return longest;
		}

		void Speak(const Facts& f, const Candidate& c, Output& out)
		{
			const Line& def = kLines[c.line];
			Use& use = m_use[c.line];
			Id clip = Clip(c.line, c.a);
			unsigned variants = kLines[clip].variants, variant = 0;
			if (variants > 1) {
				variant = Next() % (variants - 1);
				if (use.variant < variants && variant >= use.variant) ++variant;
			}
			float seconds = 0;
			char name[96];
			if (!Name(clip, variant, c, name, sizeof name, seconds)) {
				++m_stats.missing;
				if (out.missingCount < 4) Copy(out.missing[out.missingCount++], sizeof out.missing[0], name);
				return;
			}
			use.variant = variant;
			use.last = m_clock;
			++use.count;
			if (c.a < RaceCore::kRacers) {
				use.racers |= 1u << c.a;
				use.racerLast[c.a] = m_clock;
			}
			if (def.per == PerLap) use.lap = f.racers[0].laps;
			if (def.per == PerLeaderLap && m_leader != kNone) use.lap = f.racers[m_leader].laps;
			if (def.per == PerSpell) m_spellCalled = true;
			if (def.cooldown) m_cooldown[def.cooldown] = m_clock;
			if (Named(c.line)) {
				if (c.a < RaceCore::kRacers) m_racers[c.a].lastAbout = m_clock;
				if (c.b < RaceCore::kRacers) m_racers[c.b].lastAbout = m_clock;
			}
			if (def.axes & kRide) m_racers[0].lastAbout = m_clock;
			if (def.prio > 1) m_starts[m_startHead++ % 8] = m_clock;
			if (def.group == Grid && c.line != Away) ++m_grid;
			if (c.a < RaceCore::kRacers) {
				Racer& about = m_racers[c.a];
				if (c.line == OffD || c.line == OffR) about.offCalled = m_clock;
				if (c.line == BackOn) about.offCalled = -1;
				if (c.line == DownD || c.line == DownR) about.fallCalled = true;
				if (c.line == Saddle) about.fallCalled = false;
			}
			m_lastQuiet = def.quiet > 0;
			m_speaking = c.line;
			m_speakEnd = m_lastEnd = m_clock + seconds;
			++m_stats.spoken;
			Copy(out.speech.clip, sizeof out.speech.clip, name);
			out.speech.seconds = seconds;
			out.speech.line = c.line;
			out.speak = true;
		}

		void Places(const Facts& f, bool announce)
		{
			unsigned n = f.entrants;
			for (unsigned i = 0; i < n; ++i) {
				unsigned place = 1;
				double mine = f.racers[i].dnf ? -1e30 : f.racers[i].score;
				for (unsigned j = 0; j < n; ++j) {
					double other = f.racers[j].dnf ? -1e30 : f.racers[j].score;
					if (j != i && (other > mine || (other == mine && j < i))) ++place;
				}
				m_racers[i].raw = place;
			}
			unsigned before = m_racers[0].place;
			for (unsigned i = 0; i < n; ++i) {
				Racer& r = m_racers[i];
				if (!announce || r.raw != r.pending) {
					r.pending = r.raw;
					r.pendingFor = 0;
					if (announce) continue;
					r.place = r.raw;
					r.placeSince = m_clock;
					continue;
				}
				r.pendingFor += m_step;
				if (r.pendingFor >= kPlaceHold && r.place != r.pending) {
					r.place = r.pending;
					r.placeSince = m_clock;
				}
			}
			unsigned leader = AtPlace(f, 1);
			if (!announce) {
				m_leader = leader;
				m_leaderSince = m_clock;
				return;
			}
			if (leader != m_leader && leader != kNone) {
				if (m_leader != kNone && Running(f.racers[leader])) AddAbout(LeadD, LeadR, leader);
				m_leader = leader;
				m_leaderSince = m_clock;
				m_spellCalled = false;
			}
			Racer& p = m_racers[0];
			if (Running(f.racers[0]) && before && p.place != before) {
				if (p.place < before && p.place > 1) {
					if (p.worstThisLap >= p.place + kChargePlaces && p.chargeLap != f.racers[0].laps) {
						p.chargeLap = f.racers[0].laps;
						Add(ChargeR, 0, kNone, p.place);
					}
					//a gain is called in turn as a place gained and as a driver passed
					unsigned passed = AtPlace(f, p.place + 1);
					if (m_use[UpR].last > m_use[PassR].last && passed != kNone && passed) Add(PassR, passed, kNone, p.place);
					else Add(UpR, 0, kNone, p.place);
				} else if (p.place > before) {
					unsigned by = AtPlace(f, p.place - 1);
					if (by != kNone && by) Add(LoseR, by, kNone, p.place);
				}
			}
			if (p.place > p.worstThisLap) p.worstThisLap = p.place;
		}

		void Positions(const Facts& f)
		{
			unsigned n = f.entrants, second = AtPlace(f, 2), third = AtPlace(f, 3);
			if (m_leader != kNone && second != kNone && Running(f.racers[m_leader]) && Running(f.racers[second])) {
				float gap = Behind(f, m_leader, second);
				if (Ago(m_gapAt) >= kStreakWindow) {
					m_gapThen = m_streakWas;
					m_gapAt = m_clock;
				}
				bool streaking = gap > kStreakGap && m_gapThen >= 0 && gap > m_gapThen + kStreakGrowth;
				if (streaking && !m_streaking) AddAbout(StreakD, StreakR, m_leader);
				m_streaking = streaking;
				m_streakWas = gap;
				Racer& s = m_racers[second];
				if (gap > kReelFrom) s.reelArmed = true;
				else if (s.reelArmed && gap >= 0 && gap < kReelTo) {
					s.reelArmed = false;
					AddAbout(ReelD, ReelR, second);
				}
				if (third != kNone && Running(f.racers[third])) {
					float spread = Behind(f, m_leader, third);
					bool close = spread >= 0 && spread < kThreeWayGap;
					if (close && !m_threeLatched) Add(ThreeWay);
					m_threeLatched = close;
				} else m_threeLatched = false;
			} else {
				m_streakWas = 0;
				m_gapThen = -1;
				m_streaking = false;
			}
			for (unsigned i = 0; i < n; ++i)
				if (i != second) m_racers[i].reelArmed = false;
			for (unsigned place = 1; place < n; ++place) {
				unsigned a = AtPlace(f, place), b = AtPlace(f, place + 1);
				if (a == kNone || b == kNone) continue;
				float& timer = m_racers[a].battle[b];
				float gap = Running(f.racers[a]) && Running(f.racers[b]) ? Behind(f, a, b) : 1e9f;
				float was = timer;
				timer = gap >= 0 && gap < kBattleGap ? timer + m_step : 0;
				if (was < kBattleSeconds && timer >= kBattleSeconds) {
					if (a && b) Add(BattleDD, a < b ? a : b, a < b ? b : a);
					else Add(BattleDR, a ? a : b);
				}
			}
			for (unsigned i = 0; i < n; ++i) {
				Racer& r = m_racers[i];
				const RacerFacts& facts = f.racers[i];
				r.tow = Running(facts) && facts.present && facts.draft > kTowDraft ? r.tow + m_step : 0;
				if (r.tow >= kTowSeconds && !r.towLatched) AddAbout(TowD, TowR, i);
				r.towLatched = r.tow >= kTowSeconds;
				if (m_leader == kNone || i == m_leader || !Running(facts) || !f.track || !(f.track->length > 0)) continue;
				double ahead = f.racers[m_leader].score - facts.score, length = f.track->length;
				float pace = Pace(f, m_leader);
				bool lapping = ahead > length * .5 && ahead < length && pace > 0 && (length - ahead) / pace < kLappedSeconds;
				if (lapping && !r.lappedLatched) AddAbout(LappedD, LappedR, i);
				if (lapping) r.lappedLatched = true;
				else if (ahead >= length || ahead < length * .5) r.lappedLatched = false;
			}
		}

		void Trouble(const Facts& f)
		{
			for (unsigned i = 0; i < f.entrants; ++i) {
				Racer& r = m_racers[i];
				const RacerFacts& facts = f.racers[i];
				bool racing = Running(facts) && !facts.knockedOff;
				bool off = racing && facts.present && std::fabs(facts.lateral) > kOffTrackUnits;
				r.off = off ? r.off + m_step : 0;
				if (r.off >= kOffTrackSeconds && !r.offLatched) AddAbout(OffD, OffR, i);
				r.offLatched = r.off >= kOffTrackSeconds;
				if (!off && r.offCalled >= 0) {
					if (Ago(r.offCalled) <= kRejoinSeconds && racing) Add(BackOn, i);
					else r.offCalled = -1;
				}
				bool stopped = racing && facts.present && (i ? facts.stalled > kStallSeconds : std::fabs(facts.speed) < kStillSpeed);
				r.still = stopped ? r.still + m_step : 0;
				bool stop = i ? stopped : r.still >= kStillSeconds;
				if (stop && !r.stopLatched) AddAbout(StopD, StopR, i);
				r.stopLatched = stop;
				r.air = racing && facts.present && facts.airborne ? r.air + m_step : 0;
				if (r.air >= kAirSeconds && !r.airLatched) AddAbout(AirD, AirR, i);
				r.airLatched = r.air >= kAirSeconds;
				bool down = Running(facts) && facts.knockedOff;
				if (down && !r.down) AddAbout(DownD, DownR, i);
				if (!down && r.down && !facts.dnf) Add(Saddle, i);
				r.down = down;
			}
			const RacerFacts& p = f.racers[0];
			bool wrong = false;
			if (f.track && f.track->count > 1 && f.track->length > 0 && Running(p) && !p.knockedOff && p.present) {
				RaceCore::Sample at = RaceCore::At(*f.track, p.distance);
				wrong = std::fabs(RaceCore::Angle(std::atan2(at.forward.x, at.forward.y) - p.heading)) > kWrongWayAngle;
			}
			Racer& r = m_racers[0];
			r.wrong = wrong ? r.wrong + m_step : 0;
			if (r.wrong >= kWrongWaySeconds && !r.wrongLatched) Add(WrongWay, 0);
			r.wrongLatched = r.wrong >= kWrongWaySeconds;
		}

		static bool Reason(const char* reason, const char* text) { return reason && !std::strcmp(reason, text); }

		void Endings(const Facts& f)
		{
			bool results = f.phase == Phase::Results;
			for (unsigned i = 0; i < f.entrants; ++i) {
				Racer& r = m_racers[i];
				const RacerFacts& facts = f.racers[i];
				//a cancelled race fails everyone with "Race stopped", the field's time limit lands with the results
				if (facts.dnf && !r.dnfSeen) {
					r.dnfSeen = true;
					if (!Reason(facts.dnfReason, "Race stopped") && (!results || !i)) {
						if (Reason(facts.dnfReason, "Out of fuel") || Reason(facts.dnfReason, "Coolant depleted")) AddAbout(DryD, DryR, i);
						else AddAbout(OutD, OutR, i);
					}
				}
				if (facts.started && facts.laps > r.lapsSeen) {
					float lap = f.time - r.lapStart;
					r.lapStart = f.time;
					if (facts.laps >= 2 && !facts.estimated && lap > 0) {
						if (m_raceBest > 0 && lap < m_raceBest) AddAbout(FastD, FastR, i);
						if (m_raceBest <= 0 || lap < m_raceBest) m_raceBest = lap;
					}
					r.lapsSeen = facts.laps;
					r.worstThisLap = r.place;
				}
				if (!facts.finished || r.finishSeen) continue;
				r.finishSeen = true;
				if (facts.estimated) continue;
				unsigned place = ++m_finishers;
				if (place == 1) {
					m_winner = i;
					m_winnerTime = facts.finishTime;
					m_winnerClock = m_clock;
					AddAbout(WinD, WinR, i);
				} else if (place == 2 && facts.finishTime - m_winnerTime < kNoseGap) Add(Nose, m_winner);
				if (i && place == 2) Add(SecondD, i);
				if (i && place == 3) Add(ThirdD, i);
				if (i || place == 1) continue;
				if (place == f.entrants) Add(LastR, 0);
				else if (place == 2) Add(SecondR, 0);
				else if (place == 3) Add(ThirdR, 0);
				else Add(MidR, 0, kNone, place);
			}
			if (m_finishers == 1 && !m_easyDone && Ago(m_winnerClock) >= kEasyGap) {
				m_easyDone = true;
				for (unsigned i = 0; i < f.entrants; ++i)
					if (i != m_winner && !f.racers[i].dnf && !f.racers[i].finished) {
						Add(Easy, m_winner);
						break;
					}
			}
			if (results || m_leader == kNone) return;
			const RacerFacts& lead = f.racers[m_leader];
			if (!m_halfDone && f.laps >= kHalfMinimumLaps && f.track && lead.score >= f.track->length * f.laps * .5) {
				m_halfDone = true;
				Add(Half, m_leader);
			}
			if (!m_finalDone && f.laps >= 2 && lead.laps + 1 == f.laps && !lead.finished) {
				m_finalDone = true;
				Add(Final, m_leader);
			}
		}

		//a quiet spell: the most particular line that holds, never two of these running
		bool Quiet(const Facts& f, Output& out)
		{
			if (m_lastQuiet || f.phase != Phase::Running || m_leader == kNone) return false;
			float silence = Ago(m_lastEnd > m_go ? m_lastEnd : m_go);
			if (silence < kLines[RearD].quiet) return false;
			Candidate options[8];
			unsigned count = 0;
			auto offer = [&](Id line, unsigned a, unsigned place = 0, unsigned number = 0) {
				if (count >= 8 || silence < kLines[line].quiet) return;
				Candidate& c = options[count++];
				c = Candidate();
				c.line = line;
				c.a = a;
				c.place = place;
				c.number = number;
				c.since = m_clock;
			};
			unsigned last = LastRunning(f);
			if (f.entrants > 1 && last != kNone && Running(f.racers[last]) && Ago(m_racers[last].placeSince) >= kRearSeconds) offer(last ? RearD : RearR, last);
			if (Running(f.racers[m_leader]) && Ago(m_leaderSince) >= kHeldSeconds) offer(m_leader ? StillD : StillR, m_leader);
			if (Running(f.racers[0]) && m_racers[0].place >= 2 && Ago(m_racers[0].placeSince) >= kHeldSeconds) offer(RunningR, 0, m_racers[0].place);
			unsigned left = f.laps > f.racers[m_leader].laps ? f.laps - f.racers[m_leader].laps : 0;
			if (left >= 2 && left <= 9) offer(LapsLeft, kNone, 0, left);
			if (!m_wetAtStart && f.wetness > kWetRoad) offer(Slippery, kNone);
			for (unsigned place = 1; place <= f.entrants; ++place) {
				unsigned i = AtPlace(f, place);
				if (i == kNone || !i || !Running(f.racers[i]) || !m_known[i] || !Featured(f, i) || (m_use[TauntD].racers >> i & 1)) continue;
				offer(TauntD, i);
				break;
			}
			offer(Colour, kNone);
			for (unsigned k = 0; k < count; ++k) {
				bool budget;
				if (!Allowed(f, options[k], budget)) continue;
				Speak(f, options[k], out);
				if (out.speak) return true;
			}
			return false;
		}

		//the next grid line in script order that applies, one begun on the grid may run on over the lights
		bool GridLine(const Facts& f, Output& out)
		{
			if (!GridOpen(f) || m_grid >= kGridMost) return false;
			bool grid[Away] = {};
			grid[Welcome] = true;
			grid[LapsOne] = f.laps == 1;
			grid[LapsN] = f.laps >= 2 && f.laps <= 10;
			grid[GridFull] = f.entrants >= RaceCore::kRacers;
			grid[GridSmall] = f.entrants <= 4;
			grid[PoleD] = m_pole != kNone && m_pole;
			grid[PoleR] = m_pole == 0;
			grid[Wet] = f.wet;
			grid[Night] = f.dark;
			//racers can never fire in the race world, so guns are always off
			grid[Clean] = !f.raiders;
			grid[Raiders] = f.raiders > 0;
			grid[KindCars] = f.kind == kCars && !f.buggy && !f.kart;
			grid[KindBuggies] = f.buggy;
			grid[KindKarts] = f.kart;
			grid[KindHorses] = f.kind == kHorses;
			grid[KindCycles] = f.kind == kBicycles;
			for (unsigned line = 0; line < Away; ++line) {
				if (!grid[line] || m_use[line].considered) continue;
				Candidate c;
				c.line = Id(line);
				c.a = line == PoleD ? m_pole : kNone;
				c.number = f.laps;
				c.since = m_clock;
				bool budget;
				if (!Allowed(f, c, budget)) {
					if (budget) return false;
					m_use[line].considered = true;
					continue;
				}
				m_use[line].considered = true;
				Speak(f, c, out);
				return out.speak;
			}
			return false;
		}

		void Direct(const Facts& f, Output& out)
		{
			bool speaking = m_clock < m_speakEnd;
			if (!speaking) m_speaking = NoLine;
			bool free = !speaking && m_clock >= m_lastEnd + kQuietGap;
			//away is said on the lights, a line that only just ended costs it no quiet gap
			if (m_waits && (m_waiting.chained || m_waiting.line == Away ? !speaking : free)) {
				m_waits = false;
				bool budget = false;
				float waited = Ago(m_waiting.chained ? m_lastEnd : m_waiting.since);
				if (waited <= kMaxWait && StillTrue(f, m_waiting) && Allowed(f, m_waiting, budget)) {
					Speak(f, m_waiting, out);
					if (out.speak) free = false;
				} else if (budget) ++m_stats.budget;
				else ++m_stats.stale;
			}
			for (unsigned k = 1; k < m_foundCount; ++k)
				for (unsigned j = k; j > 0 && kLines[m_found[j].line].prio < kLines[m_found[j - 1].line].prio; --j) {
					Candidate swap = m_found[j];
					m_found[j] = m_found[j - 1];
					m_found[j - 1] = swap;
				}
			for (unsigned k = 0; k < m_foundCount; ++k) {
				Candidate c = m_found[k];
				bool budget = false;
				if (!Allowed(f, c, budget)) {
					if (budget) ++m_stats.budget;
					continue;
				}
				c.featured = true;
				//said straight after the win, the quiet gap waived
				if (c.line == Nose) {
					c.chained = true;
					c.since = m_speakEnd;
					if (m_waits) ++m_stats.outranked;
					m_waiting = c;
					m_waits = true;
					continue;
				}
				if ((c.line == Away ? !speaking : free) && !m_waits) {
					Speak(f, c, out);
					if (out.speak) free = false;
				} else if (!m_waits) {
					m_waiting = c;
					m_waits = true;
				} else if (kLines[c.line].prio < kLines[m_waiting.line].prio && !m_waiting.chained) {
					++m_stats.outranked;
					m_waiting = c;
				} else ++m_stats.outranked;
			}
			m_foundCount = 0;
			if (free && !m_waits && !out.speak && !GridLine(f, out)) Quiet(f, out);
		}

	public:
		Director() { Clear(); }

		void SetLevel(unsigned level) { m_level = level < kLevels ? level : kLevels - 1; }

		unsigned Level() const { return m_level; }

		const Stats& Totals() const { return m_stats; }

		bool Speaking() const { return m_clock < m_speakEnd; }

		bool Waiting() const { return m_waits; }

		bool ClipName(Id line, unsigned variant, const Candidate& c, char* out, unsigned size, float& seconds) const { return Name(line, variant, c, out, size, seconds); }

		float Clock() const { return m_clock; }

		bool Known(unsigned racer) const { return racer < RaceCore::kRacers && m_known[racer]; }

		//a new race. names are slugs, a driver with no clips of their own takes the nameless lines.
		//the voice carries over, a line still playing keeps its quiet gap
		void Begin(const Names& names, const Clips* clips, std::uint32_t seed)
		{
			unsigned level = m_level;
			float clock = m_clock, speakEnd = m_speakEnd, lastEnd = m_lastEnd;
			*this = Director();
			m_level = level;
			m_clock = clock;
			m_speakEnd = speakEnd;
			m_lastEnd = lastEnd;
			m_names = names;
			m_clips = clips;
			m_rng = seed ? seed : 1;
			for (unsigned i = 1; i < RaceCore::kRacers; ++i) {
				if (!*m_names.drivers[i]) continue;
				Candidate c;
				c.a = i;
				for (unsigned line = 0; line < LineCount && !m_known[i]; ++line)
					for (unsigned v = 0; kLines[line].axes == kDriver && v < kLines[line].variants && !m_known[i]; ++v) {
						char name[96];
						float seconds;
						m_known[i] = Name(Id(line), v, c, name, sizeof name, seconds);
					}
			}
		}

		void Reset()
		{
			unsigned level = m_level;
			*this = Director();
			m_level = level;
		}

		void Update(const Facts& f, float dt, bool live, Output& out)
		{
			out = Output();
			if (!live || !std::isfinite(dt) || dt <= 0) return;
			m_clock += dt < .25f ? dt : .25f;
			Phase was = m_phase;
			m_phase = f.phase;
			if (f.phase == Phase::Idle || !m_level) {
				m_waits = false;
				m_foundCount = 0;
				return;
			}
			if (f.phase == Phase::Grid || f.phase == Phase::Countdown) {
				Places(f, false);
				m_pole = m_leader;
				m_wetAtStart = f.wetness > kWetRoad;
			} else if (f.phase == Phase::Running && was != Phase::Running) {
				Places(f, false);
				m_analysed = m_go = m_clock;
				for (unsigned i = 0; i < f.entrants; ++i) {
					m_racers[i].worstThisLap = m_racers[i].place;
					m_racers[i].count = 0;
				}
			}
			if (f.phase == Phase::Running) {
				for (unsigned k = 0; k < f.momentCount && k < 8; ++k) {
					unsigned i = f.moments[k].racer < f.entrants ? f.moments[k].racer : kNone;
					switch (f.moments[k].kind) {
						case Moment::Kick:
							if (i != kNone && i) Add(KickD, i);
							break;
						case Moment::Fence: Add(Fence, i); break;
						case Moment::Dynamite: Add(Dynamite, i); break;
						case Moment::Record: Add(Record, 0); break;
					}
				}
				if (!m_awayDone && f.time >= kAwayDelay) {
					m_awayDone = true;
					Add(Away);
				}
			}
			if (f.phase == Phase::Running || f.phase == Phase::Results) {
				if (Ago(m_sampled) >= kSampleStep) {
					m_sampled = m_clock;
					for (unsigned i = 0; i < f.entrants; ++i) Sample(i, f.racers[i].score);
				}
				if (Ago(m_analysed) >= kStep) {
					m_step = Ago(m_analysed);
					m_analysed = m_clock;
					if (f.phase == Phase::Running) {
						Places(f, true);
						Positions(f);
						Trouble(f);
					}
					Endings(f);
				}
			}
			if (f.phase == Phase::Results && was == Phase::Running && Reason(f.racers[0].dnfReason, "Race stopped")) m_waits = false;
			Direct(f, out);
		}
	};
}
