#pragma once

#include "DeckOllie.h"
#include "JumpJudge.h"
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

//skateboard trick scoring: tricks chain into a combo that pays out once the chain ends without a bail
namespace DeckTricks {
	enum Trick : uint8_t {
		kOllie,
		kKickflip,
		kBigAir,
		kManual,
		kFiftyFifty,
		kBoardslide,
		kSpin180,
		kSpin360,
		kSpin540,
		kSpin720,
		kGrab,
		kTrickCount
	};

	struct TrickDef {
		const char* name;
		float points;
	};

	//ollie and kickflip points scale with the pop, a manual's, a grind's and a grab's are per second held, big air's with
	//the flight, a spin's are for the half turns it made
	constexpr TrickDef kTricks[kTrickCount] = {
		{"Ollie", 100},
		{"Kickflip", 250},
		{"Big air", 300},
		{"Manual", 150},
		{"50-50", 200},
		{"Boardslide", 200},
		{"180", 200},
		{"360", 500},
		{"540", 850},
		{"720", 1250},
		{"Grab", 250},
	};
	//the most half turns a spin is named for, more pay as that many
	constexpr unsigned kSpinMostHalves = 4;

	//a shorter manual is a brake tap, not a trick
	constexpr float kManualMinSeconds = 0.5f;
	//a shorter grind is a graze of the rail
	constexpr float kGrindMinSeconds = 0.3f;
	//a shorter grab is a hand brushing the board
	constexpr float kGrabMinSeconds = 0.3f;
	//big air needs this much flight or span, past what a full pop off flat ground reaches, and pays up to the most scale
	constexpr float kBigAirSeconds = 1.0f;
	constexpr float kBigAirMetres = 15.0f;
	constexpr float kBigAirMostScale = 3.0f;

	//share of a trick's points each landing grade pays, a wipeout loses the combo
	constexpr float kPerfectPay = 1.25f;
	constexpr float kCleanPay = 1.0f;
	constexpr float kRoughPay = 0.5f;
	constexpr float kBarelyPay = 0.25f;

	//seconds after a landing in which a pop or a manual still links, the jump judge's verdict lands inside it
	constexpr float kLandLinkSeconds = 1.25f;
	static_assert(kLandLinkSeconds > JumpJudge::kSettleSeconds, "big air must arrive while its landing still links");
	//seconds after a manual ends in which a pop still links
	constexpr float kManualLinkSeconds = 0.75f;
	//a board leaving a rail's end still has its drop to land before the combo banks
	constexpr float kGrindLinkSeconds = 1.25f;
	//a pop the landing gate never saw leave counts as landed clean this long after its flight should have ended,
	//longer than a seen landing takes to commit
	constexpr float kQuietLandingSeconds = 0.15f;

	//each trick past the first adds a step to the combo multiplier, up to the most
	constexpr float kComboStep = 0.5f;
	constexpr float kComboMost = 4.0f;
	//fewer tricks than this bank as single tricks, not a combo
	constexpr unsigned kComboMinTricks = 2;
	constexpr unsigned kListed = 8;
	constexpr unsigned kReportLines = 3;

	struct Combo {
		unsigned tricks = 0;
		float points = 0;
		uint8_t listed[kListed] = {};
	};

	struct State {
		float clock = 0;
		float linkUntil = 0;
		Combo combo;
		//a pop waiting for its landing
		bool air = false;
		uint8_t airTrick = kOllie;
		float airPoints = 0;
		float airFlight = 0;
		float groundTime = 0;
		bool manualling = false;
		float manualSeconds = 0;
		bool grinding = false;
		uint8_t grindTrick = kFiftyFifty;
		float grindSeconds = 0;
		bool grabbing = false;
		float grabSeconds = 0;
	};

	enum class Kind : uint8_t {
		Trick,
		Landing,
		Banked,
		Lost
	};
	enum class Reason : uint8_t {
		None,
		Bail,
		Wipeout,
		RideOver
	};

	struct Line {
		Kind kind = Kind::Trick;
		uint8_t trick = kOllie;
		JumpJudge::Grade grade = JumpJudge::kClean;
		Reason reason = Reason::None;
		//the trick's points, graded once it has landed
		float points = 0;
		float seconds = 0;
		//the combo with this trick in it, or the combo banked or lost
		unsigned tricks = 0;
		float multiplier = 1;
		float score = 0;
		Combo combo;
	};

	struct Report {
		Line lines[kReportLines];
		unsigned count = 0;
	};

	inline bool Finite(float value) { return std::isfinite(value); }

	inline float Multiplier(unsigned tricks)
	{
		if (tricks < 2) return 1;
		float multiplier = 1 + kComboStep * (float)(tricks - 1);
		return multiplier > kComboMost ? kComboMost : multiplier;
	}

	inline float GradePay(JumpJudge::Grade grade)
	{
		switch (grade) {
			case JumpJudge::kPerfect: return kPerfectPay;
			case JumpJudge::kClean: return kCleanPay;
			case JumpJudge::kRough: return kRoughPay;
			case JumpJudge::kBarely: return kBarelyPay;
			default: return 0;
		}
	}

	//the deck's own landing verdict, square to the ground it met is perfect
	inline JumpJudge::Grade LandingGrade(bool bad, bool sketchy, float upDot)
	{
		if (bad) return JumpJudge::kWipeout;
		if (sketchy) return JumpJudge::kRough;
		return Finite(upDot) && upDot >= JumpJudge::kPerfectUp ? JumpJudge::kPerfect : JumpJudge::kClean;
	}

	inline float PopPoints(bool flip, float scale)
	{
		if (!Finite(scale) || scale < DeckOllie::kTapPop) scale = DeckOllie::kTapPop;
		if (scale > DeckOllie::kFullPop) scale = DeckOllie::kFullPop;
		return kTricks[flip ? kKickflip : kOllie].points * scale;
	}

	//0 below big air, otherwise the larger of the flight and the span against their thresholds
	inline float BigAirScale(float airtime, float distance)
	{
		float byTime = Finite(airtime) && airtime > 0 ? airtime / kBigAirSeconds : 0;
		float bySpan = Finite(distance) && distance > 0 ? distance / kBigAirMetres : 0;
		float scale = byTime > bySpan ? byTime : bySpan;
		if (scale < 1) return 0;
		return scale > kBigAirMostScale ? kBigAirMostScale : scale;
	}

	inline bool IsGrind(uint8_t trick) { return trick == kFiftyFifty || trick == kBoardslide; }

	inline bool Open(const State& s) { return s.combo.tricks || s.air || s.manualling || s.grinding || s.grabbing; }

	inline Line& Add(Report& r, Kind kind)
	{
		Line& line = r.lines[r.count < kReportLines ? r.count++ : kReportLines - 1];
		line = Line();
		line.kind = kind;
		return line;
	}

	inline void Join(State& s, uint8_t trick, float points)
	{
		if (s.combo.tricks < kListed) s.combo.listed[s.combo.tricks] = trick;
		s.combo.tricks++;
		s.combo.points += points;
	}

	inline void Tally(const State& s, Line& line)
	{
		line.tricks = s.combo.tricks;
		line.multiplier = Multiplier(s.combo.tricks);
		line.score = s.combo.points * line.multiplier;
		line.combo = s.combo;
	}

	inline void Bank(State& s, Report& r)
	{
		if (!s.combo.tricks) return;
		Tally(s, Add(r, Kind::Banked));
		s.combo = Combo();
	}

	//a combo past its link window banks before a new trick starts the next one
	inline void BankStale(State& s, Report& r)
	{
		if (s.combo.tricks && !s.air && !s.manualling && !s.grinding && !s.grabbing && s.clock > s.linkUntil) Bank(s, r);
	}

	inline void Lose(State& s, Report& r, Reason reason)
	{
		if (!Open(s)) return;
		if (s.air) Join(s, s.airTrick, s.airPoints);
		if (s.manualling && s.manualSeconds >= kManualMinSeconds) Join(s, kManual, kTricks[kManual].points * s.manualSeconds);
		if (s.grinding && s.grindSeconds >= kGrindMinSeconds) Join(s, s.grindTrick, kTricks[s.grindTrick].points * s.grindSeconds);
		if (s.grabbing && s.grabSeconds >= kGrabMinSeconds) Join(s, kGrab, kTricks[kGrab].points * s.grabSeconds);
		Line& line = Add(r, Kind::Lost);
		line.reason = reason;
		Tally(s, line);
		float clock = s.clock;
		s = State();
		s.clock = clock;
	}

	inline void LandAir(State& s, Report& r, JumpJudge::Grade grade)
	{
		if (!s.air) return;
		s.air = false;
		float points = s.airPoints * GradePay(grade);
		Join(s, s.airTrick, points);
		Line& line = Add(r, Kind::Landing);
		line.trick = s.airTrick;
		line.grade = grade;
		line.points = points;
		Tally(s, line);
	}

	inline void EndManual(State& s, Report& r)
	{
		if (!s.manualling) return;
		float seconds = s.manualSeconds;
		s.manualling = false;
		s.manualSeconds = 0;
		if (seconds < kManualMinSeconds) return;
		float points = kTricks[kManual].points * seconds;
		Join(s, kManual, points);
		if (s.linkUntil < s.clock + kManualLinkSeconds) s.linkUntil = s.clock + kManualLinkSeconds;
		Line& line = Add(r, Kind::Trick);
		line.trick = kManual;
		line.points = points;
		line.seconds = seconds;
		Tally(s, line);
	}

	inline void EndGrind(State& s, Report& r)
	{
		if (!s.grinding) return;
		float seconds = s.grindSeconds;
		uint8_t trick = s.grindTrick;
		s.grinding = false;
		s.grindSeconds = 0;
		if (seconds < kGrindMinSeconds) return;
		float points = kTricks[trick].points * seconds;
		Join(s, trick, points);
		if (s.linkUntil < s.clock + kGrindLinkSeconds) s.linkUntil = s.clock + kGrindLinkSeconds;
		Line& line = Add(r, Kind::Trick);
		line.trick = trick;
		line.points = points;
		line.seconds = seconds;
		Tally(s, line);
	}

	//grounded is false in the air, an airborne board holds the combo open until it lands
	inline Report Step(State& s, float dt, bool grounded)
	{
		Report r;
		if (!Finite(dt) || dt <= 0) return r;
		s.clock += dt;
		if (s.air) {
			s.groundTime = grounded ? s.groundTime + dt : 0;
			if (s.groundTime >= s.airFlight + kQuietLandingSeconds) {
				LandAir(s, r, JumpJudge::kClean);
				if (s.linkUntil < s.clock + kLandLinkSeconds) s.linkUntil = s.clock + kLandLinkSeconds;
			}
		}
		if (grounded) BankStale(s, r);
		return r;
	}

	//flight is the seconds the pop should keep the board up on flat ground, a pop during a manual ends it
	inline Report Pop(State& s, float scale, bool flip, float flight)
	{
		Report r;
		EndManual(s, r);
		EndGrind(s, r);
		if (s.air) LandAir(s, r, JumpJudge::kClean);
		BankStale(s, r);
		s.air = true;
		s.airTrick = flip ? kKickflip : kOllie;
		s.airPoints = PopPoints(flip, scale);
		s.airFlight = Finite(flight) && flight > 0 ? flight : 0;
		s.groundTime = 0;
		Line& line = Add(r, Kind::Trick);
		line.trick = s.airTrick;
		line.points = s.airPoints;
		line.tricks = s.combo.tricks + 1;
		line.multiplier = Multiplier(line.tricks);
		line.score = (s.combo.points + s.airPoints) * line.multiplier;
		line.combo = s.combo;
		return r;
	}

	//any landing reopens the link window, a wipeout loses the combo
	inline Report Landed(State& s, JumpJudge::Grade grade)
	{
		Report r;
		if (grade == JumpJudge::kWipeout) {
			Lose(s, r, Reason::Wipeout);
			return r;
		}
		LandAir(s, r, grade);
		if (s.linkUntil < s.clock + kLandLinkSeconds) s.linkUntil = s.clock + kLandLinkSeconds;
		return r;
	}

	//a frame with the manual held, the probes can keep a low pop on the ground so a manual waits for the pop to land
	inline Report ManualTick(State& s, float dt)
	{
		Report r;
		if (!Finite(dt) || dt <= 0 || s.air) return r;
		if (!s.manualling) {
			BankStale(s, r);
			s.manualling = true;
			s.manualSeconds = 0;
		}
		s.manualSeconds += dt;
		return r;
	}

	inline Report ManualEnded(State& s)
	{
		Report r;
		EndManual(s, r);
		return r;
	}

	//a frame on a rail, trick is the grind's kind. a grind waits for the pop that reached the rail to land, and a change
	//of kind is a new grind
	inline Report GrindTick(State& s, float dt, uint8_t trick)
	{
		Report r;
		if (!Finite(dt) || dt <= 0 || !IsGrind(trick) || s.air) return r;
		if (s.grinding && s.grindTrick != trick) EndGrind(s, r);
		if (!s.grinding) {
			EndManual(s, r);
			BankStale(s, r);
			s.grinding = true;
			s.grindTrick = trick;
			s.grindSeconds = 0;
		}
		s.grindSeconds += dt;
		return r;
	}

	inline Report GrindEnded(State& s)
	{
		Report r;
		EndGrind(s, r);
		return r;
	}

	inline uint8_t SpinTrick(unsigned halves)
	{
		if (halves > kSpinMostHalves) halves = kSpinMostHalves;
		return (uint8_t)(kSpin180 + halves - 1);
	}

	//the board came down having turned this many half turns in the air, off a pop or off a ramp's lip alike
	inline Report Spun(State& s, unsigned halves)
	{
		Report r;
		if (!halves) return r;
		BankStale(s, r);
		uint8_t trick = SpinTrick(halves);
		float points = kTricks[trick].points;
		Join(s, trick, points);
		if (s.linkUntil < s.clock + kLandLinkSeconds) s.linkUntil = s.clock + kLandLinkSeconds;
		Line& line = Add(r, Kind::Trick);
		line.trick = trick;
		line.points = points;
		Tally(s, line);
		return r;
	}

	inline void EndGrab(State& s, Report& r)
	{
		if (!s.grabbing) return;
		float seconds = s.grabSeconds;
		s.grabbing = false;
		s.grabSeconds = 0;
		if (seconds < kGrabMinSeconds) return;
		float points = kTricks[kGrab].points * seconds;
		Join(s, kGrab, points);
		if (s.linkUntil < s.clock + kLandLinkSeconds) s.linkUntil = s.clock + kLandLinkSeconds;
		Line& line = Add(r, Kind::Trick);
		line.trick = kGrab;
		line.points = points;
		line.seconds = seconds;
		Tally(s, line);
	}

	//a frame in the air with a hand on the board
	inline Report GrabTick(State& s, float dt)
	{
		Report r;
		if (!Finite(dt) || dt <= 0) return r;
		if (!s.grabbing) {
			BankStale(s, r);
			s.grabbing = true;
			s.grabSeconds = 0;
		}
		s.grabSeconds += dt;
		return r;
	}

	inline Report GrabEnded(State& s)
	{
		Report r;
		EndGrab(s, r);
		return r;
	}

	//the jump judge's verdict on a flight, about a second after its landing
	inline Report BigAir(State& s, float airtime, float distance, JumpJudge::Grade grade)
	{
		Report r;
		if (grade == JumpJudge::kWipeout) {
			Lose(s, r, Reason::Wipeout);
			return r;
		}
		float scale = BigAirScale(airtime, distance);
		if (!scale) return r;
		BankStale(s, r);
		float points = kTricks[kBigAir].points * scale * GradePay(grade);
		Join(s, kBigAir, points);
		Line& line = Add(r, Kind::Trick);
		line.trick = kBigAir;
		line.grade = grade;
		line.points = points;
		line.seconds = airtime;
		Tally(s, line);
		return r;
	}

	inline Report Bailed(State& s, Reason reason)
	{
		Report r;
		Lose(s, r, reason);
		return r;
	}

	inline Report Reset(State& s)
	{
		Report r;
		Lose(s, r, Reason::RideOver);
		s = State();
		return r;
	}

	inline const char* TrickName(uint8_t trick) { return trick < kTrickCount ? kTricks[trick].name : "Trick"; }

	inline const char* ReasonName(Reason reason)
	{
		switch (reason) {
			case Reason::Bail: return "bailed";
			case Reason::Wipeout: return "wiped out";
			case Reason::RideOver: return "ride ended";
			default: return "";
		}
	}

	//trick names in order, a run of the same trick as one name with a count
	inline void Names(const Combo& combo, char* out, size_t size)
	{
		if (!size) return;
		out[0] = 0;
		size_t used = 0;
		unsigned listed = combo.tricks < kListed ? combo.tricks : kListed;
		for (unsigned i = 0; i < listed;) {
			unsigned run = 1;
			while (i + run < listed && combo.listed[i + run] == combo.listed[i]) run++;
			int wrote = run > 1 ? std::snprintf(out + used, size - used, "%s%s x%u", used ? " + " : "", TrickName(combo.listed[i]), run)
								: std::snprintf(out + used, size - used, "%s%s", used ? " + " : "", TrickName(combo.listed[i]));
			if (wrote < 0 || (size_t)wrote >= size - used) {
				out[used] = 0;
				return;
			}
			used += (size_t)wrote;
			i += run;
		}
		if (combo.tricks > listed) {
			int wrote = std::snprintf(out + used, size - used, " + %u more", combo.tricks - listed);
			if (wrote < 0 || (size_t)wrote >= size - used) out[used] = 0;
		}
	}
}
