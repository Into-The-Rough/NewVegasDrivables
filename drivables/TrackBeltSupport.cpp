#include "nvse/GameObjects.h"
#include "drivables/TrackBeltSupport.h"
#include "drivables/CarCrush.h"
#include "drivables/Config.h"
#include "drivables/Log.h"
#include "drivables/SceneApi.h"
#include "drivables/Tracks.h"
#include <cmath>

namespace Drivables::TrackBeltSupport {
	using TrackBeltStops::Stop;
	constexpr unsigned kSlots = 6;
	constexpr float kTracePeriod = 1.0f;
	//havok velocity in a metre a second
	constexpr float kHavokPerMetre = 70.0f / kGameUnitsPerHavok;

	struct Belt {
		UInt32 vehicle = 0;
		UInt8* root = nullptr;
		TESForm* base = nullptr;
		Stop stops[TrackBeltStops::kMax];
		bool left[TrackBeltStops::kMax] = {};
		unsigned count = 0;
	};

	struct Frame {
		UInt32 vehicle = 0, frame = 0;
		unsigned cast = 0, count = 0;
		Ground grounds[TrackBeltStops::kMax];
	};

	struct Trace {
		UInt32 vehicle = 0;
		float time = 0, carried = 0, peak = 0, deepest = 0, deepestX = 0, gripped = 0, gripPeak = 0;
		unsigned cast = 0, hits = 0, engaged[2] = {}, held = 0;
	};

	static Belt s_belts[kSlots];
	static unsigned s_next = 0;
	static Frame s_frame;
	static Trace s_trace;

	static const char* FitName(TrackBeltStops::Fit fit)
	{
		return fit == TrackBeltStops::kFits ? "fits" : fit == TrackBeltStops::kGroundRun ? "end run on the ground run"
																						 : "rests inside its stops";
	}

	static Belt* Bind(TESObjectREFR* vehicle, const Config& config, UInt8* root)
	{
		for (Belt& belt : s_belts)
			if (belt.vehicle == vehicle->refID && belt.root == root && belt.base == vehicle->baseForm) return &belt;
		Belt& belt = s_belts[s_next++ % kSlots];
		belt = Belt();
		belt.vehicle = vehicle->refID;
		belt.root = root;
		belt.base = vehicle->baseForm;
		Tracks::BeltRun runs[2];
		if (!Tracks::LowerRuns(vehicle, config, root, runs)) {
			Log("track stops: %08X no lower run, belt stops off", vehicle->refID);
			return &belt;
		}
		TrackBeltStops::Fit fit[2];
		float span[2], end[2];
		for (unsigned side = 0; side < 2; side++) {
			Stop* stops = belt.stops + belt.count;
			unsigned count = TrackBeltStops::Build(runs[side].stations, runs[side].count, runs[side].ground,
				config.travelF, config.travelR, config.wheelRadF, config.wheelRadR, stops);
			fit[side] = TrackBeltStops::Check(stops, count);
			span[side] = end[side] = INFINITY;
			for (unsigned i = 0; i < count; i++) {
				float& low = stops[i].sprung ? span[side] : end[side];
				if (stops[i].z < low) low = stops[i].z;
				belt.left[belt.count + i] = side == 0;
			}
			belt.count += count;
		}
		bool fits = fit[0] == TrackBeltStops::kFits && fit[1] == TrackBeltStops::kFits;
		if (!fits) belt.count = 0;
		Log("track stops: %08X %s, thickness %.2f, rest clearance span/end L %.2f/%.2f %s, R %.2f/%.2f %s",
			vehicle->refID, fits ? "on" : "off", config.trackBeltThickness, span[0], end[0], FitName(fit[0]), span[1],
			end[1], FitName(fit[1]));
		return &belt;
	}

	//a crushable car's surfaces are the climb's
	static bool CrushTarget(TESObjectREFR* ref)
	{
		return ref && (CarCrush::IsReady(ref->refID) || CarCrush::IsBound(ref->refID));
	}

	void Sample(TESObjectREFR* vehicle, TESObjectREFR* ignore, const Config& config, UInt32 filterInfo,
		const NiTransform* pose, const SceneQueries::Context& context)
	{
		s_frame.vehicle = 0;
		s_frame.cast = s_frame.count = 0;
		if (!vehicle || !pose || !config.tracked || !(config.trackBeltThickness > 0) || !std::isfinite(pose->scale)
			|| pose->scale <= 0) return;
		const NiTransform& world = *pose;
		UInt8* root = GetVehicleNode(vehicle);
		Belt* belt = root ? Bind(vehicle, config, root) : nullptr;
		if (!belt) return;
		s_frame.vehicle = vehicle->refID;
		s_frame.frame = context.frame;
		GroundProbePolicy policy;
		policy.axleSupport = true;
		policy.vehicleReach = true;
		policy.vehicleReachZ = -INFINITY;
		policy.isVehicleRef = CrushTarget;
		for (unsigned i = 0; i < belt->count; i++) {
			const Stop& stop = belt->stops[i];
			NiVector3 face(world.rotate.MultiplyVector(
				_mm_set_ps(0, stop.z * world.scale, stop.y * world.scale, stop.x * world.scale)));
			face.x += world.translate.x;
			face.y += world.translate.y;
			face.z += world.translate.z;
			policy.axleZ = TrackBeltStops::Ceiling(stop, face.z);
			float height = 0;
			NiVector3 normal(0, 0, 0);
			s_frame.cast++;
			if (!SceneQueries::ProbeGroundSelected(context, {{face.x, face.y, policy.axleZ}, filterInfo, vehicle, ignore, &policy},
					{&height, nullptr, nullptr, nullptr, nullptr, &normal}))
				continue;
			Ground& ground = s_frame.grounds[s_frame.count];
			if (!TrackBeltStops::FaceNormal(normal.x, normal.y, normal.z, ground.normal)) continue;
			ground.stop = stop;
			ground.ground = height;
			ground.left = belt->left[i];
			s_frame.count++;
		}
	}

	unsigned Grounds(UInt32 vehicle, UInt32 frame, const Ground*& out)
	{
		out = s_frame.grounds;
		return vehicle && vehicle == s_frame.vehicle && frame == s_frame.frame ? s_frame.count : 0;
	}

	void Note(UInt32 vehicle, bool player, const Ground* grounds, const float* gaps, const float* impulses,
		unsigned count, float massInverse, float dt, bool held, float gripped)
	{
#if DRIVABLES_BUILD_MODE != 0
		return;
#endif
		if (!player || !grounds || !gaps || !impulses || vehicle != s_frame.vehicle || !(dt > 0)
			|| !(massInverse > 0)) return;
		if (s_trace.vehicle != vehicle) {
			s_trace = Trace();
			s_trace.vehicle = vehicle;
		}
		float total = 0;
		for (unsigned i = 0; i < count; i++) {
			if (!(impulses[i] > 0)) continue;
			total += impulses[i];
			s_trace.engaged[grounds[i].left ? 0 : 1]++;
			if (s_trace.engaged[0] + s_trace.engaged[1] == 1 || gaps[i] < s_trace.deepest) {
				s_trace.deepest = gaps[i];
				s_trace.deepestX = grounds[i].stop.x;
			}
		}
		//share of the hull's weight the stations carried this step
		float share = total * massInverse / (9.81f * kHavokPerMetre * dt);
		s_trace.carried += share * dt;
		if (share > s_trace.peak) s_trace.peak = share;
		if (held) {
			float took = gripped * massInverse / kHavokPerMetre;
			s_trace.held++;
			s_trace.gripped += took;
			if (took > s_trace.gripPeak) s_trace.gripPeak = took;
		}
		s_trace.cast += s_frame.cast;
		s_trace.hits += s_frame.count;
		s_trace.time += dt;
		if (s_trace.time < kTracePeriod) return;
		if (s_trace.engaged[0] + s_trace.engaged[1])
			Log("track stops: veh %08X cast %u hit %u engaged L %u R %u, deepest %.1f at x %.0f, carried %.2f peak %.2f of the weight, held %u frames, grip took %.4f peak %.4f m/s a frame",
				vehicle, s_trace.cast, s_trace.hits, s_trace.engaged[0], s_trace.engaged[1], s_trace.deepest,
				s_trace.deepestX, s_trace.carried / s_trace.time, s_trace.peak, s_trace.held,
				s_trace.held ? s_trace.gripped / s_trace.held : 0.0f, s_trace.gripPeak);
		s_trace = Trace();
		s_trace.vehicle = vehicle;
	}

	void Forget(UInt32 vehicleID)
	{
		if (!vehicleID) return;
		for (Belt& belt : s_belts)
			if (belt.vehicle == vehicleID) belt = Belt();
		if (s_frame.vehicle == vehicleID) s_frame = Frame();
		if (s_trace.vehicle == vehicleID) s_trace = Trace();
	}

	void Reset()
	{
		for (Belt& belt : s_belts) belt = Belt();
		s_next = 0;
		s_frame = Frame();
		s_trace = Trace();
	}
}
