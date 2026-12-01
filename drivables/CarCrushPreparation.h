#pragma once
#include "SessionLimits.h"
#include <cmath>
#include <cstdint>

namespace Drivables::CarCrushPreparation {
	class Demand {
		struct Request {
			uint32_t id;
			float x, y, z;
		};

		Request requests[kMaxAiSessions + 1]{};
		unsigned count = 0;
		float grace = 0;
		static constexpr float kGrace = 1;

	public:
		unsigned nearby = 0;
		uint32_t first = 0;
		bool overflow = false;

		void BeginFrame()
		{
			count = nearby = first = 0;
			overflow = false;
		}

		void Observe(uint32_t id, float x, float y, float z)
		{
			if (!id || !std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)) return;
			unsigned i = 0;
			while (i < count && requests[i].id != id) ++i;
			if (i == kMaxAiSessions + 1) {
				overflow = true;
				return;
			}
			if (i == count) ++count;
			requests[i] = {id, x, y, z};
		}

		bool Active() const { return grace > 0; }

		bool Advance(float x, float y, float z, float range, float dt, bool paused, bool force)
		{
			nearby = first = 0;
			for (unsigned i = 0; i < count; ++i) {
				const auto& request = requests[i];
				float dx = request.x - x, dy = request.y - y, dz = request.z - z;
				if (dx * dx + dy * dy + dz * dz > range * range) continue;
				if (!nearby++) first = request.id;
			}
			if (force || overflow || nearby) grace = kGrace;
			else if (!paused && std::isfinite(dt) && dt > 0) {
				grace -= dt;
				if (grace < 0) grace = 0;
			}
			return Active();
		}

		void Reset() { *this = {}; }
	};
}
