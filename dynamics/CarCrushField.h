#pragma once
#include "CarCrushMesh.h"
#include <algorithm>
#include <cstdint>
#include <limits>

namespace CarCrushField
{
	using CarCrushMesh::Vector;
	using CarCrushMesh::Add;
	using CarCrushMesh::kMinHeightScale;
	constexpr unsigned kColumns=17,kRows=9,kCells=kColumns*kRows;
	constexpr unsigned kHullPatches=3,kBeltsPerVehicle=4+kHullPatches,kMaxBelts=6*kBeltsPerVehicle;
	constexpr float kReferenceLoad=40000;
	struct Belt {
		std::uint32_t vehicle=0,owner[2]{};
		unsigned side=0;
		Vector front{},rear{};
		float halfWidth=0,load=0,dt=0,endFalloff=0;
		bool contactOnly=false;
	};
	struct Grid {
		Vector minimum{},maximum{};
		float amount[kCells]{};
		float top[kCells]{};
		bool covered[kCells]{};
	};
	struct Sample { float scale=1,dx=0,dy=0; };

	inline Vector Point(const Grid& grid,unsigned index)
	{
		return {grid.minimum.x+(grid.maximum.x-grid.minimum.x)*(index%kColumns)/(kColumns-1),
			grid.minimum.y+(grid.maximum.y-grid.minimum.y)*(index/kColumns)/(kRows-1),grid.maximum.z};
	}

	//rebuild when grid bounds change
	struct Coverage {
		Vector points[kCells];

		explicit Coverage(const Grid& grid)
		{
			for (unsigned i = 0; i < kCells; ++i) points[i] = Point(grid, i);
		}
	};

	inline float Weight(const Belt& belt,Vector point,float bottom,float slack)
	{
		Vector delta=Add(belt.front,belt.rear,-1);
		float length2=delta.x*delta.x+delta.y*delta.y;
		if (length2<1 || belt.halfWidth<=0 || belt.load<=0 || belt.dt<=0) return 0;
		float length=std::sqrt(length2);
		float t=((point.x-belt.rear.x)*delta.x+(point.y-belt.rear.y)*delta.y)/length2;
		float endDistance=(std::max)(-t,t-1)*length;
		float endFalloff=belt.endFalloff>0 ? belt.endFalloff : belt.halfWidth;
		if (endDistance>=endFalloff) return 0;
		float side=std::fabs((point.x-belt.rear.x)*delta.y-(point.y-belt.rear.y)*delta.x)/length;
		if (side>=belt.halfWidth) return 0;
		float z=belt.rear.z+BodyDent::Clamp(t,0,1)*delta.z;
		if (z<bottom-slack || z>point.z+slack) return 0;
		float edge=(std::max)(side/belt.halfWidth,(std::max)(0.f,endDistance)/endFalloff);
		float w=1-edge*edge;
		return w*w;
	}
	inline void CoverRange(float minimum, float maximum, float start, float end, unsigned count, unsigned& first, unsigned& last)
	{
		float span = end - start;
		if (!(span > 0) || !std::isfinite(span)) return;
		float roundoff = (std::max)(std::fabs(start), std::fabs(end)) * std::numeric_limits<float>::epsilon();
		//retain the full axis when rounded grid points can cross the padded bounds
		if (roundoff * 8 * (count - 1) >= span) return;
		float margin = (maximum - minimum) * .0002f;
		float low = (minimum - margin - start) * (count - 1) / span;
		float high = (maximum + margin - start) * (count - 1) / span;
		if (!std::isfinite(low) || !std::isfinite(high)) return;
		//round outwards and retain a neighbouring cell for floating-point edge cases
		first = (unsigned)BodyDent::Clamp(std::floor(low) - 1, 0, (float)(count - 1));
		last = (unsigned)BodyDent::Clamp(std::ceil(high) + 1, 0, (float)(count - 1));
	}

	inline void Cover(Grid& grid, const Coverage& coverage, Vector a, Vector b, Vector c)
	{
		float det=(b.y-c.y)*(a.x-c.x)+(c.x-b.x)*(a.y-c.y);
		if (std::fabs(det)<1e-6f) return;
		unsigned left = 0, right = kColumns - 1, bottom = 0, top = kRows - 1;
		float products = std::fabs((b.y - c.y) * (a.x - c.x)) + std::fabs((c.x - b.x) * (a.y - c.y));
		if (std::isfinite(det) && std::fabs(det) > products * .0001f) {
			CoverRange((std::min)({a.x, b.x, c.x}), (std::max)({a.x, b.x, c.x}), grid.minimum.x, grid.maximum.x, kColumns, left, right);
			CoverRange((std::min)({a.y, b.y, c.y}), (std::max)({a.y, b.y, c.y}), grid.minimum.y, grid.maximum.y, kRows, bottom, top);
		}
		for (unsigned row = bottom; row <= top; ++row)
			for (unsigned column = left; column <= right; ++column) {
				unsigned i = row * kColumns + column;
				const auto& p = coverage.points[i];
				float u = ((b.y - c.y) * (p.x - c.x) + (c.x - b.x) * (p.y - c.y)) / det;
				float v = ((c.y - a.y) * (p.x - c.x) + (a.x - c.x) * (p.y - c.y)) / det;
				if (u < -.0001f || v < -.0001f || u + v > 1.0001f) continue;
				float z = u * a.z + v * b.z + (1 - u - v) * c.z;
				if (!grid.covered[i] || z > grid.top[i]) grid.top[i] = z;
				grid.covered[i] = true;
			}
	}

	inline bool Press(Grid& grid,const float (&weight)[kCells],float load,float dt,float rate)
	{
		float sum=0;
		for (float w:weight) sum+=w;
		float height=grid.maximum.z-grid.minimum.z;
		if (sum<=0 || height<=1 || load<=0 || dt<=0 || rate<=0) return false;
		bool changed=false;
		for (unsigned i=0;i<kCells;++i) {
			float pressure=BodyDent::Clamp(load*weight[i]/sum/kReferenceLoad,0,1);
			float next=(std::min)(1-kMinHeightScale,grid.amount[i]+rate*dt*pressure/height);
			changed|=next>grid.amount[i]; grid.amount[i]=next;
		}
		return changed;
	}

	inline Sample At(const Grid& grid,Vector point)
	{
		float width=grid.maximum.x-grid.minimum.x,depth=grid.maximum.y-grid.minimum.y;
		if (width<=0 || depth<=0) return {};
		float x=BodyDent::Clamp((point.x-grid.minimum.x)*(kColumns-1)/width,0,(float)(kColumns-1));
		float y=BodyDent::Clamp((point.y-grid.minimum.y)*(kRows-1)/depth,0,(float)(kRows-1));
		unsigned ix=(std::min)((unsigned)x,kColumns-2),iy=(std::min)((unsigned)y,kRows-2);
		float fx=x-ix,fy=y-iy;
		unsigned i=iy*kColumns+ix;
		float a=grid.amount[i],b=grid.amount[i+1],c=grid.amount[i+kColumns],d=grid.amount[i+kColumns+1];
		return {1-((a+(b-a)*fx)*(1-fy)+(c+(d-c)*fx)*fy),
			-((b-a)*(1-fy)+(d-c)*fy)*(kColumns-1)/width,
			-((c-a)*(1-fx)+(d-b)*fx)*(kRows-1)/depth};
	}

	inline Vector Deform(const Grid& grid,Vector point)
	{
		float scale=At(grid,point).scale;
		if (scale==1) return point;
		float height=point.z-grid.minimum.z;
		point.z=grid.minimum.z+height*scale;
		return point;
	}
}
