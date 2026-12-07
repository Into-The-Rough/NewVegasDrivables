#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "CensusRiders.h"
#include "PlacementCensus.h"
#include "CensusKinds.h"
#include "FormName.h"
#include "SceneApi.h"
#include "SpawnRetirement.h"
#include "Traffic.h"
#include "RideShares.h"
#include "Log.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace Drivables::CensusRiders {
	constexpr unsigned kTiers = 4;

	//slot 0 is s<kind name>, slots 1 to kTiers are s<kind name><tier> for the player's level tier
	struct Pool {
		std::string specs[kTiers + 1];
		std::vector<UInt32> forms[kTiers + 1];
		//s<kind name>Riders, the kind's standing riders for when the census holds none of its people
		std::string riderSpecs;
		std::vector<UInt32> riders;
	};

	//one per census kind. an empty civilian pool rides the encounter's own ride shares
	static std::vector<Pool> s_pools;
	static bool s_enabled = true;
	static bool s_resolved = false;
	static float s_reach = 6000.0f;
	static float s_groupChance = 0.35f;
	constexpr unsigned kPlacementGap = 6;
	constexpr unsigned kCivilianGap = 2;
	static UInt32 s_world = 0;
	static unsigned s_recent[kPlacementGap] = {};
	static unsigned s_next = 0;
	static unsigned s_civilianGap = 0;

	static void SyncWorld()
	{
		UInt32 world = SpawnedActorWorld();
		if (s_world == world) return;
		s_world = world;
		for (unsigned& placement : s_recent) placement = 0;
		s_next = s_civilianGap = 0;
	}

	static double Roll()
	{
		return (double)rand() / ((double)RAND_MAX + 1.0);
	}

	//s<kind name>Riders for an ini without the key, 0015441A = LvlPowderGangerAll
	constexpr struct {
		const char* kind;
		const char* riders;
	} kDefaultRiders[] = {{"PowderGangers", "0015441A"}};

	static const char* DefaultRiders(const char* kind)
	{
		for (const auto& row : kDefaultRiders)
			if (!strcmp(kind, row.kind)) return row.riders;
		return "";
	}

	void ReadSettings(const char* path)
	{
		s_enabled = GetPrivateProfileIntA("Census", "bCensusRiders", 1, path) != 0;
		char buffer[512];
		GetPrivateProfileStringA("Census", "fReach", "6000", buffer, sizeof buffer, path);
		s_reach = (float)atof(buffer);
		if (!(s_reach >= 1000.0f)) s_reach = 1000.0f;
		GetPrivateProfileStringA("Census", "fGroupChance", "0.35", buffer, sizeof buffer, path);
		s_groupChance = (float)atof(buffer);
		if (!(s_groupChance >= 0)) s_groupChance = 0;
		if (s_groupChance > 1) s_groupChance = 1;
		s_pools.assign(CensusKinds::Count(), Pool());
		for (int kind = 0; kind < CensusKinds::Count(); kind++) {
			for (unsigned tier = 0; tier <= kTiers; tier++) {
				std::string key = std::string("s") + CensusKinds::Name(kind);
				if (tier) key += std::to_string(tier);
				GetPrivateProfileStringA("Census", key.c_str(), "", buffer, sizeof buffer, path);
				s_pools[kind].specs[tier] = buffer;
			}
			std::string key = std::string("s") + CensusKinds::Name(kind) + "Riders";
			GetPrivateProfileStringA("Census", key.c_str(), DefaultRiders(CensusKinds::Name(kind)), buffer, sizeof buffer, path);
			s_pools[kind].riderSpecs = buffer;
		}
		s_resolved = false;
		Log("census riders: %s, reach %.0f, group chance %.2f", s_enabled ? "on" : "off", s_reach, s_groupChance);
	}

	//editor ids resolve lazily, the runtime map is only complete once data has loaded
	static void Resolve()
	{
		if (s_resolved) return;
		s_resolved = true;
		for (Pool& pool : s_pools)
			for (unsigned tier = 0; tier <= kTiers; tier++) Traffic::ResolveVehicles(pool.specs[tier].c_str(), pool.forms[tier]);
		for (Pool& pool : s_pools) Traffic::ResolveDrivers(pool.riderSpecs.c_str(), pool.riders);
	}

	unsigned RiderFor(int kind)
	{
		if (kind < 0 || kind >= (int)s_pools.size()) return 0;
		Resolve();
		const auto& riders = s_pools[kind].riders;
		return riders.empty() ? 0 : riders[rand() % riders.size()];
	}

	//the tier's own list when it names any vehicle, else the kind's list for every tier
	static const std::vector<UInt32>& TierForms(const Pool& pool, UInt32 tier)
	{
		return tier >= 1 && tier <= kTiers && !pool.forms[tier].empty() ? pool.forms[tier] : pool.forms[0];
	}

	static TESForm* VehicleFor(int kind)
	{
		if (kind < 0 || kind >= (int)s_pools.size()) return nullptr;
		std::vector<UInt32> forms;
		for (UInt32 form : TierForms(s_pools[kind], Traffic::PlayerTier()))
			if (RideShares::RideAllowed(form)) forms.push_back(form);
		return forms.empty() ? nullptr : LookupForm(forms[rand() % forms.size()]);
	}

	bool Choose(unsigned maxRiders, Plan* out)
	{
		if (!out) return false;
		*out = {};
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (!s_enabled || !pc || !maxRiders) return false;
		SyncWorld();
		out->world = s_world;
		if (s_civilianGap) {
			Log("census riders: civilian pool, %u successful spawns before another faction", s_civilianGap);
			return false;
		}
		Resolve();
		PlacementCensus::Pick lead;
		if (!PlacementCensus::Draw(pc->position, s_reach, PlacementCensus::kUnrecognised, Roll(), &lead)) return false;
		bool civilian = CensusKinds::Civilian(lead.kind);
		if (!civilian) {
			for (unsigned placement : s_recent) {
				if (placement != lead.placement) continue;
				Log("census riders: civilian pool, placement %08X supplied a recent patrol", lead.placement);
				return false;
			}
		}
		TESForm* leadBase = LookupForm(lead.base);
		if (!leadBase) return false;
		Plan plan;
		plan.world = s_world;
		plan.kind = lead.kind;
		plan.placement = lead.placement;
		//a civilian draw rides from the encounter's own curated rider pool, every other kind as the placement itself
		plan.drivers[0] = civilian ? nullptr : leadBase;
		plan.vehicles[0] = VehicleFor(lead.kind);
		//a faction whose every ride the mix turns off stays on foot, the road gets an ordinary rider instead
		if (!plan.vehicles[0] && !civilian) {
			Log("census riders: %s has no ride left in the mix, it walks", CensusKinds::Name(lead.kind));
			return false;
		}
		//gangs and faction patrols ride out together from tier 2, civilians always alone
		UInt32 tier = Traffic::PlayerTier();
		unsigned size = tier >= 4 ? 3 : 2;
		if (size > maxRiders) size = maxRiders;
		if (size > kMaxRiders) size = kMaxRiders;
		bool group = tier >= 2 && !civilian && size >= 2 && Roll() < s_groupChance
			&& Traffic::GroupsNear() < Traffic::LevelBudgets().groups && Traffic::SessionBudget(size);
		if (group) {
			plan.count = size;
			plan.budget = PopulationRules::kBudgetGroup;
			for (unsigned i = 1; i < size; i++) {
				PlacementCensus::Pick member;
				TESForm* base = PlacementCensus::Draw(pc->position, s_reach, lead.kind, Roll(), &member) ? LookupForm(member.base) : nullptr;
				plan.drivers[i] = base ? base : leadBase;
				plan.vehicles[i] = VehicleFor(lead.kind);
			}
		}
		*out = plan;
		return true;
	}

	void Spawned(const Plan& plan)
	{
		if (!plan.world || plan.world != SpawnedActorWorld()) return;
		SyncWorld();
		bool faction = plan.kind != PlacementCensus::kUnrecognised && !CensusKinds::Civilian(plan.kind);
		s_recent[s_next] = faction ? plan.placement : 0;
		s_next = (s_next + 1) % kPlacementGap;
		if (faction) s_civilianGap = kCivilianGap;
		else if (s_civilianGap) --s_civilianGap;
		Log("census riders: recorded %s spawn, source %08X, civilian gap %u",
			faction ? PlacementCensus::KindName(plan.kind) : "civilian", plan.placement, s_civilianGap);
	}

	const char* Describe(const Plan& plan)
	{
		static char line[256];
		const char* vehicle = plan.vehicles[0] ? FormFullName(plan.vehicles[0]) : nullptr;
		char rider[32];
		if (plan.drivers[0]) snprintf(rider, sizeof rider, "base %08X", plan.drivers[0]->refID);
		else snprintf(rider, sizeof rider, "the traffic riders");
		snprintf(line, sizeof line, "%s from placement %08X, %s on %s%s", PlacementCensus::KindName(plan.kind), plan.placement, rider,
			vehicle ? vehicle : "the encounter's own pool",
			plan.count > 1 ? (plan.count == 3 ? ", a group of 3" : ", a group of 2") : "");
		return line;
	}
}
