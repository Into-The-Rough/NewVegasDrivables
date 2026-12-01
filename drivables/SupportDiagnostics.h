#pragma once

#include <cstdint>

namespace Drivables::SceneQueries {
	struct Context;
	struct RayRequest;
}

namespace Drivables::SupportDiagnostics
{
	bool Enabled();

	struct RaySample {
		uint32_t vehicle = 0, wheel = 0;
		float fraction = 1;
		uint32_t actor = 0;
		uintptr_t body = 0;
		float normal[3] = {};
		bool hit = false, complete = false, support = false;
	};

	void RecordRay(const SceneQueries::Context& context, const SceneQueries::RayRequest& request,
		const RaySample& sample);
}
