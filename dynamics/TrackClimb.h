#pragma once
#include "BodyDent.h"
#include <algorithm>

namespace TrackClimb
{
	using BodyDent::Vector;
	using BodyDent::Add;
	using BodyDent::Dot;
	using BodyDent::Normalize;
	constexpr unsigned kSamples=6;
	struct Sample { Vector point{},tangent{},outward{}; };
	inline unsigned Arc(const Vector* loop,unsigned count,int direction,Sample (&out)[kSamples])
	{
		if (count<3 || (direction!=1 && direction!=-1)) return 0;
		float low=loop[0].z,high=low;
		for (unsigned i=0;i<count;++i) {
			if (!BodyDent::Finite(loop[i])) return 0;
			low=(std::min)(low,loop[i].z); high=(std::max)(high,loop[i].z);
		}
		if (high-low<1) return 0;
		unsigned used=0;
		for (unsigned s=0;s<kSamples;++s) {
			float z=low+(high-low)*(.10f+.16f*s);
			bool found=false; Sample best;
			for (unsigned i=0;i<count;++i) {
				auto a=loop[i],b=loop[(i+1)%count];
				if (std::fabs(b.z-a.z)<.001f) continue;
				float t=(z-a.z)/(b.z-a.z);
				if (t<0 || t>1) continue;
				auto point=Add(a,Add(b,a,-1),t);
				if (found && direction*point.x<=direction*best.point.x) continue;
				best.point=point; best.tangent=Add(b,a,-1);
				if (best.tangent.z<0) best.tangent=Add({},best.tangent,-1);
				found=true;
			}
			if (!found || !Normalize(best.tangent)) continue;
			best.outward={direction*best.tangent.z,0,-direction*best.tangent.x};
			if (!Normalize(best.outward)) continue;
			out[used++]=best;
		}
		return used;
	}
}
