#pragma once
#include "AircraftHUDPolicy.h"
#include "../dynamics/PlaneNavigation.h"

namespace PlaneInstruments
{
	enum Dial { kSpeed, kHeight, kHeading, kClimb, kCount };
	inline constexpr const char* kNodes[kCount]={
		"PlaneDialSpeed","PlaneDialHeight","PlaneDialHeading","PlaneDialClimb"};
	struct Needles { float angle[kCount]; };
	inline Needles Read(const PlaneSpec::Aircraft& spec,float airspeed,const PlaneNavigation::Flight& flight)
	{
		const float speed=spec.dialKnots?AircraftHUD::Knots(airspeed):airspeed*2.2369363f;
		return {{PlaneNavigation::Dial(speed,0,spec.dialSpeed),
			PlaneNavigation::Dial(flight.clearance,0,spec.dialHeight),
			PlaneDynamics::kPi*.5f-flight.heading,
			PlaneNavigation::Dial(flight.climb,-spec.dialClimb,spec.dialClimb)}};
	}
}
