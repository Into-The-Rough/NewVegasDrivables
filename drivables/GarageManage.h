#pragma once

#include "NativeUI.h"
#include <cstdint>

namespace Drivables::GarageManage {
	struct Outcome {
		//a ride left the world or the list, the garage rows are stale
		bool changed = false;
		uint32_t delivery = 0, base = 0, fee = 0;
		char status[96] = {};
	};

	void Configure(float scale, bool free);
	bool OfferDelivery(uint32_t ref, uint32_t base, const char* name, uint32_t approvedFee);
	uint32_t Deliver(uint32_t base, uint32_t ref, uint32_t fee, const char** failure);
	bool Open(uint32_t refID, const char* name);
	bool IsOpen();
	void Close();
	unsigned Focus();
	bool Input(int horizontal, bool accept, bool back, Outcome& outcome);
	bool Draw(ImDrawList* draw, const NativeUI::Canvas& canvas, const ImVec2& display, Outcome& outcome);
}
