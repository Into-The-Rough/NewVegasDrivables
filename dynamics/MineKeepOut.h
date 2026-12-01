#pragma once

#include <cmath>

namespace MineKeepOut {
	constexpr unsigned kMaxMines = 64;
	//a seated rider sits up to this high over the road, a mine further off the lane's level than this past its radius is out of his reach
	constexpr float kHeightGate = 150;

	struct Mine {
		unsigned refID = 0;
		//the worldspace of an exterior, the cell of an interior
		unsigned space = 0;
		float x = 0, y = 0, z = 0, radius = 0;
	};

	struct Corner { float x = 0, y = 0, z = 0; };

	struct Cut {
		//0 where no keep-out enters the lane
		unsigned refID = 0;
		//room short of the keep-out, on the scale the lane's straight range measures its sweep by
		float room = INFINITY;
		Mine mine;
		//a box of half size the radius about the mine, square to the lane where it passes
		Corner corners[8];
	};

	//the nearest mine whose keep-out the ride's swept width enters on its way from through mid to target, a mine behind it never
	template<class P>
	inline Cut Nearest(const P& from, const P& mid, const P& target, float halfWidth, unsigned space, const Mine* mines, unsigned count)
	{
		Cut cut;
		const P* ends[3] = {&from, &mid, &target};
		float lengths[2], total = 0;
		for (unsigned k = 0; k < 2; ++k) total += lengths[k] = std::hypot(ends[k + 1]->x - ends[k]->x, ends[k + 1]->y - ends[k]->y);
		const float range = std::hypot(target.x - from.x, target.y - from.y);
		if (!(total > 1) || !std::isfinite(total) || !(halfWidth >= 0)) return cut;
		const float scale = range / total;
		for (unsigned m = 0; m < count; ++m) {
			const Mine& mine = mines[m];
			if (mine.space != space || !(mine.radius > 0)) continue;
			float gap = INFINITY, along = 0, z = 0, ux = 0, uy = 0, start = 0;
			bool behind = false, first = true;
			for (unsigned k = 0; k < 2; ++k) {
				if (!(lengths[k] > 0)) continue;
				const P& a = *ends[k];
				const P& b = *ends[k + 1];
				float dx = (b.x - a.x) / lengths[k], dy = (b.y - a.y) / lengths[k];
				float t = (mine.x - a.x) * dx + (mine.y - a.y) * dy;
				float on = std::fmin(std::fmax(t, 0.0f), lengths[k]);
				float apart = std::hypot(mine.x - a.x - dx * on, mine.y - a.y - dy * on);
				if (apart < gap) {
					gap = apart;
					along = start + on;
					z = a.z + (b.z - a.z) * on / lengths[k];
					ux = dx;
					uy = dy;
					behind = first && t < 0;
				}
				first = false;
				start += lengths[k];
			}
			if (behind || !(gap < halfWidth + mine.radius) || !(std::fabs(mine.z - z) <= mine.radius + kHeightGate)) continue;
			float room = std::fmax(0.0f, along * scale - mine.radius);
			if (!(room < cut.room)) continue;
			cut.refID = mine.refID;
			cut.room = room;
			cut.mine = mine;
			for (unsigned c = 0; c < 8; ++c) {
				float ahead = c & 1 ? mine.radius : -mine.radius, across = c & 2 ? mine.radius : -mine.radius;
				cut.corners[c] = {mine.x + ux * ahead + uy * across, mine.y + uy * ahead - ux * across, mine.z + (c & 4 ? mine.radius : -mine.radius)};
			}
		}
		return cut;
	}
}
