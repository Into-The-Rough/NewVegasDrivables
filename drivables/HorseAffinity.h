#pragma once
#include "HorseAffinityTravel.h"

namespace Drivables::HorseAffinity
{
	using Token = std::uint64_t;
	using Care = HorseAffinityPolicy::Care;
	struct Scene {
		std::uintptr_t horse = 0, horseRoot = 0, player = 0, playerRoot = 0;
		bool operator==(const Scene& other) const {
			return horse && horse == other.horse && horseRoot == other.horseRoot
				&& player == other.player && playerRoot == other.playerRoot;
		}
	};
	struct View {
		bool known = false, wary = false;
		std::uint32_t bond = 0;
		HorseAffinityPolicy::Stage stage = HorseAffinityPolicy::Unfamiliar;
		HorseAffinityPolicy::Clock careRemaining = 0;
		HorseAffinityPolicy::Clock socialRemaining = 0;
	};
	HorseAffinityTravel::Sample ReadRide();
	Scene ReadCareScene(unsigned horse);
	void Update(float dt, bool gameplay);
	Token BeginCare(unsigned horse, Care kind);
	bool CompleteCare(unsigned horse, Token token, bool completed, bool restored = false);
	View Get(unsigned horse);
	bool SetForDebug(unsigned horse, float percent);
	void Reset();
}
