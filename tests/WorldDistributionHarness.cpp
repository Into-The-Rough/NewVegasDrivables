#include "world_distribution_stubs.h"
#include "../drivables/WorldDistribution.cpp"
#include <cassert>
#include <algorithm>
#include <limits>

static std::map<UInt32, TESObjectREFR> refs;
static std::map<UInt32, Actor> creatures;
static std::map<UInt32, TESForm> bases;
static std::set<UInt32> stabled, owned, led, tied;
static std::map<UInt32, float> fuel;
static std::map<UInt32, std::string> faults;
static unsigned lookups, writes, queued;
static TESForm sensorModule, repairTools;
static TESQuest volare;
static UInt32 busyVehicle;
static std::set<UInt32> retained, stored, wrecked;
static UInt32 packedBoard;
static bool giftsSucceed;
static unsigned gifts;
static std::map<unsigned, unsigned> notices;
static TESForm scramblerBase;
static float scramblerCapacity = 24;
static bool missingQuest;
//matches the version WorldDistribution::Save writes for 'DWPL'
constexpr UInt32 kSaveVersion = WORLD_DISTRIBUTION_SAVE_VERSION;
static bool owbComplete=true, owbPlaceFails=false, owbResetDuringMove=false;
static unsigned owbMoves;
static bool missingPart, missingTools, recoveryBlocked;
static unsigned relocations, recoveryChecks;
static unsigned siteResets, siteUpdates;
static TESObjectREFR *siteAircraft, *siteWreck;
static std::map<UInt32, UInt32> parts, requirements;
static UInt32 loadPrefix = 0x01000000;
static PlayerCharacter player;
static InterfaceManager ui;

PlayerCharacter* PlayerCharacter::GetSingleton() { return &player; }
InterfaceManager* InterfaceManager::GetSingleton() { return &ui; }
void Log(const char*, ...) {}

static TESForm* Find(UInt32 id)
{
	++lookups;
	if (id == 0xFF5DF) return missingQuest ? nullptr : &volare;
	if (id == 0x22109) return missingPart ? nullptr : &sensorModule;
	if (id == (loadPrefix | Drivables::VehicleServicePolicy::kCarRepairToolsLocal))
		return missingTools ? nullptr : &repairTools;
	if (creatures.count(id)) return &creatures.at(id);
	auto it = refs.find(id);
	return it == refs.end() ? nullptr : &it->second;
}

static bool deferred;

static void Drain()
{
	//0x5aa720 drains enables first, each parent changes its children synchronously
	for (auto request : {TESObjectREFR::Enable, TESObjectREFR::Disable}) {
		for (auto& [id, ref] : refs) {
			if (ref.pending != request) continue;
			ref.pending = TESObjectREFR::None;
			bool disable = request == TESObjectREFR::Disable;
			if (ref.disabled == disable) continue;
			ref.disabled = disable;
			for (auto link : replacements) {
				if (id != (loadPrefix | link.parent)) continue;
				refs.at(loadPrefix | link.vehicle).disabled = disable;
				refs.at(link.scenery).disabled = !disable;
			}
		}
	}
}

void Queue(UInt32 address, TESObjectREFR* parent)
{
	assert(address == 0x5AA5D0 || address == 0x5AA580 || address == 0x5AA500);
	++queued;
	if (deferred) {
		if (address == 0x5AA5D0) parent->pending = TESObjectREFR::None;
		else parent->pending = address == 0x5AA580 ? TESObjectREFR::Enable : TESObjectREFR::Disable;
		return;
	}
	if (address == 0x5AA580) parent->disabled = false;
	if (address == 0x5AA500) parent->disabled = true;
}

namespace Drivables
{
	void CornerMessage(const char*) {}
	namespace HorseOwnership {
		bool IsStabled(UInt32 id) { return stabled.count(id); }
		bool IsOwned(TESObjectREFR* ref) { return owned.count(ref->refID); }
	}
	namespace HorseLead { bool Active(UInt32 id) { return led.count(id); } }
	namespace HorseTethers { bool Contains(UInt32 id) { return tied.count(id); } }
	namespace CowboyLasso {
		bool OwnsHorseMovement(UInt32) { return false; }
		bool HorseHasStowedCaptive(UInt32) { return false; }
	}
	namespace OwbHoverBike {
		void Bind() {} void Reset() {}
		bool Completed() { return owbComplete; }
		bool Place(unsigned, unsigned) {
			++owbMoves;
			WorldDistribution::Update(Config());
			if (owbResetDuringMove) { WorldDistribution::OnWorldReset(true); return false; }
			return !owbPlaceFails;
		}
	}
	namespace AlienRecovery { void Bind(UInt8) {} void Reset() {} void Update(float) {} }
	namespace PrimmDeathCar { void Bind(UInt8) {} void Reset() {} void Update(float) {} }
	namespace CoveredVehicle { void Bind(UInt8) {} void Reset() {} void Update(float) {} }
	namespace BuriedHighwayman { void Bind(UInt8) {} void Reset() {} void Update() {} }
	namespace WorldVehicleRecovery {

		bool RecoverHighwayman(TESObjectREFR* ref, bool commit) {
			++recoveryChecks;
			if (recoveryBlocked) return false;
			if (commit) { ++relocations; ref->position = {28000, -58000, 6067}; }
			return true;
		}
	}

	namespace CrashSite {
		void Reset() { ++siteResets; }
		void Update(TESObjectREFR* aircraft, TESObjectREFR* wreck, float)
		{
			++siteUpdates;
			siteAircraft = aircraft;
			siteWreck = wreck;
		}
		bool Recover(TESObjectREFR* ref, bool commit, bool* onPad)
		{
			++recoveryChecks;
			if (recoveryBlocked) return false;
			if (commit) {
				++relocations;
				ref->position = {7475, -121375, 8054};
			}
			*onPad = true;
			return true;
		}
	}
	const LookupFormFn LookupForm = Find;
	bool HasVehicleHistory(UInt32 id) { return fuel.count(id) != 0; }
	bool VehicleBusy(UInt32 id) { return id == busyVehicle; }
	bool VehicleWrecked(UInt32 id) { return wrecked.count(id) != 0; }
	namespace CarriedBoard {
		bool IsPacked(UInt32 id) { return id == packedBoard; }
	}
	namespace VehicleGarage {
		bool IsStored(uint32_t id) { return stored.count(id) != 0; }
	}
	namespace VehicleAwards {
		void Notify(Notice notice) { ++notices[notice]; }
	}
	float VehicleFuel(UInt32 id) { return fuel.count(id) ? fuel[id] : 0; }
	Config* ProfileForVehicle(TESObjectREFR*)
	{
		static Config profile;
		profile.fuelCap = scramblerCapacity;
		profile.fuelOn = false;
		return &profile;
	}
	bool SetVehicleFuel(UInt32 id, float value)
	{
		++writes;
		fuel[id] = value;
		if (value > 0) WorldDistribution::Claim(id);
		return true;
	}
	namespace VehicleAccess
	{
		bool IsRetained(UInt32 id) { return retained.count(id) != 0; }
		bool GiveToPlayer(UInt32 id)
		{
			++gifts;
			if (!giftsSucceed) return false;
			retained.insert(id);
			return true;
		}
		bool SetRestoration(UInt32 id, TESForm* part, UInt32 repair) {
			if (part != &sensorModule && part != &repairTools) return false;
			parts[id] = part == &sensorModule ? 0x22109
				: loadPrefix | VehicleServicePolicy::kCarRepairToolsLocal;
			requirements[id] = repair; return true;
		}
		bool SetFault(UInt32 id, const char* text) { faults[id] = text; return true; }
		const char* Fault(UInt32 id) { return faults[id].empty() ? nullptr : faults[id].c_str(); }
	}
}

bool NVSESerializationInterface::ResolveRefID(UInt32 saved, UInt32* resolved)
{
	*resolved = loadPrefix | (saved & 0xFFFFFF);
	return true;
}

int main()
{
	using namespace Drivables;
	using namespace WorldDistributionPolicy;
	namespace W = WorldDistribution;
	constexpr unsigned kSaveLength = 4 + 5 * kCount + 4;
	//placements from first on whose tank the plugin sets
	constexpr auto seededFrom = [](unsigned first) {
		unsigned n = 0;
		for (unsigned i = first; i < kCount; ++i) n += SeedsFuel(i);
		return n;
	};
	//before the jet only the launch keeps the reserve it is found with, so a record that ends past the launch and before the jet seeds kSeeded less its rows
	constexpr unsigned kSeeded = seededFrom(0) + 1;
	static_assert(!SeedsFuel(kBoat) && !SeedsFuel(kFighterJet) && !SeedsFuel(kHovercraft) && SeedsFuel(kTandem188) && seededFrom(0) == kFighterJet - 1 + seededFrom(kFighterJet), "the placements whose tank the plugin sets");
	constexpr unsigned fuelCount = kSeeded - 1;
	//placements whose tank the plugin sets and that have no fuel record yet
	auto untouched = [&]() {
		unsigned n = 0;
		for (unsigned i = 0; i < kCount; ++i)
			if (SeedsFuel(i) && !fuel.count(loadPrefix | kVehicleIDs[i])) ++n;
		return n;
	};
	Config config;
	auto makeRefs = [] {
		refs.clear();
		creatures.clear();
		bases.clear();
		stabled.clear();
		owned.clear();
		led.clear();
		tied.clear();
		parts.clear();
		requirements.clear();
		retained.clear();
		stored.clear();
		wrecked.clear();
		notices.clear();
		refs[0x174383] = TESObjectREFR();
		refs[0x174383].disabled = false;
		refs[loadPrefix | CoveredVehicle::kHotrodParentLocal] = TESObjectREFR();
		refs[loadPrefix | CoveredVehicle::kInterceptorParentLocal] = TESObjectREFR();
		refs[loadPrefix | CoverParent(kPershing)] = TESObjectREFR();
		refs[loadPrefix | CoverParent(kCommonwealth)] = TESObjectREFR();
		refs[loadPrefix | CoverParent(kMarineAPC)] = TESObjectREFR();
		for (unsigned i = 0; i < kCount; ++i) {
			refs[loadPrefix | kVehicleIDs[i]] = TESObjectREFR();
			refs[loadPrefix | kParentIDs[i]] = TESObjectREFR();
		}
		auto place = [](TESObjectREFR& ref, UInt32 id, UInt32 base, UInt8 type) {
			ref.refID = loadPrefix | id;
			ref.typeID = type == kFormType_TESCreature ? kFormType_Creature : kFormType_TESObjectREFR;
			ref.baseForm = &bases[base];
			ref.baseForm->refID = loadPrefix | base;
			ref.baseForm->typeID = type;
			ref.disabled = false;
		};
		place(refs[loadPrefix | 0xE1A], 0xE1A, 0xE17, kFormType_TESObjectCONT);
		for (unsigned id : {0xE79, 0xE7B}) place(refs[loadPrefix | id], id, 0xE77, kFormType_TESObjectARMO);
		for (unsigned id : {0xE7C, 0xE7E, 0xE7F}) place(refs[loadPrefix | id], id, 0xE75, kFormType_TESObjectMISC);
		for (unsigned id : {0xE86, 0xE87, 0xE88, 0xE89})
			place(creatures[loadPrefix | id], id, id < 0xE88 ? 0xE84 : 0xE85, kFormType_TESCreature);
		for (auto& item : refs) item.second.refID = item.first;
		scramblerBase.refID = loadPrefix | 0xDB4;
		refs[loadPrefix | kVehicleIDs[kKhanLab]].baseForm = &scramblerBase;
		refs[loadPrefix | kVehicleIDs[kKhanLonghouse]].baseForm = &scramblerBase;
	};
	makeRefs();
	W::Bind(1);
	W::OnWorldReset(false);
	W::Update(config);
	assert(writes == fuelCount && fuel[loadPrefix | kVehicleIDs[2]] == 0);
	assert(W::RepairRequirement(loadPrefix | kVehicleIDs[1]) == 100);
	assert(!CanRepair(100, 99) && CanRepair(100, 100));
	assert(!CanRepair(100, std::numeric_limits<float>::quiet_NaN()));
	assert(!CanRepair(0, 100));
	for (unsigned i=0; i<kCount; ++i) assert(refs[loadPrefix | kParentIDs[i]].disabled == (i==kHighwayman || CoverParent(i) || i==kDeathCar || i==kAlien));
	unsigned priorLookups = lookups, priorQueued = queued;
	for (unsigned i = 0; i < 10000; ++i) W::Update(config);
	assert(lookups == priorLookups && queued == priorQueued && writes == fuelCount);

	UInt32 plane = loadPrefix | kVehicleIDs[2];
	fuel[plane] = 20;
	W::Claim(plane);
	config.worldPlacements = false;
	W::Update(config);
	assert(refs[loadPrefix | kParentIDs[0]].disabled);
	assert(refs[loadPrefix | kParentIDs[1]].disabled);
	assert(!refs[loadPrefix | kParentIDs[2]].disabled && fuel[plane] == 20);
	config.worldPlacements = true;
	config.worldBicycle = false;
	W::Update(config);
	assert(refs[loadPrefix | kParentIDs[0]].disabled);
	assert(!refs[loadPrefix | kParentIDs[1]].disabled);
	assert(writes == fuelCount);

	UInt32 bike = loadPrefix | kVehicleIDs[1];
	faults[bike].clear();
	W::Claim(bike);
	NVSESerializationInterface saved;
	W::Save(&saved);
	assert(saved.data.size() == kSaveLength && saved.version == kSaveVersion);
	W::OnWorldReset(true);
	W::PrepareLoad();
	W::Update(config);
	assert(writes == fuelCount);
	W::Load(&saved, saved.version, saved.data.size());
	W::OnPostLoad(true);
	config.worldPlacements = false;
	W::Update(config);
	assert(W::RepairRequirement(bike) == 0 && !refs[loadPrefix | kParentIDs[1]].disabled);
	assert(writes == fuelCount && fuel[plane] == 20);

	W::OnWorldReset(true);
	W::PrepareLoad();
	W::OnPostLoad(false);
	W::Update(config);
	assert(!refs[loadPrefix | kParentIDs[2]].disabled && writes == fuelCount);

	//a changed load order resolves saved references before matching placement identities
	W::OnWorldReset(true);
	loadPrefix = 0x07000000;
	makeRefs();
	W::Bind(7);
	W::PrepareLoad();
	saved.cursor = 0;
	W::Load(&saved, saved.version, saved.data.size());
	W::OnPostLoad(true);
	W::Update(config);
	assert(!refs[loadPrefix | kParentIDs[2]].disabled && writes == fuelCount);

	//a malformed record sets the placements again from the world: a vehicle with history keeps its tank,
	//an untouched one takes its starting state, nothing stays hidden and the next save is whole
	W::OnWorldReset(true);
	W::PrepareLoad();
	saved.cursor = 0;
	saved.data[8] = kClaimed;
	fuel[loadPrefix | kVehicleIDs[2]] = 37;
	unsigned rebuildWrites = writes;
	W::Load(&saved, saved.version, saved.data.size());
	W::OnPostLoad(true);
	W::Update(config);
	assert(writes == rebuildWrites + fuelCount - 1);
	assert(fuel[loadPrefix | kVehicleIDs[2]] == 37 && !refs[loadPrefix | kParentIDs[2]].disabled);
	NVSESerializationInterface rebuilt;
	W::Save(&rebuilt);
	assert(rebuilt.data.size() == kSaveLength);
	W::OnWorldReset(true);
	W::PrepareLoad();
	W::Load(&rebuilt, rebuilt.version, rebuilt.data.size());
	W::OnPostLoad(true);
	W::Update(config);
	assert(writes == rebuildWrites + fuelCount - 1 && fuel[loadPrefix | kVehicleIDs[2]] == 37);

	//an older save without this record preserves an already tracked aircraft
	W::OnWorldReset(true);
	W::PrepareLoad();
	fuel[loadPrefix | kVehicleIDs[2]] = 37;
	W::OnPostLoad(true);
	W::Update(config);
	assert(fuel[loadPrefix | kVehicleIDs[2]] == 37);
	assert(!refs[loadPrefix | kParentIDs[2]].disabled);
	assert(writes == 2 * fuelCount - 1);

	//a real new game discards claims; a synthetic new-game callback during load retains the backup
	W::OnWorldReset(true);
	W::ClearPersistent(true);
	W::OnPostLoad(false);
	W::Update(config);
	assert(writes == 2 * fuelCount - 1);
	W::OnWorldReset(false);
	fuel.clear();
	faults.clear();
	W::Update(config);
	assert(writes == 3 * fuelCount - 1 && refs[loadPrefix | kParentIDs[2]].disabled);
	assert(W::RepairRequirement(loadPrefix | kVehicleIDs[1]) == 100);
	//the shipped three-placement record migrates without draining fuel or reinstating repairs
	W::OnWorldReset(false);
	fuel.clear();
	faults.clear();
	makeRefs();
	NVSESerializationInterface legacy;
	legacy.WriteRecord32(3);
	legacy.WriteRecord32(0x01000C40); legacy.WriteRecord8(kInitialized);
	legacy.WriteRecord32(0x01000C42); legacy.WriteRecord8(kInitialized | kClaimed);
	legacy.WriteRecord32(0x01000C1D); legacy.WriteRecord8(kInitialized | kClaimed);
	fuel[loadPrefix | 0xC42] = 42;
	fuel[loadPrefix | 0xC1D] = 37;
	W::OnWorldReset(true);
	W::PrepareLoad();
	W::Load(&legacy, 1, legacy.data.size());
	W::OnPostLoad(true);
	unsigned priorWrites = writes;
	config = Config();
	W::Update(config);
	assert(writes == priorWrites + fuelCount - kLegacyCount);
	assert(fuel[loadPrefix | 0xC42] == 42 && fuel[loadPrefix | 0xC1D] == 37);
	assert(W::RepairRequirement(loadPrefix | 0xC42) == 0);
	for (unsigned i=0; i<kCount; ++i) assert(refs[loadPrefix | kParentIDs[i]].disabled == (i==kHighwayman || CoverParent(i) || i==kDeathCar || i==kAlien));

	bool Config::* switches[] = { &Config::worldSkateboardNorth, &Config::worldSkateboardEast,
		&Config::worldSkateboardNellis, &Config::worldPogo, &Config::worldUnicycle };
	for (unsigned selected = 0; selected < 5; ++selected) {
		config = Config();
		config.*switches[selected] = false;
		W::Update(config);
		for (unsigned i = 0; i < 5; ++i)
			assert(refs[loadPrefix | kParentIDs[i + 3]].disabled == (i == selected));
	}
	packedBoard = loadPrefix | 0xC45;
	config.worldSkateboardNorth = false;
	W::Update(config);
	assert(!refs[loadPrefix | 0xC46].disabled);
	packedBoard = 0;
	W::Claim(loadPrefix | 0xC45);
	config.worldPlacements = false;
	W::Update(config);
	assert(!refs[loadPrefix | 0xC46].disabled);
	//the master is for vehicles, the two horse carts stay until their own switches go
	for (unsigned i = 4; i < kCount; ++i) assert(refs[loadPrefix | kParentIDs[i]].disabled == (i != kHoverBike && Mastered(i)));
	assert(!Mastered(kWoodenCart188) && !Mastered(kWoodenCartGrub) && Mastered(kTrailerForlornHope) && Mastered(kTrailerCampGolf));
	assert(writes == priorWrites + fuelCount - kLegacyCount);
	config.worldWoodenCart188 = false;
	W::Update(config);
	assert(refs[loadPrefix | kParentIDs[kWoodenCart188]].disabled && !refs[loadPrefix | kParentIDs[kWoodenCartGrub]].disabled);
	config.worldWoodenCart188 = true;
	W::Update(config);
	assert(!refs[loadPrefix | kParentIDs[kWoodenCart188]].disabled);

	//v1 cannot name new placements, and duplicate identities cannot silently lose old state
	for (unsigned test = 0; test < 2; ++test) {
		NVSESerializationInterface bad = legacy;
		bad.cursor = 0;
		UInt32 invalid = test ? 0x01000C40 : 0x01000C45;
		for (unsigned byte = 0; byte < 4; ++byte) bad.data[9 + byte] = (invalid >> (8 * byte)) & 255;
		W::OnWorldReset(true);
		W::PrepareLoad();
		W::Load(&bad, 1, bad.data.size());
		W::OnPostLoad(true);
		priorQueued = queued;
		unsigned rebuilt341 = writes + untouched();
		W::Update(config);
		assert(writes == rebuilt341);
		{
			NVSESerializationInterface whole;
			W::Save(&whole);
			assert(whole.data.size() == kSaveLength);
		}
		{
			NVSESerializationInterface whole;
			W::Save(&whole);
			assert(whole.data.size() == kSaveLength);
		}
	}

	//the eight-placement save adds the later discoveries, preserving novelty claims and old repairs
	W::OnWorldReset(false);
	fuel.clear(); faults.clear(); makeRefs();
	NVSESerializationInterface novelty;
	novelty.WriteRecord32(kNoveltyCount);
	for (unsigned i = 0; i < kNoveltyCount; ++i) {
		novelty.WriteRecord32(0x01000000 | kVehicleIDs[i]);
		novelty.WriteRecord8(kInitialized | (i == 7 ? kClaimed : 0));
	}
	fuel[loadPrefix | 0xC42] = 42;
	fuel[loadPrefix | 0xC1D] = 37;
	W::OnWorldReset(true); W::PrepareLoad();
	W::Load(&novelty, 2, novelty.data.size()); W::OnPostLoad(true);
	config = Config(); priorWrites = writes;
	W::Update(config);
	UInt32 rusty = loadPrefix | 0xC4F, patrol = loadPrefix | 0xC51;
	assert(writes == priorWrites + fuelCount - kNoveltyCount && fuel[rusty] == 0 && fuel[patrol] == 0);
	assert(fuel[loadPrefix | 0xC42] == 42 && fuel[loadPrefix | 0xC1D] == 37);
	assert(W::RepairRequirement(loadPrefix | 0xC42) == 0);
	assert(W::RepairRequirement(rusty) == 75 && W::RepairRequirement(patrol) == 75);
	assert(!CanRepair(75, 74) && CanRepair(75, 75));
	assert(!CanRepair(75, 74.99f) && CanRepair(75, 100));
	config.worldOldRustyCar = false; W::Update(config);
	assert(refs[loadPrefix | 0xC50].disabled && !refs[loadPrefix | 0xC52].disabled);
	config.worldOldRustyCar = true; config.worldPatrolCar = false; W::Update(config);
	assert(!refs[loadPrefix | 0xC50].disabled && refs[loadPrefix | 0xC52].disabled);
	faults[rusty].clear(); W::Claim(rusty);
	fuel[rusty] = 12;
	config.worldPlacements = false; W::Update(config);
	assert(!refs[loadPrefix | 0xC50].disabled && refs[loadPrefix | 0xC52].disabled);
	assert(!refs[loadPrefix | 0xC4E].disabled);
	assert(W::RepairRequirement(rusty) == 0 && fuel[rusty] == 12);
	assert(W::RepairRequirement(patrol) == 75 && fuel[patrol] == 0);
	assert(writes == priorWrites + fuelCount - kNoveltyCount);
	NVSESerializationInterface cars;
	W::Save(&cars);
	assert(cars.version == kSaveVersion && cars.data.size() == kSaveLength);
	faults[patrol] = "Ignition damaged. Repair 50 required.";
	W::OnWorldReset(true); W::PrepareLoad();
	W::Load(&cars, cars.version, cars.data.size()); W::OnPostLoad(true); W::Update(config);
	assert(!refs[loadPrefix | 0xC50].disabled && refs[loadPrefix | 0xC52].disabled);
	assert(W::RepairRequirement(rusty) == 0 && fuel[rusty] == 12);
	assert(W::RepairRequirement(patrol) == 75 && faults[patrol] == "Ignition damaged. Repair 75 required.");
	assert(writes == priorWrites + fuelCount - kNoveltyCount);
	faults[patrol].clear(); W::Claim(patrol); W::Update(config);
	assert(W::RepairRequirement(patrol) == 0 && faults[patrol].empty());

	//legacy records cannot substitute a new car for an old identity
	for (unsigned test = 0; test < 4; ++test) {
		NVSESerializationInterface bad = novelty; bad.cursor = 0;
		if (test < 2) {
			UInt32 invalid = test ? 0x01000C40 : 0x01000C4F;
			for (unsigned byte = 0; byte < 4; ++byte) bad.data[9 + byte] = (invalid >> (8 * byte)) & 255;
		}
		if (test == 2) bad.data.pop_back();
		W::OnWorldReset(true); W::PrepareLoad();
		W::Load(&bad, test == 3 ? 10 : 2, bad.data.size()); W::OnPostLoad(true);
		priorQueued = queued;
		unsigned rebuilt409 = writes + untouched();
		W::Update(config);
		assert(writes == rebuilt409);
		{
			NVSESerializationInterface whole;
			W::Save(&whole);
			assert(whole.data.size() == kSaveLength);
		}
	}

	//v3 retains the ten existing rides; later small rides initialize
	W::OnWorldReset(false); fuel.clear(); faults.clear(); makeRefs();
	NVSESerializationInterface road;
	road.WriteRecord32(kRoadCount);
	for (unsigned i = 0; i < kRoadCount; ++i) {
		road.WriteRecord32(0x01000000 | kVehicleIDs[i]);
		road.WriteRecord8(kInitialized | kClaimed);
	}
	fuel[rusty] = 12; fuel[patrol] = 25;
	W::OnWorldReset(true); W::PrepareLoad();
	W::Load(&road, 3, road.data.size()); W::OnPostLoad(true);
	config = Config(); config.worldWheelchairClinic = false; priorWrites = writes;
	W::Update(config);
	UInt32 chair = loadPrefix | 0xC53;
	assert(writes == priorWrites + fuelCount - kRoadCount && fuel[chair] == 0 && faults[chair].empty());
	assert(W::RepairRequirement(chair) == 0);
	assert(refs[loadPrefix | 0xC54].disabled);
	assert(fuel[rusty] == 12 && fuel[patrol] == 25);
	assert(W::RepairRequirement(rusty) == 0 && W::RepairRequirement(patrol) == 0);
	config.worldWheelchairClinic = true; W::Update(config);
	assert(!refs[loadPrefix | 0xC54].disabled);
	config.worldPlacements = false; W::Update(config);
	assert(refs[loadPrefix | 0xC54].disabled);
	W::Claim(chair); W::Update(config);
	assert(!refs[loadPrefix | 0xC54].disabled && writes == priorWrites + fuelCount - kRoadCount);
	NVSESerializationInterface current; W::Save(&current);
	W::OnWorldReset(true); W::PrepareLoad();
	W::Load(&current, current.version, current.data.size()); W::OnPostLoad(true); W::Update(config);
	assert(!refs[loadPrefix | 0xC54].disabled && writes == priorWrites + fuelCount - kRoadCount);

	//a v3 record cannot substitute the new wheelchair for an existing car
	road.cursor = 0;
	UInt32 wrong = 0x01000C53;
	for (unsigned byte = 0; byte < 4; ++byte) road.data[4 + byte] = (wrong >> (8 * byte)) & 255;
	W::OnWorldReset(true); W::PrepareLoad();
	W::Load(&road, 3, road.data.size()); W::OnPostLoad(true);
	priorQueued = queued;
	unsigned rebuilt450 = writes + untouched();
	W::Update(config);
	assert(writes == rebuilt450);
	{
		NVSESerializationInterface whole;
		W::Save(&whole);
		assert(whole.data.size() == kSaveLength);
	}

	//v4 preserves earlier rides; the two new references initialize independently
	W::OnWorldReset(false); fuel.clear(); faults.clear(); makeRefs();
	NVSESerializationInterface clinic;
	clinic.WriteRecord32(kClinicCount);
	for (unsigned i = 0; i < kClinicCount; ++i) {
		clinic.WriteRecord32(0x01000000 | kVehicleIDs[i]);
		clinic.WriteRecord8(kInitialized | kClaimed);
	}
	fuel[rusty] = 12; fuel[patrol] = 25;
	W::OnWorldReset(true); W::PrepareLoad();
	W::Load(&clinic, 4, clinic.data.size()); W::OnPostLoad(true);
	config = Config(); priorWrites = writes; W::Update(config);
	UInt32 campChair = loadPrefix | 0xC55, campBike = loadPrefix | 0xC57;
	assert(writes == priorWrites + fuelCount - kClinicCount && fuel[campChair] == 0 && fuel[campBike] == 0);
	assert(faults[campChair].empty() && faults[campBike].empty());
	assert(fuel[rusty] == 12 && fuel[patrol] == 25);
	config.worldWheelchairMcCarran = false; W::Update(config);
	assert(refs[loadPrefix | 0xC56].disabled && !refs[loadPrefix | 0xC58].disabled);
	config.worldWheelchairMcCarran = true; config.worldBicycleMcCarran = false; W::Update(config);
	assert(!refs[loadPrefix | 0xC56].disabled && refs[loadPrefix | 0xC58].disabled);
	config.worldPlacements = false; W::Update(config);
	assert(refs[loadPrefix | 0xC56].disabled && refs[loadPrefix | 0xC58].disabled);
	assert(!refs[loadPrefix | 0xC54].disabled && !refs[loadPrefix | 0xC41].disabled);
	W::Claim(campChair); W::Update(config);
	assert(!refs[loadPrefix | 0xC56].disabled && refs[loadPrefix | 0xC58].disabled);
	NVSESerializationInterface latest; W::Save(&latest);
	W::OnWorldReset(true); W::PrepareLoad();
	W::Load(&latest, latest.version, latest.data.size()); W::OnPostLoad(true); W::Update(config);
	assert(!refs[loadPrefix | 0xC56].disabled && refs[loadPrefix | 0xC58].disabled);
	assert(writes == priorWrites + fuelCount - kClinicCount);
	clinic.cursor = 0; wrong = 0x01000C55;
	for (unsigned byte = 0; byte < 4; ++byte) clinic.data[4 + byte] = (wrong >> (8 * byte)) & 255;
	W::OnWorldReset(true); W::PrepareLoad();
	W::Load(&clinic, 4, clinic.data.size()); W::OnPostLoad(true);
	priorQueued = queued;
	unsigned rebuilt488 = writes + untouched();
	W::Update(config);
	assert(writes == rebuilt488);
	{
		NVSESerializationInterface whole;
		W::Save(&whole);
		assert(whole.data.size() == kSaveLength);
	}

	//v5 migration adds the existing launch without changing fuel, faults or earlier claims
	UInt32 boat = loadPrefix | 0xC16, boatParent = loadPrefix | 0xC59;
	for (unsigned existing = 0; existing < 2; ++existing) {
		W::OnWorldReset(false); fuel.clear(); faults.clear(); makeRefs();
		NVSESerializationInterface mccarran;
		mccarran.WriteRecord32(kMcCarranCount);
		for (unsigned row = 0; row < kMcCarranCount; ++row) {
			mccarran.WriteRecord32(0x01000000 | kVehicleIDs[row]);
			mccarran.WriteRecord8(kInitialized | kClaimed);
		}
		if (existing) fuel[boat] = 17;
		faults[boat] = "existing damage";
		config = Config(); config.worldBoat = false;
		W::OnWorldReset(true); W::PrepareLoad();
		W::Load(&mccarran, 5, mccarran.data.size()); W::OnPostLoad(true);
		priorWrites = writes; W::Update(config);
		assert(refs[boatParent].disabled == !existing);
		assert(writes == priorWrites + kSeeded - kMcCarranCount - 1 && faults[boat] == "existing damage");
		assert(existing ? fuel[boat] == 17 : fuel.count(boat) == 0);
		config.worldBoat = true; W::Update(config);
		assert(!refs[boatParent].disabled);
		config.worldPlacements = false; W::Update(config);
		assert(refs[boatParent].disabled == !existing);
		W::Claim(boat); config.worldBoat = false; W::Update(config);
		assert(!refs[boatParent].disabled);
		NVSESerializationInterface boats; W::Save(&boats);
		assert(boats.version == kSaveVersion && boats.data.size() == kSaveLength);
		W::OnWorldReset(true); W::PrepareLoad();
		W::Load(&boats, boats.version, boats.data.size()); W::OnPostLoad(true); W::Update(config);
		assert(!refs[boatParent].disabled && writes == priorWrites + kSeeded - kMcCarranCount - 1);
		//v5 cannot replace an earlier ride with the newly managed boat
		mccarran.cursor = 0; wrong = 0x01000C16;
		for (unsigned byte = 0; byte < 4; ++byte) mccarran.data[4 + byte] = (wrong >> (8 * byte)) & 255;
		W::OnWorldReset(true); W::PrepareLoad();
		W::Load(&mccarran, 5, mccarran.data.size()); W::OnPostLoad(true);
		priorQueued = queued;
		unsigned rebuilt527 = writes + untouched();
		W::Update(config);
		assert(writes == rebuilt527);
		{
			NVSESerializationInterface whole;
			W::Save(&whole);
			assert(whole.data.size() == kSaveLength);
		}
	}

	//v6 initializes only the new cart, and refuelling/claiming survives settings and reload
	W::OnWorldReset(false); fuel.clear(); faults.clear(); makeRefs();
	NVSESerializationInterface water;
	water.WriteRecord32(kBoatCount);
	for (unsigned row = 0; row < kBoatCount; ++row) {
		water.WriteRecord32(0x01000000 | kVehicleIDs[row]);
		water.WriteRecord8(kInitialized | kClaimed);
	}
	fuel[boat] = 17;
	W::OnWorldReset(true); W::PrepareLoad();
	W::Load(&water, 6, water.data.size()); W::OnPostLoad(true);
	UInt32 cart = loadPrefix | 0xC5A, cartParent = loadPrefix | 0xC5B;
	config = Config(); config.worldGolfCart = false; priorWrites = writes;
	W::Update(config);
	assert(writes == priorWrites + kSeeded - kBoatCount && fuel[cart] == 0 && fuel[boat] == 17);
	assert(refs[cartParent].disabled && !refs[boatParent].disabled);
	assert(faults[cart].empty() && W::RepairRequirement(cart) == 0);
	config.worldGolfCart = true; W::Update(config);
	assert(!refs[cartParent].disabled);
	config.worldPlacements = false; W::Update(config);
	assert(refs[cartParent].disabled);
	fuel[cart] = 9; W::Claim(cart); config.worldGolfCart = false; W::Update(config);
	assert(!refs[cartParent].disabled && fuel[cart] == 9);
	NVSESerializationInterface carts; W::Save(&carts);
	assert(carts.version == kSaveVersion && carts.data.size() == kSaveLength);
	W::OnWorldReset(true); W::PrepareLoad();
	W::Load(&carts, carts.version, carts.data.size()); W::OnPostLoad(true); W::Update(config);
	assert(!refs[cartParent].disabled && fuel[cart] == 9 && writes == priorWrites + kSeeded - kBoatCount);
	water.cursor = 0; wrong = 0x01000C5A;
	for (unsigned byte = 0; byte < 4; ++byte) water.data[4 + byte] = (wrong >> (8 * byte)) & 255;
	W::OnWorldReset(true); W::PrepareLoad();
	W::Load(&water, 6, water.data.size()); W::OnPostLoad(true);
	priorQueued = queued;
	unsigned rebuilt564 = writes + untouched();
	W::Update(config);
	assert(writes == rebuilt564);
	{
		NVSESerializationInterface whole;
		W::Save(&whole);
		assert(whole.data.size() == kSaveLength);
	}

	//v7 preserves the Searchlight patrol car and initializes only the new highway car
	W::OnWorldReset(false); fuel.clear(); faults.clear(); makeRefs();
	NVSESerializationInterface golf;
	golf.WriteRecord32(kCampGolfCount);
	for (unsigned row = 0; row < kCampGolfCount; ++row) {
		golf.WriteRecord32(0x01000000 | kVehicleIDs[row]);
		golf.WriteRecord8(kInitialized | kClaimed);
	}
	fuel[patrol] = 21;
	W::OnWorldReset(true); W::PrepareLoad();
	W::Load(&golf, 7, golf.data.size()); W::OnPostLoad(true);
	UInt32 highway = loadPrefix | 0xC5D, highwayParent = loadPrefix | 0xC5E;
	config = Config(); config.worldPatrolCarHighway = false; priorWrites = writes;
	W::Update(config);
	assert(writes == priorWrites + kSeeded - kCampGolfCount && fuel[highway] == 0 && fuel[patrol] == 21);
	assert(refs[highwayParent].disabled && !refs[loadPrefix | 0xC52].disabled);
	assert(W::RepairRequirement(highway) == 75 && W::RepairRequirement(patrol) == 0);
	config.worldPatrolCarHighway = true; config.worldPatrolCar = false; W::Update(config);
	assert(!refs[highwayParent].disabled);
	config.worldPlacements = false; W::Update(config);
	assert(refs[highwayParent].disabled);
	faults[highway].clear(); W::Claim(highway); config.worldPatrolCarHighway = false; W::Update(config);
	assert(!refs[highwayParent].disabled && fuel[highway] == 0 && W::RepairRequirement(highway) == 0);
	fuel[highway] = 8;
	NVSESerializationInterface highwaySave; W::Save(&highwaySave);
	assert(highwaySave.version == kSaveVersion && highwaySave.data.size() == kSaveLength);
	W::OnWorldReset(true); W::PrepareLoad();
	W::Load(&highwaySave, highwaySave.version, highwaySave.data.size()); W::OnPostLoad(true); W::Update(config);
	assert(!refs[highwayParent].disabled && fuel[highway] == 8 && writes == priorWrites + kSeeded - kCampGolfCount);
	assert(W::RepairRequirement(highway) == 0);
	golf.cursor = 0; wrong = 0x01000C5D;
	for (unsigned byte = 0; byte < 4; ++byte) golf.data[4 + byte] = (wrong >> (8 * byte)) & 255;
	W::OnWorldReset(true); W::PrepareLoad();
	W::Load(&golf, 7, golf.data.size()); W::OnPostLoad(true);
	priorQueued = queued;
	unsigned rebuilt602 = writes + untouched();
	W::Update(config);
	assert(writes == rebuilt602);
	{
		NVSESerializationInterface whole;
		W::Save(&whole);
		assert(whole.data.size() == kSaveLength);
	}

	//v8 adds the crash-site aircraft without draining or breaking existing rides
	W::OnWorldReset(false); fuel.clear(); faults.clear(); makeRefs();
	NVSESerializationInterface highwayRecord;
	highwayRecord.WriteRecord32(kHighwayCount);
	for (unsigned row = 0; row < kHighwayCount; ++row) {
		highwayRecord.WriteRecord32(0x01000000 | kVehicleIDs[row]);
		highwayRecord.WriteRecord8(kInitialized | kClaimed);
	}
	fuel[highway] = 8;
	W::OnWorldReset(true); W::PrepareLoad();
	W::Load(&highwayRecord, 8, highwayRecord.data.size()); W::OnPostLoad(true);
	UInt32 verti = loadPrefix | 0xC5F, vertiParent = loadPrefix | 0xC60;
	config = Config(); config.worldVertibird = false; priorWrites = writes;
	W::Update(config);
	assert(writes == priorWrites + kSeeded - kHighwayCount && fuel[verti] == 0 && fuel[highway] == 8);
	assert(refs[vertiParent].disabled && parts[verti] == 0x22109 && requirements[verti] == 100);
	assert(!faults[verti].empty() && W::RepairRequirement(verti) == 0); //must not offer skill-only bypass
	config.worldVertibird = true; W::Update(config);
	assert(!refs[vertiParent].disabled);
	config.worldPlacements = false; W::Update(config);
	assert(refs[vertiParent].disabled);
	faults[verti].clear(); W::Claim(verti); config.worldVertibird = false; W::Update(config);
	assert(!refs[vertiParent].disabled && fuel[verti] == 0);
	fuel[verti] = 19;
	NVSESerializationInterface vertiSave; W::Save(&vertiSave);
	assert(vertiSave.version == kSaveVersion && vertiSave.data.size() == kSaveLength);
	W::OnWorldReset(true); W::PrepareLoad();
	W::Load(&vertiSave, vertiSave.version, vertiSave.data.size()); W::OnPostLoad(true); W::Update(config);
	assert(!refs[vertiParent].disabled && fuel[verti] == 19 && faults[verti].empty());
	assert(writes == priorWrites + kSeeded - kHighwayCount);
	highwayRecord.cursor = 0; wrong = 0x01000C5F;
	for (unsigned byte = 0; byte < 4; ++byte) highwayRecord.data[4 + byte] = (wrong >> (8 * byte)) & 255;
	W::OnWorldReset(true); W::PrepareLoad();
	W::Load(&highwayRecord, 8, highwayRecord.data.size()); W::OnPostLoad(true);
	priorQueued = queued;
	unsigned rebuilt679 = writes + untouched();
	W::Update(config);
	assert(writes == rebuilt679);
	{
		NVSESerializationInterface whole;
		W::Save(&whole);
		assert(whole.data.size() == kSaveLength);
	}

	//missing restoration component must leave the aircraft disabled and uninitialized
	W::OnWorldReset(false); fuel.clear(); faults.clear(); makeRefs();
	missingPart = true; config = Config(); W::Update(config);
	assert(refs[vertiParent].disabled && fuel.count(verti) == 0);
	missingPart = false; config.worldVertibird = false; W::Update(config);
	assert(refs[vertiParent].disabled && fuel[verti] == 0 && requirements[verti] == 100);
	config.worldVertibird = true; W::Update(config); assert(!refs[vertiParent].disabled);

	//the wreck scenery of a record another plugin won is switched with the aircraft, a linked one is left to the engine
	{
		unsigned updates = siteUpdates, before = queued;
		W::UpdateRecovery(0.1f);
		assert(siteUpdates == updates + 1 && !siteWreck && siteAircraft == &refs[verti] && queued == before);
		auto& wreck = refs[kCrashWreck];
		wreck.refID = kCrashWreck;
		wreck.disabled = false;
		W::UpdateRecovery(0.1f);
		assert(wreck.disabled && queued == before + 2 && siteWreck == &wreck);
		W::UpdateRecovery(0.1f);
		assert(queued == before + 2);
		config.worldVertibird = false;
		W::Update(config);
		assert(refs[vertiParent].disabled);
		W::UpdateRecovery(0.1f);
		assert(!wreck.disabled);
		config.worldVertibird = true;
		W::Update(config);
		wreck.extraDataList.link = &wreck;
		unsigned linked = queued;
		W::UpdateRecovery(0.1f);
		assert(!wreck.disabled && queued == linked);
		//a wreck this session did not hide is another plugin's to show
		wreck.extraDataList.link = nullptr;
		W::UpdateRecovery(0.1f);
		assert(wreck.disabled);
		unsigned resets = siteResets;
		W::OnWorldReset(false);
		assert(siteResets > resets);
		fuel.clear();
		faults.clear();
		makeRefs();
		config = Config();
		config.worldVertibird = false;
		W::Update(config);
		auto& kept = refs[kCrashWreck];
		kept.refID = kCrashWreck;
		unsigned idle = queued;
		W::UpdateRecovery(0.1f);
		assert(kept.disabled && queued == idle);
		refs.erase(kCrashWreck);
		W::OnWorldReset(false);
		fuel.clear();
		faults.clear();
		makeRefs();
		config = Config();
		W::Update(config);
	}

	//legacy restored aircraft migrate only at the wreck and only once, even across saves
	fuel[verti] = 19;
	faults[verti].clear(); W::Claim(verti);
	auto& aircraft = refs[verti]; aircraft.refID = verti; aircraft.disabled = false;
	aircraft.position = NiVector3(5262.94f, -122491.94f, 7538);
	assert(AtVertibirdCrash(aircraft.position.x, aircraft.position.y, aircraft.position.z));
	NVSESerializationInterface old; W::Save(&old);
	old.data.resize(4 + 5 * kVertibirdCount); old.data[0] = kVertibirdCount;
	W::OnWorldReset(true); W::PrepareLoad(); W::Load(&old, 9, old.data.size()); W::OnPostLoad(true);
	aircraft.loaded = false; W::UpdateRecovery(1); assert(relocations == 0);
	aircraft.loaded = true; recoveryBlocked = true; W::UpdateRecovery(1); assert(relocations == 0);
	unsigned checks = recoveryChecks;
	for (unsigned i=0; i<10; ++i) W::UpdateRecovery(0.01f);
	assert(recoveryChecks == checks);
	recoveryBlocked = false; W::UpdateRecovery(1); assert(relocations == 1);
	assert(!AtVertibirdCrash(aircraft.position.x, aircraft.position.y, aircraft.position.z));
	//a recovered aircraft is past the crash site's care
	unsigned cared = siteUpdates;
	W::UpdateRecovery(1);
	assert(siteUpdates == cared);
	assert(fuel[verti] == 19 && faults[verti].empty());
	NVSESerializationInterface recovered; W::Save(&recovered);
	assert(recovered.data[8 + 5 * kVertibird] == (kInitialized | kClaimed | kRecovered));
	aircraft.position = NiVector3(5262.94f, -122491.94f, 7538);
	W::OnWorldReset(true); W::PrepareLoad(); W::Load(&recovered, recovered.version, recovered.data.size()); W::OnPostLoad(true);
	W::UpdateRecovery(2); assert(relocations == 1);
	assert(W::RecoverRestored(verti, true) && relocations == 1);
	W::OnWorldReset(true); W::PrepareLoad(); W::OnPostLoad(false);
	W::UpdateRecovery(2); assert(relocations == 1);
	//an aircraft already taken away is retired from migration without moving it
	old.cursor = 0; W::OnWorldReset(true); W::PrepareLoad(); W::Load(&old, 9, old.data.size()); W::OnPostLoad(true);
	aircraft.position = NiVector3(20000, 20000, 500);
	W::UpdateRecovery(2); assert(relocations == 1 && aircraft.position.x == 20000);
	//recovery is valid only on the vertibird in versions ten and later
	for (unsigned version : {9u, 10u, 11u, 12u, 13u, 14u}) {
		NVSESerializationInterface bad = recovered;
		unsigned count = version < 11 ? kVertibirdCount : version == 11 ? kCorvegaCount : version == 12 ? kB29Count : version == 13 ? kApocalypticBuggyCount : version == 14 ? kType736Count : kCount;
		bad.data.resize(4 + 5 * count); bad.data[0] = count;
		if (version >= 10) bad.data[8] = kInitialized | kClaimed | kRecovered;
		bad.cursor = 0;
		W::OnWorldReset(true); W::PrepareLoad(); W::Load(&bad, version, bad.data.size()); W::OnPostLoad(true);
		assert(!W::RecoverRestored(verti, true));
	}

	//v10 initializes the later discoveries; its toolbox resolves through the current plugin index
	W::OnWorldReset(false); fuel.clear(); faults.clear(); makeRefs();
	NVSESerializationInterface previous;
	previous.WriteRecord32(kVertibirdCount);
	for (unsigned row = 0; row < kVertibirdCount; ++row) {
		previous.WriteRecord32(0x01000000 | kVehicleIDs[row]);
		previous.WriteRecord8(kInitialized | kClaimed | (row == kVertibird ? kRecovered : 0));
	}
	fuel[verti] = 19; fuel[highway] = 8;
	W::OnWorldReset(true); W::PrepareLoad();
	W::Load(&previous, 10, previous.data.size()); W::OnPostLoad(true);
	UInt32 corvega = loadPrefix | kVehicleIDs[kCorvega];
	UInt32 corvegaParent = loadPrefix | kParentIDs[kCorvega];
	config = Config(); config.worldCorvega = false; priorWrites = writes; W::Update(config);
	assert(writes == priorWrites + kSeeded - kVertibirdCount && fuel[corvega] == 0);
	assert(fuel[verti] == 19 && fuel[highway] == 8);
	assert(refs[corvegaParent].disabled && !faults[corvega].empty());
	assert(parts[corvega] == (loadPrefix | VehicleServicePolicy::kCarRepairToolsLocal));
	assert(requirements[corvega] == 75 && W::RepairRequirement(corvega) == 0);
	config.worldCorvega = true; W::Update(config); assert(!refs[corvegaParent].disabled);
	config.worldPlacements = false; W::Update(config); assert(refs[corvegaParent].disabled);
	faults[corvega].clear(); fuel[corvega] = 25; W::Claim(corvega);
	config.worldCorvega = false; W::Update(config);
	assert(!refs[corvegaParent].disabled && fuel[corvega] == 25);
	NVSESerializationInterface corvegaSave; W::Save(&corvegaSave);
	W::OnWorldReset(true); W::PrepareLoad();
	W::Load(&corvegaSave, corvegaSave.version, corvegaSave.data.size()); W::OnPostLoad(true); W::Update(config);
	assert(!refs[corvegaParent].disabled && fuel[corvega] == 25 && faults[corvega].empty());
	assert(writes == priorWrites + kSeeded - kVertibirdCount);
	W::OnWorldReset(false); fuel.clear(); faults.clear(); makeRefs();
	missingTools = true; config = Config(); W::Update(config);
	assert(refs[corvegaParent].disabled && fuel.count(corvega) == 0);
	missingTools = false; config.worldCorvega = false; W::Update(config);
	assert(refs[corvegaParent].disabled && fuel[corvega] == 0 && requirements[corvega] == 75);
	config.worldCorvega = true; W::Update(config); assert(!refs[corvegaParent].disabled);

	//v11 gains a quest gate without draining a bomber that was already used in a test save
	UInt32 bomber = loadPrefix | kVehicleIDs[kB29], bomberParent = loadPrefix | kParentIDs[kB29];
	for (bool existing : {false, true}) {
		W::OnWorldReset(false); fuel.clear(); faults.clear(); makeRefs();
		NVSESerializationInterface v11;
		v11.WriteRecord32(kCorvegaCount);
		for (unsigned row = 0; row < kCorvegaCount; ++row) {
			v11.WriteRecord32(0x01000000 | kVehicleIDs[row]);
			v11.WriteRecord8(kInitialized | kClaimed);
		}
		if (existing) fuel[bomber] = 249;
		volare.questFlags = 0;
		W::OnWorldReset(true); W::PrepareLoad();
		W::Load(&v11, 11, v11.data.size()); W::OnPostLoad(true);
		config = Config(); priorWrites = writes; W::Update(config);
		assert(refs[bomberParent].disabled);
		assert(fuel[bomber] == (existing ? 249 : 0) && writes == priorWrites + kSeeded - kCorvegaCount - existing);
		assert(faults[bomber].empty());
		for (unsigned flags : {unsigned(TESQuest::kFlag_Failed), unsigned(TESQuest::kFlag_Failed | TESQuest::kFlag_Completed)}) {
			volare.questFlags = flags; W::Update(config);
			assert(refs[bomberParent].disabled);
		}
		config.worldB29 = false; volare.questFlags = TESQuest::kFlag_Completed; W::Update(config);
		assert(refs[bomberParent].disabled == !existing);
		config.worldB29 = true; config.worldPlacements = false; W::Update(config);
		assert(refs[bomberParent].disabled == !existing);
		config.worldPlacements = true; W::Update(config);
		assert(!refs[bomberParent].disabled);
		W::Claim(bomber); config.worldB29 = false; config.worldPlacements = false; W::Update(config);
		assert(!refs[bomberParent].disabled);
		NVSESerializationInterface gated; W::Save(&gated);
		volare.questFlags = 0;
		W::OnWorldReset(true); W::PrepareLoad();
		W::Load(&gated, gated.version, gated.data.size()); W::OnPostLoad(true); W::Update(config);
		assert(refs[bomberParent].disabled && writes == priorWrites + kSeeded - kCorvegaCount - existing);
	}
	//never hide an occupied old-save aircraft, including a newly added disabled parent
	refs[bomberParent].disabled = true; busyVehicle = bomber; volare.questFlags = 0;
	W::Bind(7); W::Update(config); assert(!refs[bomberParent].disabled);
	busyVehicle = 0; W::Update(config); assert(refs[bomberParent].disabled);
	volare.questFlags = TESQuest::kFlag_Completed; W::Update(config);
	assert(!refs[bomberParent].disabled);
	busyVehicle = bomber; volare.questFlags = 0; W::Update(config);
	assert(!refs[bomberParent].disabled);
	priorLookups = lookups; priorQueued = queued;
	for (unsigned i = 0; i < 10000; ++i) W::Update(config);
	assert(lookups == priorLookups && queued == priorQueued);
	busyVehicle = 0; W::Update(config);
	assert(refs[bomberParent].disabled);
	priorLookups = lookups; priorQueued = queued;
	for (unsigned i = 0; i < 10000; ++i) W::Update(config);
	assert(lookups == priorLookups && queued == priorQueued);
	//v12 adds the later buggies; fuel and claims survive saves, reloads and preference changes
	UInt32 buggy = loadPrefix | kVehicleIDs[kApocalypticBuggy];
	UInt32 buggyParent = loadPrefix | kParentIDs[kApocalypticBuggy];
	W::OnWorldReset(false); fuel.clear(); faults.clear(); makeRefs();
	NVSESerializationInterface v12;
	v12.WriteRecord32(kB29Count);
	for (unsigned row = 0; row < kB29Count; ++row) {
		v12.WriteRecord32(0x01000000 | kVehicleIDs[row]);
		v12.WriteRecord8(kInitialized | kClaimed);
	}
	fuel[bomber] = 200;
	W::OnWorldReset(true); W::PrepareLoad();
	W::Load(&v12, 12, v12.data.size()); W::OnPostLoad(true);
	config = Config(); config.worldApocalypticBuggy = false; priorWrites = writes; W::Update(config);
	assert(writes == priorWrites + kSeeded - kB29Count && fuel[buggy] == 0 && fuel[bomber] == 200);
	assert(refs[buggyParent].disabled && faults[buggy].empty() && W::RepairRequirement(buggy) == 0);
	assert(refs[bomberParent].disabled); //the new preference bit must not alias quest completion
	config.worldApocalypticBuggy = true; W::Update(config);
	assert(!refs[buggyParent].disabled && refs[bomberParent].disabled);
	volare.questFlags = TESQuest::kFlag_Completed; W::Update(config);
	assert(!refs[buggyParent].disabled && !refs[bomberParent].disabled);
	volare.questFlags = 0; W::Update(config);
	assert(!refs[buggyParent].disabled && refs[bomberParent].disabled);
	config.worldPlacements = false; W::Update(config); assert(refs[buggyParent].disabled);
	config.worldPlacements = true; W::Update(config);
	fuel[buggy] = 20; W::Claim(buggy);
	config.worldApocalypticBuggy = false; config.worldPlacements = false; W::Update(config);
	assert(!refs[buggyParent].disabled && fuel[buggy] == 20);
	NVSESerializationInterface buggySave; W::Save(&buggySave);
	assert(buggySave.version == kSaveVersion && buggySave.data.size() == kSaveLength);
	W::OnWorldReset(true); W::PrepareLoad();
	W::Load(&buggySave, buggySave.version, buggySave.data.size()); W::OnPostLoad(true); W::Update(config);
	assert(!refs[buggyParent].disabled && fuel[buggy] == 20 && writes == priorWrites + kSeeded - kB29Count);
	W::OnWorldReset(true); W::PrepareLoad(); W::OnPostLoad(false); W::Update(config);
	assert(!refs[buggyParent].disabled && fuel[buggy] == 20 && writes == priorWrites + kSeeded - kB29Count);
	//a v12 record cannot substitute the new identity for an older placement
	v12.cursor = 0; wrong = 0x01000CA6;
	for (unsigned byte = 0; byte < 4; ++byte) v12.data[4 + byte] = (wrong >> (8 * byte)) & 255;
	W::OnWorldReset(true); W::PrepareLoad(); W::Load(&v12, 12, v12.data.size()); W::OnPostLoad(true);
	priorQueued = queued;
	unsigned rebuilt864 = writes + untouched();
	W::Update(config);
	assert(writes == rebuilt864);
	{
		NVSESerializationInterface whole;
		W::Save(&whole);
		assert(whole.data.size() == kSaveLength);
	}
	W::OnWorldReset(false); fuel.clear(); faults.clear(); makeRefs(); W::Update(config);
	//v13 initializes the Brooks buggy and Highwayman and retains all previous fuel and claims
	UInt32 type736 = loadPrefix | kVehicleIDs[kType736];
	UInt32 type736Parent = loadPrefix | kParentIDs[kType736];
	W::OnWorldReset(false); fuel.clear(); faults.clear(); makeRefs();
	NVSESerializationInterface v13;
	v13.WriteRecord32(kApocalypticBuggyCount);
	for (unsigned row = 0; row < kApocalypticBuggyCount; ++row) {
		v13.WriteRecord32(0x01000000 | kVehicleIDs[row]);
		v13.WriteRecord8(kInitialized | kClaimed);
	}
	fuel[buggy] = 17; fuel[bomber] = 150;
	W::OnWorldReset(true); W::PrepareLoad();
	W::Load(&v13, 13, v13.data.size()); W::OnPostLoad(true);
	config = Config(); config.worldType736 = false; volare.questFlags = 0;
	priorWrites = writes; W::Update(config);
	assert(writes == priorWrites + kSeeded - kApocalypticBuggyCount && fuel[type736] == 0 && fuel[buggy] == 17 && fuel[bomber] == 150);
	assert(refs[type736Parent].disabled && !faults[type736].empty());
	assert(parts[type736] == (loadPrefix | VehicleServicePolicy::kCarRepairToolsLocal));
	assert(requirements[type736] == 50 && W::RepairRequirement(type736) == 0);
	config.worldType736 = true; W::Update(config);
	assert(!refs[type736Parent].disabled && refs[bomberParent].disabled);
	volare.questFlags = TESQuest::kFlag_Completed; W::Update(config);
	assert(!refs[type736Parent].disabled && !refs[bomberParent].disabled);
	config.worldPlacements = false; W::Update(config); assert(refs[type736Parent].disabled);
	config.worldPlacements = true; W::Update(config);
	faults[type736].clear(); fuel[type736] = 20; W::Claim(type736);
	config.worldType736 = false; config.worldPlacements = false; W::Update(config);
	assert(!refs[type736Parent].disabled && fuel[type736] == 20);
	NVSESerializationInterface type736Save; W::Save(&type736Save);
	assert(type736Save.version == kSaveVersion && type736Save.data.size() == kSaveLength);
	W::OnWorldReset(true); W::PrepareLoad();
	W::Load(&type736Save, type736Save.version, type736Save.data.size()); W::OnPostLoad(true); W::Update(config);
	assert(!refs[type736Parent].disabled && fuel[type736] == 20 && faults[type736].empty() && writes == priorWrites + kSeeded - kApocalypticBuggyCount);
	W::OnWorldReset(true); W::PrepareLoad(); W::OnPostLoad(false); W::Update(config);
	assert(!refs[type736Parent].disabled && fuel[type736] == 20 && writes == priorWrites + kSeeded - kApocalypticBuggyCount);
	v13.cursor = 0; wrong = 0x01000CA8;
	for (unsigned byte = 0; byte < 4; ++byte) v13.data[4 + byte] = (wrong >> (8 * byte)) & 255;
	W::OnWorldReset(true); W::PrepareLoad(); W::Load(&v13, 13, v13.data.size()); W::OnPostLoad(true);
	priorQueued = queued;
	unsigned rebuilt905 = writes + untouched();
	W::Update(config);
	assert(writes == rebuilt905);
	{
		NVSESerializationInterface whole;
		W::Save(&whole);
		assert(whole.data.size() == kSaveLength);
	}
	W::OnWorldReset(false); fuel.clear(); faults.clear(); makeRefs();
	missingTools = true; config = Config(); W::Update(config);
	assert(refs[type736Parent].disabled && fuel.count(type736) == 0);
	missingTools = false; config.worldType736 = false; W::Update(config);
	assert(refs[type736Parent].disabled && fuel[type736] == 0 && requirements[type736] == 50);
	config.worldType736 = true; W::Update(config); assert(!refs[type736Parent].disabled);
	//v14 initializes Highwayman and Hoppers without altering existing vehicles
	UInt32 highwayman = loadPrefix | kVehicleIDs[kHighwayman];
	UInt32 highwaymanParent = loadPrefix | kParentIDs[kHighwayman];
	W::OnWorldReset(false); fuel.clear(); faults.clear(); makeRefs();
	NVSESerializationInterface v14;
	v14.WriteRecord32(kType736Count);
	for (unsigned row = 0; row < kType736Count; ++row) {
		v14.WriteRecord32(0x01000000 | kVehicleIDs[row]); v14.WriteRecord8(kInitialized | kClaimed);
	}
	fuel[type736] = 17;
	W::OnWorldReset(true); W::PrepareLoad(); W::Load(&v14, 14, v14.data.size()); W::OnPostLoad(true);
	config = Config(); config.worldHighwayman = false; volare.questFlags = 0;
	priorWrites = writes; W::Update(config);
	assert(writes == priorWrites + kSeeded - kType736Count && fuel[highwayman] == 0 && fuel[type736] == 17);
	assert(requirements[highwayman] == 100 && W::RepairRequirement(highwayman) == 0);
	assert(W::RestorationCount(highwayman, parts[highwayman]) == 2);
	assert(W::RestorationCount(type736, loadPrefix | VehicleServicePolicy::kCarRepairToolsLocal) == 1);
	assert(W::RestorationCount(highwayman, 0x22109) == 1);
	assert(refs[highwaymanParent].disabled && refs[bomberParent].disabled);
	assert(!W::HighwaymanRepairAvailable(highwayman));
	config.worldHighwayman = true; W::Update(config);
	assert(refs[highwaymanParent].disabled && refs[bomberParent].disabled);
	assert(W::HighwaymanRepairAvailable(highwayman));
	//claiming through an old test save's fuel/storage cannot expose the unrepaired car
	W::Claim(highwayman); W::Update(config);
	assert(refs[highwaymanParent].disabled && W::HighwaymanRepairAvailable(highwayman));
	recoveryBlocked = true; unsigned moved = relocations;
	assert(!W::RecoverRestored(highwayman, false));
	assert(!W::FinishHighwaymanRepair(highwayman) && relocations == moved);
	W::Update(config);
	assert(refs[highwaymanParent].disabled && VehicleAccess::Fault(highwayman));
	recoveryBlocked = false;
	assert(W::FinishHighwaymanRepair(highwayman) && relocations == moved + 1);
	assert(!VehicleAccess::Fault(highwayman));
	assert(!W::HighwaymanRepairAvailable(highwayman) && !W::FinishHighwaymanRepair(highwayman));
	assert(W::RecoverRestored(highwayman, true) && relocations == moved + 1);
	config.worldPlacements = false; config.worldHighwayman = false; W::Update(config);
	assert(!refs[highwaymanParent].disabled);
	NVSESerializationInterface highwaymanSave; W::Save(&highwaymanSave);
	assert(highwaymanSave.version == kSaveVersion && highwaymanSave.data[8 + 5 * kHighwayman] == (kInitialized | kClaimed | kRecovered));
	W::OnWorldReset(true); W::PrepareLoad(); W::Load(&highwaymanSave, highwaymanSave.version, highwaymanSave.data.size()); W::OnPostLoad(true); W::Update(config);
	assert(!refs[highwaymanParent].disabled && writes == priorWrites + kSeeded - kType736Count);
	assert(W::RecoverRestored(highwayman, true) && relocations == moved + 1);
	W::OnWorldReset(true); W::PrepareLoad(); W::OnPostLoad(false); W::Update(config);
	assert(W::RecoverRestored(highwayman, true) && relocations == moved + 1);
	W::OnWorldReset(false); fuel.clear(); faults.clear(); makeRefs(); missingTools = true; config = Config(); W::Update(config);
	assert(refs[highwaymanParent].disabled && !fuel.count(highwayman));
	missingTools = false; config.worldHighwayman = false; W::Update(config);
	assert(fuel[highwayman] == 0 && requirements[highwayman] == 100 && refs[highwaymanParent].disabled);

	//v15 initializes only the two outdoor Hoppers; each switch and the Volare bit stay independent
	W::OnWorldReset(false); fuel.clear(); faults.clear(); makeRefs();
	NVSESerializationInterface v15;
	v15.WriteRecord32(kHighwaymanCount);
	for (unsigned row=0; row<kHighwaymanCount; ++row) {
		v15.WriteRecord32(0x01000000 | kVehicleIDs[row]);
		v15.WriteRecord8(kInitialized | kClaimed | (row==kHighwayman ? kRecovered : 0));
	}
	fuel[highwayman]=37;
	W::OnWorldReset(true); W::PrepareLoad(); W::Load(&v15,15,v15.data.size()); W::OnPostLoad(true);
	config=Config(); config.worldHopperNovac=false; volare.questFlags=0; priorWrites=writes;
	W::Update(config);
	UInt32 vaultHopper=loadPrefix|kVehicleIDs[kHopperVault21], novacHopper=loadPrefix|kVehicleIDs[kHopperNovac];
	UInt32 vaultParent=loadPrefix|kParentIDs[kHopperVault21], novacParent=loadPrefix|kParentIDs[kHopperNovac];
	assert(writes == priorWrites + kSeeded - kHighwaymanCount && fuel[highwayman] == 37);
	assert(!refs[vaultParent].disabled && refs[novacParent].disabled && refs[bomberParent].disabled);
	assert(!VehicleAccess::Fault(vaultHopper) && !VehicleAccess::Fault(novacHopper));
	assert(!parts.count(vaultHopper) && !parts.count(novacHopper));
	config.worldHopperVault21=false; config.worldHopperNovac=true; W::Update(config);
	assert(refs[vaultParent].disabled && !refs[novacParent].disabled && refs[bomberParent].disabled);
	volare.questFlags=TESQuest::kFlag_Completed; W::Update(config);
	assert(refs[vaultParent].disabled && !refs[novacParent].disabled && !refs[bomberParent].disabled);
	W::Claim(novacHopper); config.worldHopperNovac=false; config.worldPlacements=false; W::Update(config);
	assert(refs[vaultParent].disabled && !refs[novacParent].disabled && writes == priorWrites + kSeeded - kHighwaymanCount);
	NVSESerializationInterface hoppers; W::Save(&hoppers);
	assert(hoppers.version == kSaveVersion && hoppers.data.size() == kSaveLength);
	W::OnWorldReset(true); W::PrepareLoad(); W::Load(&hoppers,hoppers.version,hoppers.data.size()); W::OnPostLoad(true); W::Update(config);
	assert(refs[vaultParent].disabled && !refs[novacParent].disabled && writes == priorWrites + kSeeded - kHighwaymanCount);
	W::OnWorldReset(true); W::PrepareLoad(); W::OnPostLoad(false); W::Update(config);
	assert(!refs[novacParent].disabled && writes == priorWrites + kSeeded - kHighwaymanCount);
	priorLookups=lookups; priorQueued=queued;
	for(unsigned i=0;i<10000;++i) W::Update(config);
	assert(lookups==priorLookups && queued==priorQueued);

	//missing or wrong-type quest records fail closed without dereferencing a false quest
	for (bool absent : {false, true}) {
		volare.questFlags = TESQuest::kFlag_Completed;
		volare.typeID = absent ? kFormType_TESQuest : 0;
		missingQuest = absent;
		W::Bind(7); W::Update(config);
		assert(refs[bomberParent].disabled);
	}

	puts("world distribution: preferences, claims, fuel, repair threshold, load order, failed loads, migration and rejected records passed");

	//v16 creates the OWB reward without refilling or moving any earlier discovery
	NVSESerializationInterface v16;
	v16.WriteRecord32(kHopperCount);
	for (unsigned row=0; row<kHopperCount; ++row) {
		v16.WriteRecord32(loadPrefix | kVehicleIDs[row]);
		v16.WriteRecord8(kInitialized | kClaimed);
	}
	missingQuest=false; volare.typeID=kFormType_TESQuest;
	W::OnWorldReset(true); W::PrepareLoad(); W::Load(&v16,16,v16.data.size()); W::OnPostLoad(true);
	makeRefs(); fuel.clear(); faults.clear(); config=Config(); owbComplete=false;
	UInt32 hover=loadPrefix|kVehicleIDs[kHoverBike], hoverParent=loadPrefix|kParentIDs[kHoverBike];
	unsigned movesBefore=owbMoves; priorWrites=writes;
	W::Update(config);
	assert(refs[hoverParent].disabled && owbMoves == movesBefore && writes == priorWrites + kSeeded - kHopperCount);
	W::Claim(hover); W::Update(config);
	assert(refs[hoverParent].disabled && owbMoves==movesBefore);
	owbComplete=true; config.worldHoverBike=false; W::Update(config);
	assert(refs[hoverParent].disabled && owbMoves==movesBefore);
	config.worldHoverBike=true; config.worldPlacements=false; W::Update(config);
	assert(refs[hoverParent].disabled && owbMoves==movesBefore);
	config.worldPlacements=true; owbPlaceFails=true; W::Update(config);
	assert(refs[hoverParent].disabled && owbMoves==movesBefore+1);
	for(unsigned i=0;i<10000;++i) W::Update(config);
	assert(owbMoves==movesBefore+1);
	owbPlaceFails=false; W::UpdateRecovery(1.01f); W::Update(config);
	assert(!refs[hoverParent].disabled && owbMoves==movesBefore+2);
	fuel[hover]=83; config.worldHoverBike=false; config.worldPlacements=false; W::Update(config);
	assert(!refs[hoverParent].disabled && fuel[hover]==83 && owbMoves==movesBefore+2);
	NVSESerializationInterface reward; W::Save(&reward);
	assert(reward.version == kSaveVersion && reward.data[8 + 5 * kHoverBike] == 7);
	W::OnWorldReset(true); W::PrepareLoad(); W::Load(&reward,reward.version,reward.data.size()); W::OnPostLoad(true); W::Update(config);
	W::OnWorldReset(true); W::PrepareLoad(); W::OnPostLoad(false); W::Update(config);
	assert(!refs[hoverParent].disabled && fuel[hover]==83 && owbMoves==movesBefore+2);
	//a world reset during the move cannot award or enable a reference in the replacement world
	W::OnWorldReset(false); makeRefs(); fuel.clear(); faults.clear(); config=Config(); owbResetDuringMove=true;
	W::Update(config); assert(refs[hoverParent].disabled);
	NVSESerializationInterface interrupted; W::Save(&interrupted);
	assert(!(interrupted.data[8+5*kHoverBike]&kRecovered));
	owbResetDuringMove=false; W::OnPostLoad(false); W::Update(config);
	assert(!refs[hoverParent].disabled);
	puts("OWB distribution lifecycle passed");

	//v17 adds the Hotrod without resetting earlier repairs, rewards, claims or fuel
	W::OnWorldReset(false); makeRefs(); fuel.clear(); faults.clear(); config=Config();
	NVSESerializationInterface v17;
	v17.WriteRecord32(kHoverBikeCount);
	for (unsigned row=0; row<kHoverBikeCount; ++row) {
		v17.WriteRecord32(loadPrefix | kVehicleIDs[row]);
		v17.WriteRecord8(kInitialized | kClaimed | (row==kHoverBike ? kRecovered : 0));
	}
	fuel[hover]=83; fuel[type736]=17;
	W::OnWorldReset(true); W::PrepareLoad(); W::Load(&v17,17,v17.data.size()); W::OnPostLoad(true);
	UInt32 hotrod=loadPrefix|kVehicleIDs[kHotrod], hotrodParent=loadPrefix|kParentIDs[kHotrod];
	config.worldHotrod=false; priorWrites=writes; movesBefore=owbMoves; W::Update(config);
	assert(writes == priorWrites + kSeeded - kHoverBikeCount && fuel[hotrod] == 0 && fuel[hover] == 83 && fuel[type736] == 17);
	assert(owbMoves==movesBefore && refs[hotrodParent].disabled && !refs[hoverParent].disabled);
	assert(parts[hotrod]==(loadPrefix|VehicleServicePolicy::kCarRepairToolsLocal));
	assert(requirements[hotrod]==75 && W::RestorationCount(hotrod,parts[hotrod])==1);
	assert(W::RepairRequirement(hotrod)==0 && !faults[hotrod].empty());
	config.worldHotrod=true; W::Update(config); assert(refs[hotrodParent].disabled && !refs[loadPrefix|CoveredVehicle::kHotrodParentLocal].disabled);
	config.worldPlacements=false; W::Update(config); assert(refs[hotrodParent].disabled);
	config.worldPlacements=true; W::Update(config);
	faults[hotrod].clear(); fuel[hotrod]=40; W::Claim(hotrod);
	config.worldHotrod=false; config.worldPlacements=false; W::Update(config);
	assert(!refs[hotrodParent].disabled && fuel[hotrod]==40);
	NVSESerializationInterface hotrodSave; W::Save(&hotrodSave);
	assert(hotrodSave.version == kSaveVersion && hotrodSave.data.size() == kSaveLength);
	W::OnWorldReset(true); W::PrepareLoad();
	W::Load(&hotrodSave,hotrodSave.version,hotrodSave.data.size()); W::OnPostLoad(true); W::Update(config);
	W::OnWorldReset(true); W::PrepareLoad(); W::OnPostLoad(false); W::Update(config);
	assert(!refs[hotrodParent].disabled && faults[hotrod].empty() && fuel[hotrod] == 40 && writes == priorWrites + kSeeded - kHoverBikeCount);
	priorLookups=lookups; priorQueued=queued;
	for(unsigned i=0;i<10000;++i) W::Update(config);
	assert(lookups==priorLookups && queued==priorQueued);
	v17.cursor=0; wrong=hotrod;
	for(unsigned byte=0;byte<4;++byte) v17.data[4+byte]=(wrong>>(8*byte))&255;
	W::OnWorldReset(true); W::PrepareLoad(); W::Load(&v17,17,v17.data.size()); W::OnPostLoad(true);
	priorQueued = queued;
	unsigned rebuilt1099 = writes + untouched();
	W::Update(config);
	assert(writes == rebuilt1099);
	{
		NVSESerializationInterface whole;
		W::Save(&whole);
		assert(whole.data.size() == kSaveLength);
	}
	W::OnWorldReset(false); makeRefs(); fuel.clear(); faults.clear(); config=Config(); missingTools=true;
	W::Update(config); assert(refs[hotrodParent].disabled && !fuel.count(hotrod));
	missingTools=false; config.worldHotrod=false; W::Update(config);
	assert(refs[hotrodParent].disabled && fuel[hotrod]==0 && requirements[hotrod]==75);
	config.worldHotrod=true; W::Update(config); assert(refs[hotrodParent].disabled && !refs[loadPrefix|CoveredVehicle::kHotrodParentLocal].disabled);
	assert(W::CoveredRepairAvailable(hotrod) && !W::RecoverRestored(hotrod,false));
	assert(W::FinishCoveredRepair(hotrod)); W::Update(config);
	assert(!refs[hotrodParent].disabled && refs[loadPrefix|CoveredVehicle::kHotrodParentLocal].disabled);
	assert(!W::CoveredRepairAvailable(hotrod) && !W::FinishCoveredRepair(hotrod));
	assert(faults[hotrod].empty() && fuel[hotrod]==0 && W::RecoverRestored(hotrod,false));
	NVSESerializationInterface coverSave; W::Save(&coverSave);
	assert(coverSave.version == kSaveVersion && coverSave.data[8 + 5 * kHotrod] == 7);
	W::OnWorldReset(true); W::PrepareLoad(); W::Load(&coverSave,coverSave.version,coverSave.data.size()); W::OnPostLoad(true);
	config.worldPlacements=false; config.worldHotrod=false; W::Update(config);
	assert(!refs[hotrodParent].disabled && refs[loadPrefix|CoveredVehicle::kHotrodParentLocal].disabled);
	//an unfinished v18 save gains the cover; a finished one keeps its car and fuel
	coverSave.data.resize(4+5*kHotrodCount);
	coverSave.data[0]=kHotrodCount;
	coverSave.data[8+5*kHotrod]=kInitialized; coverSave.cursor=0;
	faults[hotrod]="Engine unfinished. Repair 75 and Car Repair Tools required.";
	W::OnWorldReset(true); W::PrepareLoad(); W::Load(&coverSave,18,coverSave.data.size()); W::OnPostLoad(true);
	W::Update(config);
	assert(refs[hotrodParent].disabled && refs[loadPrefix|CoveredVehicle::kHotrodParentLocal].disabled && !W::CoveredRepairAvailable(hotrod));
	config=Config(); W::Update(config);
	assert(refs[hotrodParent].disabled && !refs[loadPrefix|CoveredVehicle::kHotrodParentLocal].disabled && W::CoveredRepairAvailable(hotrod));
	coverSave.cursor=0; faults[hotrod].clear(); fuel[hotrod]=28;
	W::OnWorldReset(true); W::PrepareLoad(); W::Load(&coverSave,18,coverSave.data.size()); W::OnPostLoad(true); W::Update(config);
	assert(!refs[hotrodParent].disabled && refs[loadPrefix|CoveredVehicle::kHotrodParentLocal].disabled && fuel[hotrod]==28);
	puts("Hotrod placement, cover, repair reveal and save lifecycle passed");
	//v18/v19 saves initialize both independent replacements without touching old discoveries
	for (UInt32 version : {18u, 19u}) {
		W::OnWorldReset(false); makeRefs(); fuel.clear(); faults.clear(); config=Config();
		NVSESerializationInterface old;
		old.WriteRecord32(kHotrodCount);
		for (unsigned row=0;row<kHotrodCount;++row) {
			old.WriteRecord32(loadPrefix|kVehicleIDs[row]);
			old.WriteRecord8(kInitialized|kClaimed|((row==kHoverBike || row==kHighwayman || (version==19 && row==kHotrod)) ? kRecovered : 0));
		}
		fuel[hotrod]=28; fuel[hover]=83;
		W::OnWorldReset(true); W::PrepareLoad(); W::Load(&old,version,old.data.size()); W::OnPostLoad(true);
		UInt32 junction=loadPrefix|kVehicleIDs[kTruckJunction], powder=loadPrefix|kVehicleIDs[kTruckPowder];
		UInt32 junctionParent=loadPrefix|kParentIDs[kTruckJunction], powderParent=loadPrefix|kParentIDs[kTruckPowder];
		config.worldTruckPowder=false; priorWrites=writes; W::Update(config);
		assert(writes == priorWrites + kSeeded - kHotrodCount && fuel[junction] == 0 && fuel[powder] == 0 && fuel[hotrod] == 28 && fuel[hover] == 83);
		assert(!refs[junctionParent].disabled && refs[powderParent].disabled);
		for (UInt32 truck : {junction,powder}) {
			assert(parts[truck]==(loadPrefix|VehicleServicePolicy::kCarRepairToolsLocal));
			assert(requirements[truck]==50 && W::RestorationCount(truck,parts[truck])==1 && !faults[truck].empty());
		}
		config.worldTruckJunction=false; config.worldTruckPowder=true; W::Update(config);
		assert(refs[junctionParent].disabled && !refs[powderParent].disabled);
		config.worldPlacements=false; W::Update(config);
		assert(refs[junctionParent].disabled && refs[powderParent].disabled);
		config.worldPlacements=true; config.worldTruckJunction=true; W::Update(config);
		faults[junction].clear(); fuel[junction]=40; W::Claim(junction);
		config.worldPlacements=false; config.worldTruckJunction=false; config.worldTruckPowder=false; W::Update(config);
		assert(!refs[junctionParent].disabled && refs[powderParent].disabled && fuel[junction]==40 && faults[junction].empty());
		NVSESerializationInterface trucks; W::Save(&trucks);
		assert(trucks.version == kSaveVersion && trucks.data.size() == kSaveLength);
		W::OnWorldReset(true); W::PrepareLoad(); W::Load(&trucks,trucks.version,trucks.data.size()); W::OnPostLoad(true); W::Update(config);
		assert(!refs[junctionParent].disabled && refs[powderParent].disabled && fuel[junction] == 40 && writes == priorWrites + kSeeded - kHotrodCount);
		W::OnWorldReset(true); W::PrepareLoad(); W::OnPostLoad(false); W::Update(config);
		assert(!refs[junctionParent].disabled && refs[powderParent].disabled);
		priorLookups=lookups; priorQueued=queued;
		for(unsigned i=0;i<10000;++i) W::Update(config);
		assert(lookups == priorLookups && queued == priorQueued && writes == priorWrites + kSeeded - kHotrodCount);
		trucks.cursor=0; trucks.data[8+5*kTruckPowder]=kInitialized|kClaimed|kRecovered;
		W::OnWorldReset(true); W::PrepareLoad(); W::Load(&trucks,trucks.version,trucks.data.size()); W::OnPostLoad(true);
		config = Config();
		unsigned rebuilt1169 = writes + untouched();
		W::Update(config);
		assert(writes == rebuilt1169);
		{
			NVSESerializationInterface whole;
			W::Save(&whole);
			assert(whole.data.size() == kSaveLength);
		}
	}
	puts("Flatbed Truck restoration, separate settings, retention and v18/v19/v20 saves passed");

	//v20 gains the casino discovery; the full preference/quest mask must not collide with an invalid cache
	W::OnWorldReset(false); makeRefs(); fuel.clear(); faults.clear(); config=Config();
	NVSESerializationInterface preDeathCar;
	preDeathCar.WriteRecord32(kTruckCount);
	for(unsigned i=0;i<kTruckCount;++i){preDeathCar.WriteRecord32(loadPrefix|kVehicleIDs[i]);preDeathCar.WriteRecord8(kInitialized);}
	W::OnWorldReset(true); W::PrepareLoad(); W::Load(&preDeathCar,20,preDeathCar.data.size()); W::OnPostLoad(true);
	UInt32 death=loadPrefix|kVehicleIDs[kDeathCar], deathParent=loadPrefix|kParentIDs[kDeathCar];
	priorWrites=writes; W::Update(config);
	assert(writes == priorWrites + kSeeded - kTruckCount && fuel[death] == 0 && refs[deathParent].disabled && W::DeathCarRepairAvailable(death));
	assert(requirements[death]==75&&parts[death]==(loadPrefix|VehicleServicePolicy::kCarRepairToolsLocal));
	assert(W::RestorationCount(death,parts[death])==1&&!W::RecoverRestored(death,true));
	W::Claim(death); W::Update(config); assert(refs[deathParent].disabled);
	config.worldDeathCar=false; W::Update(config); assert(!W::DeathCarRepairAvailable(death)&&!W::FinishDeathCarRepair(death));
	config.worldDeathCar=true; W::Update(config); assert(W::FinishDeathCarRepair(death)); W::Update(config);
	assert(!refs[deathParent].disabled&&faults[death].empty()&&fuel[death]==0&&!W::FinishDeathCarRepair(death));
	NVSESerializationInterface deathSave; W::Save(&deathSave);
	assert(deathSave.version == kSaveVersion && deathSave.data[8 + 5 * kDeathCar] == 7);
	config.worldDeathCar=false;config.worldPlacements=false;fuel[death]=37;
	W::OnWorldReset(true); W::PrepareLoad(); W::Load(&deathSave,deathSave.version,deathSave.data.size()); W::OnPostLoad(true); W::Update(config);
	assert(!refs[deathParent].disabled&&fuel[death]==37&&!W::DeathCarRepairAvailable(death)&&W::RecoverRestored(death,true));
	W::OnWorldReset(true); W::PrepareLoad(); W::OnPostLoad(false); W::Update(config);
	assert(!refs[deathParent].disabled&&fuel[death]==37);
	priorLookups=lookups;for(unsigned i=0;i<10000;++i)W::Update(config);assert(priorLookups==lookups);
	puts("Death Car hidden discovery, one-time restoration, settings, v20 migration and v21 save retention passed");

	//v21 preserves every existing restoration and seeds only the new covered discovery
	W::OnWorldReset(false); makeRefs(); fuel.clear(); faults.clear(); config=Config();
	NVSESerializationInterface v21;
	v21.WriteRecord32(kDeathCarCount);
	for(unsigned i=0;i<kDeathCarCount;++i){
		v21.WriteRecord32(loadPrefix|kVehicleIDs[i]);
		v21.WriteRecord8(kInitialized|kClaimed|((i==kHotrod||i==kDeathCar)?kRecovered:0));
	}
	fuel[hotrod]=28;fuel[death]=37;
	W::OnWorldReset(true);W::PrepareLoad();W::Load(&v21,21,v21.data.size());W::OnPostLoad(true);
	UInt32 interceptor=loadPrefix|kVehicleIDs[kInterceptor],interceptorParent=loadPrefix|kParentIDs[kInterceptor];
	UInt32 interceptorCover=loadPrefix|CoveredVehicle::kInterceptorParentLocal;
	priorWrites=writes;config.worldInterceptor=false;W::Update(config);
	assert(writes == priorWrites + kSeeded - kDeathCarCount && fuel[interceptor] == 0 && fuel[hotrod] == 28 && fuel[death] == 37);
	assert(refs[interceptorParent].disabled&&refs[interceptorCover].disabled&&!W::CoveredRepairAvailable(interceptor));
	assert(parts[interceptor]==(loadPrefix|VehicleServicePolicy::kCarRepairToolsLocal)&&requirements[interceptor]==75);
	config.worldInterceptor=true;W::Update(config);
	assert(refs[interceptorParent].disabled&&!refs[interceptorCover].disabled&&W::CoveredRepairAvailable(interceptor));
	assert(!W::CoveredRepairAvailable(death)&&!W::CoveredRepairAvailable(0));
	assert(!W::RecoverRestored(interceptor,false));
	assert(W::FinishCoveredRepair(interceptor));W::Update(config);
	assert(!refs[interceptorParent].disabled&&refs[interceptorCover].disabled&&!W::FinishCoveredRepair(interceptor));
	assert(faults[interceptor].empty()&&fuel[interceptor]==0&&W::RecoverRestored(interceptor,false));
	NVSESerializationInterface interceptorSave;W::Save(&interceptorSave);
	assert(interceptorSave.version == kSaveVersion && interceptorSave.data[8 + 5 * kInterceptor] == 7);
	config.worldPlacements=false;config.worldInterceptor=false;fuel[interceptor]=60;
	refs[interceptor].position={100,200,300};
	W::OnWorldReset(true);W::PrepareLoad();W::Load(&interceptorSave,interceptorSave.version,interceptorSave.data.size());W::OnPostLoad(true);W::Update(config);
	assert(!refs[interceptorParent].disabled&&refs[interceptorCover].disabled&&fuel[interceptor]==60&&refs[interceptor].position.x==100);
	W::OnWorldReset(true);W::PrepareLoad();W::OnPostLoad(false);W::Update(config);
	assert(!refs[interceptorParent].disabled&&fuel[interceptor]==60);
	//the two quest bits remain independent after expanding the settings mask beyond 32 bits
	W::OnWorldReset(false);makeRefs();fuel.clear();faults.clear();config=Config();owbComplete=false;volare.questFlags=0;W::Bind(7);
	W::Update(config);assert(refs[hoverParent].disabled&&refs[bomberParent].disabled);
	owbComplete=true;W::Update(config);assert(!refs[hoverParent].disabled&&refs[bomberParent].disabled);
	volare.questFlags=TESQuest::kFlag_Completed;W::Update(config);assert(!refs[bomberParent].disabled);
	priorLookups=lookups;for(unsigned i=0;i<10000;++i)W::Update(config);assert(lookups==priorLookups);
	puts("Interceptor cover, one-time repair, settings, v21 migration, current-save retention and independent quest flags passed");

	//v22 keeps the restored fleet intact and initializes only the Horowitz discovery
	W::OnWorldReset(false);makeRefs();fuel.clear();faults.clear();config=Config();
	NVSESerializationInterface v22;
	v22.WriteRecord32(kInterceptorCount);
	for(unsigned i=0;i<kInterceptorCount;++i){
		v22.WriteRecord32(loadPrefix|kVehicleIDs[i]);
		v22.WriteRecord8(kInitialized|kClaimed|(i==kInterceptor?kRecovered:0));
	}
	fuel[interceptor]=60;
	W::OnWorldReset(true);W::PrepareLoad();W::Load(&v22,22,v22.data.size());W::OnPostLoad(true);
	UInt32 desoto=loadPrefix|kVehicleIDs[kDeSoto],desotoParent=loadPrefix|kParentIDs[kDeSoto];
	priorWrites=writes;config.worldDeSoto=false;W::Update(config);
	assert(writes == priorWrites + kSeeded - kInterceptorCount && fuel[desoto] == 0 && fuel[interceptor] == 60 && refs[desotoParent].disabled);
	assert(parts[desoto]==(loadPrefix|VehicleServicePolicy::kCarRepairToolsLocal)&&requirements[desoto]==50);
	assert(faults[desoto]=="Engine damaged. Repair 50 and Car Repair Tools required.");
	assert(W::RestorationCount(desoto,parts[desoto])==1&&!W::CoveredRepairAvailable(desoto));
	config.worldDeSoto = true;
	W::Update(config);
	assert(!refs[desotoParent].disabled && writes == priorWrites + kSeeded - kInterceptorCount);
	faults[desoto].clear();W::Claim(desoto);fuel[desoto]=40;refs[desoto].position={100,200,300};
	NVSESerializationInterface desotoSave;W::Save(&desotoSave);
	assert(desotoSave.version == kSaveVersion && desotoSave.data.size() == kSaveLength && desotoSave.data[8 + 5 * kDeSoto] == 3);
	config.worldPlacements=false;config.worldDeSoto=false;
	W::OnWorldReset(true);W::PrepareLoad();W::Load(&desotoSave,desotoSave.version,desotoSave.data.size());W::OnPostLoad(true);W::Update(config);
	assert(!refs[desotoParent].disabled && faults[desoto].empty() && fuel[desoto] == 40 && refs[desoto].position.x == 100 && writes == priorWrites + kSeeded - kInterceptorCount);
	W::OnWorldReset(true);W::PrepareLoad();W::OnPostLoad(false);W::Update(config);
	assert(!refs[desotoParent].disabled&&fuel[desoto]==40);
	W::OnWorldReset(false);makeRefs();fuel.clear();faults.clear();config=Config();owbComplete=false;volare.questFlags=0;
	W::Update(config);config.worldDeSoto=false;W::Update(config);
	assert(refs[desotoParent].disabled&&refs[hoverParent].disabled&&refs[bomberParent].disabled);
	owbComplete=true;W::Update(config);assert(refs[desotoParent].disabled&&!refs[hoverParent].disabled&&refs[bomberParent].disabled);
	volare.questFlags=TESQuest::kFlag_Completed;W::Update(config);assert(refs[desotoParent].disabled&&!refs[bomberParent].disabled);
	config.worldDeSoto=true;W::Update(config);assert(!refs[desotoParent].disabled&&!refs[bomberParent].disabled&&!refs[hoverParent].disabled);
	priorLookups=lookups;priorQueued=queued;for(unsigned i=0;i<10000;++i)W::Update(config);
	assert(lookups==priorLookups&&queued==priorQueued);
	puts("Horowitz DeSoto: toolbox recipe, independent setting, v22 migration, current-save retention and unchanged idle cost passed");

	//v23 keeps the DeSoto and earlier discoveries; the tank occupies bit 31 of the save mask
	W::OnWorldReset(false);makeRefs();fuel.clear();faults.clear();config=Config();
	NVSESerializationInterface v23;
	v23.WriteRecord32(kDeSotoCount);
	for(unsigned i=0;i<kDeSotoCount;++i){
		v23.WriteRecord32(loadPrefix|kVehicleIDs[i]);v23.WriteRecord8(kInitialized|kClaimed);
	}
	fuel[desoto]=37;
	W::OnWorldReset(true);W::PrepareLoad();W::Load(&v23,23,v23.data.size());W::OnPostLoad(true);
	UInt32 pershing=loadPrefix|kVehicleIDs[kPershing],pershingParent=loadPrefix|kParentIDs[kPershing];
	priorWrites=writes;config.worldPershing=false;W::Update(config);
	assert(writes == priorWrites + kSeeded - kDeSotoCount && fuel[pershing] == 0 && fuel[desoto] == 37 && refs[pershingParent].disabled);
	assert(parts[pershing]==(loadPrefix|VehicleServicePolicy::kCarRepairToolsLocal)&&requirements[pershing]==100);
	assert(faults[pershing]=="Engine seized. Repair 100 and two Car Repair Tools required.");
	assert(W::RestorationCount(pershing,parts[pershing])==2&&!W::CoveredRepairAvailable(pershing));
	config.worldPershing = true;
	W::Update(config);
	assert(refs[pershingParent].disabled && !refs[loadPrefix | CoverParent(kPershing)].disabled && W::CoveredRepairAvailable(pershing) && writes == priorWrites + kSeeded - kDeSotoCount);
	faults[pershing].clear();W::Claim(pershing);fuel[pershing]=80;refs[pershing].position={200,300,400};
	NVSESerializationInterface pershingSave;W::Save(&pershingSave);
	assert(pershingSave.version == kSaveVersion && pershingSave.data.size() == kSaveLength && pershingSave.data[8 + 5 * kPershing] == 3);
	config.worldPlacements=false;config.worldPershing=false;
	W::OnWorldReset(true);W::PrepareLoad();W::Load(&pershingSave,pershingSave.version,pershingSave.data.size());W::OnPostLoad(true);W::Update(config);
	assert(!refs[pershingParent].disabled && faults[pershing].empty() && fuel[pershing] == 80 && refs[pershing].position.x == 200 && writes == priorWrites + kSeeded - kDeSotoCount);
	W::OnWorldReset(true);W::PrepareLoad();W::OnPostLoad(false);W::Update(config);assert(!refs[pershingParent].disabled&&fuel[pershing]==80);
	pershingSave.cursor=0;pershingSave.data[8+5*kPershing]=5;
	W::OnWorldReset(true);W::PrepareLoad();W::Load(&pershingSave,pershingSave.version,pershingSave.data.size());W::OnPostLoad(true);
	priorQueued = queued;
	unsigned rebuilt1312 = writes + untouched();
	W::Update(config);
	assert(writes == rebuilt1312 && fuel[pershing] == 80);
	{
		NVSESerializationInterface whole;
		W::Save(&whole);
		assert(whole.data.size() == kSaveLength);
	}
	W::OnWorldReset(false);makeRefs();fuel.clear();faults.clear();config=Config();owbComplete=false;volare.questFlags=0;
	W::Update(config);config.worldPershing=false;W::Update(config);
	assert(refs[pershingParent].disabled&&refs[hoverParent].disabled&&refs[bomberParent].disabled);
	owbComplete=true;W::Update(config);assert(refs[pershingParent].disabled&&!refs[hoverParent].disabled&&refs[bomberParent].disabled);
	volare.questFlags=TESQuest::kFlag_Completed;W::Update(config);assert(refs[pershingParent].disabled&&!refs[bomberParent].disabled);
	config.worldPershing=true;W::Update(config);assert(refs[pershingParent].disabled && !refs[loadPrefix|CoverParent(kPershing)].disabled && !refs[bomberParent].disabled && !refs[hoverParent].disabled);
	priorLookups=lookups;priorQueued=queued;for(unsigned i=0;i<10000;++i)W::Update(config);assert(lookups==priorLookups&&queued==priorQueued);
	puts("Pershing: two-toolbox recipe, v23 migration, current-save retention, independent high bits and idle cost passed");

	//v24 has exactly 32 entries; bit 32 must neither alias the bicycle nor reject a valid save
	W::OnWorldReset(false);makeRefs();fuel.clear();faults.clear();config=Config();
	NVSESerializationInterface v24;
	v24.WriteRecord32(kPershingCount);
	for(unsigned i=0;i<kPershingCount;++i){v24.WriteRecord32(loadPrefix|kVehicleIDs[i]);v24.WriteRecord8(kInitialized|kClaimed);}
	W::OnWorldReset(true);W::PrepareLoad();W::Load(&v24,24,v24.data.size());W::OnPostLoad(true);
	UInt32 alien=loadPrefix|kVehicleIDs[kAlien],alienParent=loadPrefix|kParentIDs[kAlien];
	priorWrites=writes;W::Update(config);
	assert(writes == priorWrites + kSeeded - kPershingCount && refs[alienParent].disabled && !refs[0x174383].disabled);
	assert(W::AlienRepairAvailable(alien)&&!W::AlienRecovered()&&!W::RecoverRestored(alien,true));
	assert(requirements[alien]==100&&W::RestorationCount(alien,parts[alien])==2);
	config.worldAlienCraft=false;W::Update(config);
	assert(!W::AlienRepairAvailable(alien)&&!W::FinishAlienRepair(alien)&&!refs[0x174383].disabled);
	config.worldAlienCraft=true;W::Update(config);assert(W::FinishAlienRepair(alien));W::Update(config);
	assert(W::AlienRecovered()&&!refs[alienParent].disabled&&refs[0x174383].disabled&&faults[alien].empty());
	assert(!W::FinishAlienRepair(alien)&&W::RecoverRestored(alien,false));
	NVSESerializationInterface alienSave;W::Save(&alienSave);
	assert(alienSave.version == kSaveVersion && alienSave.data.size() == kSaveLength && alienSave.data[8 + 5 * kAlien] == 7);
	config.worldPlacements=false;config.worldAlienCraft=false;refs[alien].position={10,20,30};
	W::OnWorldReset(true);
	W::PrepareLoad();
	W::Load(&alienSave, alienSave.version, alienSave.data.size());
	W::OnPostLoad(true);
	refs[0x174383].disabled=false;W::Update(config);
	assert(W::AlienRecovered()&&refs[0x174383].disabled&&!refs[alienParent].disabled&&refs[alien].position.x==10);
	priorLookups=lookups;priorQueued=queued;for(unsigned i=0;i<10000;++i)W::Update(config);
	assert(lookups==priorLookups&&queued==priorQueued);
	W::OnWorldReset(true);W::PrepareLoad();W::OnPostLoad(false);W::Update(config);assert(W::AlienRecovered());
	//duplicate the last row into the first, exercising a duplicate at index 32
	NVSESerializationInterface duplicate=alienSave;duplicate.cursor=0;
	for(unsigned j=0;j<5;++j)duplicate.data[4+j]=duplicate.data[4+5*kAlien+j];
	W::OnWorldReset(true);
	W::PrepareLoad();
	W::Load(&duplicate, duplicate.version, duplicate.data.size());
	W::OnPostLoad(true);
	priorQueued = queued;
	unsigned rebuilt1358 = writes + untouched();
	W::Update(config);
	assert(writes == rebuilt1358 && !W::AlienRecovered());
	{
		NVSESerializationInterface whole;
		W::Save(&whole);
		assert(whole.data.size() == kSaveLength);
	}
	W::OnWorldReset(false);makeRefs();fuel.clear();faults.clear();config=Config();
	W::Update(config);config.worldAlienCraft=false;W::Update(config);assert(!refs[0x174383].disabled&&refs[alienParent].disabled);
	puts("Alien recovery: v24 migration, 36-entry v27 saves, bit-32 duplicates, native UFO swap, single claim and load retention passed");

#include "TankCoversHarness.inl"
#include "QuarryCoveHarness.inl"

	W::OnWorldReset(false);
	makeRefs();
	fuel.clear();
	faults.clear();
	config = Config();
	owbComplete = false;
	volare.questFlags = 0;
	W::Update(config);
	UInt32 khanLab = loadPrefix | kVehicleIDs[kKhanLab];
	UInt32 khanLonghouse = loadPrefix | kVehicleIDs[kKhanLonghouse];
	UInt32 labParent = loadPrefix | kParentIDs[kKhanLab];
	UInt32 longhouseParent = loadPrefix | kParentIDs[kKhanLonghouse];
	assert(kVehicleIDs[kKhanLab] == 0xDC8 && kVehicleIDs[kKhanLonghouse] == 0xDCA);
	assert(kParentIDs[kKhanLab] == 0xDC9 && kParentIDs[kKhanLonghouse] == 0xDCB);
	assert(W::PlacedRefForBase(scramblerBase.refID) == khanLab);
	assert(!refs[labParent].disabled && !refs[longhouseParent].disabled);
	assert(!W::RepairRequirement(khanLab) && !W::RepairRequirement(khanLonghouse));
	assert(fuel[khanLab] == scramblerCapacity * .25f && fuel[khanLonghouse] == scramblerCapacity * .25f);
	priorWrites = writes;
	//the goodsprings bike's switch is not theirs
	config.worldMotorbike = false;
	W::Update(config);
	assert(!refs[labParent].disabled && !refs[longhouseParent].disabled && refs[loadPrefix | kParentIDs[kMotorbike]].disabled);
	config.worldMotorbike = true;
	priorWrites = writes;
	config.worldKhanScramblers = false;
	W::Update(config);
	assert(refs[labParent].disabled && refs[longhouseParent].disabled);
	config.worldKhanScramblers = true;
	W::Update(config);
	assert(!refs[labParent].disabled && !refs[longhouseParent].disabled);
	config.worldPlacements = false;
	W::Update(config);
	assert(refs[labParent].disabled && refs[longhouseParent].disabled);
	retained.insert(khanLab);
	W::Claim(khanLab);
	fuel[khanLab] = 9;
	refs[khanLab].position = {101, 202, 303};
	W::Update(config);
	assert(!refs[labParent].disabled && refs[longhouseParent].disabled);
	retained.insert(khanLonghouse);
	W::Claim(khanLonghouse);
	stored.insert(khanLonghouse);
	refs[khanLonghouse].disabled = true;
	fuel[khanLonghouse] = 11;
	refs[khanLonghouse].position = {404, 505, 606};
	faults[khanLonghouse] = "existing garage damage";
	for (bool enabled : {true, false, true, false}) {
		config.worldPlacements = enabled;
		config.worldKhanScramblers = enabled;
		W::Update(config);
		assert(!refs[labParent].disabled && refs[longhouseParent].disabled);
		assert(refs[khanLonghouse].disabled && stored.count(khanLonghouse));
		assert(retained.count(khanLab) && retained.count(khanLonghouse));
		assert(fuel[khanLab] == 9 && fuel[khanLonghouse] == 11);
		assert(refs[khanLab].position.x == 101 && refs[khanLonghouse].position.x == 404);
		assert(faults[khanLonghouse] == "existing garage damage" && writes == priorWrites);
	}
	NVSESerializationInterface khanSave;
	W::Save(&khanSave);
	assert(khanSave.version == kSaveVersion && khanSave.data.size() == kSaveLength);
	assert(khanSave.data[8 + 5 * kKhanLab] == (kInitialized | kClaimed | kFuelSeeded));
	assert(khanSave.data[8 + 5 * kKhanLonghouse] == (kInitialized | kClaimed | kFuelSeeded));
	W::OnWorldReset(true);
	W::PrepareLoad();
	W::Load(&khanSave, khanSave.version, khanSave.data.size());
	W::OnPostLoad(true);
	W::Update(config);
	assert(!refs[labParent].disabled && refs[longhouseParent].disabled && refs[khanLonghouse].disabled);
	assert(writes == priorWrites && fuel[khanLonghouse] == 11 && retained.count(khanLonghouse));
	stored.erase(khanLonghouse);
	config.worldKhanScramblers = true;
	W::Update(config);
	assert(!refs[longhouseParent].disabled && writes == priorWrites && fuel[khanLonghouse] == 11);

	W::OnWorldReset(false);
	makeRefs();
	fuel.clear();
	faults.clear();
	config = Config();
	config.worldKhanScramblers = false;
	NVSESerializationInterface v30;
	static_assert(kFireTruckCount == 45 && kKhanCount == kFireTruckCount + 2, "v30 has 45 existing references and the Khan update adds two");
	v30.WriteRecord32(kFireTruckCount);
	for (unsigned i = 0; i < kFireTruckCount; ++i) {
		UInt32 id = loadPrefix | kVehicleIDs[i];
		v30.WriteRecord32(id);
		v30.WriteRecord8(kInitialized | (i % 2 ? kClaimed : 0));
		fuel[id] = 100 + i;
		faults[id] = "existing vehicle damage";
		refs[id].position = {float(i), float(i + 1), float(i + 2)};
	}
	W::OnWorldReset(true);
	W::PrepareLoad();
	W::Load(&v30, 30, v30.data.size());
	W::OnPostLoad(true);
	NVSESerializationInterface migrated;
	W::Save(&migrated);
	assert(migrated.version == kSaveVersion && migrated.data.size() == kSaveLength);
	assert(std::equal(v30.data.begin() + 4, v30.data.end(), migrated.data.begin() + 4));
	assert(!migrated.data[8 + 5 * kKhanLab] && !migrated.data[8 + 5 * kKhanLonghouse]);
	priorWrites = writes;
	W::Update(config);
	assert(writes == priorWrites + seededFrom(kFireTruckCount) && refs[labParent].disabled && refs[longhouseParent].disabled);
	for (unsigned i = 0; i < kFireTruckCount; ++i) {
		UInt32 id = loadPrefix | kVehicleIDs[i];
		assert(fuel[id] == 100 + i && refs[id].position.x == i && faults[id] == "existing vehicle damage");
	}
	NVSESerializationInterface initialized;
	W::Save(&initialized);
	assert(std::equal(v30.data.begin() + 4, v30.data.end(), initialized.data.begin() + 4));
	assert(initialized.data[8 + 5 * kKhanLab] == (kInitialized | kFuelSeeded) && initialized.data[8 + 5 * kKhanLonghouse] == (kInitialized | kFuelSeeded));
	assert(fuel[khanLab] == scramblerCapacity * .25f && fuel[khanLonghouse] == scramblerCapacity * .25f);
	puts("Khan distribution: separate parents, own switch apart from the Goodsprings bike, master gate, claimed/stored preservation and exact 45-row v30 migration passed");

	NVSESerializationInterface v31 = initialized;
	//a v31 record ends with the scramblers
	v31.data.resize(4 + 5 * kKhanCount);
	v31.data[0] = kKhanCount;
	v31.data[8 + 5 * kKhanLab] = kInitialized;
	v31.data[8 + 5 * kKhanLonghouse] = kInitialized | kClaimed;
	fuel[khanLab] = fuel[khanLonghouse] = 0;
	stored.insert(khanLonghouse);
	retained.insert(khanLonghouse);
	W::OnWorldReset(true);
	W::PrepareLoad();
	W::Load(&v31, 31, v31.data.size());
	W::OnPostLoad(true);
	priorWrites = writes;
	scramblerCapacity = -1;
	W::Update(config);
	assert(writes == priorWrites);
	scramblerCapacity = 20;
	config.worldKhanScramblers = !config.worldKhanScramblers;
	W::Update(config);
	assert(writes == priorWrites + 2 && fuel[khanLab] == 5 && fuel[khanLonghouse] == 5);
	NVSESerializationInterface seeded;
	W::Save(&seeded);
	assert(seeded.data[8 + 5 * kKhanLab] == (kInitialized | kFuelSeeded));
	assert(seeded.data[8 + 5 * kKhanLonghouse] == (kInitialized | kClaimed | kFuelSeeded));
	fuel[khanLab] = fuel[khanLonghouse] = 0;
	W::OnWorldReset(true);
	W::PrepareLoad();
	W::Load(&seeded, seeded.version, seeded.data.size());
	W::OnPostLoad(true);
	config.worldKhanScramblers = true;
	W::Update(config);
	assert(writes == priorWrites + 2 && fuel[khanLab] == 0 && fuel[khanLonghouse] == 0);
	W::OnWorldReset(true);
	W::PrepareLoad();
	W::OnPostLoad(false);
	W::Update(config);
	assert(writes == priorWrites + 2 && fuel[khanLab] == 0 && fuel[khanLonghouse] == 0);
	v31.cursor = 0;
	fuel[khanLab] = 1;
	fuel[khanLonghouse] = 18;
	W::OnWorldReset(true);
	W::PrepareLoad();
	W::Load(&v31, 31, v31.data.size());
	W::OnPostLoad(true);
	W::Update(config);
	assert(writes == priorWrites + 2 && fuel[khanLab] == 1 && fuel[khanLonghouse] == 18);
	scramblerCapacity = 24;
	puts("Khan fuel: quarter-tank initialization, empty v31 migration including garage, nonempty preservation, missing-capacity retry and no refill after consumption/load passed");

	W::OnWorldReset(false);
	makeRefs();
	fuel.clear();
	faults.clear();
	retained.clear();
	stored.clear();
	config = Config();
	volare.questFlags = 0;
	owbComplete = false;
	UInt32 jet = loadPrefix | kVehicleIDs[kFighterJet];
	assert(kVehicleIDs[kFighterJet] == 0xDA3 && kParentIDs[kFighterJet] == kVehicleIDs[kFighterJet]);
	refs[jet].disabled = false;
	priorWrites = writes;
	W::Update(config);
	assert(!refs[jet].disabled && writes == priorWrites + fuelCount && !fuel.count(jet) && !W::RepairRequirement(jet));
	config.worldFighterJet = false;
	W::Update(config);
	assert(refs[jet].disabled && !refs[loadPrefix | kParentIDs[kB29 - 1]].disabled);
	config.worldFighterJet = true;
	W::Update(config);
	assert(!refs[jet].disabled);
	config.worldPlacements = false;
	W::Update(config);
	assert(refs[jet].disabled);
	W::Claim(jet);
	W::Update(config);
	config.worldFighterJet = false;
	W::Update(config);
	assert(!refs[jet].disabled && writes == priorWrites + fuelCount && !fuel.count(jet));
	NVSESerializationInterface jetSave;
	W::Save(&jetSave);
	assert(jetSave.version == kSaveVersion && jetSave.data.size() == kSaveLength);
	assert(jetSave.data[8 + 5 * kFighterJet] == (kInitialized | kClaimed));
	W::OnWorldReset(true);
	W::PrepareLoad();
	W::Load(&jetSave, jetSave.version, jetSave.data.size());
	W::OnPostLoad(true);
	W::Update(config);
	assert(!refs[jet].disabled && writes == priorWrites + fuelCount);

	//a v32 record ends with the scramblers: an untouched jet answers to its switch from then on, a flown one is kept
	for (bool flown : {false, true}) {
		W::OnWorldReset(false);
		makeRefs();
		fuel.clear();
		faults.clear();
		refs[jet].disabled = false;
		config = Config();
		config.worldFighterJet = false;
		NVSESerializationInterface v32;
		v32.WriteRecord32(kKhanCount);
		for (unsigned i = 0; i < kKhanCount; ++i) {
			v32.WriteRecord32(loadPrefix | kVehicleIDs[i]);
			v32.WriteRecord8(kInitialized);
			//the first row has no tank on record, so a rejected save would fill it again
			if (i) fuel[loadPrefix | kVehicleIDs[i]] = 30;
		}
		if (flown) fuel[jet] = 77;
		W::OnWorldReset(true);
		W::PrepareLoad();
		W::Load(&v32, 32, v32.data.size());
		W::OnPostLoad(true);
		priorWrites = writes;
		W::Update(config);
		assert(refs[jet].disabled == !flown && writes == priorWrites + seededFrom(kKhanCount) && (!flown || fuel[jet] == 77));
		NVSESerializationInterface after;
		W::Save(&after);
		assert(after.data.size() == kSaveLength && after.data[8] == kInitialized);
		assert(after.data[8 + 5 * kFighterJet] == (kInitialized | (flown ? kClaimed : 0)));
	}
	puts("Nellis jet: own switch and master gate, switched as its own reference, found reserve kept, claimed retention and 47-row v32 migration passed");

	W::OnWorldReset(false);
	makeRefs();
	fuel.clear();
	faults.clear();
	retained.clear();
	stored.clear();
	config = Config();
	UInt32 hovercraft = loadPrefix | kVehicleIDs[kHovercraft];
	assert(kVehicleIDs[kHovercraft] == 0xE4A && kParentIDs[kHovercraft] == kVehicleIDs[kHovercraft]);
	refs[hovercraft].disabled = false;
	priorWrites = writes;
	W::Update(config);
	assert(!refs[hovercraft].disabled && writes == priorWrites + fuelCount && !fuel.count(hovercraft) && !W::RepairRequirement(hovercraft));
	config.worldHovercraft = false;
	W::Update(config);
	assert(refs[hovercraft].disabled && !refs[jet].disabled);
	config.worldHovercraft = true;
	W::Update(config);
	assert(!refs[hovercraft].disabled);
	config.worldPlacements = false;
	W::Update(config);
	assert(refs[hovercraft].disabled);
	W::Claim(hovercraft);
	config.worldHovercraft = false;
	W::Update(config);
	assert(!refs[hovercraft].disabled && writes == priorWrites + fuelCount && !fuel.count(hovercraft));
	NVSESerializationInterface hovercraftSave;
	W::Save(&hovercraftSave);
	assert(hovercraftSave.version == kSaveVersion && hovercraftSave.data.size() == kSaveLength);
	assert(hovercraftSave.data[8 + 5 * kHovercraft] == (kInitialized | kClaimed));
	W::OnWorldReset(true);
	W::PrepareLoad();
	W::Load(&hovercraftSave, hovercraftSave.version, hovercraftSave.data.size());
	W::OnPostLoad(true);
	W::Update(config);
	assert(!refs[hovercraft].disabled && writes == priorWrites + fuelCount);

	//a v33 record ends with the jet: an untouched hovercraft answers to its switch from then on, a driven one is kept
	for (bool driven : {false, true}) {
		W::OnWorldReset(false);
		makeRefs();
		fuel.clear();
		faults.clear();
		refs[hovercraft].disabled = false;
		config = Config();
		config.worldHovercraft = false;
		NVSESerializationInterface v33;
		v33.WriteRecord32(kFighterJetCount);
		for (unsigned i = 0; i < kFighterJetCount; ++i) {
			v33.WriteRecord32(loadPrefix | kVehicleIDs[i]);
			v33.WriteRecord8(kInitialized);
			if (i) fuel[loadPrefix | kVehicleIDs[i]] = 30;
		}
		if (driven) fuel[hovercraft] = 12;
		W::OnWorldReset(true);
		W::PrepareLoad();
		W::Load(&v33, 33, v33.data.size());
		W::OnPostLoad(true);
		priorWrites = writes;
		W::Update(config);
		assert(refs[hovercraft].disabled == !driven && writes == priorWrites + seededFrom(kFighterJetCount) && (!driven || fuel[hovercraft] == 12));
		NVSESerializationInterface after;
		W::Save(&after);
		assert(after.data.size() == kSaveLength && after.data[8] == kInitialized);
		assert(after.data[8 + 5 * kHovercraft] == (kInitialized | (driven ? kClaimed : 0)));
	}
	puts("Fisherman's Pride hovercraft: own switch and master gate, switched as its own reference, found reserve kept, claimed retention and 48-row v33 migration passed");

	W::OnWorldReset(false);
	makeRefs();
	fuel.clear();
	faults.clear();
	retained.clear();
	stored.clear();
	config = Config();
	UInt32 tandem = loadPrefix | kVehicleIDs[kTandem188];
	assert(kVehicleIDs[kTandem188] == 0xE4E && kParentIDs[kTandem188] == kVehicleIDs[kTandem188]);
	refs[tandem].disabled = false;
	priorWrites = writes;
	W::Update(config);
	assert(!refs[tandem].disabled && writes == priorWrites + fuelCount && fuel.count(tandem) && fuel[tandem] == 0 && !W::RepairRequirement(tandem));
	config.worldTandem188 = false;
	W::Update(config);
	assert(refs[tandem].disabled && !refs[hovercraft].disabled);
	config.worldTandem188 = true;
	W::Update(config);
	assert(!refs[tandem].disabled);
	config.worldPlacements = false;
	W::Update(config);
	assert(refs[tandem].disabled);
	W::Claim(tandem);
	config.worldTandem188 = false;
	W::Update(config);
	assert(!refs[tandem].disabled && writes == priorWrites + fuelCount);
	NVSESerializationInterface tandemSave;
	W::Save(&tandemSave);
	assert(tandemSave.version == kSaveVersion && tandemSave.data.size() == kSaveLength);
	assert(tandemSave.data[8 + 5 * kTandem188] == (kInitialized | kClaimed));
	W::OnWorldReset(true);
	W::PrepareLoad();
	W::Load(&tandemSave, tandemSave.version, tandemSave.data.size());
	W::OnPostLoad(true);
	W::Update(config);
	assert(!refs[tandem].disabled && writes == priorWrites + fuelCount);

	//a v34 record ends with the hovercraft: an untouched tandem answers to its switch from then on, a ridden one is kept
	for (bool ridden : {false, true}) {
		W::OnWorldReset(false);
		makeRefs();
		fuel.clear();
		faults.clear();
		refs[tandem].disabled = false;
		config = Config();
		config.worldTandem188 = false;
		NVSESerializationInterface v34;
		v34.WriteRecord32(kHovercraftCount);
		for (unsigned i = 0; i < kHovercraftCount; ++i) {
			v34.WriteRecord32(loadPrefix | kVehicleIDs[i]);
			v34.WriteRecord8(kInitialized);
			if (i) fuel[loadPrefix | kVehicleIDs[i]] = 30;
		}
		if (ridden) fuel[tandem] = 0;
		W::OnWorldReset(true);
		W::PrepareLoad();
		W::Load(&v34, 34, v34.data.size());
		W::OnPostLoad(true);
		priorWrites = writes;
		W::Update(config);
		assert(refs[tandem].disabled == !ridden && writes == priorWrites + seededFrom(kHovercraftCount) - (ridden ? 1 : 0) && fuel[tandem] == 0);
		NVSESerializationInterface after;
		W::Save(&after);
		assert(after.data.size() == kSaveLength && after.data[8] == kInitialized);
		assert(after.data[8 + 5 * kTandem188] == (kInitialized | (ridden ? kClaimed : 0)));
	}
	puts("188 tandem: own switch and master gate, switched as its own reference, tank seeded empty as the other bicycles, claimed retention and 49-row v34 migration passed");

	W::OnWorldReset(false);
	makeRefs();
	fuel.clear();
	faults.clear();
	config = Config();
	config.worldPlacements = false;
	UInt32 flea = loadPrefix | kVehicleIDs[kFusionFlea];
	assert(kVehicleIDs[kFusionFlea] == 0xE1A && kParentIDs[kFusionFlea] == kVehicleIDs[kFusionFlea]);
	refs[flea].disabled = false;
	NVSESerializationInterface v35;
	v35.WriteRecord32(kTandemCount);
	for (unsigned i = 0; i < kTandemCount; ++i) {
		v35.WriteRecord32(loadPrefix | kVehicleIDs[i]);
		if (SeedsFuel(i)) fuel[loadPrefix | kVehicleIDs[i]] = 30;
		v35.WriteRecord8(i == kTandem188 ? kInitialized | kClaimed : kInitialized);
	}
	W::OnWorldReset(true);
	W::PrepareLoad();
	W::Load(&v35, 35, v35.data.size());
	W::OnPostLoad(true);
	priorWrites = writes;
	W::Update(config);
	assert(!refs[tandem].disabled && refs[flea].disabled && writes == priorWrites + 1);
	assert(fuel.count(flea) && fuel[flea] == 0 && W::RepairRequirement(flea) == 40 && !parts.count(flea));
	assert(!W::RepairRequirement(loadPrefix | 0x030F06));
	config.worldPlacements = true;
	W::Update(config);
	assert(!refs[flea].disabled);
	faults.erase(flea);
	fuel[flea] = 17;
	W::Claim(flea);
	config.worldPlacements = false;
	W::Update(config);
	NVSESerializationInterface fleaSave;
	W::Save(&fleaSave);
	assert(fleaSave.data[8 + 5 * kFusionFlea] == (kInitialized | kClaimed));
	W::OnWorldReset(true);
	W::PrepareLoad();
	W::Load(&fleaSave, fleaSave.version, fleaSave.data.size());
	W::OnPostLoad(true);
	W::Update(config);
	assert(!refs[flea].disabled && fuel[flea] == 17 && !W::RepairRequirement(flea) && writes == priorWrites + 1);
	puts("REPCONN Flea: v35 migration, master setting, skill-only repair, fuel and claimed retention passed");

	W::OnWorldReset(false);
	makeRefs();
	fuel.clear();
	faults.clear();
	config = Config();
	volare.questFlags = TESQuest::kFlag_Completed;
	owbComplete = false;
	giftsSucceed = true;
	gifts = 0;
	wrecked.insert(bomber);
	W::Update(config);
	assert(gifts == 0 && !notices.count(VehicleAwards::B29));
	wrecked.erase(bomber);
	config.worldBicycle = false;
	W::Update(config);
	assert(gifts == 1 && retained.count(bomber) && notices[VehicleAwards::B29] == 1);
	config.worldPlacements = false;
	W::Update(config);
	assert(gifts == 1 && !refs[bomberParent].disabled && retained.count(bomber));
	stored.insert(bomber);
	refs[bomberParent].disabled = true;
	refs[bomber].disabled = true;
	unsigned priorNotices = notices[VehicleAwards::B29];
	config.worldBicycle = true;
	W::Update(config);
	assert(gifts == 1 && notices[VehicleAwards::B29] == priorNotices && refs[bomberParent].disabled && refs[bomber].disabled);
	giftsSucceed = false;
	puts("World rewards: successful ownership/notification, destroyed rejection and stored-parent protection passed");

	W::OnWorldReset(false);
	makeRefs();
	fuel.clear();
	faults.clear();
	config = Config();
	config.worldFusionFlea = false;
	W::Update(config);
	assert(refs[flea].disabled);
	config.worldFusionFlea = true;
	W::Update(config);
	assert(!refs[flea].disabled);
	config.worldPlacements = false;
	config.worldMountsOnly = true;
	W::Update(config);
	assert(refs[flea].disabled);
	for (auto& entry : creatures) assert(!entry.second.disabled);
	for (unsigned id : {0xE79, 0xE7B, 0xE7C, 0xE7E, 0xE7F}) assert(refs.at(loadPrefix | id).disabled);
	config.worldMountsOnly = false;
	W::Update(config);
	for (auto& entry : creatures) assert(entry.second.disabled);
	NVSESerializationInterface switchSave;
	W::Save(&switchSave);
	assert(switchSave.version == kSaveVersion && switchSave.data.size() == kSaveLength);
	W::OnWorldReset(true);
	W::PrepareLoad();
	W::Load(&switchSave, switchSave.version, switchSave.data.size());
	W::OnPostLoad(true);
	W::OnWorldReset(true);
	W::PrepareLoad();
	W::OnPostLoad(false);
	config.worldPlacements = true;
	W::Update(config);
	for (auto& entry : creatures) assert(!entry.second.disabled);
	for (unsigned id : {0xE79, 0xE7B, 0xE7C, 0xE7E, 0xE7F, 0xE1A}) assert(!refs.at(loadPrefix | id).disabled);

	auto loadSwitches = [&](NVSESerializationInterface record, unsigned version) {
		record.cursor = 0;
		W::OnWorldReset(true);
		W::PrepareLoad();
		W::Load(&record, version, record.data.size());
		W::OnPostLoad(true);
		W::Update(config);
	};
	auto oldSwitches = switchSave;
	oldSwitches.data.resize(kSaveLength - 4);
	refs.at(loadPrefix | 0xE79).disabled = true;
	loadSwitches(oldSwitches, 36);
	assert(refs.at(loadPrefix | 0xE79).disabled && W::RepairRequirement(flea) == 40);
	auto corruptSwitches = switchSave;
	corruptSwitches.data.back() |= 128;
	refs.at(flea).disabled = true;
	auto& usedPack = refs.at(loadPrefix | 0xE7E);
	usedPack.disabled = usedPack.taken = true;
	loadSwitches(corruptSwitches, 37);
	assert(!refs.at(flea).disabled && usedPack.disabled);
	usedPack.disabled = usedPack.taken = false;
	assert(!refs.at(loadPrefix | 0xE79).disabled);
	for (bool callback : {true, false}) for (bool consumed : {false, true}) {
		config.worldPlacements = config.worldMountsOnly = false;
		W::Update(config);
		assert(refs.at(loadPrefix | 0xE79).disabled && refs.at(flea).disabled);
		for (auto& entry : creatures) assert(entry.second.disabled);
		usedPack.taken = consumed;
		W::OnWorldReset(true);
		if (callback) W::PrepareLoad();
		W::OnPostLoad(true);
		config.worldPlacements = true;
		W::Update(config);
		for (auto& entry : creatures) assert(!entry.second.disabled);
		assert(!refs.at(flea).disabled && usedPack.disabled == consumed);
		for (unsigned id : {0xE79, 0xE7B, 0xE7C, 0xE7F}) assert(!refs.at(loadPrefix | id).disabled);
		usedPack.disabled = usedPack.taken = false;
	}
	refs.at(flea).disabled = true;
	retained.insert(flea);
	loadSwitches(corruptSwitches, 37);
	assert(refs.at(flea).disabled);
	retained.erase(flea);
	faults.erase(flea);
	fuel[flea] = 17;
	loadSwitches(corruptSwitches, 37);
	assert(refs.at(flea).disabled && fuel[flea] == 17 && !W::RepairRequirement(flea));

	W::OnWorldReset(false);
	makeRefs();
	fuel.clear();
	faults.clear();
	refs.at(loadPrefix | 0xE79).disabled = true;
	refs.at(loadPrefix | 0xE7B).taken = true;
	refs.at(loadPrefix | 0xE7C).deleted = true;
	refs.at(loadPrefix | 0xE7E).baseForm = &bases.at(0xE77);
	refs.at(loadPrefix | 0xE7F).typeID = kFormType_Creature;
	refs.at(flea).disabled = true;
	creatures.at(loadPrefix | 0xE86).dead = true;
	retained.insert(loadPrefix | 0xE87);
	stabled.insert(loadPrefix | 0xE88);
	busyVehicle = loadPrefix | 0xE89;
	config.worldPlacements = false;
	W::Update(config);
	for (auto& entry : creatures) assert(!entry.second.disabled);
	for (unsigned id : {0xE7B, 0xE7C, 0xE7E, 0xE7F}) assert(!refs.at(loadPrefix | id).disabled);
	config.worldPlacements = true;
	W::Update(config);
	assert(refs.at(loadPrefix | 0xE79).disabled && refs.at(flea).disabled);
	busyVehicle = 0;
	stabled.clear();
	retained.clear();
	config.worldPlacements = false;
	W::Update(config);
	for (auto& entry : creatures) assert(!entry.second.disabled);

	W::OnWorldReset(false);
	makeRefs();
	fuel.clear();
	faults.clear();
	W::Claim(loadPrefix | 0xE86);
	owned.insert(loadPrefix | 0xE87);
	led.insert(loadPrefix | 0xE88);
	tied.insert(loadPrefix | 0xE89);
	W::Update(config);
	for (auto& entry : creatures) assert(!entry.second.disabled);
	puts("Loose placement identity, ownership, mounts-only, other disables, Flea switch and DWPL v36/v37 rollback passed");

	W::OnWorldReset(false);
	makeRefs();
	fuel.clear();
	faults.clear();
	config = Config();
	giftsSucceed = owbComplete = true;
	volare.questFlags = TESQuest::kFlag_Completed;
	W::Update(config);
	assert(W::FinishAlienRepair(alien));
	W::Update(config);
	assert(retained.count(bomber) && retained.count(alien) && retained.count(loadPrefix | kVehicleIDs[kHoverBike]));
	const unsigned crushed[] = {kB29, kAlien, kHoverBike, kKhanLab, kFighterJet, kHovercraft, kTandem188, kFusionFlea};
	for (unsigned index : crushed) W::Claim(loadPrefix | kVehicleIDs[index]);
	NVSESerializationInterface beforePress;
	W::Save(&beforePress);
	for (unsigned index : crushed) {
		UInt32 id = loadPrefix | kVehicleIDs[index];
		refs[id].disabled = true;
		retained.erase(id);
		fuel.erase(id);
		faults.erase(id);
		W::Scrap(id);
	}
	unsigned oldGifts = gifts, oldMoves = owbMoves;
	auto oldNotices = notices;
	auto checkScrap = [&]() {
		for (unsigned index : crushed) {
			UInt32 id = loadPrefix | kVehicleIDs[index];
			assert(refs[id].disabled && refs[loadPrefix | kParentIDs[index]].disabled);
			assert(!retained.count(id) && !fuel.count(id));
		}
		assert(W::PlacedRefForBase(scramblerBase.refID) == (loadPrefix | kVehicleIDs[kKhanLonghouse]));
		assert(gifts == oldGifts && notices == oldNotices && owbMoves == oldMoves);
		assert(W::AlienRecovered() && refs[AlienRecovery::kShip].disabled);
	};
	W::Update(config);
	checkScrap();
	NVSESerializationInterface afterPress;
	W::Save(&afterPress);
	assert(afterPress.version == kSaveVersion && afterPress.data.size() == kSaveLength);
	for (unsigned index : crushed) {
		auto state = afterPress.data[8 + 5 * index];
		assert(Valid(state) && (state & kScrapped) && !Enabled(state, true, true));
		refs[loadPrefix | kVehicleIDs[index]].disabled = false;
		refs[loadPrefix | kParentIDs[index]].disabled = false;
	}
	loadSwitches(afterPress, afterPress.version);
	checkScrap();
	for (bool enabled : {false, true}) {
		config.worldPlacements = enabled;
		W::Update(config);
		checkScrap();
	}
	W::OnWorldReset(true);
	W::PrepareLoad();
	W::Load(&beforePress, beforePress.version, beforePress.data.size());
	W::OnPostLoad(false);
	W::Update(config);
	checkScrap();
	assert(!Valid(kScrapped) && !Valid(kScrapped | kInitialized) && !Valid(kScrapped | kClaimed));
	loadSwitches(beforePress, 37);
	assert(!refs[tandem].disabled && !refs[bomberParent].disabled && retained.count(bomber) && retained.count(alien));
	loadSwitches(afterPress, 37);
	assert(!refs[tandem].disabled);
	puts("Scrapped placements stay disabled through settings, saves and failed loads, with legacy claims preserved");

	W::OnWorldReset(false);
	makeRefs();
	fuel.clear();
	faults.clear();
	config = Config();
	W::Update(config);
	deferred = true;
	for (unsigned i = 0; i < kCount; ++i) {
		bool inverse = std::any_of(std::begin(replacements), std::end(replacements), [i](auto link) {
			return link.parent == kParentIDs[i] && link.vehicle == kVehicleIDs[i];
		});
		assert(ReplacesScenery(i) == inverse);
	}
	for (auto link : replacements) {
		if (!refs.count(loadPrefix | link.parent)) continue;
		refs.at(loadPrefix | link.parent).disabled = false;
		auto& scenery = refs[link.scenery];
		scenery.refID = link.scenery;
		scenery.extraDataList.link = &refs.at(loadPrefix | link.parent);
		UInt32 id = loadPrefix | link.vehicle;
		refs.at(id).disabled = true;
		W::Scrap(id);
	}
	auto checkSwaps = [&]() {
		Drain();
		for (auto link : replacements) {
			if (!refs.count(loadPrefix | link.parent)) continue;
			assert(refs.at(link.scenery).disabled);
			assert(!refs.at(loadPrefix | link.parent).disabled);
			assert(refs.at(loadPrefix | link.vehicle).disabled);
		}
	};
	W::Update(config);
	checkSwaps();
	NVSESerializationInterface swaps;
	W::Save(&swaps);
	for (bool pending : {false, true}) {
		for (auto link : replacements) {
			if (!refs.count(loadPrefix | link.parent)) continue;
			auto& parent = refs.at(loadPrefix | link.parent);
			parent.disabled = true;
			refs.at(link.scenery).disabled = false;
			if (pending) Queue(0x5AA580, &parent);
		}
		loadSwitches(swaps, swaps.version);
		checkSwaps();
	}
	for (bool enabled : {false, true}) {
		config.worldPlacements = enabled;
		W::Update(config);
		checkSwaps();
	}
	auto& wreck = refs.at(kCrashWreck);
	wreck.extraDataList.link = nullptr;
	wreck.disabled = false;
	W::UpdateRecovery(.1f);
	checkSwaps();
	puts("Scrapped replacements keep inverse scenery hidden through native queue order, reload and settings changes");
}
