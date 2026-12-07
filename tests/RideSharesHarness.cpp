#include "../drivables/RideShares.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <random>

using namespace Drivables::RideShares;

static int s_failures = 0;
static int s_checks = 0;

static void Check(bool ok, const char* what)
{
	s_checks++;
	if (ok) return;
	s_failures++;
	std::printf("FAIL: %s\n", what);
}

static Table Defaults()
{
	Table table;
	Check(Parse("Bicycle:90,Horse:8,Comedy:2", table) == 0, "default shares parse cleanly");
	return table;
}

//the shipped DrvTrafficVehicles membership with its profile groups
static std::vector<Member> TrafficPool()
{
	return {
		{ 0x01000AE6, "Bicycle" },
		{ 0x01000AEF, "Comedy" }, { 0x01000AF6, "Comedy" }, { 0x01000B01, "Comedy" },
		{ 0x01000B2A, "Comedy" }, { 0x01000B26, "Comedy" },
		{ 0x01000C25, "Horse" }, { 0x01000C27, "Horse" }, { 0x01000C28, "Horse" },
		{ 0x01000C29, "Horse" }, { 0x01000C2A, "Horse" }, { 0x01000C2B, "Horse" },
	};
}

static std::map<std::uint32_t, unsigned> Roll(const Table& table, const std::vector<Member>& pool,
	unsigned rolls, unsigned seed, std::map<std::string, unsigned>* groups = nullptr)
{
	std::mt19937 rng(seed);
	std::uniform_real_distribution<double> unit(0.0, 1.0);
	std::map<std::uint32_t, unsigned> hits;
	for (unsigned i = 0; i < rolls; i++) {
		Pick pick;
		if (!Choose(table, pool, unit(rng), unit(rng), pick)) continue;
		hits[pick.formID]++;
		if (groups) (*groups)[pick.group]++;
	}
	return hits;
}

static bool Near(double measured, double expected, double tolerance)
{
	return std::fabs(measured - expected) <= tolerance;
}

static void SharesHonoured()
{
	const unsigned rolls = 400000;
	std::map<std::string, unsigned> groups;
	auto hits = Roll(Defaults(), TrafficPool(), rolls, 7, &groups);
	double bicycle = groups["Bicycle"] / (double)rolls;
	double horse = groups["Horse"] / (double)rolls;
	double comedy = groups["Comedy"] / (double)rolls;
	std::printf("traffic pool over %u rolls: bicycle %.3f%% horse %.3f%% comedy %.3f%%\n",
		rolls, bicycle * 100, horse * 100, comedy * 100);
	Check(Near(bicycle, 0.90, 0.003), "bicycle group lands near 90%");
	Check(Near(horse, 0.08, 0.003), "horse group lands near 8%");
	Check(Near(comedy, 0.02, 0.002), "comedy group lands near 2%");
	//six coats split the horse share evenly, they do not each take it
	for (std::uint32_t coat : { 0x01000C25u, 0x01000C27u, 0x01000C28u, 0x01000C29u, 0x01000C2Au, 0x01000C2Bu })
		Check(Near(hits[coat] / (double)rolls, 0.08 / 6, 0.0015), "each coat holds a sixth of the horse share");
	for (std::uint32_t ride : { 0x01000AEFu, 0x01000AF6u, 0x01000B01u, 0x01000B2Au, 0x01000B26u })
		Check(Near(hits[ride] / (double)rolls, 0.02 / 5, 0.001), "each comedy ride holds a fifth of the comedy share");
}

static void ChanceReported()
{
	Table table = Defaults();
	Pick pick;
	Check(Choose(table, TrafficPool(), 0.95, 0.0, pick), "late roll picks");
	Check(pick.group == "Horse" && Near(pick.chance, 0.08, 1e-9) && pick.groupMembers == 6,
		"a roll in the horse band reports its share, chance and six members");
	Check(Choose(table, TrafficPool(), 0.0, 0.0, pick) && pick.formID == 0x01000AE6,
		"the first band is the first group met in the pool");
	Check(Choose(table, TrafficPool(), 0.999999, 0.999999, pick) && pick.group == "Horse"
		&& pick.formID == 0x01000C2B, "the top of both rolls stays inside the last group");
}

static void Dedupe()
{
	Table table = Defaults();
	std::vector<Member> doubled = TrafficPool();
	doubled.insert(doubled.begin(), { 0x01000AE6, "Bicycle" });
	doubled.push_back({ 0x01000C25, "Horse" });
	doubled.push_back({ 0x01000C25, "Horse" });
	std::map<std::string, unsigned> groups;
	auto hits = Roll(table, doubled, 200000, 11, &groups);
	Check(Near(groups["Horse"] / 200000.0, 0.08, 0.003), "repeated members leave the group share alone");
	Check(Near(hits[0x01000C25] / 200000.0, 0.08 / 6, 0.0015), "a repeated coat is not favoured inside its group");
	std::vector<Member> twoSame = { { 0x01000AE6, "Bicycle" }, { 0x01000AE6, "Bicycle" } };
	Pick pick;
	Check(Choose(table, twoSame, 0.5, 0.99, pick) && pick.groupMembers == 1, "a base listed twice counts once");
}

static void Renormalise()
{
	Table table = Defaults();
	std::vector<Member> noBikes;
	for (const Member& member : TrafficPool())
		if (member.group != "Bicycle") noBikes.push_back(member);
	std::map<std::string, unsigned> groups;
	Roll(table, noBikes, 200000, 13, &groups);
	Check(Near(groups["Horse"] / 200000.0, 0.8, 0.005), "without bicycles horses take 8 of 10");
	Check(Near(groups["Comedy"] / 200000.0, 0.2, 0.005), "without bicycles comedy takes 2 of 10");
	Check(groups.count("Bicycle") == 0, "an absent group is never reported");
	std::vector<Member> onlyHorses = { { 0x01000C25, "Horse" }, { 0x01000C27, "Horse" } };
	Pick pick;
	Check(Choose(table, onlyHorses, 0.99, 0.0, pick) && Near(pick.chance, 1.0, 1e-9),
		"a single present group takes every roll");
}

static void Ungrouped()
{
	Table table = Defaults();
	Check(Near(table.ungrouped, 1.0, 1e-12), "ungrouped share defaults to 1");
	//a gang pool: four rides with no group weigh the same, each its own group
	std::vector<Member> gang = { { 0x01000ADB, "" }, { 0x01000AF8, "" }, { 0x01000AE9, "" }, { 0x01000B17, "" } };
	auto hits = Roll(table, gang, 200000, 17);
	for (const auto& entry : hits)
		Check(Near(entry.second / 200000.0, 0.25, 0.005), "ungrouped rides share evenly");
	Pick pick;
	Check(Choose(table, gang, 0.6, 0.0, pick) && pick.group.empty() && pick.groupMembers == 1
		&& Near(pick.chance, 0.25, 1e-9), "an ungrouped ride is a group of one");
	//a courier pool: one bicycle against one ungrouped motorcycle
	std::vector<Member> courier = { { 0x01000AE6, "Bicycle" }, { 0x01000AE9, "" } };
	hits = Roll(table, courier, 200000, 19);
	Check(Near(hits[0x01000AE9] / 200000.0, 1.0 / 91.0, 0.002), "an ungrouped ride weighs fUngroupedShare");
	//a group the table does not name weighs like an ungrouped ride, as one group
	std::vector<Member> unknown = { { 1, "Bicycle" }, { 2, "Boats" }, { 3, "boats" } };
	Check(Choose(table, unknown, 0.995, 0.0, pick) && pick.group == "Boats" && pick.groupMembers == 2
		&& Near(pick.share, 1.0, 1e-12), "an unlisted group takes the ungrouped share as a whole, names fold case");
	table.ungrouped = 0;
	hits = Roll(table, courier, 20000, 23);
	Check(hits.size() == 1 && hits.count(0x01000AE6), "a zero ungrouped share removes ungrouped rides");
}

static void Empty()
{
	Table table = Defaults();
	Pick pick;
	Check(!Choose(table, {}, 0.5, 0.5, pick), "an empty pool picks nothing");
	Check(!Choose(table, { { 0, "Bicycle" } }, 0.5, 0.5, pick), "null members are skipped");
	Table zero;
	Check(Parse("Bicycle:0", zero) == 0, "a zero share parses");
	zero.ungrouped = 0;
	Check(!Choose(zero, { { 0x01000AE6, "Bicycle" }, { 0x01000AE9, "" } }, 0.5, 0.5, pick),
		"a pool whose groups all hold zero picks nothing");
}

static void Parsing()
{
	Table table;
	Check(Parse(" Bicycle : 90 , Horse:8,,Comedy:2.5 ", table) == 0 && table.groups.size() == 3
		&& Near(table.groups[2].share, 2.5, 1e-12), "spaces, empty pairs and fractions parse");
	Check(Parse("Bicycle:90,Horse,Comedy:x,:4,Pogo:-1,bicycle:5,Hopper:3", table) == 5
		&& table.groups.size() == 2 && table.groups[1].name == "Hopper", "malformed, negative and repeated pairs are skipped");
	Check(Parse("", table) == 0 && table.groups.empty(), "an empty list names no groups");
	Check(Near(ShareOf(Defaults(), "HORSE"), 8, 1e-12), "share lookup folds case");
	Check(Parse("Comedy rides:2,Horse:8", table) == 1 && table.groups.size() == 1 && table.groups[0].name == "Horse",
		"a group name with a space is malformed, as it is on a profile");
	Check(Parse("ThirtyTwoCharactersIsTooLongOkay:2,Horse:8", table) == 1 && table.groups.size() == 1,
		"a group name no profile could hold is malformed");
	Check(Parse("Horse:8x,Bicycle:9 0,Comedy:1e10,Hopper:nan,Pogo:inf", table) == 5 && table.groups.empty(),
		"a share with trailing junk, out of range or not a number is malformed");
}

static void NameRule()
{
	Check(GroupNameValid("Horse") && GroupNameValid("ThirtyOneCharactersIsJustRight!"), "plain names are valid");
	for (const char* bad : { "", "Two Words", "Tab\tbed", "Horse:8", "A,B", "ThirtyTwoCharactersIsTooLongOkay" })
		Check(!GroupNameValid(bad), "spaces, separators, empty and overlong names are invalid");
}

static void StrictShare()
{
	double value = -1;
	Check(ParseShare("1", value) && Near(value, 1, 1e-12), "a plain number parses");
	Check(ParseShare(" 0.25 ", value) && Near(value, 0.25, 1e-12), "surrounding blanks are allowed");
	Check(ParseShare("0", value) && Near(value, 0, 1e-12), "zero parses");
	value = 7;
	for (const char* bad : { "", " ", "1x", "1 2", "-1", "nan", "inf", "2e9", "x1" })
		Check(!ParseShare(bad, value) && Near(value, 7, 1e-12), "junk is refused and the value is left alone");
}

static void Audited()
{
	Audit audit = AuditGroups(Defaults(), { "Bicycle", "", "horse", "Pogo", "POGO", "Comedy" });
	Check(audit.unused.empty(), "every listed group has a profile");
	Check(audit.unlisted.size() == 1 && audit.unlisted[0] == "Pogo", "an unlisted profile group is named once");
	audit = AuditGroups(Defaults(), { "Bicycle" });
	Check(audit.unused.size() == 2 && audit.unused[0] == "Horse" && audit.unused[1] == "Comedy" && audit.unlisted.empty(),
		"listed groups no profile carries are named");
}

static void RidesChoice()
{
	Table table = Defaults();
	std::vector<Member> pool = {{1, "Bicycle"}, {2, "Horse"}, {3, ""}, {4, "horse"}};
	Pick pick;
	for (double roll : {0.0, 0.3, 0.6, 0.999}) {
		Check(Choose(table, pool, roll, roll, pick, kRidesHorses) && (pick.formID == 2 || pick.formID == 4) && Near(pick.chance, 1, 1e-12),
			"horses only picks from the Horse group whatever the roll");
		Check(Choose(table, pool, roll, roll, pick, kRidesNoHorses) && (pick.formID == 1 || pick.formID == 3),
			"no horses never picks from the Horse group");
	}
	Check(!Choose(table, {{1, "Bicycle"}, {3, ""}}, 0.5, 0.5, pick, kRidesHorses), "a pool without a horse has no ride under horses only");
	Check(!Choose(table, {{2, "Horse"}}, 0.5, 0.5, pick, kRidesNoHorses), "a pool of horses has no ride under no horses");
	Check(ShareOf(table, "Horse", kRidesAll) == ShareOf(table, "Horse") && ShareOf(table, "", kRidesAll) == table.ungrouped,
		"every ride leaves the table as it is");
	Check(ShareOf(table, "", kRidesHorses) == 0 && ShareOf(table, "HORSE", kRidesNoHorses) == 0, "a ride with no group is not a horse");
}

static void PlayerMix()
{
	Table shipped, player, world;
	Check(Parse("Bicycle:76,Horse:22,Comedy:2,Wheelchair:0.5", shipped) == 0, "shipped mix parses");
	Check(Format(shipped) == "Bicycle:76,Horse:22,Comedy:2,Wheelchair:0.5", "a parsed mix formats back to its own text");
	Check(Parse("Horse:44,Wheelchair:0", player) == 0, "a partial player mix parses");
	Table merged = Merged(shipped, player);
	Check(merged.groups.size() == 4 && ShareOf(merged, "Bicycle") == 76 && ShareOf(merged, "Horse") == 44
			&& ShareOf(merged, "Wheelchair") == 0,
		"a shipped group the player's mix lacks keeps its shipped share");
	std::vector<Member> pool = {{1, "Bicycle"}, {2, "Horse"}, {3, "Comedy"}, {4, "Wheelchair"}};
	bool wheelchair = false;
	for (int i = 0; i < 1000; ++i) {
		Pick pick;
		if (Choose(merged, pool, i / 1000.0, 0.5, pick)) wheelchair = wheelchair || pick.formID == 4;
	}
	Check(!wheelchair, "a group turned off is never picked");
	Check(Parse("Bicycle:95,Horse:2,Comedy:2,Wheelchair:0.5", world) == 0, "world mix parses");
	Table scaled = Scaled(world, shipped, merged);
	Check(ShareOf(scaled, "Bicycle") == 95 && ShareOf(scaled, "Comedy") == 2, "an unchanged group keeps the world's share");
	Check(ShareOf(scaled, "Horse") == 4, "a doubled group doubles in the world's mix");
	Check(ShareOf(scaled, "Wheelchair") == 0, "a group turned off is off in the world's mix too");
	Check(Format(Scaled(world, shipped, shipped)) == Format(world), "the shipped mix leaves a world's mix alone");
	auto near = [](double a, double b) {
		return a > b - 1e-6 && a < b + 1e-6;
	};
	auto sum = [&](const Table& table, Rides rides) {
		double total = 0;
		for (size_t i = 0; i < table.groups.size(); ++i) total += Percent(table, i, rides);
		return total;
	};
	Check(near(Percent(shipped, 0, kRidesAll), 7600 / 100.5), "a percent is the share of the whole grouped road");
	Table set = WithPercent(shipped, 1, 50, kRidesAll);
	Check(near(Percent(set, 1, kRidesAll), 50) && near(sum(set, kRidesAll), 100), "a set percent shows as set and the mix adds up to 100");
	Check(near(Percent(set, 0, kRidesAll) / Percent(set, 2, kRidesAll), 38), "the other groups keep their proportions");
	Table zero = WithPercent(set, 3, 0, kRidesAll);
	Check(ShareOf(zero, "Wheelchair") == 0 && near(sum(zero, kRidesAll), 100), "0% turns a group off");
	Check(near(Percent(WithPercent(zero, 3, 1, kRidesAll), 3, kRidesAll), 1), "1% brings a group back");
	Table crowd = WithPercent(shipped, 3, 100, kRidesAll);
	Check(near(Percent(crowd, 3, kRidesAll), kCrowdedPercent) && ShareOf(crowd, "Bicycle") > 0, "the others are never crowded out to off");
	Table alone;
	Check(Parse("Bicycle:0,Horse:0,Comedy:0,Wheelchair:5", alone) == 0, "lone group parses");
	Check(near(Percent(WithPercent(alone, 3, 40, kRidesAll), 3, kRidesAll), 100), "the only group on stays at 100");
	Check(ShareOf(WithPercent(alone, 3, 0, kRidesAll), "Wheelchair") == 0, "the only group on can still be turned off");
	Table horses = WithPercent(shipped, 0, 60, kRidesNoHorses);
	Check(near(Percent(horses, 0, kRidesNoHorses), 60) && near(sum(horses, kRidesNoHorses), 100), "a percent set under a rides choice is of the roads it allows");
	Check(near(Percent(horses, 1, kRidesAll), Percent(shipped, 1, kRidesAll)) && near(sum(horses, kRidesAll), 100),
		"a group the rides choice leaves out keeps its part of the whole mix");
	Check(near(Percent(horses, 2, kRidesNoHorses) / Percent(horses, 3, kRidesNoHorses), 4), "the other allowed groups keep their proportions");
	Table lone = WithPercent(shipped, 1, 60, kRidesHorses, 22);
	Check(near(Percent(lone, 1, kRidesHorses), 100), "the only included group stays at 100");
	Check(Format(lone) == Format(shipped), "a percent on the only included group leaves the whole mix alone");
	Table off = WithPercent(shipped, 1, 0, kRidesHorses, 22);
	Check(ShareOf(off, "Horse") == 0 && ShareOf(off, "Bicycle") == 76, "the only included group turns off without touching the rest");
	Check(Format(WithPercent(off, 1, 22, kRidesHorses, 22)) == Format(shipped), "the only included group comes back on at the alone share");
	Check(Format(WithPercent(shipped, 3, 100, kRidesAll)) == Format(WithPercent(WithPercent(shipped, 3, 100, kRidesAll), 3, 100, kRidesAll)),
		"a percent past the crowded cap set twice changes nothing the second time");
	Check(Format(WithPercent(shipped, 0, 10, kRidesHorses)) == Format(shipped), "a group the rides choice leaves out cannot be set");
}

int main()
{
	RidesChoice();
	PlayerMix();
	SharesHonoured();
	ChanceReported();
	Dedupe();
	Renormalise();
	Ungrouped();
	Empty();
	Parsing();
	NameRule();
	StrictShare();
	Audited();
	std::printf("RideSharesHarness: %d checks, %d failed\n", s_checks, s_failures);
	return s_failures ? 1 : 0;
}
