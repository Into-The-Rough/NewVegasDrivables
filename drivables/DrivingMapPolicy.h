#pragma once
#include <cmath>

namespace Drivables::DrivingMap
{
	struct MapPoint { float x, y; bool inside; };

	inline bool Project(float x, float y, int west, int north, int east, int south, MapPoint& out)
	{
		if (!std::isfinite(x) || !std::isfinite(y) || east < west || north < south) return false;
		//0x79c380 needs a live mapmenu. use its chart bounds and texture gutter for this hud image
		constexpr float kCellSize = 4096.0f;
		constexpr float kMapArea = 0.796875f;
		constexpr float kMapBorder = 0.1015625f;
		out.x = kMapBorder + kMapArea * (x - west * kCellSize) / ((east - west + 1) * kCellSize);
		out.y = kMapBorder + kMapArea * (y - (north + 1) * kCellSize) / ((south - north - 1) * kCellSize);
		out.inside = out.x >= 0 && out.x <= 1 && out.y >= 0 && out.y <= 1;
		return true;
	}
}
