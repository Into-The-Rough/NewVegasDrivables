#pragma once
#include "VertibirdHUDPolicy.h"
#include "../dynamics/PlaneNavigation.h"

namespace VertibirdInstrumentPolicy
{
	enum Dial { kSpeed, kHeight, kHeading, kClimb, kCount };
	constexpr float kSpeedKnots=180, kHeightMetres=500, kClimbMetresPerSecond=10;
	inline constexpr const char* kNodes[kCount]={
		"VertibirdDialSpeed","VertibirdDialHeight","VertibirdDialHeading","VertibirdDialClimb"};
	struct Needles { float angle[kCount]={};bool visible[kCount]={}; };
	inline Needles Read(const VertibirdHUD::Telemetry& t)
	{
		Needles result;
		if(!VertibirdHUD::Valid(t))return result;
		result.angle[kSpeed]=PlaneNavigation::Dial(AircraftHUD::Knots(std::hypot(t.vx,t.vy)),0,kSpeedKnots);
		result.angle[kHeight]=PlaneNavigation::Dial(t.height,0,kHeightMetres);
		result.angle[kHeading]=std::remainder(t.heading,2*AircraftHUD::kPi);
		result.angle[kClimb]=PlaneNavigation::Dial(t.climb,-kClimbMetresPerSecond,kClimbMetresPerSecond);
		for(unsigned i=0;i<kCount;++i)result.visible[i]=i!=kHeight||t.height>=0;
		return result;
	}
}
