#pragma once
#include "World.h"
#include <cmath>
#include <cstdint>
#include <unordered_map>
#include <vector>

//statics bucketed by ground cell so collision and sweep queries look only nearby
namespace Sim {
	constexpr float kGridCell = 512.0f;

	class StaticGrid {
	public:
		void Build(const std::vector<Static>& statics)
		{
			cells.clear();
			for (uint32_t k = 0; k < statics.size(); ++k) {
				const Box& b = statics[k].box;
				Cover(b.cx, b.cy, b.radius, [&](int64_t key) { cells[key].push_back(k); });
			}
		}

		template<class Visit>
		void Query(float x, float y, float radius, Visit visit) const
		{
			seen.clear();
			Cover(x, y, radius, [&](int64_t key) {
				auto found = cells.find(key);
				if (found == cells.end()) return;
				for (uint32_t k : found->second) {
					bool dup = false;
					for (uint32_t s : seen)
						if (s == k) dup = true;
					if (dup) continue;
					seen.push_back(k);
					visit(k);
				}
			});
		}

	private:
		std::unordered_map<int64_t, std::vector<uint32_t>> cells;
		mutable std::vector<uint32_t> seen;

		template<class Each>
		static void Cover(float x, float y, float radius, Each each)
		{
			int x0 = int(std::floor((x - radius) / kGridCell)), x1 = int(std::floor((x + radius) / kGridCell));
			int y0 = int(std::floor((y - radius) / kGridCell)), y1 = int(std::floor((y + radius) / kGridCell));
			for (int i = x0; i <= x1; ++i)
				for (int j = y0; j <= y1; ++j) each((int64_t(i) << 32) ^ uint32_t(j));
		}
	};
}
