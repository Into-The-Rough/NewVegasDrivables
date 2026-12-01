#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "drivables/RiderWalks.h"
#include "drivables/JourneyPackages.h"
#include "drivables/SceneApi.h"
#include "Log.h"
#include <cmath>

namespace Drivables::RiderWalks {
	namespace {
		//as many walkers as the walk pool has leases
		constexpr unsigned kSlots = 8;
		constexpr float kCheckInterval = 1.0f;
		//refusals in a row before a walker is let go
		constexpr unsigned kRefusals = 3;

		struct Walk {
			uint32_t rider = 0, base = 0, destination = 0;
			float x = 0, y = 0, radius = 0, age = 0;
			unsigned refused = 0;
			bool run = false;
		};

		Walk s_walks[kSlots];
		float s_check = 0;

		void Release(Walk& w, const char* why)
		{
			JourneyPackages::End(w.rider, JourneyPackages::Pool::Walk);
			Log("rider walks: %08X %s", w.rider, why);
			w = {};
		}
	}

	void Start(uint32_t rider, uint32_t riderBase, uint32_t destination, float x, float y, float radius, bool run)
	{
		if (!rider || !riderBase || !destination) return;
		Walk* slot = nullptr;
		for (Walk& w : s_walks)
			if (w.rider == rider || (!slot && !w.rider)) slot = &w;
		if (!slot) {
			//the longest walking rider gives its lease to the newest
			slot = &s_walks[0];
			for (Walk& w : s_walks)
				if (w.age > slot->age) slot = &w;
			Release(*slot, "stops walking for a newer walker");
		}
		//a walk asked for again keeps its age and refusals, only where it ends may move
		if (slot->rider == rider && slot->destination == destination) {
			slot->x = x, slot->y = y, slot->radius = radius, slot->run = run;
			return;
		}
		*slot = {rider, riderBase, destination, x, y, radius, 0, 0, run};
		s_check = 0;
	}

	void Stop(uint32_t rider)
	{
		for (Walk& w : s_walks)
			if (rider && w.rider == rider) Release(w, "stops walking to get on its ride");
	}

	void StopTo(uint32_t destination)
	{
		for (Walk& w : s_walks)
			if (destination && w.rider && w.destination == destination) Release(w, "stops walking, where it was going is gone");
	}

	void Update(float dt)
	{
		if (!(dt > 0)) return;
		for (Walk& w : s_walks)
			if (w.rider) w.age += dt;
		s_check -= dt;
		if (s_check > 0) return;
		s_check = kCheckInterval;
		for (Walk& w : s_walks) {
			if (!w.rider) continue;
			TESForm* form = LookupForm(w.rider);
			Actor* actor = form && form->IsActor() ? static_cast<Actor*>(form) : nullptr;
			if (!actor || actor->IsDeleted() || actor->GetDisabled() || actor->GetDead()) {
				Release(w, "is gone");
				continue;
			}
			float dx = actor->position.x - w.x, dy = actor->position.y - w.y;
			if (dx * dx + dy * dy <= w.radius * w.radius) {
				Release(w, "arrived");
				continue;
			}
			//the engine puts the rider's own package back whenever it reevaluates, the lease is set again each check
			auto result = JourneyPackages::Set(w.rider, w.base, JourneyPackages::Kind::Travel, w.destination, (unsigned)w.radius,
				JourneyPackages::Pool::Walk, w.run);
			if (result == JourneyPackages::Result::Installed || result == JourneyPackages::Result::Busy) w.refused = 0;
			else if (++w.refused >= kRefusals) Release(w, "cannot be sent on its way");
		}
	}

	void Clear()
	{
		for (Walk& w : s_walks)
			if (w.rider) JourneyPackages::End(w.rider, JourneyPackages::Pool::Walk);
		for (Walk& w : s_walks) w = {};
		s_check = 0;
	}
}
