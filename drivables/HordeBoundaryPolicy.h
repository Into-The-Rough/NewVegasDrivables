#pragma once
#include <cmath>
#include <algorithm>

namespace Drivables::HordeBoundaryPolicy
{
	//fixed around the authored MDH arrival, well inside the copied landscape rectangle.
	constexpr float kCentreX=-34365.2f, kCentreY=-104194.1f;
	constexpr float kRadius=8500, kWarning=1400, kRelease=600;
	constexpr float kSpawnInset=180, kPickupInset=1000;
	struct State { bool repelling=false; float tick=0, flash=0; };
	struct Result { float vx=0, vy=0, warning=0, flash=0; bool changed=false, hit=false, tick=false; };
	inline bool Inside(float x, float y, float inset=0)
	{
		float dx=x-kCentreX, dy=y-kCentreY, radius=kRadius-inset;
		return std::isfinite(dx) && std::isfinite(dy) && radius>0 && dx*dx+dy*dy<=radius*radius;
	}
	inline Result Step(State& state, float x, float y, float vx, float vy, float dt)
	{
		Result out; out.vx=vx; out.vy=vy;
		if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(vx) || !std::isfinite(vy)
			|| !std::isfinite(dt) || dt<=0) return out;
		dt=(std::min)(dt,0.1f);
		float dx=x-kCentreX, dy=y-kCentreY, distance=std::sqrt(dx*dx+dy*dy);
		if (!std::isfinite(distance)) return out;
		state.flash=(std::max)(0.0f,state.flash-dt);
		if (distance<kRadius-kRelease) state.repelling=false;
		if (distance>=kRadius && !state.repelling) {
			state.repelling=true; out.hit=true; state.flash=0.4f;
		}
		out.warning=std::clamp((distance-(kRadius-kWarning))/kWarning,0.0f,1.0f);
		out.flash=state.flash/0.4f;
		state.tick-=dt;
		if (out.warning>0 && state.tick<=0) {
			out.tick=true; state.tick=0.8f-0.65f*out.warning;
		}
		if (!out.warning) state.tick=0;
		//the release band debounces contact effects; it must never keep pushing a car inside.
		if (!state.repelling || distance<kRadius) return out;
		float nx=dx/distance, ny=dy/distance, radial=vx*nx+vy*ny;
		//cancel outward drive every frame; tangential speed and faster inward motion survive.
		float depth=(std::max)(0.0f,distance-kRadius);
		float inward=(std::min)(8.0f,3.0f+depth*0.005f);
		if (radial>-inward) {
			out.vx=vx-nx*(radial+inward); out.vy=vy-ny*(radial+inward); out.changed=true;
		}
		return out;
	}
}
