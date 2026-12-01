#ifndef ROADSIDE_FX_TEST
#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameTasks.h"
#include "drivables/Log.h"
#endif
#include "RoadsideFx.h"
#include <cmath>
#include <cstddef>

namespace Drivables::RoadsideFx
{
	static bool s_attempted = false;
	static bool s_ready[kBandCount] = {};
	static bool s_woodReady[kBandCount] = {};

#ifndef ROADSIDE_FX_TEST
	static bool Start(TESObjectCELL* cell, const char* path, Matrix rotation, Point point)
	{
		return TempParticle::Spawn(cell, path, rotation, point, kLifetime, 1.0f);
	}
#endif

	void Warm()
	{
		if (s_attempted) return;
		auto loader = ModelLoader::GetSingleton();
		if (!loader) return;
		s_attempted = true;
		//retain each small speed band once; don't mutate shared emitter state on impact
		for (unsigned band = 0; band < kBandCount; ++band) {
			s_ready[band] = loader->LoadModel(kPaths[band], 0, true, false, false) != nullptr;
			Log("prop fx: preload %s %s", kPaths[band], s_ready[band] ? "ready" : "failed; smoke fallback");
			s_woodReady[band] = loader->LoadModel(kWoodPaths[band], 0, true, false, false) != nullptr;
			Log("prop fx: preload %s %s", kWoodPaths[band], s_woodReady[band] ? "ready" : "failed; crate retained");
		}
	}

	bool Spawn(TESObjectREFR* plant, const Impact& impact, bool wood)
	{
		if (!plant || !plant->parentCell || plant->IsDeleted() || plant->GetDisabled()) return false;
		auto point = impact.point;
		float dx = impact.direction.x, dy = impact.direction.y;
		if (!std::isfinite(point.x) || !std::isfinite(point.y) || !std::isfinite(point.z)
			|| !std::isfinite(dx) || !std::isfinite(dy) || !std::isfinite(impact.speed)) return false;
		float length = std::hypot(dx, dy);
		if (!std::isfinite(length)) return false;
		if (length > .001f) { dx /= length; dy /= length; }
		else { dx = 0; dy = 1; }
		//local +y carries the impact speed, +/-x clears the sides, +z stays vertical
		Matrix rotation{{{dy, dx, 0}, {-dx, dy, 0}, {0, 0, 1}}};
		float speed = impact.speed;
		if (speed < 0) speed = 0;
		if (speed > (kBandCount - 1) * kSpeedStep) speed = (kBandCount - 1) * kSpeedStep;
		unsigned band = (unsigned)(speed / kSpeedStep + .5f);
		bool started = (wood ? s_woodReady[band] : s_ready[band])
			&& Start(plant->parentCell, wood ? kWoodPaths[band] : kPaths[band], rotation, point);
		float launch = band * kSpeedStep + kSpeedStep * .5f + kForwardKick;
		if (wood) {
			if (started) Log("prop fx: crate started band %.0f impact %.2f launch %.2f dir %.3f/%.3f wood chips dust 2.4s",
				band*kSpeedStep,impact.speed,launch,dx,dy);
			return started;
		}
		Log("prop fx: fan %s band %.0f impact %.2f launch %.2f relative %.2f dir %.3f/%.3f sides 340 up 460 gravity isolated dust 2.4s",
			started ? "started" : "failed", band * kSpeedStep, impact.speed,
			launch, launch - impact.speed, dx, dy);
		return started;
	}
}
