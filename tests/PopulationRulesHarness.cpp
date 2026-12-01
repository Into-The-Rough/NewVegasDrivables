#include "../drivables/PopulationRules.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <random>

using namespace Drivables::PopulationRules;

static int s_failures = 0;
static int s_checks = 0;

static void Check(bool ok, const char* what)
{
	s_checks++;
	if (ok) return;
	s_failures++;
	std::printf("FAIL: %s\n", what);
}

static bool Near(double a, double b, double tolerance)
{
	return std::fabs(a - b) <= tolerance;
}

static void Categories()
{
	Check(Resolve(-1, 0, false) == kAmbient, "no iCategory, road placement, not hostile is ambient");
	Check(Resolve(-1, 3, false) == kAmbient, "a journey is ambient");
	Check(Resolve(-1, 4, false) == kAmbient, "an adoption without iCategory is ambient");
	Check(Resolve(-1, 2, true) == kHostile, "iHostile 1 is hostile");
	Check(Resolve(-1, 5, false) == kAir, "placement 5 is air");
	Check(Resolve(-1, 5, true) == kAir, "a hostile aircraft counts as air");
	Check(Resolve(2, 0, true) == kConvoy, "iCategory wins over iHostile");
	Check(Resolve(1, 4, false) == kHostile, "a hit squad with iCategory 1 is hostile");
	Check(Resolve(4, 0, false) == kWater, "iCategory 4 is water");
	Check(Resolve(9, 0, true) == kHostile && Resolve(-3, 5, false) == kAir, "an iCategory out of range falls back");
	Check(!std::strcmp(CategoryName(kConvoy), "convoy"), "category names");
}

static void Caps()
{
	Tunables tune;
	World world;
	Quest quest;
	Check(tune.hostileGroups == 2 && tune.waterGroups == 1 && tune.sessionReserve == 2 && tune.nightFactor == 1.0f,
		"cap defaults are hostile 2, water 1, reserve 2, and the night as busy as the day");
	Check(world.aircraftCap == 2 && world.groupCap == 1, "the air cap defaults to two aircraft, the group budget to one");

	quest.category = kAmbient;
	Check(!Refusal(quest, world, tune), "ambient with room spawns");
	quest.budget = false;
	Check(!std::strcmp(Refusal(quest, world, tune), "riders full"), "an ordinary rider without budget room is full");
	quest.budgetClass = kBudgetOwn;
	Check(!std::strcmp(Refusal(quest, world, tune), "no driver budget"), "an own-budget quest without a free driver");

	quest = Quest();
	quest.category = kHostile;
	quest.budgetClass = kBudgetOwn;
	quest.count = 3;
	world.groups[kHostile] = 1;
	Check(!Refusal(quest, world, tune), "one hostile group out, a second may spawn");
	world.groups[kHostile] = 2;
	const char* full = Refusal(quest, world, tune);
	Check(full && !std::strcmp(full, "hostile full, 2 of 2 groups"), "two hostile groups fill the category");
	world.groups[kHostile] = 0;

	quest.category = kConvoy;
	quest.budgetClass = kBudgetGroup;
	world.groups[kConvoy] = 3;
	Check(!Refusal(quest, world, tune), "convoys far away do not fill the group budget");
	world.groupsNear = 1;
	full = Refusal(quest, world, tune);
	Check(full && !std::strcmp(full, "groups full, 1 of 1 near you"), "one group near you fills a group budget of one");
	world.groupCap = 2;
	Check(!Refusal(quest, world, tune), "a group budget of two takes a second group");
	world.groupCap = 1;
	quest.category = kHostile;
	quest.budgetClass = kBudgetOwn;
	Check(!Refusal(quest, world, tune), "a full group budget leaves hostile open");
	world.groupsNear = 0;

	quest.category = kWater;
	world.groups[kWater] = 1;
	Check(Refusal(quest, world, tune) != nullptr, "one water group fills its category");

	quest.category = kAir;
	quest.count = 1;
	world.aircraft = 2;
	full = Refusal(quest, world, tune);
	Check(full && !std::strcmp(full, "air full, 2 of 2 aircraft"), "two aircraft fill the air");
	world.aircraft = 1;
	Check(!Refusal(quest, world, tune), "one aircraft aloft, a second may spawn");
	world.aircraftCap = 1;
	Check(Refusal(quest, world, tune) != nullptr, "iAiAircraftMax lowers the air cap");
}

static void Reserve()
{
	Tunables tune;
	World world;
	world.sessionCap = 8;
	world.sessionsUsed = 4;
	Check(!BankFits(3, world, tune), "4 of 8 out, a group of three does not fit whole with 2 kept free");
	Check(BankFits(2, world, tune), "4 of 8 out, a pair fits with 2 kept free");
	world.sessionsUsed = 3;
	Check(BankFits(3, world, tune), "3 of 8 out, a group of three fits whole");
	world.sessionsUsed = 5;
	Check(!BankFits(3, world, tune), "5 of 8 out, a group of three waits");
	Check(BankFits(1, world, tune), "5 of 8 out, a lone rider fits");
	Check(BankFits(0, world, tune), "an unset iCount needs one driver");
	world.sessionsUsed = 6;
	Check(!BankFits(1, world, tune), "6 of 8 out, the reserve is untouched");

	Quest quest;
	quest.category = kHostile;
	quest.budgetClass = kBudgetOwn;
	quest.count = 3;
	world.sessionsUsed = 5;
	const char* why = Refusal(quest, world, tune);
	Check(why && !std::strcmp(why, "no bank for the group, 5 of 8 drivers out, 2 kept free"), "the reserve refusal names its numbers");
	quest.category = kAmbient;
	quest.budgetClass = kBudgetOrdinary;
	quest.count = 1;
	Check(!Refusal(quest, world, tune), "5 of 8 out, a lone ordinary rider fits beside the reserve");
	world.sessionsUsed = 6;
	Check(Refusal(quest, world, tune) != nullptr, "6 of 8 out, an ordinary rider keeps the reserve free too");
	world.sessionsUsed = 5;
	tune.sessionReserve = 0;
	quest.category = kHostile;
	quest.budgetClass = kBudgetOwn;
	quest.count = 3;
	Check(!Refusal(quest, world, tune), "a zero reserve lets the group use every driver");
}

static void Tiers()
{
	Check(Tier(1) == 1 && Tier(8) == 1 && Tier(9) == 2 && Tier(16) == 2, "levels 1 to 8 are tier 1, 9 to 16 tier 2");
	Check(Tier(17) == 3 && Tier(25) == 3 && Tier(26) == 4 && Tier(50) == 4, "levels 17 to 25 are tier 3, 26 on tier 4");
	Check(Tier(0) == 1, "an unread level of 0 is tier 1");
	const uint32_t riders[4] = {2, 3, 4, 5}, groups[4] = {1, 1, 2, 2};
	for (uint32_t tier = 1; tier <= 4; tier++) {
		Budgets normal = ForTier(tier, kNormal);
		Check(normal.riders == riders[tier - 1] && normal.groups == groups[tier - 1], "normal budgets are riders 2 3 4 5, groups 1 1 2 2");
		Budgets quiet = ForTier(tier, kQuiet);
		Check(quiet.riders >= 1 && quiet.groups >= 1 && quiet.riders <= normal.riders, "quiet never drops a budget under 1");
		Budgets busy = ForTier(tier, kBusy);
		Check(busy.riders > normal.riders && busy.groups > normal.groups, "busy raises every budget");
	}
	Check(ForTier(4, kQuiet).riders == 3 && ForTier(4, kQuiet).groups == 1, "quiet halves tier 4 to riders 3, groups 1");
	Check(ForTier(1, kBusy).riders == 3 && ForTier(4, kBusy).riders == 8 && ForTier(3, kBusy).groups == 3,
		"busy takes half again, rounded up");
	Check(ForTier(0, kNormal).riders == 2 && ForTier(9, kNormal).riders == 5, "a tier out of range clamps");
	Check(ConvoyMinutes(1, kNormal) == 20 && ConvoyMinutes(2, kNormal) == 12 && ConvoyMinutes(3, kNormal) == 8
			&& ConvoyMinutes(4, kNormal) == 6,
		"convoys aim for 20, 12, 8 and 6 minutes apart by tier");
	Check(ConvoyMinutes(1, kQuiet) == 30 && ConvoyMinutes(4, kBusy) == 4, "quiet stretches the interval, busy shortens it");
}

static void NightWindow()
{
	Tunables tune;
	Check(Night(20.0, tune) && Night(23.5, tune) && Night(0.0, tune) && Night(5.99, tune), "20:00 to 06:00 is night");
	Check(!Night(19.99, tune) && !Night(6.0, tune) && !Night(12.0, tune), "the day is not night");
	tune.nightStart = 1;
	tune.nightEnd = 4;
	Check(Night(2.0, tune) && !Night(0.5, tune) && !Night(4.0, tune), "a window inside one day");
	tune.nightStart = tune.nightEnd = 3;
	Check(!Night(3.0, tune), "an empty window is never night");
}

static void Absorption()
{
	Tunables tune;
	tune.nightFactor = 0.5f;
	Check(Absorb(1, 0, 12, tune) == 1.0f && Absorb(1, 0, 22, tune) == 0.5f, "night halves the share of a dense population");
	Check(Absorb(0.5f, 0, 22, tune) == 0.25f, "density and night multiply");
	Check(Absorb(0, 0, 12, tune) == 0 && Absorb(-1, 0, 12, tune) == 0, "density 0 or below removes the population");
	Check(Absorb(NAN, 0, 12, tune) == 1.0f, "an unreadable density counts as 1");
	Check(Absorb(2, 0, 12, tune) == 2.0f, "a busy zone may exceed 1");
	Check(Absorb(0.2f, kPlacementAdopt, 22, tune) == 1.0f && Absorb(0, kPlacementAdopt, 2, tune) == 1.0f,
		"vanilla hit squad adoption ignores night and density");
	Check(Absorb(1, kPlacementAir, 22, tune) == 0.5f, "air takes the night rule");
	Check(Absorb(1, kPlacementJourney, 22, tune) == 0.5f, "journeys take the night rule");
	tune.nightFactor = 1;
	Check(Absorb(1, 0, 22, tune) == 1.0f, "fNightFactor 1 turns the night rule off");
}

static void RepeatWindow()
{
	Tunables tune;
	Check(Repeat(-1, tune) == 1.0f, "never spawned, no penalty");
	Check(Repeat(0, tune) == 0.25f && Repeat(359.9, tune) == 0.25f, "inside 360 s the weight is a quarter");
	Check(Repeat(360, tune) == 1.0f && Repeat(1e6, tune) == 1.0f, "from 360 s on, full weight");
}

//shares of the roll outcomes over many uniform rolls, the last slot is the empty road
static void Shares(Candidate* candidates, uint32_t count, double hour, const Tunables& tune, double* shares)
{
	std::mt19937 rng(1234);
	std::uniform_real_distribution<double> uniform(0.0, 1.0);
	constexpr int kRolls = 200000;
	for (uint32_t i = 0; i <= count; i++) shares[i] = 0;
	for (int r = 0; r < kRolls; r++) {
		int32_t pick = Pick(candidates, count, hour, tune, uniform(rng), nullptr, nullptr);
		shares[pick < 0 ? count : (uint32_t)pick] += 1.0 / kRolls;
	}
}

static void Rolls()
{
	Tunables tune;
	tune.nightFactor = 0.5f;
	double shares[4];
	Candidate three[3];
	three[0].weight = 1;
	three[1].weight = 0.3f;
	three[2].weight = 2;
	float empty = -1, total = -1;
	Check(Pick(three, 3, 12, tune, 0.999, &empty, &total) >= 0 && empty == 0, "by day with all densities 1 the road never stays empty");
	Shares(three, 3, 12, tune, shares);
	Check(shares[3] == 0 && Near(shares[0], 1 / 3.3, 0.01) && Near(shares[2], 2 / 3.3, 0.01), "by day the pick follows fWeight");

	Shares(three, 3, 22, tune, shares);
	Check(Near(shares[3], 0.5, 0.01), "at night with all densities 1 half the attempts leave the road empty");
	Check(Near(shares[0], 0.5 / 3.3, 0.01) && Near(shares[2], 1.0 / 3.3, 0.01), "at night each population keeps its relative weight");
	Pick(three, 3, 22, tune, 0.5, &empty, &total);
	Check(Near(empty, 1.65, 1e-5) && Near(total, 3.3, 1e-5), "night mass: the empty road holds half of 3.3");

	Candidate pair[2];
	Shares(pair, 2, 12, tune, shares);
	double alone = shares[1];
	pair[0].density = 0;
	Shares(pair, 2, 12, tune, shares);
	Check(shares[0] == 0, "density 0 removes a population from the roll");
	Check(Near(shares[1], alone, 0.01) && Near(shares[2], 0.5, 0.01), "a thinned population's share goes to the empty road, not to the others");

	pair[0].density = 1;
	pair[0].sinceSpawn = 100;
	Shares(pair, 2, 12, tune, shares);
	Check(Near(shares[0], 0.2, 0.01) && Near(shares[1], 0.8, 0.01) && shares[2] == 0,
		"the repeat penalty hands the slot to another population, the road is no emptier");
	Check(pair[0].repeat == 0.25f && pair[1].repeat == 1.0f, "Pick records each candidate's repeat factor");
	pair[0].sinceSpawn = 400;
	Shares(pair, 2, 12, tune, shares);
	Check(Near(shares[0], 0.5, 0.01), "outside the window the penalty lifts");

	Candidate lone;
	lone.sinceSpawn = 10;
	Shares(&lone, 1, 12, tune, shares);
	Check(shares[1] == 0, "a lone repeat still rides, the penalty only redistributes");

	Candidate gone;
	gone.density = 0;
	Check(Pick(&gone, 1, 12, tune, 0.3, &empty, &total) == -1 && empty == 1.0f && total == 1.0f,
		"a population at density 0 leaves its whole weight to the empty road");
	Check(Pick(nullptr, 0, 12, tune, 0.3, &empty, &total) == -1 && total == 0, "nothing to roll: the road stays empty");
	Check(Pick(three, 3, 12, tune, 0.9999999, nullptr, nullptr) == 2, "a roll at the top lands on the last population when the road has no mass");

	Candidate odd;
	odd.weight = -3;
	Pick(&odd, 1, 12, tune, 0.1, &empty, &total);
	Check(odd.mass == 1.0f, "a weight that is not positive counts as 1");
}

static void TopUps()
{
	Tunables tune;
	tune.nightFactor = 0.5f;
	std::mt19937 rng(99);
	std::uniform_real_distribution<double> uniform(0.0, 1.0);
	int day = 0, night = 0, thin = 0, adopt = 0;
	constexpr int kTries = 100000;
	for (int i = 0; i < kTries; i++) {
		day += TopUp(1, kPlacementJourney, 12, tune, uniform(rng));
		night += TopUp(1, kPlacementJourney, 23, tune, uniform(rng));
		thin += TopUp(0, kPlacementJourney, 12, tune, uniform(rng));
		adopt += TopUp(0.1f, kPlacementAdopt, 23, tune, uniform(rng));
	}
	Check(day == kTries, "by day every journey attempt passes");
	Check(Near(night / (double)kTries, 0.5, 0.01), "at night half the journey attempts pass");
	Check(thin == 0, "a journey quest at density 0 never tops up");
	Check(adopt == kTries, "adoption is never thinned");
}

static void Logging()
{
	Tunables tune;
	tune.nightFactor = 0.5f;
	Candidate pair[2];
	pair[0].name = "DrvTrafficEncounter";
	pair[0].weight = 2;
	pair[0].sinceSpawn = 30;
	pair[1].name = "DrvBossFiendWarlord";
	pair[1].weight = 0.3f;
	pair[1].density = 0.5f;
	float empty = 0, total = 0;
	int32_t pick = Pick(pair, 2, 22, tune, 0.99, &empty, &total);
	const char* line = Describe(pair, 2, pick, empty, total, true);
	Check(pick == -1, "a high roll at night lands on the empty road");
	Check(std::strstr(line, "roll at night") && std::strstr(line, "the road stays empty"), "the roll line names night and the empty road");
	Check(std::strstr(line, "DrvTrafficEncounter 0.25 repeat x0.25") != nullptr, "the roll line names the repeat penalty");
	Check(std::strstr(line, "DrvBossFiendWarlord 0.08 density 0.50") != nullptr, "the roll line names a thinned density");
	line = Describe(pair, 2, 1, empty, total, false);
	Check(std::strstr(line, ", DrvBossFiendWarlord") != nullptr && !std::strstr(line, "at night"), "the roll line names the winner");
	Candidate many[40];
	for (Candidate& c : many) c.name = "DrvAVeryLongEncounterQuestEditorID";
	Pick(many, 40, 12, tune, 0.5, &empty, &total);
	line = Describe(many, 40, 0, empty, total, false);
	Check(std::strlen(line) < 512, "a long roll line stays inside its buffer");
}

//a convoy draws one to three riders by weight, capped by its quest, bad weights leave the sizes alone
static void Convoys()
{
	ConvoySizes sizes;
	Check(ConvoyRiders(sizes, 3, 0.0) == 1 && ConvoyRiders(sizes, 3, 0.49) == 1, "half of convoys bring one rider");
	Check(ConvoyRiders(sizes, 3, 0.5) == 2 && ConvoyRiders(sizes, 3, 0.79) == 2, "three in ten bring two");
	Check(ConvoyRiders(sizes, 3, 0.8) == 3 && ConvoyRiders(sizes, 3, 0.999) == 3, "two in ten bring three");
	Check(ConvoyRiders(sizes, 2, 0.7) == 2 && ConvoyRiders(sizes, 2, 0.99) == 2, "a pair's quest never draws three");
	Check(ConvoyRiders(sizes, 4, 0.999) == 3, "an unweighted size is never drawn");
	Check(ParseConvoySizes("10, 0, 90", sizes) && ConvoyRiders(sizes, 3, 0.5) == 3 && ConvoyRiders(sizes, 3, 0.05) == 1, "weights read from text");
	ConvoySizes kept = sizes;
	Check(!ParseConvoySizes("a,b", sizes) && !ParseConvoySizes("0,0", sizes) && !ParseConvoySizes("-1,2", sizes) && !ParseConvoySizes("", sizes),
		"unreadable weights are refused");
	Check(sizes.weights[0] == kept.weights[0] && sizes.weights[2] == kept.weights[2], "a refused text leaves the sizes alone");
	Check(ParseConvoySizes("0,100", sizes) && ConvoyRiders(sizes, 1, 0.5) == 1, "a single rider quest stays single");
}

//a quest sizes its road group by the convoy draw, by the count it names, or evenly from one up to it
static void Sizings()
{
	ConvoySizes sizes;
	for (uint32_t most = 1; most <= 4; most++)
		for (double roll : {0.0, 0.3, 0.6, 0.999})
			Check(GroupRiders(kSizeConvoy, sizes, most, roll) == ConvoyRiders(sizes, most, roll), "the convoy sizing is the convoy draw");
	Check(GroupRiders(kSizeNamed, sizes, 4, 0.0) == 4 && GroupRiders(kSizeNamed, sizes, 2, 0.999) == 2 && GroupRiders(kSizeNamed, sizes, 1, 0.5) == 1,
		"a named size is brought whole");
	Check(GroupRiders(kSizeEven, sizes, 3, 0.0) == 1 && GroupRiders(kSizeEven, sizes, 3, 0.333) == 1 && GroupRiders(kSizeEven, sizes, 3, 0.334) == 2,
		"an even draw gives each size a third");
	Check(GroupRiders(kSizeEven, sizes, 3, 0.667) == 3 && GroupRiders(kSizeEven, sizes, 3, 0.999) == 3 && GroupRiders(kSizeEven, sizes, 3, 1.0) == 3,
		"an even draw never passes the count");
	Check(GroupRiders(kSizeNamed, sizes, 0, 0.5) == 1 && GroupRiders(kSizeNamed, sizes, 9, 0.5) == 4 && GroupRiders(kSizeEven, sizes, 9, 0.999) == 4,
		"every sizing stays within one to four riders");
	Check(GroupRiders(7, sizes, 3, 0.9) == ConvoyRiders(sizes, 3, 0.9), "an unknown sizing is the convoy draw");
}

int main()
{
	Convoys();
	Sizings();
	Categories();
	Caps();
	Reserve();
	Tiers();
	NightWindow();
	Absorption();
	RepeatWindow();
	Rolls();
	TopUps();
	Logging();
	std::printf("PopulationRulesHarness: %d checks, %d failures\n", s_checks, s_failures);
	return s_failures ? 1 : 0;
}
