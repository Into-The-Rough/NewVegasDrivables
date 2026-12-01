#pragma once
#include <cmath>
#include <cstring>

namespace Drivables::HighwaymanFuelCap
{
	constexpr unsigned kProfile = 0x000B03;
	constexpr const char* kShape = "HighwaymanBody0_Body";
	constexpr const char* kCoating = "DrvDirtBody";
	struct Cap { const char* shape; float u, v, radius; };
	//the black cap in each shape's own uv: the body's on highwayman_body_d.dds, the coating's at twice atlas 0
	constexpr Cap kCaps[] = {
		{kShape, 2105.37f / 4096, 3245.19f / 4096, 50.23f / 4096},
		{kCoating, 455.5f / 2048, 1685.0f / 2048, 17.5f / 2048},
	};

	inline const Cap* Find(const char* shape)
	{
		if (!shape) return nullptr;
		for (auto& cap : kCaps)
			if (!std::strcmp(cap.shape, shape)) return &cap;
		return nullptr;
	}

	inline bool Hit(const Cap& cap, float u, float v, float side)
	{
		if (!std::isfinite(u) || !std::isfinite(v) || !(side > 0)) return false;
		float x = u - cap.u, y = v - cap.v;
		return x * x + y * y <= cap.radius * cap.radius;
	}
}
