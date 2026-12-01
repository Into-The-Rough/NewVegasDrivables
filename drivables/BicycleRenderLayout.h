#pragma once
#include <cstddef>
#include <cstdint>

namespace Drivables::BicycleRenderDiagnostics {
	struct SkinDataView {
		uint8_t prefix[0x44];
		uint32_t boneCount;
	};

	static_assert(offsetof(SkinDataView, boneCount) == 0x44);
}
