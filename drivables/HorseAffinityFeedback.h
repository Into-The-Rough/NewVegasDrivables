#pragma once
#include "HorseAffinityPolicy.h"

struct ImDrawList;
struct ImVec2;

namespace Drivables::HorseAffinityFeedback
{
	struct Card {
		std::uint64_t serial = 0;
		char name[64] = {}, title[32] = {}, detail[144] = {};
		float alpha = 0, age = 0, before = 0, after = 0;
		bool milestone = false, reducedMotion = false;
	};
	void Report(unsigned horse, const HorseAffinityPolicy::Change& change, bool travel);
	void Update(float dt, bool allowed);
	bool HasCard();
	bool CurrentCard(Card& card);
	void Rendered(std::uint64_t serial);
	void Draw(ImDrawList* draw, const ImVec2& display, const Card& card, bool pad, float right, float bottom);
	void Forget(unsigned horse);
	void Reset();
}
