#include "../dynamics/DeckTricks.h"
#include <cmath>
#include <cstdio>
#include <cstring>

static int s_failures = 0;

static void Check(bool ok, const char* what)
{
	std::printf("%s %s\n", ok ? "PASS" : "FAIL", what);
	if (!ok) s_failures++;
}

using namespace DeckTricks;

static bool Near(float a, float b) { return std::fabs(a - b) < 0.01f; }

static const Line* Find(const Report& r, Kind kind)
{
	for (unsigned i = 0; i < r.count; i++)
		if (r.lines[i].kind == kind) return &r.lines[i];
	return nullptr;
}

//steps grounded until something banks, returns that report
static Report Roll(State& s, float seconds, bool grounded = true)
{
	Report last;
	for (float t = 0; t < seconds; t += 1.0f / 60.0f) {
		Report r = Step(s, 1.0f / 60.0f, grounded);
		if (r.count) last = r;
	}
	return last;
}

int main()
{
	{
		State s;
		Report pop = Pop(s, DeckOllie::kFullPop, false, 0.8f);
		Check(pop.count == 1 && pop.lines[0].kind == Kind::Trick && pop.lines[0].trick == kOllie
				&& Near(pop.lines[0].points, kTricks[kOllie].points * DeckOllie::kFullPop) && pop.lines[0].tricks == 1,
			"a full pop shows an ollie at its scaled points");
		Report land = Landed(s, JumpJudge::kClean);
		const Line* landing = Find(land, Kind::Landing);
		Check(landing && Near(landing->points, kTricks[kOllie].points * DeckOllie::kFullPop) && landing->tricks == 1,
			"a clean landing pays the ollie in full");
		Report early = Roll(s, kLandLinkSeconds - 0.1f);
		Check(!early.count && s.combo.tricks == 1, "the combo stays open through the link window");
		Report bank = Roll(s, 0.2f);
		const Line* banked = Find(bank, Kind::Banked);
		Check(banked && banked->tricks == 1 && Near(banked->multiplier, 1) && Near(banked->score, 130) && !s.combo.tricks,
			"the window closing banks a single trick at no multiplier");
	}
	{
		State tap, full;
		Pop(tap, DeckOllie::kTapPop, false, 0.3f);
		Pop(full, 99.0f, true, 0.8f);
		Pop(full, NAN, false, 0.8f);
		Check(Near(tap.airPoints, kTricks[kOllie].points * DeckOllie::kTapPop), "a tap pop pays the low ollie");
		Check(full.combo.tricks == 1 && full.combo.listed[0] == kKickflip && Near(full.combo.points, kTricks[kKickflip].points * DeckOllie::kFullPop),
			"a flip pop is a kickflip at no more than the full pop, a second pop lands the first clean");
		Check(Near(full.airPoints, kTricks[kOllie].points * DeckOllie::kTapPop), "a bad pop scale pays the tap");
	}
	{
		float paid[4];
		JumpJudge::Grade grades[4] = {JumpJudge::kPerfect, JumpJudge::kClean, JumpJudge::kRough, JumpJudge::kBarely};
		for (int i = 0; i < 4; i++) {
			State s;
			Pop(s, 1.0f, true, 0.6f);
			Report r = Landed(s, grades[i]);
			paid[i] = r.count ? r.lines[0].points : -1;
		}
		Check(Near(paid[0], 250 * kPerfectPay) && paid[0] > paid[1], "a perfect landing pays more than in full");
		Check(Near(paid[1], 250), "a clean landing pays in full");
		Check(Near(paid[2], 250 * kRoughPay) && paid[2] < paid[1], "a rough landing pays less");
		Check(Near(paid[3], 250 * kBarelyPay) && paid[3] < paid[2], "barely making it pays least");
		State s;
		Pop(s, 1.0f, false, 0.6f);
		Landed(s, JumpJudge::kClean);
		Pop(s, 1.0f, true, 0.6f);
		Report wipe = Landed(s, JumpJudge::kWipeout);
		const Line* lost = Find(wipe, Kind::Lost);
		Check(lost && lost->reason == Reason::Wipeout && lost->tricks == 2 && !Open(s), "a wipeout loses the combo with the trick in the air");
		Check(!Roll(s, 3.0f).count, "a lost combo never banks");
	}
	{
		Check(LandingGrade(true, false, 1.0f) == JumpJudge::kWipeout && LandingGrade(false, true, 1.0f) == JumpJudge::kRough
				&& LandingGrade(false, false, 0.99f) == JumpJudge::kPerfect && LandingGrade(false, false, 0.95f) == JumpJudge::kClean
				&& LandingGrade(false, false, NAN) == JumpJudge::kClean,
			"the deck's landing verdict maps to a grade");
	}
	{
		State s;
		Pop(s, 1.0f, false, 0.6f);
		Landed(s, JumpJudge::kClean);
		Roll(s, kLandLinkSeconds * 0.5f);
		Report second = Pop(s, 1.0f, true, 0.6f);
		Check(second.count == 1 && second.lines[0].tricks == 2 && Near(second.lines[0].multiplier, 1 + kComboStep),
			"a pop inside the window links");
		Landed(s, JumpJudge::kClean);
		Roll(s, 0.5f);
		Report third = Pop(s, 1.0f, false, 0.6f);
		Check(third.lines[0].tricks == 3 && Near(third.lines[0].multiplier, 1 + 2 * kComboStep), "the multiplier grows with each trick");
		Landed(s, JumpJudge::kClean);
		const Line* banked = Find(Roll(s, kLandLinkSeconds + 0.1f), Kind::Banked);
		Check(banked && banked->tricks == 3 && Near(banked->score, (100 + 250 + 100) * (1 + 2 * kComboStep)), "a clean combo banks its points times the multiplier");
		char names[96];
		Names(banked->combo, names, sizeof(names));
		Check(!std::strcmp(names, "Ollie + Kickflip + Ollie"), "the banked combo lists its tricks in order");
	}
	{
		State s;
		for (int i = 0; i < 12; i++) {
			Pop(s, 1.0f, false, 0.5f);
			Landed(s, JumpJudge::kClean);
			Roll(s, 0.3f);
		}
		Check(s.combo.tricks == 12 && Near(Multiplier(s.combo.tricks), kComboMost), "the multiplier tops out");
		char names[96];
		Names(s.combo, names, sizeof(names));
		Check(!std::strcmp(names, "Ollie x8 + 4 more"), "a run of one trick collapses and the list is capped");
		char tiny[8];
		Names(s.combo, tiny, sizeof(tiny));
		Check(std::strlen(tiny) < sizeof(tiny), "names never overrun a short buffer");
	}
	{
		State s;
		Pop(s, 1.0f, false, 0.6f);
		Landed(s, JumpJudge::kClean);
		Report bank = Roll(s, kLandLinkSeconds + 0.1f);
		Check(Find(bank, Kind::Banked) != nullptr, "the window expires");
		Report late = Pop(s, 1.0f, false, 0.6f);
		Check(late.lines[0].tricks == 1 && s.combo.tricks == 0, "a pop after the window starts a new combo");
	}
	{
		State s;
		Pop(s, 1.0f, false, 0.6f);
		Landed(s, JumpJudge::kClean);
		Report linked = Pop(s, 1.0f, false, 0.6f);
		Check(linked.count == 1 && linked.lines[0].tricks == 2, "a pop straight off a landing links");
		State t;
		Pop(t, 1.0f, false, 0.6f);
		Landed(t, JumpJudge::kClean);
		t.clock += kLandLinkSeconds + 1.0f;
		Report missed = Pop(t, 1.0f, false, 0.6f);
		Check(Find(missed, Kind::Banked) && Find(missed, Kind::Banked)->tricks == 1 && missed.lines[missed.count - 1].tricks == 1,
			"a pop after a missed window banks the old combo first");
	}
	{
		State s;
		Pop(s, 1.0f, false, 0.6f);
		Report air = Roll(s, 5.0f, false);
		Check(!air.count && s.air, "a board in the air holds its pop until it lands");
		Landed(s, JumpJudge::kClean);
		Roll(s, kLandLinkSeconds + 0.1f, true);
		Check(!s.combo.tricks, "and banks once it is down");
		State drop;
		Pop(drop, 1.0f, false, 0.6f);
		Landed(drop, JumpJudge::kClean);
		Roll(drop, 1.0f, true);
		Report held = Roll(drop, 3.0f, false);
		Check(!held.count && drop.combo.tricks == 1, "rolling off a ledge holds the combo through the drop");
		Landed(drop, JumpJudge::kRough);
		Check(Near(drop.linkUntil, drop.clock + kLandLinkSeconds) && drop.combo.tricks == 1, "landing the drop reopens the window without a trick");
	}
	{
		State s;
		Pop(s, DeckOllie::kTapPop, false, 0.3f);
		Report quiet;
		for (int i = 0; i < 60 && !quiet.count; i++) quiet = Step(s, 1.0f / 60.0f, true);
		const Line* landing = Find(quiet, Kind::Landing);
		Check(landing && landing->grade == JumpJudge::kClean && s.clock >= 0.3f + kQuietLandingSeconds - 0.001f && s.clock < 0.3f + kQuietLandingSeconds + 0.05f,
			"a pop the landing gate never saw lands clean once its flight is over");
		Check(Near(s.linkUntil, s.clock + kLandLinkSeconds), "the quiet landing opens the window");
		State seen;
		Pop(seen, 1.0f, false, 0.6f);
		Roll(seen, 0.1f, true);
		Roll(seen, 0.4f, false);
		Roll(seen, 0.1f, true);
		Check(seen.air, "a seen flight waits for its graded landing past the quiet margin");
	}
	{
		State s;
		Pop(s, 1.0f, false, 0.6f);
		Landed(s, JumpJudge::kClean);
		Roll(s, 0.5f);
		Report start;
		for (int i = 0; i < 90; i++) {
			Report r = ManualTick(s, 1.0f / 60.0f);
			if (r.count) start = r;
			Report st = Step(s, 1.0f / 60.0f, true);
			if (st.count) start = st;
		}
		Check(!start.count && s.manualling && s.combo.tricks == 1, "a manual held past the window keeps the combo open");
		Report end = ManualEnded(s);
		const Line* manual = Find(end, Kind::Trick);
		Check(manual && manual->trick == kManual && Near(manual->seconds, 1.5f) && Near(manual->points, kTricks[kManual].points * 1.5f) && manual->tricks == 2,
			"a manual banks its points per second when it ends");
		Check(Near(s.linkUntil, s.clock + kManualLinkSeconds), "a manual's end opens its own window");
		Report pop = Pop(s, 1.0f, true, 0.6f);
		Check(pop.lines[0].tricks == 3, "a pop inside the manual window links");
		Check(!ManualEnded(s).count, "a manual ends once");
	}
	{
		State s;
		ManualTick(s, 0.2f);
		Report tap = ManualEnded(s);
		Check(!tap.count && !Open(s), "a brake tap is no manual");
		ManualTick(s, 0.6f);
		ManualTick(s, 0.4f);
		Report pop = Pop(s, 1.0f, false, 0.6f);
		Check(pop.count == 2 && pop.lines[0].trick == kManual && pop.lines[1].trick == kOllie && pop.lines[1].tricks == 2,
			"a pop out of a manual ends the manual and links");
		State air;
		Pop(air, 1.0f, false, 0.6f);
		Check(!ManualTick(air, 0.1f).count && air.air && !air.manualling, "a manual waits for a pop the probes kept on the ground");
		Report quiet;
		for (int i = 0; i < 60 && !Find(quiet, Kind::Landing); i++) {
			ManualTick(air, 1.0f / 60.0f);
			quiet = Step(air, 1.0f / 60.0f, true);
		}
		ManualTick(air, 0.5f);
		ManualTick(air, 0.25f);
		Report again = ManualEnded(air);
		Check(Find(quiet, Kind::Landing) && Find(again, Kind::Trick) && Near(Find(again, Kind::Trick)->seconds, 0.75f) && air.combo.tricks == 2,
			"a manual held through a low pop starts afresh once the pop lands");
		State overheld;
		Pop(overheld, 1.0f, false, 0.6f);
		Landed(overheld, JumpJudge::kClean);
		ManualTick(overheld, 2.4f);
		Check(Near(overheld.manualSeconds, 2.4f), "a manual counts the seconds it is held");
		Report bail = Bailed(overheld, Reason::Bail);
		const Line* lost = Find(bail, Kind::Lost);
		Check(lost && lost->reason == Reason::Bail && lost->tricks == 2 && !Open(overheld), "a bail loses the combo with its running manual");
		Check(!Bailed(overheld, Reason::Bail).count, "a bail with no combo reports nothing");
	}
	{
		State s;
		Pop(s, 1.0f, false, 0.6f);
		Landed(s, JumpJudge::kClean);
		Roll(s, JumpJudge::kSettleSeconds);
		Report big = BigAir(s, 2.0f, 10.0f, JumpJudge::kPerfect);
		const Line* air = Find(big, Kind::Trick);
		Check(air && air->trick == kBigAir && Near(air->points, kTricks[kBigAir].points * 2.0f * kPerfectPay) && air->tricks == 2,
			"the judge's big air joins the combo its landing opened");
		Check(BigAirScale(0.85f, 12.0f) == 0, "a full pop off flat ground is no big air");
		Check(Near(BigAirScale(0.5f, 30.0f), 2.0f) && Near(BigAirScale(9.0f, 0), kBigAirMostScale), "big air scales by its flight or span, up to the most");
		Check(BigAirScale(NAN, -4.0f) == 0, "a bad verdict is no big air");
		Check(!BigAir(s, 0.6f, 4.0f, JumpJudge::kClean).count, "a small flight adds nothing");
		Report wipe = BigAir(s, 2.0f, 10.0f, JumpJudge::kWipeout);
		Check(Find(wipe, Kind::Lost) && !Open(s), "a judged wipeout loses the combo");
		State fresh;
		Report alone = BigAir(fresh, 1.5f, 0, JumpJudge::kClean);
		Check(alone.lines[0].tricks == 1 && fresh.combo.tricks == 1, "a drop-in big air starts its own combo");
	}
	{
		State s;
		Report idle = Step(s, 1.0f / 60.0f, true);
		Check(!idle.count && !Landed(s, JumpJudge::kClean).count && !ManualEnded(s).count, "nothing happens without a trick");
		Pop(s, 1.0f, false, 0.6f);
		Landed(s, JumpJudge::kClean);
		float clock = s.clock;
		Check(!Step(s, -1.0f, true).count && !Step(s, NAN, true).count && !Step(s, INFINITY, true).count && !Step(s, 0, true).count
				&& s.clock == clock && s.combo.tricks == 1,
			"a bad frame time neither advances the clock nor banks");
		Check(!ManualTick(s, NAN).count && !ManualTick(s, -1.0f).count && !s.manualling, "a bad manual time starts nothing");
		Pop(s, 1.0f, false, NAN);
		Check(s.airFlight == 0, "a bad flight time waits no flight");
		Report over = Reset(s);
		const Line* lost = Find(over, Kind::Lost);
		Check(lost && lost->reason == Reason::RideOver && lost->tricks == 2 && !Open(s) && s.clock == 0, "the ride ending drops the combo");
		Check(!Reset(s).count, "an empty reset reports nothing");
	}
	{
		State s;
		Pop(s, DeckOllie::kFullPop, false, 0.6f);
		Check(!GrindTick(s, 0.1f, kFiftyFifty).count && !s.grinding, "a grind waits for the pop that reached the rail to land");
		Landed(s, JumpJudge::kClean);
		for (int i = 0; i < 120; i++) GrindTick(s, 1.0f / 60.0f, kFiftyFifty);
		Check(s.grinding && Near(s.grindSeconds, 2.0f) && s.combo.tricks == 1, "the grind counts its seconds on the rail");
		Check(!Roll(s, kLandLinkSeconds + 1.0f).count && s.combo.tricks == 1, "the combo stays open while the grind lasts");
		Report end = GrindEnded(s);
		const Line* grind = Find(end, Kind::Trick);
		Check(grind && grind->trick == kFiftyFifty && Near(grind->seconds, 2.0f) && Near(grind->points, kTricks[kFiftyFifty].points * 2.0f)
				&& grind->tricks == 2 && Near(grind->multiplier, 1 + kComboStep),
			"a 50-50 pays its points a second and links to the ollie");
		Check(Near(s.linkUntil, s.clock + kGrindLinkSeconds) && !GrindEnded(s).count, "its end opens a window for the drop off the rail, once");
		Check(!Roll(s, 2.0f, false).count, "the drop off the rail holds the combo open in the air");
		Landed(s, JumpJudge::kClean);
		Check(!Roll(s, kLandLinkSeconds - 0.1f).count, "and its landing still links");
		Report bank = Roll(s, 0.3f);
		const Line* banked = Find(bank, Kind::Banked);
		char names[128];
		if (banked) Names(banked->combo, names, sizeof(names));
		Check(banked && banked->tricks == 2 && !std::strcmp(names, "Ollie + 50-50"), "then the combo banks under the grind's name");
	}
	{
		State s;
		for (int i = 0; i < 60; i++) GrindTick(s, 1.0f / 60.0f, kBoardslide);
		Report pop = Pop(s, DeckOllie::kFullPop, true, 0.6f);
		Check(pop.count == 2 && pop.lines[0].trick == kBoardslide && pop.lines[1].trick == kKickflip && pop.lines[1].tricks == 2 && !s.grinding,
			"a pop off a boardslide ends it and links the flip");
		Report lost = Bailed(s, Reason::Bail);
		Check(lost.count == 1 && lost.lines[0].kind == Kind::Lost && lost.lines[0].tricks == 2, "a bail loses both");
		State graze;
		GrindTick(graze, 0.2f, kFiftyFifty);
		Check(!GrindEnded(graze).count && !graze.combo.tricks, "a graze of the rail is no trick");
		State rail;
		GrindTick(rail, 1.0f, kFiftyFifty);
		Report bail = Bailed(rail, Reason::Bail);
		Check(bail.count == 1 && bail.lines[0].tricks == 1 && Near(bail.lines[0].score, kTricks[kFiftyFifty].points), "a bail on the rail loses the grind");
		State turned;
		GrindTick(turned, 1.0f, kFiftyFifty);
		Report change = GrindTick(turned, 0.5f, kBoardslide);
		Check(change.count == 1 && change.lines[0].trick == kFiftyFifty && turned.grindTrick == kBoardslide && Near(turned.grindSeconds, 0.5f),
			"a change of kind on the rail starts a new grind");
		State bad;
		Check(!GrindTick(bad, NAN, kFiftyFifty).count && !GrindTick(bad, 0.1f, kOllie).count && !bad.grinding, "bad input starts no grind");
		Check(!std::strcmp(TrickName(kFiftyFifty), "50-50") && !std::strcmp(TrickName(kBoardslide), "Boardslide"), "the grinds are named");
	}
	{
		Check(Multiplier(0) == 1 && Multiplier(1) == 1 && Near(Multiplier(2), 1 + kComboStep), "one trick is no combo");
		Check(!std::strcmp(TrickName(kTrickCount), "Trick") && !std::strcmp(ReasonName(Reason::Bail), "bailed"), "names stay in range");
		Report r;
		for (int i = 0; i < 5; i++) Add(r, Kind::Trick);
		Check(r.count == kReportLines, "a report never overflows");
	}
	{
		//a spin lands off a ramp's lip with no pop under it, and off a pop alike
		State s;
		Check(!Spun(s, 0).count && !s.combo.tricks, "a flight with no half turn in it is no spin");
		Report half = Spun(s, 1);
		Check(half.count == 1 && half.lines[0].trick == kSpin180 && Near(half.lines[0].points, kTricks[kSpin180].points) && s.combo.tricks == 1
				&& Near(s.linkUntil, s.clock + kLandLinkSeconds),
			"a half turn is a 180 and opens the landing's window");
		Pop(s, DeckOllie::kFullPop, false, 0.6f);
		Report full = Spun(s, 2);
		Landed(s, JumpJudge::kClean);
		Check(full.lines[0].trick == kSpin360 && full.lines[0].tricks == 2 && s.combo.tricks == 3, "a full turn off a pop is a 360 linked to the 180 and the ollie");
		Check(SpinTrick(3) == kSpin540 && SpinTrick(4) == kSpin720 && SpinTrick(9) == kSpin720, "spins are named to two turns, more pay as two");
		Report bank = Roll(s, kLandLinkSeconds + 0.3f);
		const Line* banked = Find(bank, Kind::Banked);
		char names[128];
		if (banked) Names(banked->combo, names, sizeof(names));
		Check(banked && banked->tricks == 3 && !std::strcmp(names, "180 + 360 + Ollie"), "and the combo banks with the spins named");
	}
	{
		State s;
		Pop(s, DeckOllie::kFullPop, false, 0.9f);
		for (int i = 0; i < 30; i++) GrabTick(s, 1.0f / 60.0f);
		Check(s.grabbing && Near(s.grabSeconds, 0.5f) && !Roll(s, 2.0f, false).count, "a grab counts its seconds and holds the combo open");
		Report end = GrabEnded(s);
		Check(end.count == 1 && end.lines[0].trick == kGrab && Near(end.lines[0].seconds, 0.5f) && Near(end.lines[0].points, kTricks[kGrab].points * 0.5f)
				&& !GrabEnded(s).count,
			"letting go pays the grab its points a second, once");
		State brush;
		GrabTick(brush, 0.1f);
		Check(!GrabEnded(brush).count && !brush.combo.tricks, "a hand brushing the board is no grab");
		State held;
		for (int i = 0; i < 60; i++) GrabTick(held, 1.0f / 60.0f);
		Report lost = Bailed(held, Reason::Bail);
		Check(lost.count == 1 && lost.lines[0].kind == Kind::Lost && lost.lines[0].tricks == 1 && Near(lost.lines[0].score, kTricks[kGrab].points),
			"a bail with the board in hand loses the grab");
		State bad;
		Check(!GrabTick(bad, NAN).count && !bad.grabbing, "bad input starts no grab");
	}
	if (s_failures) {
		std::printf("%d failures\n", s_failures);
		return 1;
	}
	std::puts("deck tricks passed");
	return 0;
}
