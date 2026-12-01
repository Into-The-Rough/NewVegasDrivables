#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "TrafficHorn.h"
#include "audio/LoopApi.h"
#include "audio/SoundPlayback.h"
#include "drivables/Config.h"
#include "drivables/PatrolRoads.h"
#include "drivables/Log.h"
#include "drivables/VehicleProfiles.h"
#include "drivables/VehicleRefApi.h"
#include "drivables/RideApi.h"
#include "drivables/RideContinuation.h"
#include "drivables/RideNavigationAccess.h"
#include "drivables/HavokBodyApi.h"
#include "drivables/SceneApi.h"
#include "drivables/SceneQueries.h"
#include <cmath>
#include <cstring>

namespace Drivables::TrafficHorn {
	void Observe(State& state, TESObjectREFR* vehicle, const Config& config, float heading, float speed, bool enabled, float dt)
	{
		if (!vehicle || !std::isfinite(dt) || dt <= 0) return;
		dt = std::fmin(dt, .25f);
		bool stopped = std::isfinite(speed) && std::fabs(speed) < .5f;
		bool eligible = enabled && stopped && std::isfinite(heading) && !config.livingMount
			&& !config.boat && !config.fixedWing && !UsesRotorcraftPresentation(config) && !SoundDisabled(config.sndHorn);
		UInt32 obstruction = 0;
		bool road = PatrolRoads::TakeObstruction(vehicle->refID, obstruction);
		state.trace = std::fmax(0.0f, state.trace - dt);
		if (!eligible) {
			state.sensed = 0;
			state.poll = 0;
		} else if (road) {
			state.sensed = obstruction;
			state.poll = 0;
		} else {
			state.poll -= dt;
			if (state.poll <= 0) {
				state.poll = .5f;
				state.sensed = 0;
				auto continuation = RideContinuation::Capture();
				const NiVector3 at = vehicle->position;
				float forward = EffectiveDynamicsFrontDistance(config);
				float halfWidth = std::fmin(EffectiveDynamicsHalfTrack(config, 35), 150.0f);
				float s = std::sin(heading), c = std::cos(heading), nearest = 1;
				UInt32 filter = VehicleFilterInfo(vehicle, 37);
				UInt32 own = vehicle->refID, rider = RideDriverForVehicle(own);
				for (float height : {25.0f, 65.0f}) {
					for (float side : {-halfWidth, 0.0f, halfWidth}) {
						NiVector3 from(at.x + c * side, at.y - s * side, at.z + height);
						float fraction = 1;
						UInt32 hitID = 0;
						bool complete = false;
						SceneQueries::RayOutputs output{&fraction};
						output.ownerRefID = &hitID;
						output.complete = &complete;
						bool hit = SceneQueries::ProbeRay(RideNavigationAccess::RayContext(),
							{from, {from.x + s * (forward + 350), from.y + c * (forward + 350), from.z}, filter, true, own, rider}, output);
						if (!RideContinuation::Current(continuation)) return;
						if (!complete) {
							state.sensed = 0;
							Update(state, vehicle, config, 0, dt);
#if DRIVABLES_BUILD_MODE == 0
							if (state.trace <= 0) {
								state.trace = 5;
								Log("traffic horn check: %08X query incomplete", own);
							}
#endif
							return;
						}
						if (hit && fraction < nearest) {
							nearest = fraction;
							state.sensed = hitID;
						}
					}
				}
				if (UInt32 ride = RideVehicleForDriver(state.sensed)) state.sensed = ride;
			}
		}
#if DRIVABLES_BUILD_MODE == 0
		if (stopped && !config.livingMount && !SoundDisabled(config.sndHorn) && state.trace <= 0) {
			state.trace = 5;
			Log("traffic horn check: %08X enabled %u eligible %u ahead %08X wait %.1f cooldown %.1f source %s",
				vehicle->refID, enabled, eligible, state.sensed, state.waiting, state.cooldown, road ? "road" : "rays");
		}
#endif
		Update(state, vehicle, config, state.sensed, dt);
	}

	void Update(State& state, TESObjectREFR* vehicle, const Config& config, uint32_t blocker, float dt)
	{
		if (!std::isfinite(dt) || dt <= 0) return;
		dt = std::fmin(dt, .25f);
		state.cooldown = std::fmax(0.0f, state.cooldown - dt);
		if (!vehicle || config.livingMount || SoundDisabled(config.sndHorn)) blocker = 0;
		if (!blocker || blocker != state.blocker) state.waiting = 0;
		state.blocker = blocker;
		if (!blocker) return;
		state.waiting += dt;
		if (state.cooldown > 0 || state.waiting < 3.0f + (vehicle->refID % 3) * .5f) return;
		state.waiting = 0;
		state.cooldown = 1;
		TESObjectREFR* ahead = ResolveVehicleRef(blocker);
		//a living thing in the way is hooted at as a vehicle is
		if (!ahead)
			if (TESForm* form = LookupForm(blocker); form && form->IsActor() && form->GetIsReference()) ahead = static_cast<TESObjectREFR*>(form);
		if (!ahead || ahead == vehicle || ahead->IsDeleted() || ahead->GetDisabled() || (!ProfileForVehicle(ahead) && !ahead->IsActor())) return;
		if (vehicle->IsDeleted() || vehicle->GetDisabled()) return;
		state.cooldown = 12.0f + vehicle->refID % 9;
		uint32_t vehicleID = vehicle->refID;
		NiVector3 at = vehicle->position;
		char path[sizeof(config.sndHorn)];
		strcpy_s(path, config.sndHorn);
		bool ai = true, driving = false, passive = false;
		float gain = SoundPlayback::ListenerGainTo(at), loadGain = 1;
		if (gain < .02f) return;
		SoundPlayback::Source source{vehicleID, ai, driving, passive, gain, loadGain, false};
		Log("traffic horn: %08X waiting behind %08X", vehicleID, blocker);
		//sound callbacks only see snapshots, never the patrol binding or profile
		const float level = powf(10.0f, config.hornDb / 20.0f);
		if (path[strlen(path) - 1] == '\\') SoundPlayback::PlayRandomFromFolder(source, path, level, &at, false);
		else SoundPlayback::PlayOneShotVol(source, path, level, &at);
	}
}
