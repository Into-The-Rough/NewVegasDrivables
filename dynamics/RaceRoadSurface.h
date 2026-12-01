#pragma once
#include "RaceCore.h"
#include "RecoveryPlacement.h"

namespace RaceRoadSurface
{
	using namespace RaceCore;
	inline float Bank(const Track& track, float distance)
	{
		if (!track.bankCount || track.bankCount!=track.count) return 0;
		float f=Wrap(distance,track.length)*track.count/track.length;
		unsigned i=(unsigned)f;
		return track.bank[i%track.count]*(1-(f-i))+track.bank[(i+1)%track.count]*(f-i);
	}
	inline float Height(const Track& track, const Sample& sample)
	{
		float horizontal=std::hypot(sample.forward.x,sample.forward.y);
		return sample.p.z+Bank(track,sample.distance)*sample.lateral/(std::max)(.01f,horizontal);
	}
	inline bool Frame(const Track& track, const Car& car, float axes[3][3])
	{
		if (!track.bankCount || track.bankCount!=track.count) return false;
		auto sample=At(track,car.distance);
		float horizontal=std::hypot(sample.forward.x,sample.forward.y);
		if (horizontal<.01f) return false;
		float fx=sample.forward.x/horizontal, fy=sample.forward.y/horizontal;
		float grade=sample.forward.z/horizontal, bank=Bank(track,car.distance);
		float span=track.length/track.count;
		auto before=At(track,car.distance-span), after=At(track,car.distance+span);
		float curvature=Angle(std::atan2(after.forward.x,after.forward.y)-std::atan2(before.forward.x,before.forward.y))/(2*span);
		float lateral=car.lateral/horizontal;
		//the inside lane covers less horizontal distance for the same elevation change
		grade=(grade+lateral*(Bank(track,car.distance+span)-Bank(track,car.distance-span))/(2*span))
			/(std::max)(.1f,1-lateral*curvature);
		float gx=fx*grade+fy*bank, gy=fy*grade-fx*bank;
		float s=std::sin(car.heading), c=std::cos(car.heading), columns[3][4];
		if (!RecoveryPlacement::GroundRotation(car.heading,std::atan(s*gx+c*gy),-std::atan(c*gx-s*gy),columns)) return false;
		for (unsigned i=0;i<3;++i) for (unsigned j=0;j<3;++j) axes[i][j]=columns[i][j];
		return true;
	}
}
