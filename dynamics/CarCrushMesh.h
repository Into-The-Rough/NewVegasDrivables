#pragma once
#include "BodyDent.h"

namespace CarCrushMesh
{
	using BodyDent::Vector;
	using BodyDent::Add;
	using BodyDent::Cross;
	using BodyDent::Dot;
	using BodyDent::Normalize;
	constexpr float kMinHeightScale=.25f;
	struct Space { Vector up; float offset,units; };

	inline float HeightScale(float floor,float top,float amount)
	{
		return amount>0 && top>floor ? BodyDent::Clamp(1-amount/(top-floor),kMinHeightScale,1) : 1;
	}

	inline float Height(Vector point,const Space& space)
	{
		return Dot(point,space.up)*space.units+space.offset;
	}

	inline Vector Compress(Vector point,const Space& space,float floor,float scale)
	{
		if (scale==1) return point;
		return Add(point,space.up,(floor-Height(point,space))*(1-scale)/space.units);
	}

	inline bool FrameGradient(Vector& normal,Vector& binormal,Vector& tangent,Vector authoredNormal,
		Vector up,Vector gradient,float scale)
	{
		if (!BodyDent::Finite(up) || !BodyDent::Finite(gradient) || !std::isfinite(scale) || scale<=0) return false;
		if (!BodyDent::Finite(binormal)) binormal={};
		if (!BodyDent::Finite(tangent)) tangent={};
		bool hasBinormal=Dot(binormal,binormal)>1e-12f, hasTangent=Dot(tangent,tangent)>1e-12f;
		float sign=Dot(Cross(authoredNormal,tangent),binormal)<0 ? -1.f : 1.f;
		if (!Normalize(normal)) {
			normal=Add(authoredNormal,gradient,-Dot(authoredNormal,up)/scale);
			if (!Normalize(normal)) {
				normal=up;
				if (!Normalize(normal)) return false;
			}
		}
		if (!hasBinormal && !hasTangent) { binormal=tangent={}; return true; }
		binormal=Add(binormal,up,Dot(binormal,gradient));
		tangent=Add(tangent,up,Dot(tangent,gradient));
		tangent=Add(tangent,normal,-Dot(tangent,normal));
		if (!Normalize(tangent)) {
			tangent=Add({},Cross(binormal,normal),sign);
			if (!Normalize(tangent)) {
				Vector axis=std::fabs(normal.z)<.9f ? Vector{0,0,1} : Vector{0,1,0};
				tangent=Cross(axis,normal);
				if (!Normalize(tangent)) return false;
			}
		}
		binormal=Add({},Cross(normal,tangent),sign);
		if (!Normalize(binormal)) return false;
		tangent=Add({},Cross(binormal,normal),sign);
		if (!Normalize(tangent)) return false;
		if (!hasBinormal) binormal={};
		if (!hasTangent) tangent={};
		return true;
	}
	inline bool Frame(Vector& normal,Vector& binormal,Vector& tangent,Vector authoredNormal,Vector up,float scale)
	{
		return FrameGradient(normal,binormal,tangent,authoredNormal,up,Add({},up,scale-1),scale);
	}
}
