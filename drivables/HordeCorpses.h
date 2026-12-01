#pragma once
#include <cstdint>

namespace Drivables::HordeCorpses {
	void Track(uint32_t refID);
	void Update(float dt);
	void Reset();
	void Clear();
}
