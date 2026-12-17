#pragma once
#include <cstdint>
struct ImDrawList;
struct ImVec2;

namespace Drivables::AwardNotification {
	struct Card {
		uint64_t serial = 0;
		char name[64]{}, detail[112]{};
		float alpha = 0;
	};

	bool Enqueue(uint32_t token, const char* name, const char* detail);
	uint32_t TakeShown();
	void Update(float dt, bool allowed);
	bool CurrentCard(Card& card);
	bool HasCard();
	void Rendered(uint64_t serial);
	bool DismissIfDisabled();
	void Draw(ImDrawList* draw, const ImVec2& display, const Card& card, bool pad);
	void Reset();
}
