#pragma once
#include <cstdint>

//which encounter quests may spawn this attempt and how often the road stays empty, over a snapshot
//the director fills in, no engine state read here

namespace Drivables {
	namespace PopulationRules {
		enum Category : uint8_t {
			kAmbient = 0,
			kHostile = 1,
			kConvoy = 2,
			kAir = 3,
			kWater = 4,
			kCategoryCount
		};

		//which road budget a spawn counts against, independent of its faction and whether it hunts
		enum Budget : uint8_t {
			kBudgetOrdinary = 0, //single riders, mounted travellers and journey riders near the player
			kBudgetGroup = 1, //convoys and other groups near the player, one slot per group
			kBudgetOwn = 2 //hunters, bosses, adopted squads and aircraft, held by their own caps
		};

		enum Density : uint32_t {
			kQuiet = 0,
			kNormal = 1,
			kBusy = 2
		};

		struct Budgets {
			uint32_t riders = 1;
			uint32_t groups = 1;
		};

		enum Placement : int32_t {
			kPlacementJourney = 3,
			kPlacementAdopt = 4,
			kPlacementAir = 5
		};

		struct Tunables {
			float nightFactor = 1.0f;
			float nightStart = 20.0f;
			float nightEnd = 6.0f;
			float repeatWindow = 360.0f;
			float repeatFactor = 0.25f;
			uint32_t hostileGroups = 2;
			uint32_t waterGroups = 1;
			uint32_t sessionReserve = 2;
		};

		struct World {
			uint32_t groups[kCategoryCount] = {}; //groups alive per category
			uint32_t groupsNear = 0; //group-budget groups with a member loaded near the player
			uint32_t groupCap = 1; //the tier's group budget
			uint32_t aircraft = 0;
			uint32_t aircraftCap = 2; //iAiAircraftMax
			uint32_t sessionsUsed = 0; //ai sessions in use, pending requests included
			uint32_t sessionCap = 8; //iMaxAiDrivers
		};

		struct Quest {
			Category category = kAmbient;
			Budget budgetClass = kBudgetOrdinary;
			uint32_t count = 1; //riders the group spawns with
			bool budget = true; //the quest's rider budget, or the ai session cap for its own budget, has room
		};

		//riders per road convoy, weight i for i + 1 riders
		struct ConvoySizes {
			float weights[4] = {50, 30, 20, 0};
		};

		struct Candidate {
			const char* name = nullptr;
			float weight = 1.0f; //fWeight
			float density = 1.0f; //fDensity
			double sinceSpawn = -1.0; //seconds of play since its last spawn, negative when it never spawned
			float repeat = 1.0f;
			float mass = 0;
		};

		//iCategory when it names one, else air for placement 5, hostile for iHostile, else ambient
		Category Resolve(int32_t category, int32_t placement, bool hostile);
		const char* CategoryName(Category category);
		//level bands 1 to 8, 9 to 16, 17 to 25, then 26 on
		uint32_t Tier(uint32_t level);
		//riders 2 3 4 5 and groups 1 1 2 2 by tier, quiet halves them, busy takes half again, never under 1
		Budgets ForTier(uint32_t tier, uint32_t density);
		//minutes of play the director aims to leave between convoys, 20 12 8 6 by tier, quiet half again, busy two thirds
		float ConvoyMinutes(uint32_t tier, uint32_t density);
		bool Night(double hour, const Tunables& tune);
		//the absorptive share of a population left on the road, adoption follows vanilla's own cadence
		float Absorb(float density, int32_t placement, double hour, const Tunables& tune);
		float Repeat(double sinceSpawn, const Tunables& tune);
		//every rider of the group fits under the session cap less the reserve
		bool BankFits(uint32_t count, const World& world, const Tunables& tune);
		//why the quest may not spawn this attempt, null when it may, the text lives until the next call
		const char* Refusal(const Quest& quest, const World& world, const Tunables& tune);
		//fills each candidate's repeat and mass, returns the pick for a roll in [0,1) or -1 for the empty road
		int32_t Pick(Candidate* candidates, uint32_t count, double hour, const Tunables& tune, double roll,
			float* emptyMass, float* totalMass);
		//one log line for a roll, each candidate's mass and penalty and what won, the text lives until the next call
		const char* Describe(const Candidate* candidates, uint32_t count, int32_t pick, float emptyMass, float totalMass,
			bool night);
		//comma-separated weights for one, two, three and four riders, false leaves the sizes as they were
		bool ParseConvoySizes(const char* text, ConvoySizes& sizes);
		//a convoy's riders for a roll in [0,1), never over the quest's own count
		uint32_t ConvoyRiders(const ConvoySizes& sizes, uint32_t most, double roll);
		//how a road group's quest sizes it, iSizing
		enum Sizing : int32_t {
			kSizeConvoy = 0, //the convoy draw up to its count
			kSizeNamed = 1, //exactly its count, a script may set that by level
			kSizeEven = 2 //any number from one to its count, each as likely
		};
		uint32_t GroupRiders(int32_t sizing, const ConvoySizes& sizes, uint32_t most, double roll);
		//a self-topping population takes its absorptive share as a chance per attempt
		bool TopUp(float density, int32_t placement, double hour, const Tunables& tune, double roll);
	}
}
