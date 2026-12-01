#include "drivables/SpawnPoints.h"
#include <cmath>
#include <cstdio>

namespace Drivables {
	namespace SpawnPoints {
		bool InAnchor(const Anchor* anchors, uint32_t count, float x, float y)
		{
			for (uint32_t i = 0; i < count; i++) {
				float dx = x - anchors[i].x, dy = y - anchors[i].y;
				if (dx * dx + dy * dy < anchors[i].radius * anchors[i].radius) return true;
			}
			return false;
		}

		float RayExit(const Anchor* anchors, uint32_t count, float x, float y, float dx, float dy, float from, float margin)
		{
			float t = from;
			for (uint32_t pass = 0; pass <= count; pass++) {
				if (!InAnchor(anchors, count, x + dx * t, y + dy * t)) return t;
				for (uint32_t i = 0; i < count; i++) {
					float r = anchors[i].radius;
					float cx = anchors[i].x - x, cy = anchors[i].y - y;
					float px = x + dx * t - anchors[i].x, py = y + dy * t - anchors[i].y;
					if (!(r > 0) || px * px + py * py >= r * r) continue;
					float along = cx * dx + cy * dy;
					float off2 = cx * cx + cy * cy - along * along;
					float leave = r + margin;
					float exit = along + sqrtf(fmaxf(leave * leave - off2, 0.0f));
					if (exit > t) t = exit;
				}
			}
			return t;
		}

		uint32_t Band(const Marker* markers, uint32_t count, float x, float y, float minReach, float maxReach,
			double (*roll)(), Marker* out, uint32_t max)
		{
			uint32_t n = 0;
			for (uint32_t i = 0; i < count && n < max; i++) {
				float dx = markers[i].x - x, dy = markers[i].y - y;
				float d2 = dx * dx + dy * dy;
				if (std::isfinite(d2) && d2 >= minReach * minReach && d2 <= maxReach * maxReach) out[n++] = markers[i];
			}
			for (uint32_t i = n; i > 1; i--) {
				double r = roll();
				uint32_t j = r > 0 && r < 1 ? (uint32_t)(r * i) : 0;
				Marker swap = out[i - 1];
				out[i - 1] = out[j];
				out[j] = swap;
			}
			return n;
		}

		const char* Describe(const Tally& tally)
		{
			static char line[160];
			if (!tally.tried) return "no marker within reach";
			snprintf(line, sizeof(line), "%u markers, %u in view, %u unsafe%s%s%s, %u refused at the footprint",
				tally.tried, tally.inView, tally.unsafe, tally.unsafeWhy ? " (" : "",
				tally.unsafeWhy ? tally.unsafeWhy : "", tally.unsafeWhy ? ")" : "", tally.refused);
			return line;
		}
	}
}
