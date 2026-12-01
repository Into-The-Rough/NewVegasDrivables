#pragma once

#include "HorseExperiencePolicy.h"
#include <array>
#include <cmath>
#include <cstdint>

namespace WildHorsePolicy
{
	constexpr unsigned kLivingHerds = 3, kHerds = 5;
	//most horses a herd holds and the fewest a fresh one starts with, ghoul herds after the living ones
	inline constexpr std::uint8_t kHerdSize[kHerds] = {4, 4, 4, 2, 2}, kHerdLeast[kHerds] = {2, 2, 2, 1, 1};
	constexpr unsigned First(unsigned herd)
	{
		unsigned slot = 0;
		for (unsigned h = 0; h < herd && h < kHerds; ++h) slot += kHerdSize[h];
		return slot;
	}
	constexpr unsigned kHerdSlots = First(kHerds);
	constexpr unsigned Herd(unsigned slot)
	{
		unsigned herd = 0;
		while (herd < kHerds && slot >= First(herd + 1)) ++herd;
		return herd;
	}
	constexpr bool Ghoul(unsigned herd) { return herd >= kLivingHerds && herd < kHerds; }
	constexpr unsigned kPreviousHorse = kHerdSlots, kCount = kHerdSlots + 1;
	constexpr float kReplenishDays = 3;
	constexpr unsigned kRareProfile = 7, kGhoulProfile = 8, kCoatCount = 9, kRareRoll = 20;
	constexpr unsigned kWhiteCoat = 5, kVersion1Coats = 5, kRareGhoulCoat = 7;
	//share of fresh horses born with each coat, in a living herd and in a ghoul herd
	inline constexpr std::uint8_t kCoatShare[2][kCoatCount] = {{4, 4, 4, 4, 4, 4, 0, 0, 0}, {0, 0, 0, 0, 0, 0, 1, 0, 1}};
	constexpr unsigned kEasySlot = 0, kVeteranSlot = First(2);
	struct Profile { const char* name; unsigned survival; std::uint8_t speed, endurance, nerve; };
	inline constexpr Profile kProfiles[] = {
		{"All-rounder", 0, 3, 3, 3}, {"Sprinter", 50, 5, 2, 2},
		{"Distance horse", 50, 2, 5, 2}, {"Steady horse", 50, 2, 2, 5},
		{"Athlete", 75, 5, 4, 2}, {"Trail horse", 75, 3, 5, 4},
		{"Battle companion", 75, 3, 4, 5}, {"Rare", 100, 5, 5, 5},
		{"Survivor", 50, 2, 3, 5}};
	enum Phase : std::uint8_t { Unused, Pending, Wild, Tamed, Dead };
	struct Horse {
		std::uint32_t ref = 0;
		std::uint8_t profile = 0, coat = 0;
		Phase phase = Unused;
	};
	struct State {
		std::uint32_t seed = 0;
		std::array<Horse, kCount> horses {};
		std::array<float, kHerds> awaySince {};
		std::array<std::uint8_t, kHerds> count {};
	};
	inline std::uint32_t Roll(std::uint32_t& seed)
	{
		if (!seed) seed = 1;
		seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5;
		return seed;
	}
	inline unsigned RollCoat(std::uint32_t& seed, bool ghoul = false)
	{
		const auto& shares = kCoatShare[ghoul];
		unsigned total = 0;
		for (unsigned share : shares) total += share;
		unsigned pick = Roll(seed) % total;
		for (unsigned coat = 0; coat < kCoatCount; ++coat) {
			if (pick < shares[coat]) return coat;
			pick -= shares[coat];
		}
		return 0;
	}
	//living and ghoul herds each hold one wild rare horse at most, the fixed white horse counts as living
	inline bool HasWildRare(const State& state, bool ghoul = false)
	{
		for (unsigned slot = 0; slot < kCount; ++slot) {
			const auto& horse = state.horses[slot];
			if (Ghoul(Herd(slot)) == ghoul && horse.profile == kRareProfile
				&& (horse.phase == Pending || horse.phase == Wild)) return true;
		}
		return false;
	}
	inline const char* Name(const Horse& horse, bool tamed)
	{
		static constexpr const char* normal[] = {"Bay Horse", "Black Horse", "Grey Horse", "Dapple Grey Horse", "Palomino Horse", "White Horse", "Ghoul Horse", "Ghoul Horse", "Ghoul Horse"};
		static constexpr const char* rare[] = {"Rare Bay Horse", "Rare Black Horse", "Rare Grey Horse", "Rare Dapple Grey Horse", "Rare Palomino Horse", "Rare White Horse", "Rare Ghoul Horse", "Rare Ghoul Horse", "Rare Ghoul Horse"};
		static constexpr const char* wild[] = {"Rare Wild Bay Horse", "Rare Wild Black Horse", "Rare Wild Grey Horse", "Rare Wild Dapple Grey Horse", "Rare Wild Palomino Horse", "Rare Wild White Horse", "Rare Wild Ghoul Horse", "Rare Wild Ghoul Horse", "Rare Wild Ghoul Horse"};
		if (horse.coat >= kCoatCount) return nullptr;
		return horse.profile == kRareProfile ? (tamed ? rare : wild)[horse.coat] : tamed ? normal[horse.coat] : nullptr;
	}
	inline Horse Fresh(unsigned slot, State& state)
	{
		auto& seed = state.seed;
		unsigned herd = Herd(slot);
		if (Ghoul(herd)) {
			//the dark horse is the ghoul herds' rare one
			bool rare = !HasWildRare(state, true) && Roll(seed) % kRareRoll == 0;
			return {0, (std::uint8_t)(rare ? kRareProfile : kGhoulProfile),
				(std::uint8_t)(rare ? kRareGhoulCoat : RollCoat(seed, true)), Pending};
		}
		unsigned profile = herd == 0 ? (slot == kEasySlot ? 0 : Roll(seed) % 4)
			: herd == 1 ? 1 + Roll(seed) % 3
			: 1 + Roll(seed) % 6;
		if (slot == kVeteranSlot) profile = 4 + Roll(seed) % 3;
		unsigned coat = RollCoat(seed);
		//keep the guaranteed easy and survival-75 horses in their herds
		if (slot != kEasySlot && slot != kVeteranSlot && !HasWildRare(state) && Roll(seed) % kRareRoll == 0) profile = kRareProfile;
		return { 0, (std::uint8_t)profile, (std::uint8_t)coat, Pending };
	}
	inline void Populate(State& state, unsigned herd, float now)
	{
		state.count[herd] = kHerdLeast[herd] + Roll(state.seed) % (kHerdSize[herd] - kHerdLeast[herd] + 1);
		state.awaySince[herd] = now;
		for (unsigned n = 0; n < state.count[herd]; ++n)
			state.horses[First(herd) + n] = Fresh(First(herd) + n, state);
	}
	inline void Initialize(State& state, std::uint32_t seed, float now)
	{
		state = {};
		state.seed = seed ? seed : 1;
		for (unsigned herd = 0; herd < kHerds; ++herd) Populate(state, herd, now);
	}
	inline HorseExperiencePolicy::State Traits(unsigned profile)
	{
		const auto& p = kProfiles[profile < std::size(kProfiles) ? profile : 0];
		return { p.speed, p.endurance, p.nerve, 0, 0, 0 };
	}
	inline bool CanTame(const Horse& horse, float survival)
	{
		return horse.phase == Wild && horse.profile < std::size(kProfiles)
			&& std::isfinite(survival) && (kProfiles[horse.profile].survival == 0
				|| survival >= kProfiles[horse.profile].survival);
	}
	inline bool Due(const State& state, unsigned slot, float now)
	{
		if (slot >= kHerdSlots || !std::isfinite(now)) return false;
		const auto& horse = state.horses[slot];
		return (horse.phase == Dead || horse.phase == Tamed)
			&& now - state.awaySince[Herd(slot)] >= kReplenishDays;
	}
	inline void Visit(State& state, unsigned herd, float now, bool nearby)
	{
		if (herd < kHerds && std::isfinite(now) && (nearby || now < state.awaySince[herd]))
			state.awaySince[herd] = now;
	}
	inline bool Valid(const State& state, bool previousVersion = false)
	{
		if (!state.seed) return false;
		for (unsigned h = 0; h < kHerds; ++h)
			if (state.count[h] < kHerdLeast[h] || state.count[h] > kHerdSize[h]
				|| !std::isfinite(state.awaySince[h]) || state.awaySince[h] < 0) return false;
		unsigned wildRare[2] = {};
		for (unsigned i = 0; i < kCount; ++i) {
			const auto& horse = state.horses[i];
			if (horse.phase > Dead || horse.profile >= std::size(kProfiles) || horse.coat >= kCoatCount) return false;
			unsigned herd = Herd(i);
			bool ghoul = Ghoul(herd);
			if (i < kHerdSlots) {
				if (i - First(herd) >= state.count[herd]) {
					if (horse.phase != Unused || horse.ref) return false;
					continue;
				}
				if (horse.phase == Unused) return false;
				if (ghoul) {
					if (horse.profile == kRareProfile ? horse.coat != kRareGhoulCoat
													  : horse.profile != kGhoulProfile || !kCoatShare[1][horse.coat]) return false;
				} else {
					if (previousVersion && (horse.profile == kRareProfile || horse.coat >= kVersion1Coats)) return false;
					if (horse.profile == kGhoulProfile) return false;
					if (i == kEasySlot && horse.profile != 0) return false;
					if (i == kVeteranSlot && (horse.profile < 4 || horse.profile > 6)) return false;
					if (horse.profile != kRareProfile && ((herd == 0 && horse.profile > 3) || (herd == 1 && (horse.profile < 1 || horse.profile > 3)) || (herd == 2 && horse.profile < 1))) return false;
				}
			}
			else if (horse.phase == Unused) {
				if (previousVersion || horse.ref || horse.profile || horse.coat) return false;
				continue;
			} else if (horse.profile != kRareProfile || horse.coat != kWhiteCoat || horse.phase < Wild) return false;
			if (horse.profile == kRareProfile && (horse.phase == Pending || horse.phase == Wild) && ++wildRare[ghoul] > 1) return false;
			if ((horse.phase == Wild || horse.phase == Tamed) && !horse.ref) return false;
			if (horse.phase == Pending && horse.ref) return false;
			for (unsigned j = 0; horse.ref && j < i; ++j)
				if (state.horses[j].ref == horse.ref) return false;
		}
		return true;
	}
}
