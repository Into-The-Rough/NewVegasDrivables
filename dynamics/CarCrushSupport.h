#pragma once
#include "CarCrushField.h"
#include "ContactGrip.h"

namespace CarCrushSupport
{
	inline float Grip(float friction,bool tracked,float mass,float minimum,float multiplier,bool contact)
	{
		if (!contact || !tracked || !std::isfinite(mass) || !std::isfinite(minimum) || minimum<0 || mass<minimum
			|| !std::isfinite(multiplier) || multiplier<=1) return friction;
		return (std::min)(ContactGrip::kMaximum,friction*(std::min)(multiplier,2.f));
	}
	inline float Advance(CarCrushField::Grid& next,const CarCrushField::Grid& target,float height,float maxDrop)
	{
		float difference=0;
		for (unsigned i=0;i<CarCrushField::kCells;++i)
			difference=(std::max)(difference,std::fabs(target.amount[i]-next.amount[i])*height);
		if (difference<=0 || height<=0 || maxDrop<=0) return 0;
		float fraction=(std::min)(1.f,maxDrop/difference);
		for (unsigned i=0;i<CarCrushField::kCells;++i) next.amount[i]+=(target.amount[i]-next.amount[i])*fraction;
		return (std::min)(difference,maxDrop);
	}
}
