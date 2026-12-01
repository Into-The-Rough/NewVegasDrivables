#pragma once
#include <algorithm>
#include <cmath>
#include <vector>

//oriented boxes in the ground plane, with a height band for the static filter
namespace Sim {
	struct Box {
		float cx = 0, cy = 0;
		float ax = 0, ay = 1, bx = 1, by = 0; //unit axes, a forward and b to the right
		float ha = 0, hb = 0; //half extents along a and b
		float zLow = -1.0e9f, zHigh = 1.0e9f;
		float radius = 0;

		void Corners(float* xs, float* ys) const
		{
			const float sa[4] = {1, 1, -1, -1}, sb[4] = {1, -1, -1, 1};
			for (int k = 0; k < 4; ++k) {
				xs[k] = cx + ax * ha * sa[k] + bx * hb * sb[k];
				ys[k] = cy + ay * ha * sa[k] + by * hb * sb[k];
			}
		}
	};

	inline Box MakeBox(float cx, float cy, float heading, float front, float rear, float halfWidth)
	{
		Box b;
		b.ax = std::sin(heading);
		b.ay = std::cos(heading);
		b.bx = b.ay;
		b.by = -b.ax;
		float shift = (front - rear) * .5f;
		b.cx = cx + b.ax * shift;
		b.cy = cy + b.ay * shift;
		b.ha = (front + rear) * .5f;
		b.hb = halfWidth;
		b.radius = std::hypot(b.ha, b.hb);
		return b;
	}

	//a placed bounds box, clockwise yaw: local x runs (cos z, -sin z) and local y (sin z, cos z)
	inline Box StaticBox(float x, float y, float z, float yaw, float minX, float maxX, float minY, float maxY, float minZ, float maxZ)
	{
		Box b;
		float c = std::cos(yaw), s = std::sin(yaw);
		float mx = (minX + maxX) * .5f, my = (minY + maxY) * .5f;
		b.cx = x + mx * c + my * s;
		b.cy = y - mx * s + my * c;
		b.ax = s;
		b.ay = c;
		b.bx = c;
		b.by = -s;
		b.ha = (maxY - minY) * .5f;
		b.hb = (maxX - minX) * .5f;
		b.zLow = z + minZ;
		b.zHigh = z + maxZ;
		b.radius = std::hypot(b.ha, b.hb);
		return b;
	}

	inline void Project(const Box& b, float nx, float ny, float& lo, float& hi)
	{
		float c = b.cx * nx + b.cy * ny;
		float r = b.ha * std::fabs(b.ax * nx + b.ay * ny) + b.hb * std::fabs(b.bx * nx + b.by * ny);
		lo = c - r;
		hi = c + r;
	}

	inline bool Overlap(const Box& p, const Box& q)
	{
		if (std::hypot(p.cx - q.cx, p.cy - q.cy) > p.radius + q.radius) return false;
		const float axes[4][2] = {{p.ax, p.ay}, {p.bx, p.by}, {q.ax, q.ay}, {q.bx, q.by}};
		for (const auto& n : axes) {
			float a0, a1, b0, b1;
			Project(p, n[0], n[1], a0, a1);
			Project(q, n[0], n[1], b0, b1);
			if (a1 <= b0 || b1 <= a0) return false;
		}
		return true;
	}

	//a convex outline in the ground plane, a static's plan hull placed in the world, the box's corners when no hull is known
	struct Hull {
		std::vector<float> xs, ys;
		float cx = 0, cy = 0, radius = 0;
	};

	inline Hull HullOf(const Box& b)
	{
		Hull h;
		h.xs.resize(4);
		h.ys.resize(4);
		b.Corners(h.xs.data(), h.ys.data());
		h.cx = b.cx;
		h.cy = b.cy;
		h.radius = b.radius;
		return h;
	}

	inline void Project(const Hull& h, float nx, float ny, float& lo, float& hi)
	{
		lo = 1.0e9f;
		hi = -1.0e9f;
		for (size_t i = 0; i < h.xs.size(); ++i) {
			float c = h.xs[i] * nx + h.ys[i] * ny;
			lo = std::min(lo, c);
			hi = std::max(hi, c);
		}
	}

	//the separating axes of a box against a hull: the box's two and each hull edge's normal
	template<class F> inline void HullAxes(const Box& p, const Hull& q, F&& each)
	{
		each(p.ax, p.ay);
		each(p.bx, p.by);
		for (size_t i = 0; i < q.xs.size(); ++i) {
			size_t j = (i + 1) % q.xs.size();
			float ex = q.xs[j] - q.xs[i], ey = q.ys[j] - q.ys[i], l = std::hypot(ex, ey);
			if (l > 1.0e-3f) each(ey / l, -ex / l);
		}
	}

	inline bool Overlap(const Box& p, const Hull& q)
	{
		if (std::hypot(p.cx - q.cx, p.cy - q.cy) > p.radius + q.radius) return false;
		bool apart = false;
		HullAxes(p, q, [&](float nx, float ny) {
			if (apart) return;
			float a0, a1, b0, b1;
			Project(p, nx, ny, a0, a1);
			Project(q, nx, ny, b0, b1);
			if (a1 <= b0 || b1 <= a0) apart = true;
		});
		return !apart;
	}

	inline float Sweep(const Box& p, float ux, float uy, float range, const Hull& q)
	{
		if (std::hypot(p.cx - q.cx, p.cy - q.cy) > p.radius + q.radius + range) return range;
		float enter = 0, leave = range;
		bool initial = true, clear = false;
		HullAxes(p, q, [&](float nx, float ny) {
			if (clear) return;
			float a0, a1, b0, b1;
			Project(p, nx, ny, a0, a1);
			Project(q, nx, ny, b0, b1);
			float k = ux * nx + uy * ny;
			if (a1 <= b0 || b1 <= a0) initial = false;
			if (std::fabs(k) < 1.0e-6f) {
				if (a1 <= b0 || b1 <= a0) clear = true;
				return;
			}
			float s0 = (b0 - a1) / k, s1 = (b1 - a0) / k;
			if (s0 > s1) std::swap(s0, s1);
			enter = std::max(enter, s0);
			leave = std::min(leave, s1);
			if (enter >= leave) clear = true;
		});
		if (clear) return range;
		if (initial) return -1;
		return enter;
	}

	//how deep p stands in q, the least overlap over the separating axes, 0 when apart
	inline float Penetration(const Box& p, const Box& q)
	{
		if (std::hypot(p.cx - q.cx, p.cy - q.cy) > p.radius + q.radius) return 0;
		const float axes[4][2] = {{p.ax, p.ay}, {p.bx, p.by}, {q.ax, q.ay}, {q.bx, q.by}};
		float depth = 1.0e9f;
		for (const auto& n : axes) {
			float a0, a1, b0, b1;
			Project(p, n[0], n[1], a0, a1);
			Project(q, n[0], n[1], b0, b1);
			float d = std::min(a1 - b0, b1 - a0);
			if (d <= 0) return 0;
			depth = std::min(depth, d);
		}
		return depth;
	}

	inline float Penetration(const Box& p, const Hull& q)
	{
		if (std::hypot(p.cx - q.cx, p.cy - q.cy) > p.radius + q.radius) return 0;
		float depth = 1.0e9f;
		HullAxes(p, q, [&](float nx, float ny) {
			if (depth <= 0) return;
			float a0, a1, b0, b1;
			Project(p, nx, ny, a0, a1);
			Project(q, nx, ny, b0, b1);
			depth = std::min(depth, std::min(a1 - b0, b1 - a0));
		});
		return std::max(depth, 0.0f);
	}

	inline float PointSegment(float px, float py, float ax, float ay, float bx, float by)
	{
		float dx = bx - ax, dy = by - ay, l = dx * dx + dy * dy;
		float t = l > 0 ? std::clamp(((px - ax) * dx + (py - ay) * dy) / l, 0.0f, 1.0f) : 0.0f;
		return std::hypot(px - ax - dx * t, py - ay - dy * t);
	}

	inline float Distance(const Box& p, const Box& q)
	{
		if (Overlap(p, q)) return 0;
		float px[4], py[4], qx[4], qy[4];
		p.Corners(px, py);
		q.Corners(qx, qy);
		float best = 1.0e9f;
		for (int i = 0; i < 4; ++i)
			for (int j = 0; j < 4; ++j) {
				best = std::min(best, PointSegment(px[i], py[i], qx[j], qy[j], qx[(j + 1) & 3], qy[(j + 1) & 3]));
				best = std::min(best, PointSegment(qx[i], qy[i], px[j], py[j], px[(j + 1) & 3], py[(j + 1) & 3]));
			}
		return best;
	}

	//how far p can move along (ux, uy) before touching q, range when clear, -1 when they already overlap
	inline float Sweep(const Box& p, float ux, float uy, float range, const Box& q)
	{
		if (std::hypot(p.cx - q.cx, p.cy - q.cy) > p.radius + q.radius + range) return range;
		const float axes[4][2] = {{p.ax, p.ay}, {p.bx, p.by}, {q.ax, q.ay}, {q.bx, q.by}};
		float enter = 0, leave = range;
		bool initial = true;
		for (const auto& n : axes) {
			float a0, a1, b0, b1;
			Project(p, n[0], n[1], a0, a1);
			Project(q, n[0], n[1], b0, b1);
			float k = ux * n[0] + uy * n[1];
			if (a1 <= b0 || b1 <= a0) initial = false;
			if (std::fabs(k) < 1.0e-6f) {
				if (a1 <= b0 || b1 <= a0) return range;
				continue;
			}
			float s0 = (b0 - a1) / k, s1 = (b1 - a0) / k;
			if (s0 > s1) std::swap(s0, s1);
			enter = std::max(enter, s0);
			leave = std::min(leave, s1);
			if (enter >= leave) return range;
		}
		if (initial) return -1;
		return enter;
	}
}
