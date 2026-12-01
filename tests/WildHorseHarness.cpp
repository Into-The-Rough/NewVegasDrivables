#include "../drivables/WildHorsePolicy.h"
#include "../drivables/WildHorseSave.h"
#include "../drivables/HorseOwnershipPolicy.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <limits>
#include <vector>

using namespace WildHorsePolicy;
struct Stream {
	std::vector<unsigned char> data;
	unsigned at = 0, remove = 0;
	bool reorder = false, alias = false;
	void Write32(unsigned value) { for (unsigned i = 0; i < 4; ++i) data.push_back((value >> (i*8)) & 255); }
	void Write8(unsigned value) { data.push_back(value); }
	void WriteFloat(float value) { unsigned bits; memcpy(&bits, &value, 4); Write32(bits); }
	unsigned Read8() { assert(at < data.size()); return data[at++]; }
	unsigned Read32() { unsigned n = 0; for (unsigned i = 0; i < 4; ++i) n |= Read8() << (i*8); return n; }
	bool ReadFloat(float& value) { if (at + 4 > data.size()) return false; unsigned bits = Read32(); memcpy(&value, &bits, 4); return true; }
	bool Resolve(unsigned id, unsigned& resolved) {
		resolved = alias && id != 0x01000CF3 ? 0xFF123456
			: reorder && (id >> 24) == 1 ? 0x2B000000 | (id & 0xFFFFFF) : id;
		return id != remove;
	}
};

//the record versions 1 and 2 wrote: three living herds of four and the fixed white horse
static void WriteLegacy(Stream& stream, const State& state)
{
	stream.Write32(state.seed);
	for (unsigned h = 0; h < kLivingHerds; ++h) {
		stream.Write8(state.count[h]);
		stream.WriteFloat(state.awaySince[h]);
	}
	for (unsigned i = 0; i <= First(kLivingHerds); ++i) {
		const auto& horse = state.horses[i < First(kLivingHerds) ? i : kPreviousHorse];
		stream.Write32(horse.ref);
		stream.Write8(horse.profile);
		stream.Write8(horse.coat);
		stream.Write8(horse.phase);
	}
}

//what a load of that record leaves: the saved herds, and the ghoul herds rolled fresh from the saved seed
static State Migrated(State state)
{
	for (unsigned i = First(kLivingHerds); i < kHerdSlots; ++i) state.horses[i] = {};
	for (unsigned h = kLivingHerds; h < kHerds; ++h) Populate(state, h, 0);
	return state;
}

static void Demote(State& state)
{
	for (unsigned i = 0; i < kCount; ++i) {
		auto& horse = state.horses[i];
		if (horse.profile != kRareProfile) continue;
		if (Ghoul(Herd(i))) {
			horse.profile = kGhoulProfile;
			horse.coat = 6;
		} else horse.profile = 1;
	}
}

int main()
{
	static_assert(kHerdSlots == 16 && kPreviousHorse == 16 && kCount == 17 && kVeteranSlot == 8);
	static_assert(Herd(0) == 0 && Herd(3) == 0 && Herd(4) == 1 && Herd(11) == 2 && Herd(12) == 3 && Herd(13) == 3
		&& Herd(14) == 4 && Herd(15) == 4 && Herd(kPreviousHorse) == kHerds);
	static_assert(!Ghoul(2) && Ghoul(3) && Ghoul(4) && !Ghoul(Herd(kPreviousHorse)));
	static_assert(WildHorseSave::Bytes(kLivingHerds) == 110 && WildHorseSave::kBytes == 148);
	bool counts[kHerds][4]{}, profiles[std::size(kProfiles)]{}, coats[2][kCoatCount]{}, rareCoats[2][kCoatCount]{}, rareHerds[kHerds]{};
	for (unsigned seed = 1; seed <= 10000; ++seed) {
		State state;
		Initialize(state, seed, 10);
		assert(Valid(state));
		for (unsigned h = 0; h < kHerds; ++h) counts[h][state.count[h] - 1] = true;
		for (unsigned i = 0; i < kCount; ++i) {
			const auto& horse = state.horses[i];
			if (horse.phase == Unused) continue;
			bool ghoul = Ghoul(Herd(i));
			profiles[horse.profile] = true;
			coats[ghoul][horse.coat] = true;
			auto traits = Traits(horse.profile);
			assert(HorseExperiencePolicy::Valid(traits) && traits.bond == 0);
			assert(i != kPreviousHorse);
			assert(ghoul == (horse.coat >= 6));
			assert((horse.profile == kGhoulProfile) == (ghoul && horse.coat != kRareGhoulCoat));
			if (horse.profile == kRareProfile) {
				rareCoats[ghoul][horse.coat] = true;
				rareHerds[Herd(i)] = true;
			}
		}
		assert(state.horses[0].profile == 0);
		assert(state.horses[8].profile >= 4 && state.horses[8].profile <= 6);
	}
	for (unsigned h = 0; h < kHerds; ++h)
		for (unsigned n = 1; n <= 4; ++n) assert(counts[h][n - 1] == (n >= kHerdLeast[h] && n <= kHerdSize[h]));
	assert(kHerdLeast[0] == 2 && kHerdSize[0] == 4 && kHerdLeast[3] == 1 && kHerdSize[3] == 2);
	for (bool seen : profiles) assert(seen);
	for (unsigned coat = 0; coat < kCoatCount; ++coat) {
		assert(coats[0][coat] == (kCoatShare[0][coat] != 0));
		assert(rareCoats[0][coat] == (kCoatShare[0][coat] != 0));
		assert(coats[1][coat] == (kCoatShare[1][coat] != 0 || coat == kRareGhoulCoat));
		assert(rareCoats[1][coat] == (coat == kRareGhoulCoat));
		assert(!(kCoatShare[0][coat] && kCoatShare[1][coat]) && !kCoatShare[1][kRareGhoulCoat]);
	}
	for (bool seen : rareHerds) assert(seen);
	unsigned rareRolls = 0, ghoulRareRolls = 0, ghoulBesideLivingRare = 0;
	for (unsigned seed = 1; seed <= 100000; ++seed) {
		State trial; trial.seed = seed;
		auto horse = Fresh(1, trial);
		if (horse.profile == kRareProfile) ++rareRolls;
		trial.horses[1] = { 0, kRareProfile, 0, Pending };
		assert(Fresh(5, trial).profile != kRareProfile);
		trial.horses[1] = { 1, kRareProfile, 0, Wild };
		assert(Fresh(5, trial).profile != kRareProfile);
		assert(HasWildRare(trial) && !HasWildRare(trial, true));
		//a living rare horse does not stand in the dark horse's way
		if (Fresh(12, trial).profile == kRareProfile) ++ghoulBesideLivingRare;
		trial.horses[1].phase = Tamed; assert(!HasWildRare(trial));
		trial.horses[1].phase = Dead; assert(!HasWildRare(trial));
		State ghoul;
		ghoul.seed = seed;
		horse = Fresh(14, ghoul);
		if (horse.profile == kRareProfile) {
			++ghoulRareRolls;
			assert(horse.coat == kRareGhoulCoat);
		} else assert(horse.profile == kGhoulProfile && kCoatShare[1][horse.coat]);
		ghoul.horses[14] = {0, kRareProfile, kRareGhoulCoat, Pending};
		assert(Fresh(12, ghoul).profile == kGhoulProfile && Fresh(15, ghoul).profile == kGhoulProfile);
		assert(HasWildRare(ghoul, true) && !HasWildRare(ghoul));
		ghoul.horses[14] = {1, kRareProfile, kRareGhoulCoat, Tamed};
		assert(!HasWildRare(ghoul, true));
	}
	assert(rareRolls > 4500 && rareRolls < 5500);
	assert(ghoulRareRolls > 4500 && ghoulRareRolls < 5500);
	assert(ghoulBesideLivingRare > 4500 && ghoulBesideLivingRare < 5500);
	Horse named { 42, kRareProfile, 0, Wild };
	assert(!strcmp(Name(named, false), "Rare Wild Bay Horse"));
	assert(!strcmp(Name(named, true), "Rare Bay Horse"));
	for (unsigned coat = 0; coat < kCoatCount; ++coat) {
		named.coat = coat;
		assert(!strncmp(Name(named, false), "Rare Wild ", 10));
		assert(!strncmp(Name(named, true), "Rare ", 5));
		assert(strlen(Name(named, true)) < 32);
	}
	named.coat = kRareGhoulCoat;
	assert(!strcmp(Name(named, false), "Rare Wild Ghoul Horse") && !strcmp(Name(named, true), "Rare Ghoul Horse"));
	named.profile = 0;
	named.coat = kWhiteCoat;
	assert(!Name(named, false) && !strcmp(Name(named, true), "White Horse"));
	named.coat = kCoatCount - 1;
	assert(!Name(named, false) && !strcmp(Name(named, true), "Ghoul Horse"));
	named.profile = kGhoulProfile;
	assert(!Name(named, false) && !strcmp(Name(named, true), "Ghoul Horse"));
	//a ghoul horse is a little slower than an all-rounder and steadier, the dark one is not slowed
	auto survivor = Traits(kGhoulProfile), allRounder = Traits(0), rare = Traits(kRareProfile);
	assert(survivor.speed == 2 && survivor.endurance == 3 && survivor.nerve == 5);
	assert(HorseExperiencePolicy::Speed(survivor) < HorseExperiencePolicy::Speed(allRounder));
	assert(HorseExperiencePolicy::Speed(survivor) > .94f && HorseExperiencePolicy::Speed(rare) > HorseExperiencePolicy::Speed(allRounder));
	assert(kProfiles[kGhoulProfile].survival == 50 && !strcmp(kProfiles[kGhoulProfile].name, "Survivor"));
	for (unsigned p = 0; p < std::size(kProfiles); ++p) {
		Horse horse { 42, (unsigned char)p, 0, Wild };
		unsigned gate = kProfiles[p].survival;
		assert(CanTame(horse, float(gate)));
		assert(CanTame(horse, gate + .25f));
		if (gate) assert(!CanTame(horse, gate - .01f));
		else assert(CanTame(horse, -20));
		assert(!CanTame(horse, std::numeric_limits<float>::quiet_NaN()));
		horse.phase = Dead; assert(!CanTame(horse, 100));
		horse.phase = Tamed; assert(!CanTame(horse, 100));
	}
	State state;
	Initialize(state, 7, 10);
	unsigned id = 0xFF001000;
	for (auto& horse : state.horses) if (horse.phase == Pending) { horse.ref = id++; horse.phase = Wild; }
	state.horses[0].phase = Dead;
	state.horses[4].phase = Tamed;
	state.horses[12].phase = Dead;
	state.horses[14].phase = Tamed;
	state.horses[kPreviousHorse] = { 0x01000CF3, kRareProfile, 5, Dead };
	assert(!Due(state, 0, 12.999f) && Due(state, 0, 13));
	assert(Due(state, 4, 13));
	assert(!Due(state, 12, 12.999f) && Due(state, 12, 13) && Due(state, 14, 13));
	assert(!Due(state, kPreviousHorse, 10000));
	assert(!Due(state, 1, 10000));
	Visit(state, 0, 12, true);
	assert(!Due(state, 0, 13) && Due(state, 0, 15));
	assert(Due(state, 12, 13) && Due(state, 14, 13));
	Visit(state, 3, 12, true);
	assert(!Due(state, 12, 13) && Due(state, 12, 15) && Due(state, 14, 13));
	Visit(state, 0, 9, false);
	assert(!Due(state, 0, 11.99f));
	Stream stream;
	WildHorseSave::Write(stream, state);
	assert(stream.data.size() == WildHorseSave::kBytes);
	State restored;
	stream.reorder = true;
	assert(WildHorseSave::Read(stream, WildHorseSave::kVersion, stream.data.size(), 0x2B000CF3, restored));
	assert(restored.horses[kPreviousHorse].phase == Dead && restored.horses[kPreviousHorse].ref == 0x2B000CF3);
	assert(restored.horses[4].phase == Tamed && restored.horses[4].ref == state.horses[4].ref);
	assert(restored.horses[14].phase == Tamed && restored.horses[14].ref == state.horses[14].ref);
	for (unsigned i = 0; i < kCount; ++i)
		assert(restored.horses[i].profile == state.horses[i].profile && restored.horses[i].coat == state.horses[i].coat);
	assert(restored.seed == state.seed && restored.awaySince == state.awaySince && restored.count == state.count);
	stream.at = 0; stream.remove = 0x01000CF3;
	assert(WildHorseSave::Read(stream, WildHorseSave::kVersion, stream.data.size(), 0x2B000CF3, restored));
	assert(restored.horses[kPreviousHorse].phase == Dead && !restored.horses[kPreviousHorse].ref);
	assert(!Due(restored, kPreviousHorse, 10000));
	stream.at = 0; stream.remove = state.horses[1].ref;
	assert(WildHorseSave::Read(stream, WildHorseSave::kVersion, stream.data.size(), 0x2B000CF3, restored));
	assert(restored.horses[1].phase == Dead && !restored.horses[1].ref);
	const auto previousSeed = restored.seed;
	stream.at = 0; stream.alias = true;
	assert(!WildHorseSave::Read(stream, WildHorseSave::kVersion, stream.data.size(), 0x2B000CF3, restored));
	assert(restored.seed == previousSeed);
	assert(!WildHorseSave::Read(stream, WildHorseSave::kVersion + 1, stream.data.size(), 0x2B000CF3, restored));
	assert(!WildHorseSave::Read(stream, WildHorseSave::kVersion, stream.data.size()-1, 0x2B000CF3, restored));
	//a record of this version is never read at an older version's length, nor an older one at this length
	stream.at = 0;
	assert(!WildHorseSave::Read(stream, 2, stream.data.size(), 0x2B000CF3, restored));
	stream.at = 0;
	assert(!WildHorseSave::Read(stream, WildHorseSave::kVersion, WildHorseSave::Bytes(kLivingHerds), 0x2B000CF3, restored));
	stream.at = 0; stream.alias = false; stream.data[4] = 20;
	assert(!WildHorseSave::Read(stream, WildHorseSave::kVersion, stream.data.size(), 0x2B000CF3, restored));
	HorseOwnershipPolicy::State owned;
	owned.RecordOwned(0xFF123456); owned.SetExperience(0xFF123456, Traits(6));
	owned.RegisterStable(0xFF123456, 0, HorseOwnershipPolicy::kOwned);
	assert(owned.SetBondForDebug(0xFF123456, 50));
	state.horses[4] = Fresh(4, state);
	assert(owned.Find(0xFF123456)->experience.bond == 5000);
	assert(owned.Find(0xFF123456)->experience.nerve == 5);
	State duplicate;
	Initialize(duplicate, 5, 10);
	Demote(duplicate);
	assert(Valid(duplicate));
	duplicate.horses[1] = { 0, kRareProfile, 0, Pending };
	duplicate.horses[5] = { 0, kRareProfile, 2, Pending };
	assert(!Valid(duplicate));
	duplicate.horses[1] = { 42, kRareProfile, 0, Tamed };
	assert(Valid(duplicate));
	duplicate.horses[1].phase = Dead; assert(Valid(duplicate));
	duplicate.horses[0].profile = kRareProfile; assert(!Valid(duplicate));

	State herds;
	Initialize(herds, 5, 10);
	Demote(herds);
	herds.count[3] = herds.count[4] = 2;
	herds.horses[12] = {0, kGhoulProfile, 6, Pending};
	herds.horses[13] = {0, kGhoulProfile, 8, Pending};
	herds.horses[14] = {0, kGhoulProfile, 6, Pending};
	herds.horses[15] = {0, kGhoulProfile, 8, Pending};
	assert(Valid(herds));
	//a living rare horse and the dark horse stand wild together, two dark horses do not
	herds.horses[5] = {0, kRareProfile, 2, Pending};
	herds.horses[12] = {0, kRareProfile, kRareGhoulCoat, Pending};
	assert(Valid(herds));
	herds.horses[15] = {0, kRareProfile, kRareGhoulCoat, Pending};
	assert(!Valid(herds));
	herds.horses[15] = {0, kGhoulProfile, 8, Pending};
	State wrong = herds;
	wrong.horses[13].coat = kRareGhoulCoat;
	assert(!Valid(wrong));
	wrong = herds;
	wrong.horses[13].coat = 2;
	assert(!Valid(wrong));
	wrong = herds;
	wrong.horses[13].profile = 3;
	assert(!Valid(wrong));
	wrong = herds;
	wrong.horses[12].coat = 6;
	assert(!Valid(wrong));
	wrong = herds;
	wrong.horses[9].profile = kGhoulProfile;
	assert(!Valid(wrong));
	wrong = herds;
	wrong.count[3] = 0;
	wrong.horses[12] = wrong.horses[13] = {};
	assert(!Valid(wrong));
	wrong = herds;
	wrong.count[3] = 3;
	assert(!Valid(wrong));
	wrong = herds;
	wrong.count[4] = 1;
	assert(!Valid(wrong));
	wrong.horses[15] = {};
	assert(Valid(wrong));
	//a ghoul coat a living herd rolled before the ghoul herds existed stays valid
	wrong = herds;
	wrong.horses[9].coat = 6;
	assert(Valid(wrong));

	State old;
	Initialize(old, 17, 10);
	Demote(old);
	for (unsigned i = 0; i < kCount; ++i) {
		auto& horse = old.horses[i];
		if (i < First(kLivingHerds)) horse.coat %= 5;
		if (horse.phase == Pending) { horse.ref = ++id; horse.phase = Wild; }
	}
	old.horses[kPreviousHorse] = { 0x01000CF3, kRareProfile, 5, Wild };
	assert(Valid(old, true));
	Stream legacy;
	WriteLegacy(legacy, old);
	assert(legacy.data.size() == 110);
	legacy.reorder = true;
	assert(WildHorseSave::Read(legacy, 1, legacy.data.size(), 0x2B000CF3, restored));
	assert(restored.horses[kPreviousHorse].ref == 0x2B000CF3 && HasWildRare(restored));
	assert(!strcmp(Name(restored.horses[kPreviousHorse], false), "Rare Wild White Horse"));
	State expected = Migrated(old);
	assert(restored.horses[0].ref == old.horses[0].ref && restored.seed == expected.seed);
	for (unsigned i = 0; i < First(kLivingHerds); ++i)
		assert(restored.horses[i].ref == old.horses[i].ref && restored.horses[i].profile == old.horses[i].profile
			&& restored.horses[i].coat == old.horses[i].coat && restored.horses[i].phase == old.horses[i].phase);
	for (unsigned h = 0; h < kLivingHerds; ++h) assert(restored.count[h] == old.count[h] && restored.awaySince[h] == old.awaySince[h]);
	//the ghoul herds a version 1 or 2 save never held are planned, unplaced, on its load
	unsigned planned = 0;
	for (unsigned h = kLivingHerds; h < kHerds; ++h) {
		assert(restored.count[h] == expected.count[h] && restored.count[h] >= 1 && restored.count[h] <= 2 && restored.awaySince[h] == 0);
		for (unsigned n = 0; n < kHerdSize[h]; ++n) {
			const auto& horse = restored.horses[First(h) + n];
			assert(horse.profile == expected.horses[First(h) + n].profile && horse.coat == expected.horses[First(h) + n].coat);
			assert(!horse.ref && horse.phase == (n < restored.count[h] ? Pending : Unused));
			if (horse.phase == Pending) {
				++planned;
				assert(horse.coat >= 6);
			}
		}
	}
	assert(planned >= 2 && planned <= 4);
	legacy.at = 0; legacy.remove = 0x01000CF3;
	assert(WildHorseSave::Read(legacy, 1, legacy.data.size(), 0x2B000CF3, restored));
	assert(restored.horses[kPreviousHorse].phase == Dead && !HasWildRare(restored));
	legacy.at = 0; legacy.remove = 0;
	assert(!WildHorseSave::Read(legacy, 1, legacy.data.size(), 0x2B000FFF, restored));
	legacy.at = 0;
	assert(!WildHorseSave::Read(legacy, WildHorseSave::kVersion, legacy.data.size(), 0x2B000CF3, restored));

	State pending;
	Initialize(pending, 99, 30);
	Demote(pending);
	pending.horses[1] = { 0, kRareProfile, 4, Pending };
	Stream plannedStream;
	WriteLegacy(plannedStream, pending);
	assert(WildHorseSave::Read(plannedStream, 2, plannedStream.data.size(), 0x2B000CF3, restored));
	assert(restored.seed == Migrated(pending).seed && restored.horses[1].profile == kRareProfile && restored.horses[1].phase == Pending);
	assert(restored.horses[1].coat == 4 && !restored.horses[1].ref);
	assert(Fresh(5, restored).profile != kRareProfile);
	assert(restored.horses[kPreviousHorse].phase == Unused);
	Stream current;
	WildHorseSave::Write(current, restored);
	State again;
	assert(WildHorseSave::Read(current, WildHorseSave::kVersion, current.data.size(), 0x2B000CF3, again));
	for (unsigned i = 0; i < kCount; ++i)
		assert(again.horses[i].profile == restored.horses[i].profile && again.horses[i].coat == restored.horses[i].coat
			&& again.horses[i].phase == restored.horses[i].phase);
	assert(again.seed == restored.seed && again.count == restored.count);
	std::printf("wild horse roll, name, skill, mortality, replacement and save contracts passed (%u/100000 rare rolls, %u/100000 dark ghoul rolls)\n", rareRolls, ghoulRareRolls);
}
