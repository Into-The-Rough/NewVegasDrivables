#pragma once
#include "CarCrushField.h"

namespace CarCrushSurface
{
	using namespace CarCrushField;
	using Vector=CarCrushField::Vector;
	constexpr unsigned kNoBody=~0u;
	struct Cell {
		Vector vertex[3]{};
		float barycentric[3]{},height=0;
		unsigned body=kNoBody;
	};
	struct Map { Cell cell[kCells]; };

	inline void Cover(Map& map,const Grid& grid,unsigned body,Vector a,Vector b,Vector c)
	{
		float det=(b.y-c.y)*(a.x-c.x)+(c.x-b.x)*(a.y-c.y);
		if (std::fabs(det)<1e-6f) return;
		for (unsigned i=0;i<kCells;++i) {
			auto p=Point(grid,i);
			float u=((b.y-c.y)*(p.x-c.x)+(c.x-b.x)*(p.y-c.y))/det;
			float v=((c.y-a.y)*(p.x-c.x)+(a.x-c.x)*(p.y-c.y))/det;
			if (u<0 || v<0 || u+v>1) continue;
			float z=u*a.z+v*b.z+(1-u-v)*c.z;
			auto& cell=map.cell[i];
			if (cell.body!=kNoBody && z<=cell.height) continue;
			cell={{a,b,c},{u,v,1-u-v},z,body};
		}
	}
	inline Vector Point(const Cell& cell,const Grid* applied)
	{
		Vector result{};
		for (unsigned i=0;i<3;++i)
			result=Add(result,applied ? Deform(*applied,cell.vertex[i]) : cell.vertex[i],cell.barycentric[i]);
		return result;
	}
	inline void Scatter(const Grid& grid,Vector point,float weight,float (&out)[kCells])
	{
		float width=grid.maximum.x-grid.minimum.x,depth=grid.maximum.y-grid.minimum.y;
		if (width<=0 || depth<=0 || weight<=0) return;
		float x=BodyDent::Clamp((point.x-grid.minimum.x)*(kColumns-1)/width,0,(float)(kColumns-1));
		float y=BodyDent::Clamp((point.y-grid.minimum.y)*(kRows-1)/depth,0,(float)(kRows-1));
		unsigned ix=(std::min)((unsigned)x,kColumns-2),iy=(std::min)((unsigned)y,kRows-2);
		float fx=x-ix,fy=y-iy;
		unsigned i=iy*kColumns+ix;
		out[i]+=weight*(1-fx)*(1-fy); out[i+1]+=weight*fx*(1-fy);
		out[i+kColumns]+=weight*(1-fx)*fy; out[i+kColumns+1]+=weight*fx*fy;
	}
	inline void Transfer(const Cell& cell,const Grid& grid,float weight,float (&out)[kCells])
	{
		//the installed face only moves when its vertices move
		for (unsigned i=0;i<3;++i) Scatter(grid,cell.vertex[i],weight*cell.barycentric[i],out);
	}
}
