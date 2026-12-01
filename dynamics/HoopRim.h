#pragma once
#include "PlaneDynamics.h"

//a stunt hoop's rim pushes a point of the airframe that reaches it back across the ring, toward the
//side the plane's centre is on, so a clipped wing costs speed and a knock instead of the run
namespace HoopRim
{
	using namespace PlaneDynamics;
	//stunt_hoop.nif in metres: rails 0.43 m thick round a 16.26 m ring, 0.91 m either side of its plane
	constexpr float kRadius = 1138/70.0f, kRail = 30/70.0f, kHalf = 64/70.0f;
	//m/s2 per metre a point sits in the rim, per m/s it closes, and the most one point pushes
	constexpr float kStiffness = 60, kDamping = 10, kMostPush = 80;
	//share of a push's lever torque the airframe feels, and the scrape's friction along the rim
	constexpr float kSpin = .25f, kFriction = .3f;
	//metres ahead the flight path marker sits with no hoop ahead, and the nearest and farthest hoop it locks to
	constexpr float kLead = 150, kLeadMin = 15, kLeadMax = 400;
	constexpr unsigned kPoints = 9;

	struct Ring { Vec centre, axis; float scale = 1; };

	inline float Length(Vec v) { return std::sqrt(Dot(v,v)); }

	inline bool Valid(const Ring& r)
	{
		return Finite(r.centre)&&Finite(r.axis)&&std::isfinite(r.scale)&&r.scale>.01f
			&&std::fabs(Length(r.axis)-1)<.01f;
	}

	inline bool Inside(const Ring& r,Vec centre)
	{
		Vec d=Add(centre,Scale(r.centre,-1));
		Vec planar=Add(d,Scale(r.axis,-Dot(d,r.axis)));
		return Length(planar)<kRadius*r.scale;
	}

	//wingtips above and below, nose, fin and wheels in hull-local game units
	inline unsigned Points(const PlaneSpec::Aircraft& spec,Vec out[kPoints])
	{
		float x=(spec.wings.x[0]+spec.wings.x[1])*.5f,y=spec.wings.y[1];
		unsigned n=0;
		for (float side:{1.0f,-1.0f}) for (float z:{spec.wings.z[0],spec.wings.z[1]}) out[n++]={x,side*y,z};
		out[n++]={spec.dents.x[1],0,(spec.dents.z[0]+spec.dents.z[1])*.5f};
		out[n++]={spec.dents.x[0],0,spec.dents.z[1]};
		for (unsigned i=0;i<PlaneSpec::kWheels;++i)
			out[n++]={spec.wheel[i].x,spec.wheel[i].y,spec.wheel[i].z-spec.wheel[i].radius};
		return n;
	}

	//point and velocity in metres, writes the push in m/s2
	inline bool Push(const Ring& r,bool inside,Vec point,Vec velocity,Vec& push)
	{
		push={};
		if (!Valid(r)||!Finite(point)||!Finite(velocity)) return false;
		Vec d=Add(point,Scale(r.centre,-1));
		float y=Dot(d,r.axis);
		if (std::fabs(y)>(kHalf+kRail)*r.scale) return false;
		Vec planar=Add(d,Scale(r.axis,-y));
		float rho=Length(planar);
		if (rho<1e-3f) return false;
		Vec out=Scale(planar,1/rho);
		float depth=inside?rho-(kRadius-kRail)*r.scale:(kRadius+kRail)*r.scale-rho;
		if (depth<=0) return false;
		Vec n=inside?Scale(out,-1):out;
		float closing=-Dot(velocity,n);
		float load=Clamp(kStiffness*depth+kDamping*(std::max)(closing,0.0f),0,kMostPush);
		Vec slide=Add(velocity,Scale(n,closing));
		float sliding=Length(slide);
		push=Scale(n,load);
		if (sliding>.1f) push=Add(push,Scale(slide,-kFriction*load/sliding));
		return true;
	}

	//metres along the flight path to the nearest hoop it will pass through or near, else kLead
	inline float Lead(const Ring* rings,unsigned count,Vec position,Vec direction)
	{
		float best=kLead;bool found=false;
		if (!Finite(position)||!Finite(direction)) return best;
		for (unsigned i=0;i<count;++i) {
			const Ring& r=rings[i];
			if (!Valid(r)) continue;
			float facing=Dot(direction,r.axis);
			if (std::fabs(facing)<.3f) continue;
			float t=Dot(Add(r.centre,Scale(position,-1)),r.axis)/facing;
			if (t<kLeadMin||t>kLeadMax||(found&&t>=best)) continue;
			Vec miss=Add(Add(position,Scale(direction,t)),Scale(r.centre,-1));
			if (Length(miss)>2*kRadius*r.scale) continue;
			best=t;found=true;
		}
		return best;
	}
}
