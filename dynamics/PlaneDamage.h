#pragma once
#include <cmath>
#include "PlaneSpec.h"

namespace PlaneDamagePolicy
{
	constexpr unsigned kProfile = PlaneSpec::kSmallPlane.profile;
	constexpr unsigned kHeavyProfile = PlaneSpec::kB29.profile;
	constexpr float kDentDepth = 14;
	constexpr unsigned kProps[] = {0x000C1E,0x000C1F};
	constexpr const char* kMarkers[] = {"smallplane_wing_l","smallplane_wing_r"};
	constexpr const char* kNodes[] = {"PlaneWingL","PlaneWingR"};
	constexpr const char* kCaps[] = {"PlaneFractureL","PlaneFractureR"};
	constexpr float kCenters[2][3] = {{80,342,122},{80,-342,122}};
	inline float Unit(float value) { return std::isfinite(value) ? (value<0?0:value>1?1:value) : 0; }
	inline bool Supports(unsigned profile) { return PlaneSpec::Find(profile)!=nullptr; }
	inline bool WingLoss(unsigned profile) { auto spec=PlaneSpec::Find(profile);return spec&&spec->wingLoss; }
	inline float Toughness(unsigned profile) { auto spec=PlaneSpec::Find(profile);return spec?spec->toughness:1.0f; }
	inline int Side(unsigned profile,float x,float y,float z) {
		auto spec=PlaneSpec::Find(profile);
		if (!spec||!std::isfinite(x)||!std::isfinite(y)||!std::isfinite(z)) return -1;
		return PlaneSpec::Inside(spec->wings,x,y,z) ? (y>0?0:1) : -1;
	}
	inline float Crash(float speed) {
		return std::isfinite(speed)&&speed>12 ? Unit((speed-12)*(speed-12)/(14*14)) : 0;
	}
	inline float Shot(float damage) { return Unit(damage/450); }
	//a hit in the nacelle band belongs to the engine whose shaft is nearest across the span
	inline int EngineSide(unsigned profile,float x,float y,float z) {
		auto spec=PlaneSpec::Find(profile);
		if (!spec||!std::isfinite(x)||!std::isfinite(y)||!std::isfinite(z)||!PlaneSpec::Inside(spec->nacelles,x,y,z)) return -1;
		int nearest=-1;float best=0;
		for (unsigned i=0;i<spec->engines&&i<PlaneSpec::kMaxEngines;++i) {
			float gap=std::fabs(y-spec->engineY[i]);
			if (nearest<0||gap<best) { nearest=(int)i;best=gap; }
		}
		return nearest;
	}
	inline const char* EngineName(unsigned profile,unsigned index) {
		auto spec=PlaneSpec::Find(profile);
		return spec&&index<spec->engines?spec->engineNames[index]:"";
	}
	inline float EngineCrash(float speed) {
		return std::isfinite(speed)&&speed>8 ? Unit((speed-8)*(speed-8)/(18*18)) : 0;
	}
	inline float EngineShot(float damage) { return Unit(damage/350); }
	inline unsigned Mask(const float (&damage)[2]) { return (damage[0]>=1?1u:0u)|(damage[1]>=1?2u:0u); }
	inline float Lift(float damage,bool missing) { return missing?.28f:1-.15f*Unit(damage); }
	inline const char* PropMarker(unsigned id) {
		for (unsigned i=0;i<2;++i) if (id==kProps[i]) return kMarkers[i];
		return nullptr;
	}
}
