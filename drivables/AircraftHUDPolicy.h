#pragma once
#include "../dynamics/VertibirdHardpoints.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace AircraftHUD
{
	constexpr float kPi=3.14159265358979323846f;
	inline float Clamp(float x,float lo,float hi) { return x<lo?lo:x>hi?hi:x; }
	inline float Knots(float metresPerSecond) { return metresPerSecond*(3600.0f/1852.0f); }
	inline int Heading(float clockwiseRadians) {
		return (int)std::lround(std::fmod(std::remainder(clockwiseRadians,2*kPi)*180/kPi+360,360))%360;
	}
	struct Stores {
		VertibirdHardpoints::Payload payload=VertibirdHardpoints::kGuided;
		bool fitted=false, locked=false, low=false;
		int count=-1;	//inventory rounds for the payload, -1 when it feeds itself
		unsigned capacity = 0;
		float cooldown=0;
		const char* refusal="";
	};
	inline void PayloadReadout(char (&out)[80],const Stores& s) {
		char ready[16]="---";
		if(s.refusal&&*s.refusal)std::snprintf(ready,sizeof(ready),"%.8s",s.refusal);
		else if(s.fitted&&s.count==0)std::snprintf(ready,sizeof(ready),"EMPTY");
		else if(s.fitted&&s.low)std::snprintf(ready,sizeof(ready),"LOW");
		else if(s.fitted&&std::isfinite(s.cooldown)) {
			if(s.cooldown>0)std::snprintf(ready,sizeof(ready),"%.0fs",std::ceil(Clamp(s.cooldown,0,99)));
			else std::snprintf(ready,sizeof(ready),"%s",s.locked&&s.payload==VertibirdHardpoints::kGuided?"LOCK":"READY");
		}
		if (s.fitted && s.capacity)
			std::snprintf(out, 80, "%s %d/%u %s", VertibirdHardpoints::Label(s.payload), (std::max)(0, s.count), s.capacity, ready);
		else if (s.fitted && s.count > 0)
			std::snprintf(out,80,"%s x%d %s",VertibirdHardpoints::Label(s.payload),(std::min)(s.count,99),ready);
		else std::snprintf(out,80,"%s %s",VertibirdHardpoints::Label(s.payload),ready);
	}
}
