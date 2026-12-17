#include "internal/prefix.h"
#include "nvse/PluginAPI.h"
#include "internal/havok.h"
#include "drivables/Config.h"
#include "dynamics/TumbleCore.h"
#include "dynamics/TyrePatch.h"
#include "dynamics/SkidMarks.h"
#include "dynamics/SuspensionContactShadow.h"
#include "dynamics/RestingSuspension.h"
#include "audio/FnvImpactBackend.h"
#include "drivables/CoreState.h"
#include "drivables/HavokPhysics.h"
#include "drivables/SceneApi.h"
#include "drivables/SceneQueries.h"
#include "drivables/SuspensionSpringState.h"
#include "drivables/SupportRide.h"
#include "drivables/LooseBodies.h"
#include "drivables/SupportEnergyDiagnostics.h"
#include "drivables/SupportDiagnostics.h"
#include "drivables/Log.h"
#include "dynamics/SupportFrameCore.h"
#include "dynamics/SupportSuspension.h"
#include "dynamics/RollingWheelContact.h"
#include "dynamics/TravelStopCore.h"
#include "dynamics/CompliantTravelStop.h"
#include "dynamics/CompliantSuspension.h"
#include "dynamics/CompliantTyre.h"
#include "dynamics/RoadHandling.h"
#include "dynamics/EasyRoads.h"
#include "drivables/HullStrikes.h"
#include "drivables/EasyBikes.h"
#include "dynamics/MotorcycleRoadRecovery.h"
#include "drivables/RideControls.h"
#include <cmath>

namespace Drivables::SupportRide
{
	using namespace SupportFrameCore;

	struct Wheel
	{
		bool valid = false;
		//the tyre is on the surface within its travel
		bool touches = false;
		float point[3] = {};
		float normal[3] = {};
		float compression = 0;
		float contactOffset = 0, refinedRise = 0;
		float tyreDeflection = -1;
		float support = 0;
		float springLoad = 0;
		float stopLoad = 0;
		float previous = 0;
		float rate = 0;
		bool previousValid = false;
	};

	struct State
	{
		UInt32 body = 0;
		UInt32 sampleFrame = 0;
		Frame frame;
		Wheel wheel[4];
		UInt32 basisFrame = 0;
		Frame basis;
		TravelStopCore::Lead lead[4];
		bool engaged = false;
		bool offLevel = false;
		bool twoWheels = false;
		bool motorcycleRoad = false;
		bool rollingTyres = false;
		bool compliant = false;
		float logWait = 0;
		MotorcycleRoadRecovery::State recovery;
		float recoveryDelta = 0;
		float roadBlend = 0, roadSupport = 0, roadDamping = 0, roadPitchDelta = 0;
		float easyLevel = 0, leanTaken = 0, leanQuiet = 0;
	};

	static State s_state;
	//havok units per second a corner past its stop is pushed back out, 1 m/s
	constexpr float kStopRecovery = 70.0f / kGameUnitsPerHavok;

	bool SingleTrack()
	{
		return s_cfg.supportRide && s_cfg.bicycle && !s_cfg.deckPropulsion && !s_cfg.hoverBike;
	}

	static bool MotorcycleRoadAssist()
	{
		return s_cfg.bicycle && s_cfg.motorcycle && !s_cfg.hoverBike;
	}

	static bool Compliant()
	{
		return s_cfg.compliantSuspension && !SingleTrack()
			&& CompliantSuspension::ValidDroop(s_cfg.springDroopF, s_cfg.wheelTravelDownF)
			&& CompliantSuspension::ValidDroop(s_cfg.springDroopR, s_cfg.wheelTravelDownR)
			&& CompliantSuspension::ValidTravel(s_cfg.travelF, s_cfg.springCompressionF, s_cfg.wheelTravelUpF, s_cfg.wheelBumpStartF)
			&& CompliantSuspension::ValidTravel(s_cfg.travelR, s_cfg.springCompressionR, s_cfg.wheelTravelUpR, s_cfg.wheelBumpStartR);
	}

	bool Enabled()
	{
		return s_cfg.supportRide && s_cur == &s_playerSession && HkActive() && s_hkBody
			&& s_hkRoot && !s_cur->flightAuthority && UsesTyreContact(s_cfg)
			&& !UsesSuspensionContactAuthority(s_cfg);
	}

	bool Engaged()
	{
		bool singleTrack = SingleTrack();
		return Enabled() && s_state.frame.valid && s_state.body == (UInt32)s_hkBody
			&& s_state.twoWheels == singleTrack
			&& s_state.motorcycleRoad == MotorcycleRoadAssist()
			&& s_state.rollingTyres == (singleTrack || s_cfg.rollingTyreSupport)
			&& s_state.compliant == Compliant()
			&& DrivablesFrame() - s_state.sampleFrame <= 1;
	}

	bool Clear()
	{
		if (!Enabled() || s_state.body != (UInt32)s_hkBody || DrivablesFrame() - s_state.sampleFrame > 1) return false;
		for (int w = 0; w < 4; w++)
			if (s_state.wheel[w].touches) return false;
		return true;
	}

	bool Touching()
	{
		if (!Enabled() || s_state.body != (UInt32)s_hkBody || DrivablesFrame() - s_state.sampleFrame > 1) return false;
		for (int w = 0; w < 4; w++)
			if (s_state.wheel[w].touches) return true;
		return false;
	}

	float TouchingSupport()
	{
		if (!Engaged()) return 0;
		float total = 0;
		if (s_state.twoWheels) {
			for (int w : {0, 2})
				if (s_state.wheel[w].valid && s_state.wheel[w].touches)
					total += s_state.wheel[w].support;
			return total * 0.5f;
		}
		for (int w = 0; w < 4; w++)
			if (s_state.wheel[w].valid && s_state.wheel[w].touches)
				total += s_state.wheel[w].support;
		return total * 0.25f;
	}

	bool OffLevel()
	{
		return Engaged() && s_state.frame.up[2] < kWorldLevelUp;
	}

	float EasyLevel(const void* body)
	{
		return Engaged() && (UInt32)body == s_state.body ? s_state.easyLevel : 0;
	}

	static void BodyAxes(const hkpMotion& motion, float forward[3], float left[3], float up[3])
	{
		const auto& rotation = motion.motionState.transform.rotation;
		for (int i = 0; i < 3; i++) {
			forward[i] = rotation.cr[0][i];
			left[i] = rotation.cr[1][i];
			up[i] = rotation.cr[2][i];
		}
	}

	float Up(float worldUp)
	{
		if (!Engaged()) return worldUp;
		float forward[3], left[3], up[3];
		BodyAxes(((hkpRigidBody*)s_hkBody)->motion, forward, left, up);
		return Dot(up, s_state.frame.up);
	}

	void QueryUp(NiVector3& out)
	{
		if (Engaged()) out = NiVector3(s_state.frame.up[0], s_state.frame.up[1], s_state.frame.up[2]);
		else out = NiVector3(0, 0, 1);
	}

	bool RoadPitch(float& degrees)
	{
		if (!Engaged()) return false;
		float z = s_state.frame.forward[2];
		degrees = asinf(z < -1.0f ? -1.0f : (z > 1.0f ? 1.0f : z)) * 57.29578f;
		return true;
	}

	bool SurfaceUp(float& z)
	{
		if (!Engaged()) return false;
		z = s_state.frame.up[2];
		return true;
	}

	void Reset()
	{
		s_state = State();
	}

	void ForgetRates()
	{
		for (auto& wheel : s_state.wheel) {
			wheel.previousValid = false;
			wheel.rate = 0;
			wheel.tyreDeflection = -1;
		}
		for (auto& lead : s_state.lead) lead = TravelStopCore::Lead();
	}

	static void Release()
	{
		s_state.recovery = {};
		for (int w = 0; w < 4; w++) {
			s_hkSuspN[w] = 0;
			s_state.wheel[w] = Wheel();
		}
		for (auto& lead : s_state.lead) lead = TravelStopCore::Lead();
		s_state.frame = Frame();
	}

	static void Trace(TESObjectREFR* veh, float dt, const float up[3], const float forward[3])
	{
		bool engaged = s_state.frame.valid;
		bool offLevel = engaged && s_state.frame.up[2] < kWorldLevelUp;
		bool changed = engaged != s_state.engaged || offLevel != s_state.offLevel;
		s_state.engaged = engaged;
		s_state.offLevel = offLevel;
		//a wheel stop carrying load is a short event, trace every frame of it
		bool rigid = false;
		for (int w = 0; w < 4 && !rigid; w++) rigid = s_state.wheel[w].valid && s_state.wheel[w].stopLoad > 0;
		s_state.logWait -= dt;
		if (!changed && !rigid && s_state.logWait > 0) return;
		s_state.logWait = s_state.recovery.remaining > 0 ? 0.05f
			: (engaged && s_state.frame.up[2] < 0.99f ? 0.1f : 1.0f);
		const Wheel* w = s_state.wheel;
		//keep the baseline trace fields, havok owns belly contact
		Log("support: %08X %s mask %X n %.2f/%.2f/%.2f rel %.2f u %.1f/%.1f/%.1f/%.1f spring %.0f/%.0f/%.0f/%.0f stop %.0f/%.0f/%.0f/%.0f skid %d/%.0f peak %.0f@%.0f/%.0f at %.1f/%.1f/%.1f fwd %.3f/%.3f/%.3f road %.2f/%.2f damping %.2f pitch-delta %.4f hop %.3f/%.4f catch %u",
			veh->refID, engaged ? (offLevel ? "off-level" : "level") : "free", s_state.frame.mask,
			s_state.frame.up[0], s_state.frame.up[1], s_state.frame.up[2],
			engaged ? Dot(up, s_state.frame.up) : 0.0f,
			w[0].valid ? w[0].compression : -99.0f, w[1].valid ? w[1].compression : -99.0f,
			w[2].valid ? w[2].compression : -99.0f, w[3].valid ? w[3].compression : -99.0f,
			w[0].springLoad, w[1].springLoad, w[2].springLoad, w[3].springLoad,
			w[0].stopLoad, w[1].stopLoad, w[2].stopLoad, w[3].stopLoad,
			0, 0.0, 0.0, 0.0, 0.0, veh->position.x, veh->position.y, veh->position.z,
			forward[0], forward[1], forward[2], s_state.roadBlend, s_state.roadSupport,
			s_state.roadDamping, s_state.roadPitchDelta, s_state.recovery.remaining, s_state.recoveryDelta, s_state.recovery.catching ? 1u : 0u);
	}

	void Apply(TESObjectREFR* veh, float dt, float front, float rear, float half)
	{
		s_state.recoveryDelta = 0;
		s_state.roadBlend = s_state.roadSupport = s_state.roadDamping = s_state.roadPitchDelta = 0;
		s_state.easyLevel = 0;
		if (!veh || !Enabled() || !std::isfinite(dt) || dt <= 0) { Release(); return; }
		hkpRigidBody* body = (hkpRigidBody*)s_hkBody;
		hkpMotion& motion = body->motion;
		if ((motion.type != hkpMotion::kMotionType_Box && motion.type != hkpMotion::kMotionType_Sphere)
			|| motion.bodyMassInv <= 0) { Release(); return; }
		SupportEnergyDiagnostics::Observe(SupportEnergyDiagnostics::kOther);
		bool singleTrack = SingleTrack();
		bool motorcycleRoad = MotorcycleRoadAssist();
		bool rollingTyres = singleTrack || s_cfg.rollingTyreSupport;
		bool compliant = Compliant();
		if (s_state.body != (UInt32)s_hkBody || s_state.twoWheels != singleTrack
			|| s_state.motorcycleRoad != motorcycleRoad
			|| s_state.rollingTyres != rollingTyres || s_state.compliant != compliant) {
			Release();
			s_state.body = (UInt32)s_hkBody;
			s_state.twoWheels = singleTrack;
			s_state.motorcycleRoad = motorcycleRoad;
			s_state.rollingTyres = rollingTyres;
			s_state.compliant = compliant;
			if (s_cfg.compliantSuspension)
				Log("support model: %08X coupled springs/buffers %u compression %.2f/%.2f bump %.2f/%.2f, joint work in stops, approach predicts gravity",
					veh->refID, compliant ? 1u : 0u, s_cfg.springCompressionF, s_cfg.springCompressionR, s_cfg.wheelBumpStartF, s_cfg.wheelBumpStartR);
			if (compliant)
				Log("support reach: %08X physical droop %.2f/%.2f, refined rolling contact, series tyre compliance, remote ground carries no force or support",
					veh->refID, s_cfg.springDroopF, s_cfg.springDroopR);
			Log("support: %08X hull contacts havok, wheel stops %u compliant, rolling samples %u", veh->refID, singleTrack ? 2u : 4u,
				rollingTyres ? RollingWheelContact::kSamples : 1u);
		}
		if (DrivablesFrame() - s_state.sampleFrame != 1) s_state.recovery = {};
		s_state.sampleFrame = DrivablesFrame();
		float mass = 1.0f / motion.bodyMassInv;
		float forward[3], left[3], up[3];
		BodyAxes(motion, forward, left, up);
		const auto& origin = motion.motionState.transform.translation;
		SceneQueries::Context query;
		query.driveBody = s_hkBody;
		query.frame = DrivablesFrame();
		query.up = NiVector3(up[0], up[1], up[2]);
		query.looseBody = LooseBodies::SeeThrough;
		UInt32 filter = VehicleFilterInfo(veh, 37);
		Contact contacts[4];
		float travel[4] = {}, compressionLimit[4] = {};
		for (int w = 0; w < 4; w++) {
			Wheel& wheel = s_state.wheel[w];
			wheel.valid = wheel.touches = false;
			wheel.contactOffset = wheel.refinedRise = 0;
			wheel.springLoad = wheel.stopLoad = 0;
			if (singleTrack && (w & 1)) {
				wheel.previousValid = false;
				continue;
			}
			bool frontAxle = w < 2;
			float ax = frontAxle ? front : -rear;
			float axleHalf = SuspensionContactShadow::AxleHalfTrack(w, half,
				s_cfg.suspensionHalfTrackF, s_cfg.suspensionHalfTrackR);
			float ay = singleTrack ? 0 : ((w & 1) ? -axleHalf : axleHalf);
			travel[w] = frontAxle ? s_cfg.travelF : s_cfg.travelR;
			if (travel[w] < 3.5f) travel[w] = 3.5f;
			float physical = frontAxle ? s_cfg.springCompressionF : s_cfg.springCompressionR;
			float bump = frontAxle ? s_cfg.wheelBumpStartF : s_cfg.wheelBumpStartR;
			compressionLimit[w] = (singleTrack || compliant) && std::isfinite(physical) && physical > 0
					&& physical <= travel[w] && std::isfinite(bump) && bump >= 0 && bump < physical
				? physical
				: travel[w];
			float radius = frontAxle ? s_cfg.wheelRadF : s_cfg.wheelRadR;
			float above = travel[w] + (radius > 0 ? radius : 0);
			float below = travel[w] + kReleaseOvertravel;
			float datum[3];
			for (int i = 0; i < 3; i++)
				datum[i] = (&origin.x)[i] * kGameUnitsPerHavok + forward[i] * ax + left[i] * ay;
			//the flight cast owns whole-body envelopes, not a narrow rolling tyre; reuse filtered rays.
			unsigned samples = rollingTyres && std::isfinite(radius) && radius > 0
				? RollingWheelContact::kSamples : 1;
			RollingWheelContact::Sample selected;
			RollingWheelContact::Sample seed;
			float potential = 0;
			selected.compression = -below;
			bool found = false;
			auto probe = [&](float offset, RollingWheelContact::Sample& hit) {
				float rise = samples > 1 ? RollingWheelContact::Rise(offset, radius) : 0;
				NiVector3 from, to;
				for (int i = 0; i < 3; ++i) {
					(&from.x)[i] = datum[i] + forward[i] * offset + up[i] * above;
					(&to.x)[i] = datum[i] + forward[i] * offset - up[i] * below;
				}
				float fraction = 1;
				UInt32 actor = 0;
				NiVector3 normal(0, 0, 0);
				bool supports = false;
				bool complete = false;
				UInt8* hitBody = nullptr;
				bool hitRay = SceneQueries::ProbeSupportRay(query, {from, to, filter},
					{&fraction, &actor, nullptr, nullptr, &hitBody, &normal, &complete, &supports});
				if (offset == 0)
					SupportDiagnostics::RecordRay(query, {from, to, filter},
						{veh->refID, static_cast<uint32_t>(w), fraction, static_cast<uint32_t>(actor), reinterpret_cast<uintptr_t>(hitBody),
							{normal.x, normal.y, normal.z}, hitRay, complete, supports});
				if (!hitRay
					|| actor || !supports || !std::isfinite(fraction) || fraction < 0 || fraction > 1) return false;
				float n[3] = {normal.x, normal.y, normal.z};
				if (Normalize(n) <= 0) return false;
				if (Dot(n, up) < 0)
					for (int i = 0; i < 3; ++i) n[i] = -n[i];
				float distance = fraction * (above + below);
				hit.offset = offset;
				hit.compression = above - distance - rise;
				for (int i = 0; i < 3; ++i) {
					hit.point[i] = (&from.x)[i] - up[i] * distance;
					hit.normal[i] = n[i];
				}
				return true;
			};
			for (unsigned sample = 0; sample < samples; ++sample) {
				RollingWheelContact::Sample hit;
				float offset = samples > 1 ? RollingWheelContact::Offset(sample, radius) : 0;
				if (!probe(offset, hit)) continue;
				if (compliant && samples > 1) {
					float candidate = RollingWheelContact::Potential(hit, radius, forward, up);
					if (!found || candidate > potential + radius * 0.0001f
						|| (std::fabs(candidate - potential) <= radius * 0.0001f && hit.compression > seed.compression)) {
						seed = hit;
						potential = candidate;
					}
				}
				if (!found || hit.compression > selected.compression) selected = hit;
				found = true;
			}
			if (found) {
				float coarse = selected.compression;
				if (compliant && samples > 1 && potential > selected.compression + radius * 0.0001f) {
					RollingWheelContact::Refine(radius, seed, probe);
					if (seed.compression > selected.compression) selected = seed;
				}
				wheel.contactOffset = selected.offset;
				wheel.refinedRise = selected.compression - coarse;
				for (int i = 0; i < 3; ++i) wheel.point[i] = selected.point[i];
				if (samples > 1) RollingWheelContact::Normal(selected.offset, radius, forward, up, selected.normal,
					wheel.normal, compliant ? RollingWheelContact::kRefinedFaceTolerance : RollingWheelContact::kFaceTolerance);
				else
					for (int i = 0; i < 3; ++i) wheel.normal[i] = selected.normal[i];
			}
			float best = selected.compression;
			wheel.compression = best;
			wheel.touches = found && -best <= travel[w];
			wheel.support = found ? Support(best, travel[w]) : 0;
			if (compliant && !CompliantSuspension::Reaches(best, frontAxle ? s_cfg.springDroopF : s_cfg.springDroopR))
				wheel.support = 0;
			if (wheel.support <= 0) {
				wheel.previousValid = false;
				wheel.tyreDeflection = -1;
				continue;
			}
			for (int i = 0; i < 3; ++i) contacts[w].normal[i] = wheel.normal[i];
			contacts[w].valid = true;
			wheel.valid = true;
		}
		s_state.frame = Build(contacts, forward, left, up);
		bool recoveryEligible = motorcycleRoad && !s_cur->passiveMotion && !s_mountPhase
			&& !s_rollover && !s_hkRollover.active && s_jumpGrace <= 0
			&& !RideControls::Held(RideControls::Action::Jump)
			&& !s_cur->motorcyclePitch.leanBack && !s_cur->motorcyclePitch.gestureArmed
			&& !s_cur->motorcyclePitch.backHeld;
		auto recover = [&](float scale, const float corrected[3]) {
			if (scale <= 0) return;
			float delta[3];
			for (int i = 0; i < 3; ++i) delta[i] = (corrected[i] - (&motion.angVelocity.x)[i]) * scale;
			hkVector4 velocity(motion.angVelocity.x + delta[0], motion.angVelocity.y + delta[1],
				motion.angVelocity.z + delta[2], 0);
			motion.SetAngularVelocity(&velocity);
			s_state.recoveryDelta = std::sqrt(Dot(delta, delta));
		};
		auto correction = [&](float corrected[3]) {
			float current[3] = {motion.angVelocity.x, motion.angVelocity.y, motion.angVelocity.z};
			float load = 0;
			for (int w = 0; w < 4; ++w) {
				const Wheel& wheel = s_state.wheel[w];
				if ((s_state.frame.mask & (1u << w)) && wheel.compression >= -travel[w])
					load += wheel.springLoad + wheel.stopLoad;
			}
			bool landing = s_cur->motorcycleLanding.remaining > 0;
			bool grounded = s_state.frame.valid && !s_airborne && load > mass * 9.81f * 0.05f
				&& Dot(up, s_state.frame.up) >= (landing ? 0.65f : 0.94f);
			MotorcycleRoadRecovery::Advance(s_state.recovery, recoveryEligible,
				grounded, s_state.frame.valid ? s_state.frame.up : nullptr, EasyBikes::Preset(s_cfg), dt, landing);
			return MotorcycleRoadRecovery::Correct(s_state.recovery, EasyBikes::Preset(s_cfg),
				up, left, current, dt, corrected);
		};
		if (!s_state.frame.valid) {
			float corrected[3];
			if (correction(corrected)) recover(1, corrected);
			SupportEnergyDiagnostics::Observe(SupportEnergyDiagnostics::kAssist);
			for (int w = 0; w < 4; w++) {
				s_hkSuspN[w] = 0;
				s_state.wheel[w].valid = false;
				s_state.wheel[w].tyreDeflection = -1;
			}
			for (auto& lead : s_state.lead) lead = TravelStopCore::Lead();
			Trace(veh, dt, up, forward);
			return;
		}
		for (int w = 0; w < 4; w++)
			if (!(s_state.frame.mask & (1u << w))) {
				s_state.wheel[w].valid = false;
				s_state.wheel[w].previousValid = false;
				s_state.wheel[w].tyreDeflection = -1;
			}
		//on steep track the springs stay fully squashed, the stop keeps the body off the curve
		if (s_state.frame.up[2] < kWorldLevelUp && s_cfg.supportSteepTravel > 0)
			for (int w = 0; w < 4; w++)
				if (travel[w] > s_cfg.supportSteepTravel) travel[w] = s_cfg.supportSteepTravel;
		float freq = s_cfg.rideFrequencyHz > 0.05f ? s_cfg.rideFrequencyHz : 1.8f;
		float zeta = s_cfg.rideDampingRatio > 0.05f ? s_cfg.rideDampingRatio : 0.30f;
		RoadHandling::Tune road = RoadHandling::Resolve(EasyBikes::Preset(s_cfg), s_state.frame.up[2], motorcycleRoad);
		bool loose = s_cur->passiveMotion || s_mountPhase || s_airborne || s_jumpGrace > 0
			|| s_rollover || s_hkRollover.active || DrivingDynamics::InClearAir(s_landingGate)
			|| s_cur->motorcyclePitch.raised || s_cur->motorcyclePitch.stoppie
			|| s_cur->motorcyclePitch.backHeld;
		if (loose) road.blend = 0;
		if (!loose && s_cfgGlobal.easyRoads && (HullStrikes::Eligible(s_cfg) || EasyBikes::Hold()))
			s_state.easyLevel = LevelBlend(s_state.frame.up[2]);
		zeta = RoadHandling::Damping(road, zeta);
		float roadCompression[4] = {}, roadSupport[4] = {};
		for (int w = 0; w < 4; ++w)
			if (s_state.wheel[w].valid) {
				roadCompression[w] = s_state.wheel[w].compression;
				roadSupport[w] = s_state.wheel[w].support;
			}
		float support = RoadHandling::NearbySupport(singleTrack, roadCompression, travel, roadSupport, motorcycleRoad);
		s_state.roadBlend = road.blend;
		s_state.roadSupport = support;
		s_state.roadDamping = zeta;
		float angular[3] = {motion.angVelocity.x, motion.angVelocity.y, motion.angVelocity.z}, damped[3];
		if (RoadHandling::Damp(road, s_state.frame.up, s_state.frame.left, up,
				angular, support, singleTrack, dt, damped)) {
			hkVector4 velocity(damped[0], damped[1], damped[2], 0);
			//sphere/box slot 0x44 stores the aligned vector at motion+0xe0, ret 4 (0xc864d0)
			motion.SetAngularVelocity(&velocity);
			for (int i = 0; i < 3; ++i)
				s_state.roadPitchDelta += (damped[i] - angular[i]) * s_state.frame.left[i];
		}
		float omega = 6.2831853f * freq;
		float capHi = s_cfg.hkSuspCapG > 0.5f ? s_cfg.hkSuspCapG : 4.0f;
		float capLo = capHi < 2.2f ? capHi : 2.2f;
		float capG = Remap(fabsf(s_cur->planarMotion.speed), 150.0f, 1000.0f, capLo, capHi);
		float impulsePerNewton = dt * HavokBody::kMetresToGame * HavokBody::kVelScale * s_hkImpScale;
		float mFront = RestingSuspension::CornerMass(mass, front, rear, s_hkComX, s_cfg.hkPitchTrim, true);
		float mRear = RestingSuspension::CornerMass(mass, front, rear, s_hkComX, s_cfg.hkPitchTrim, false);
		SupportEnergyDiagnostics::Observe(SupportEnergyDiagnostics::kAssist);
		SupportEnergyDiagnostics::Wheel diagnostics[4];
		hkVector4 point[4];
		CompliantTravelStop::Row springRow[4];
		float springImpulse[4] = {};
		const auto springLinear = motion.linVelocity;
		const auto springAngular = motion.angVelocity;
		const auto springCenter = motion.motionState.sweptTransform.centerOfMass1;
		float velocityScale = HavokBody::kMetresToGame * HavokBody::kVelScale * s_hkImpScale;
		for (int w = 0; w < 4; w++) {
			Wheel& wheel = s_state.wheel[w];
			if (!wheel.valid) { s_hkSuspN[w] = 0; continue; }
			float cornerMass = w < 2 ? mFront : mRear;
			//one tyre carries the whole axle; the tyre solver reads only slots 0 and 2
			if (singleTrack) cornerMass *= 2.0f;
			float travelM = std::fmin(travel[w], compressionLimit[w]) / 70.0f;
			float droopM = travel[w] * 2.0f / 70.0f;
			float u = wheel.compression / 70.0f;
			if (!compliant && u > travelM) u = travelM;
			else if (u < -droopM) u = -droopM;
			float rate = wheel.previousValid && dt > 0.001f ? (u - wheel.previous) / dt : 0;
			if (rate > 3.0f) rate = 3.0f; else if (rate < -3.0f) rate = -3.0f;
			wheel.previous = u;
			point[w] = hkVector4(wheel.point[0] / kGameUnitsPerHavok, wheel.point[1] / kGameUnitsPerHavok,
				wheel.point[2] / kGameUnitsPerHavok, 0);
			float offset[3] = {point[w].x - springCenter.x, point[w].y - springCenter.y, point[w].z - springCenter.z};
			wheel.rate = SupportSuspension::CompressionRate(&springLinear.x, &springAngular.x,
				offset, wheel.normal, Dot(wheel.normal, up), velocityScale);
			wheel.previousValid = true;
			HavokBody::SuspensionCornerForceInput springInput;
			springInput.compressionM = u;
			springInput.compressionRate = wheel.rate;
			springInput.cornerMass = cornerMass;
			springInput.angularFrequency = omega;
			springInput.dampingRatio = zeta;
			springInput.support = wheel.support;
			HavokBody::SuspensionCornerForceResult spring =
				HavokBody::SolveSuspensionCornerForce(springInput);
			float axial = spring.valid ? spring.force : 0;
			float cap = cornerMass * capG * 9.81f;
			if (axial > cap) axial = cap;
			wheel.springLoad = NormalForce(axial, Dot(wheel.normal, up));
			auto& diagnostic = diagnostics[w];
			diagnostic.index = w;
			diagnostic.dt = dt;
			diagnostic.compression = u;
			diagnostic.rawRate = rate;
			diagnostic.filteredRate = wheel.rate;
			diagnostic.preload = spring.preloadForce;
			diagnostic.elastic = spring.springForce;
			diagnostic.damper = spring.dampingForce;
			diagnostic.force = wheel.springLoad;
			diagnostic.potential = cornerMass * (9.81f * u + 0.5f * omega * omega * u * u);
			diagnostic.road = road.blend;
			diagnostic.contactOffset = wheel.contactOffset;
			diagnostic.refinedRise = wheel.refinedRise;
			for (int i = 0; i < 3; ++i) diagnostic.normal[i] = wheel.normal[i];
			if (compliant) {
				springRow[w] = CompliantSuspension::Prepare(wheel.compression / kGameUnitsPerHavok, cornerMass, omega,
					zeta, 9.81f * velocityScale, Dot(wheel.normal, up), wheel.support, dt);
				wheel.springLoad = 0;
				continue;
			}
			float magnitude = wheel.springLoad * impulsePerNewton;
			if (magnitude > 0 && std::isfinite(magnitude)) {
				hkVector4 impulse(wheel.normal[0] * magnitude, wheel.normal[1] * magnitude,
					wheel.normal[2] * magnitude, 0);
				motion.ApplyPointImpulse(&impulse, &point[w]);
				s_hkImpulsedThisFrame = true;
			}
		}
		SupportEnergyDiagnostics::Observe(SupportEnergyDiagnostics::kSprings);
		//at full travel the tyre supplies compliance along the contact normal
		constexpr int kStops = 4;
		float inverse[kStops] = {}, allowed[kStops] = {}, accumulated[kStops] = {}, gaps[kStops] = {};
		float stopNormal[kStops][3] = {};
		hkVector4 stopPoint[kStops];
		bool stopLive[kStops] = {};
		CompliantTravelStop::Row stopRow[kStops];
		for (int w = 0; w < 4; w++) {
			Wheel& wheel = s_state.wheel[w];
			if (!wheel.valid) continue;
			float bumpStart = w < 2 ? s_cfg.wheelBumpStartF : s_cfg.wheelBumpStartR;
			float limit = std::fmin(travel[w], compressionLimit[w]);
			bool buffered = (singleTrack || compliant) && std::isfinite(bumpStart) && bumpStart >= 0 && bumpStart < limit;
			float gap = (buffered ? bumpStart : limit) - wheel.compression;
			if (!TravelStopCore::Climbable(limit - wheel.compression, w < 2 ? s_cfg.wheelRadF : s_cfg.wheelRadR)) continue;
			stopPoint[w] = point[w];
			for (int i = 0; i < 3; i++) stopNormal[w][i] = wheel.normal[i];
			gaps[w] = gap * Dot(wheel.normal, up) / kGameUnitsPerHavok;
			diagnostics[w].lead = TravelStopCore::LeadSpeed(s_state.lead[w], gaps[w], dt);
			allowed[w] = TravelStopCore::RecoveringApproach(gaps[w], dt, kStopRecovery)
				- diagnostics[w].lead;
			allowed[w] = RoadHandling::StopApproach(road, allowed[w], kStopRecovery);
			float cornerMass = (w < 2 ? mFront : mRear) * (singleTrack ? 2.0f : 1.0f);
			float radius = (w < 2 ? s_cfg.wheelRadF : s_cfg.wheelRadR) / kGameUnitsPerHavok;
			float stroke = (limit - bumpStart) * Dot(wheel.normal, up) / kGameUnitsPerHavok;
			stopRow[w] = compliant && buffered
				? CompliantSuspension::Buffer(gaps[w], stroke, cornerMass, 9.81f * velocityScale, Dot(wheel.normal, up), dt)
				: buffered
				? CompliantTravelStop::PrepareBuffer(gaps[w], stroke, cornerMass, 9.81f * velocityScale, dt)
				: CompliantTravelStop::Prepare(gaps[w], radius, cornerMass, 9.81f * velocityScale, dt);
			if (stopRow[w].valid) allowed[w] = stopRow[w].allowed;
			diagnostics[w].softness = stopRow[w].valid ? stopRow[w].softness : 0;
			diagnostics[w].stiffness = stopRow[w].valid ? stopRow[w].stiffness : 0;
			diagnostics[w].stopDamping = stopRow[w].valid ? stopRow[w].damping : 0;
			diagnostics[w].gap = gaps[w];
			diagnostics[w].recoveryAllowed = TravelStopCore::RecoveringApproach(gaps[w], dt, kStopRecovery);
			diagnostics[w].allowed = allowed[w];
			stopLive[w] = true;
		}
		CompliantTyre::Row tyre[kStops];
		if (compliant)
			for (int w = 0; w < kStops; ++w) {
				Wheel& wheel = s_state.wheel[w];
				if (!wheel.valid || !springRow[w].valid) continue;
				float alignment = Dot(wheel.normal, up);
				float weight = (w < 2 ? mFront : mRear) * 9.81f * velocityScale / alignment;
				float radius = (w < 2 ? s_cfg.wheelRadF : s_cfg.wheelRadR) / kGameUnitsPerHavok;
				tyre[w] = CompliantTyre::Prepare(radius, weight, w < 2 ? mFront : mRear, dt);
				if (!(tyre[w].stiffness > 0)) continue;
				float compression = wheel.compression * alignment / kGameUnitsPerHavok;
				float bump = (w < 2 ? s_cfg.wheelBumpStartF : s_cfg.wheelBumpStartR) * alignment / kGameUnitsPerHavok;
				if (wheel.tyreDeflection < 0)
					wheel.tyreDeflection = CompliantTyre::Equilibrium(compression, bump, weight,
						springRow[w].stiffness, stopRow[w].valid ? stopRow[w].stiffness : 0, tyre[w]);
				tyre[w].previousSpeed = tyre[w].stiffness * wheel.tyreDeflection * dt * tyre[w].softness;
				float deformation = wheel.tyreDeflection - tyre[w].rest;
				springRow[w] = CompliantTravelStop::Spring(-compression + deformation - weight / springRow[w].stiffness,
					springRow[w].stiffness, springRow[w].damping, dt);
				if (stopRow[w].valid) {
					gaps[w] += deformation;
					stopRow[w] = CompliantTravelStop::Spring(gaps[w], stopRow[w].stiffness, stopRow[w].damping, dt);
					allowed[w] = stopRow[w].allowed;
					diagnostics[w].gap = gaps[w];
					diagnostics[w].allowed = allowed[w];
				}
			}
		for (int c = 0; c < kStops; c++) {
			if (!stopLive[c] && !springRow[c].valid) continue;
			hkVector4 axis(s_state.wheel[c].normal[0], s_state.wheel[c].normal[1], s_state.wheel[c].normal[2], 0);
			float ignored = 0;
			//sphere motion reverses the angular term of the velocity, the inverse mass is sign free
			motion.GetProjectedPointVelocity(&point[c], &axis, &ignored, &inverse[c]);
		}
		const auto& com = motion.motionState.sweptTransform.centerOfMass1;
		hkVector4 gravity(0, 0, -9.81f * velocityScale, 0);
		//0xc95a80: world+0x10 supplies next-step gravity.
		if (compliant && body->pWorld) gravity = body->pWorld->gravity;
		auto approachAt = [&](int c) {
			const float* n = s_state.wheel[c].normal;
			const hkVector4& v = motion.linVelocity;
			const hkVector4& a = motion.angVelocity;
			float rx = point[c].x - com.x, ry = point[c].y - com.y, rz = point[c].z - com.z;
			float vx = v.x + a.y * rz - a.z * ry;
			float vy = v.y + a.z * rx - a.x * rz;
			float vz = v.z + a.x * ry - a.y * rx;
			return -(vx * n[0] + vy * n[1] + vz * n[2])
				- (compliant ? dt * (gravity.x * n[0] + gravity.y * n[1] + gravity.z * n[2]) : 0);
		};
		for (int c = 0; c < kStops; c++)
			if (!stopLive[c]) s_state.lead[c] = TravelStopCore::Lead();
		for (int c = 0; c < kStops; ++c)
			if (stopLive[c]) diagnostics[c].before = approachAt(c);
		for (int pass = 0; pass < TravelStopCore::kPasses; pass++)
			for (int c = 0; c < kStops; c++) {
				if (springRow[c].valid) {
					float delta = CompliantTyre::Step(approachAt(c), inverse[c], springRow[c], tyre[c], accumulated[c], springImpulse[c]);
					if (delta != 0) {
						const float* n = s_state.wheel[c].normal;
						hkVector4 impulse(n[0] * delta, n[1] * delta, n[2] * delta, 0);
						motion.ApplyPointImpulse(&impulse, &point[c]);
						s_hkImpulsedThisFrame = true;
					}
				}
				if (!stopLive[c]) continue;
				const float* n = stopNormal[c];
				float approach = approachAt(c);
				float delta = stopRow[c].valid
					? CompliantTyre::Step(approach, inverse[c], stopRow[c], tyre[c], springImpulse[c], accumulated[c])
					: TravelStopCore::Step(approach, allowed[c], inverse[c], accumulated[c]);
				if (delta == 0) continue;
				hkVector4 impulse(n[0] * delta, n[1] * delta, n[2] * delta, 0);
				motion.ApplyPointImpulse(&impulse, &stopPoint[c]);
				s_hkImpulsedThisFrame = true;
			}
		SupportEnergyDiagnostics::Observe(SupportEnergyDiagnostics::kStops);
		for (int c = 0; c < kStops; ++c) {
			if (!s_state.wheel[c].valid) continue;
			if (stopLive[c]) diagnostics[c].after = approachAt(c);
			diagnostics[c].impulse = accumulated[c];
			if (compliant) {
				s_state.wheel[c].springLoad = impulsePerNewton > 0 ? springImpulse[c] / impulsePerNewton : 0;
				diagnostics[c].force = s_state.wheel[c].springLoad;
				if (tyre[c].stiffness > 0)
					s_state.wheel[c].tyreDeflection = CompliantTyre::Deflection(tyre[c], springImpulse[c] + accumulated[c], s_state.wheel[c].tyreDeflection, dt);
				diagnostics[c].tyreDeflection = s_state.wheel[c].tyreDeflection * kGameUnitsPerHavok;
			}
			SupportEnergyDiagnostics::TraceWheel(diagnostics[c]);
		}
		for (int w = 0; w < 4; ++w)
			s_state.wheel[w].stopLoad = impulsePerNewton > 0 ? accumulated[w] / impulsePerNewton : 0;
		float corrected[3];
		if (correction(corrected)) {
			float delta[3], scale = 1;
			for (int i = 0; i < 3; ++i) delta[i] = corrected[i] - (&motion.angVelocity.x)[i];
			for (int c = 0; c < kStops; ++c) {
				if (!stopLive[c]) continue;
				float arm[3] = {stopPoint[c].x - com.x, stopPoint[c].y - com.y, stopPoint[c].z - com.z};
				float change[3];
				Cross(delta, arm, change);
				scale = MotorcycleRoadRecovery::ContactScale(scale, -approachAt(c), allowed[c], Dot(change, stopNormal[c]));
			}
			recover(scale, corrected);
		}
		for (int c = 0; c < kStops; c++)
			if (stopLive[c]) TravelStopCore::Remember(s_state.lead[c], gaps[c], approachAt(c), dt);
		for (int w = 0; w < 4; w++) {
			Wheel& wheel = s_state.wheel[w];
			if (!wheel.valid) { s_hkSuspN[w] = 0; continue; }
			s_hkSuspN[w] = wheel.springLoad + wheel.stopLoad;
		}
		float spin[3] = {motion.angVelocity.x, motion.angVelocity.y, motion.angVelocity.z}, held[3];
		if (EasyRoads::Lean(s_state.frame.up, up, spin, s_state.easyLevel, held)) {
			hkVector4 velocity(held[0], held[1], held[2], 0);
			motion.SetAngularVelocity(&velocity);
			for (int i = 0; i < 3; ++i) spin[i] -= held[i];
			s_state.leanTaken += std::sqrt(Dot(spin, spin));
			s_state.leanQuiet = 0;
		} else if (s_state.leanTaken > 0 && (s_state.leanQuiet += dt) > 0.5f) {
			Log("easy roads: veh %08X lean held, %.2f rad/s taken out, body up %.3f against the ground",
				veh->refID, s_state.leanTaken, Dot(up, s_state.frame.up));
			s_state.leanTaken = 0;
		}
		SupportEnergyDiagnostics::Observe(SupportEnergyDiagnostics::kAssist);
		Trace(veh, dt, up, forward);
	}

	void PublishEvidence(SuspensionSprings::State& springs)
	{
		if (!Enabled()) return;
		bool engaged = Engaged();
		for (int w = 0; w < 4; w++) {
			//legacy balance and landing average four slots; duplicate evidence, never forces
			const Wheel& wheel = s_state.wheel[s_state.twoWheels ? (w & ~1) : w];
			springs.fWheelSupport[w] = engaged && wheel.valid ? wheel.support : 0;
			springs.fWheelGnd[w] = springs.fWheelSupport[w] > 0.0001f;
		}
	}

	void SeedSolver(float& forward, float& left, float& speedAlpha)
	{
		s_state.basisFrame = 0;
		if (!Engaged()) return;
		const hkpMotion& motion = ((hkpRigidBody*)s_hkBody)->motion;
		float bodyForward[3], bodyLeft[3], bodyUp[3];
		BodyAxes(motion, bodyForward, bodyLeft, bodyUp);
		Frame basis = s_state.frame;
		if (!SupportFrameCore::Basis(basis.up, bodyForward, bodyLeft, basis.forward, basis.left)) return;
		float published = kHavokPerGameVel * 70.0f * s_hkImpScale;
		if (!(published > 0)) return;
		float velocity[3] = { motion.linVelocity.x / published, motion.linVelocity.y / published,
			motion.linVelocity.z / published };
		float angular[3] = { motion.angVelocity.x, motion.angVelocity.y, motion.angVelocity.z };
		TangentVelocity(basis, velocity, forward, left);
		speedAlpha = -Dot(angular, basis.up);
		s_state.basis = basis;
		s_state.basisFrame = DrivablesFrame();
	}

	void ParkingGravity(float& forward, float& left)
	{
		forward = left = 0;
		if (!s_state.basisFrame || s_state.basisFrame != DrivablesFrame() || !Engaged()) return;
		const hkpRigidBody* body = (hkpRigidBody*)s_hkBody;
		float published = kHavokPerGameVel * 70.0f * s_hkImpScale;
		if (!body->pWorld || !(published > 0) || !std::isfinite(published)) return;
		const hkVector4& gravity = body->pWorld->gravity;
		float acceleration[3] = {gravity.x / published, gravity.y / published, gravity.z / published};
		if (!std::isfinite(acceleration[0]) || !std::isfinite(acceleration[1]) || !std::isfinite(acceleration[2])) return;
		TangentVelocity(s_state.basis, acceleration, forward, left);
	}

	bool TangentDrive(float dForward, float dLeft, float dYaw, float velocity[3], float angular[3])
	{
		if (!s_state.basisFrame || s_state.basisFrame != DrivablesFrame() || !Engaged()) return false;
		TangentDelta(s_state.basis, dForward, dLeft, velocity);
		hkpRigidBody* body = (hkpRigidBody*)s_hkBody;
		__declspec(align(16)) hkMatrix3x4 inverseInertia;
		body->motion.GetInertiaInvWorld(&inverseInertia);
		float rows[9];
		for (int r = 0; r < 3; r++)
			for (int c = 0; c < 3; c++) rows[r * 3 + c] = inverseInertia.cr[c][r];
		if (!AxisImpulse(rows, s_state.basis.up, dYaw, angular))
			angular[0] = angular[1] = angular[2] = 0;
		return true;
	}
}
