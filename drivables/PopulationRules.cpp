#include "drivables/PopulationRules.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace Drivables {
	namespace PopulationRules {
		static char s_refusal[96];

		static float NonNegative(float value, float fallback)
		{
			return std::isfinite(value) ? (value > 0 ? value : 0) : fallback;
		}

		Category Resolve(int32_t category, int32_t placement, bool hostile)
		{
			if (category >= 0 && category < kCategoryCount) return (Category)category;
			if (placement == kPlacementAir) return kAir;
			return hostile ? kHostile : kAmbient;
		}

		const char* CategoryName(Category category)
		{
			static const char* kNames[kCategoryCount] = {"ambient", "hostile", "convoy", "air", "water"};
			return category < kCategoryCount ? kNames[category] : "unknown";
		}

		uint32_t Tier(uint32_t level)
		{
			return level <= 8 ? 1 : level <= 16 ? 2
				: level <= 25                   ? 3
												: 4;
		}

		Budgets ForTier(uint32_t tier, uint32_t density)
		{
			static const uint32_t kRiders[4] = {2, 3, 4, 5};
			static const uint32_t kGroups[4] = {1, 1, 2, 2};
			uint32_t index = tier < 1 ? 0 : tier > 4 ? 3
													 : tier - 1;
			auto scale = [density](uint32_t value) -> uint32_t {
				if (density == kQuiet) return (value + 1) / 2;
				if (density == kBusy) return (value * 3 + 1) / 2;
				return value;
			};
			Budgets budgets;
			budgets.riders = scale(kRiders[index]);
			budgets.groups = scale(kGroups[index]);
			return budgets;
		}

		float ConvoyMinutes(uint32_t tier, uint32_t density)
		{
			static const float kMinutes[4] = {20.0f, 12.0f, 8.0f, 6.0f};
			float minutes = kMinutes[tier < 1 ? 0 : tier > 4 ? 3
															 : tier - 1];
			if (density == kQuiet) return minutes * 1.5f;
			if (density == kBusy) return minutes / 1.5f;
			return minutes;
		}

		bool Night(double hour, const Tunables& tune)
		{
			if (tune.nightStart > tune.nightEnd) return hour >= tune.nightStart || hour < tune.nightEnd;
			return hour >= tune.nightStart && hour < tune.nightEnd;
		}

		float Absorb(float density, int32_t placement, double hour, const Tunables& tune)
		{
			if (placement == kPlacementAdopt) return 1.0f;
			float night = Night(hour, tune) ? NonNegative(tune.nightFactor, 1.0f) : 1.0f;
			return NonNegative(density, 1.0f) * night;
		}

		float Repeat(double sinceSpawn, const Tunables& tune)
		{
			if (!(sinceSpawn >= 0) || !(sinceSpawn < tune.repeatWindow)) return 1.0f;
			return NonNegative(tune.repeatFactor, 1.0f);
		}

		bool BankFits(uint32_t count, const World& world, const Tunables& tune)
		{
			uint32_t need = count ? count : 1;
			return world.sessionsUsed + need + tune.sessionReserve <= world.sessionCap;
		}

		const char* Refusal(const Quest& quest, const World& world, const Tunables& tune)
		{
			if (!quest.budget) return quest.budgetClass == kBudgetOrdinary ? "riders full" : "no driver budget";
			if (quest.budgetClass == kBudgetGroup && world.groupsNear >= world.groupCap) {
				snprintf(s_refusal, sizeof(s_refusal), "groups full, %u of %u near you", world.groupsNear, world.groupCap);
				return s_refusal;
			}
			uint32_t cap = 0;
			switch (quest.category) {
				case kAmbient:
				case kConvoy:
					break;
				case kAir:
					if (world.aircraft >= world.aircraftCap) {
						snprintf(s_refusal, sizeof(s_refusal), "air full, %u of %u aircraft", world.aircraft, world.aircraftCap);
						return s_refusal;
					}
					break;
				default:
					cap = quest.category == kHostile ? tune.hostileGroups : tune.waterGroups;
					if (world.groups[quest.category] >= cap) {
						snprintf(s_refusal, sizeof(s_refusal), "%s full, %u of %u groups", CategoryName(quest.category),
							world.groups[quest.category], cap);
						return s_refusal;
					}
			}
			if (!BankFits(quest.count, world, tune)) {
				snprintf(s_refusal, sizeof(s_refusal), "no bank for the group, %u of %u drivers out, %u kept free",
					world.sessionsUsed, world.sessionCap, tune.sessionReserve);
				return s_refusal;
			}
			return nullptr;
		}

		int32_t Pick(Candidate* candidates, uint32_t count, double hour, const Tunables& tune, double roll,
			float* emptyMass, float* totalMass)
		{
			float empty = 0, total = 0;
			for (uint32_t i = 0; i < count; i++) {
				Candidate& c = candidates[i];
				float weight = std::isfinite(c.weight) && c.weight > 0 ? c.weight : 1.0f;
				c.repeat = Repeat(c.sinceSpawn, tune);
				float w = weight * c.repeat;
				float a = Absorb(c.density, 0, hour, tune);
				c.mass = w * a;
				empty += a < 1.0f ? w * (1.0f - a) : 0;
				total += c.mass;
			}
			total += empty;
			if (emptyMass) *emptyMass = empty;
			if (totalMass) *totalMass = total;
			if (!(total > 0)) return -1;
			double target = (roll > 0 ? roll : 0) * total;
			double running = 0;
			int32_t last = -1;
			for (uint32_t i = 0; i < count; i++) {
				if (!(candidates[i].mass > 0)) continue;
				last = (int32_t)i;
				running += candidates[i].mass;
				if (target < running) return last;
			}
			return empty > 0 ? -1 : last;
		}

		const char* Describe(const Candidate* candidates, uint32_t count, int32_t pick, float emptyMass, float totalMass,
			bool night)
		{
			static char line[512];
			int at = snprintf(line, sizeof(line), "roll%s, empty road %.2f of %.2f:", night ? " at night" : "", emptyMass,
				totalMass);
			for (uint32_t i = 0; i < count && at > 0 && at < (int)sizeof(line); i++) {
				const Candidate& c = candidates[i];
				at += snprintf(line + at, sizeof(line) - at, " %s %.2f", c.name ? c.name : "quest", c.mass);
				if (at > 0 && at < (int)sizeof(line) && c.repeat < 1.0f)
					at += snprintf(line + at, sizeof(line) - at, " repeat x%.2f", c.repeat);
				if (at > 0 && at < (int)sizeof(line) && c.density != 1.0f)
					at += snprintf(line + at, sizeof(line) - at, " density %.2f", c.density);
			}
			if (at > 0 && at < (int)sizeof(line))
				snprintf(line + at, sizeof(line) - at, ", %s", pick < 0 ? "the road stays empty" : candidates[pick].name);
			return line;
		}

		bool ParseConvoySizes(const char* text, ConvoySizes& sizes)
		{
			if (!text) return false;
			ConvoySizes read;
			for (float& w : read.weights) w = 0;
			uint32_t n = 0;
			float total = 0;
			for (const char* at = text; *at && n < 4;) {
				char* end = nullptr;
				float w = strtof(at, &end);
				if (end == at) return false;
				if (!(w >= 0) || !std::isfinite(w)) return false;
				read.weights[n++] = w;
				total += w;
				at = end;
				while (*at == ' ' || *at == '\t') at++;
				if (*at == ',') at++;
				else if (*at) return false;
			}
			if (!n || !(total > 0)) return false;
			sizes = read;
			return true;
		}

		uint32_t ConvoyRiders(const ConvoySizes& sizes, uint32_t most, double roll)
		{
			if (most < 1) most = 1;
			if (most > 4) most = 4;
			float total = 0;
			for (uint32_t i = 0; i < most; i++) total += sizes.weights[i];
			if (!(total > 0)) return most;
			double target = roll * total, running = 0;
			for (uint32_t i = 0; i < most; i++) {
				running += sizes.weights[i];
				if (sizes.weights[i] > 0 && target < running) return i + 1;
			}
			for (uint32_t i = most; i > 0; i--)
				if (sizes.weights[i - 1] > 0) return i;
			return most;
		}

		uint32_t GroupRiders(int32_t sizing, const ConvoySizes& sizes, uint32_t most, double roll)
		{
			if (most < 1) most = 1;
			if (most > 4) most = 4;
			if (sizing == kSizeNamed) return most;
			if (sizing != kSizeEven) return ConvoyRiders(sizes, most, roll);
			uint32_t drawn = 1 + (uint32_t)(roll * most);
			return drawn > most ? most : drawn;
		}

		bool TopUp(float density, int32_t placement, double hour, const Tunables& tune, double roll)
		{
			return roll < Absorb(density, placement, hour, tune);
		}
	}
}
