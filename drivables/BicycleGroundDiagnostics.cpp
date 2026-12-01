#include "internal/prefix.h"
#include "nvse/PluginAPI.h"
#include "drivables/Config.h"
#include "dynamics/TumbleCore.h"
#include "dynamics/SkidMarks.h"
#include "drivables/CoreState.h"
#include "drivables/BicycleGroundDiagnostics.h"
#include "drivables/BicycleRenderDiagnostics.h"
#include "drivables/BicycleGroundSurface.h"
#include "drivables/WheelClearance.h"
#include "drivables/SuspensionRuntime.h"
#include "drivables/SceneApi.h"
#include "drivables/WheelClearanceQueries.h"
#include "drivables/PuncturedTyre.h"
#include "drivables/HavokPhysics.h"
#include "drivables/Log.h"

namespace Drivables {
	UInt32 DrivablesFrame();
}

namespace Drivables::BicycleGroundDiagnostics {
	static uint32_t s_ref = 0, s_frame = 0, s_updates = 0, s_fallback = 0, s_unsolved = 0;
	static uint32_t s_status[static_cast<uint32_t>(BicycleGroundFit::Fit::Status::Count)] = {};
	static float s_wait = 0, s_minimum[2] = {999, 999};

	Trace::Trace(const Config& config, const WheelClearance::Scene& scene,
		const WheelClearance::Motion& motion, const SuspensionWheelVisualFrame& wheels,
		const float* radius) : scene(scene), motion(motion), wheels(wheels), radius(radius)
	{
#if DRIVABLES_BUILD_MODE != 0
		return;
#endif
		if (!scene.vehicle || !scene.root || !config.bicycleGroundFit
			|| !config.bicycle || config.motorcycle || !config.oneBody
			|| s_cur != &s_playerSession || s_cur->passiveMotion) return;
		enabled = true;
		uint32_t frame = DrivablesFrame();
		if (s_ref != scene.refID || frame < s_frame || frame - s_frame > 1) {
			s_ref = scene.refID;
			s_updates = s_fallback = s_unsolved = 0;
			for (auto& count : s_status) count = 0;
			s_minimum[0] = s_minimum[1] = 999;
			s_wait = 0;
			Log("bicycle trace: start ref %08X v3 clearance=visible-road post=wheel-clearance-exit sample=0.1s counts=every-update status=sample/depth/gap/geometry/pitch/resample/lift/clear/applied/protected/limited", scene.refID);
		}
		s_frame = frame;
		if (std::isfinite(scene.dt) && scene.dt > 0) s_wait -= scene.dt;
		sample = s_wait <= 0;
		if (!sample) return;
		s_wait = 0.1f;
		for (int i = 0; i < 2; ++i) {
			int w = i * 2;
			if (w >= wheels.count || !wheels.node[w]) continue;
			const auto& position = ((NiAVObject*)wheels.node[w])->m_transformWorld.translate;
			before[i] = {position.x, position.y, position.z};
		}
	}

	Trace::~Trace()
	{
#if DRIVABLES_BUILD_MODE != 0
		return;
#endif
		if (!enabled) return;
		BicycleRenderDiagnostics::Capture(scene, wheels, radius,
			{static_cast<uint32_t>(result.fit.status), result.fit.pitch, result.fit.lift, result.solved, result.applied}, sample);
		++s_updates;
		if (!result.applied) ++s_fallback;
		if (result.solved) {
			++s_status[static_cast<uint32_t>(result.fit.status)];
			for (int i = 0; i < 2; ++i)
				if ((result.fit.measured & (1u << i)) && result.fit.before[i] < s_minimum[i])
					s_minimum[i] = result.fit.before[i];
		} else ++s_unsolved;
		if (!sample) return;
		Log("bicycle trace: frame %u ref %08X dt %.4f speed %.3f vz %.3f stage %s wheel %d used %u flags mount/jump/wheelie/air/flight/roll %u/%.2f/%.2f/%u/%u/%u hk %u fitStatus %u measured/predicted %u/%u before %.4f/%.4f predicted %.4f/%.4f pitch %.5f lift %.4f updates/fallback/unsolved %u/%u/%u status %u/%u/%u/%u/%u/%u/%u/%u/%u/%u/%u minBefore %.4f/%.4f",
			DrivablesFrame(), scene.refID, scene.dt, motion.horizontalSpeed, motion.verticalSpeed,
			result.stage, result.wheel, result.applied ? 1u : 0u,
			static_cast<uint32_t>(s_mountPhase), s_jumpGrace, s_cur->cyclePresentation.wheelieTime,
			motion.airborne ? 1u : 0u, motion.flight ? 1u : 0u,
			(motion.rollover || motion.rolloverActive || motion.havokRollover) ? 1u : 0u, HkActive() ? 1u : 0u,
			static_cast<uint32_t>(result.fit.status), result.fit.measured, result.fit.predicted,
			result.fit.before[0], result.fit.before[1], result.fit.after[0], result.fit.after[1], result.fit.pitch, result.fit.lift,
			s_updates, s_fallback, s_unsolved,
			s_status[0], s_status[1], s_status[2], s_status[3], s_status[4], s_status[5], s_status[6], s_status[7], s_status[8], s_status[9], s_status[10],
			s_minimum[0], s_minimum[1]);
		auto stats = SceneQueries::Stats();
		uint32_t rejects = SceneQueries::RejectCount();
		BicycleGroundSurface::Probe surface(scene);
		for (int i = 0; i < 2; ++i) {
			int w = i * 2;
			auto* node = w < wheels.count ? (NiAVObject*)wheels.node[w] : nullptr;
			BicycleGroundFit::Wheel wheel = {};
			if (!node || !WheelAxis(node, wheel.axis.x, wheel.axis.y, wheel.axis.z, wheel.scale)) {
				Log("bicycle tyre: frame %u ref %08X wheel %d unavailable", DrivablesFrame(), scene.refID, w);
				continue;
			}
			const auto& position = node->m_transformWorld.translate;
			wheel.centre = {position.x, position.y, position.z};
			wheel.radius = radius[w];
			wheel.halfWidth = PuncturedTyre::HalfWidth(PuncturedTyre::Find(node));
			float clearance = 999, ground = 0;
			uint32_t probes = 0, misses = 0;
			bool measured = BicycleGroundFit::Clearance(wheel, [&](float x, float y, float z, float& height) {
				++probes;
				bool hit = surface(x, y, z, height);
				if (!hit) ++misses;
				return hit; }, clearance, true);
			GroundContactTrace contact;
			bool centreHit = ProbeVisualWheelSupport(position.x, position.y, position.z, scene.filterInfo,
				&ground, scene.vehicle, scene.ignore, &contact);
			float slope = centreHit ? std::atan2(-(contact.normal.x * motion.sinHeading + contact.normal.y * motion.cosHeading),
										  contact.normal.z)
					* 57.2957795f
									: 0;
			auto expected = result.applied ? BicycleGroundFit::Point(before[i], result.fit) : before[i];
			Log("bicycle tyre: frame %u ref %08X wheel %d hit %u support %.3f pre %.4f/%.4f/%.4f post %.4f/%.4f/%.4f expectedError %.4f/%.4f/%.4f localZ %.4f axis %.4f/%.4f/%.4f radius/width/scale %.3f/%.3f/%.3f measured %u clearance %.4f centreHit %u ground %.4f normal %.4f/%.4f/%.4f slope %.3f owner %08X base %08X layer %u probes/misses %u/%u",
				DrivablesFrame(), scene.refID, w, wheels.hit[w] ? 1u : 0u, wheels.support[w],
				before[i].x, before[i].y, before[i].z, position.x, position.y, position.z,
				position.x - expected.x, position.y - expected.y, position.z - expected.z,
				node->m_transformLocal.translate.z, wheel.axis.x, wheel.axis.y, wheel.axis.z,
				wheel.radius, wheel.halfWidth, wheel.scale, measured ? 1u : 0u, clearance,
				centreHit ? 1u : 0u, ground, contact.normal.x, contact.normal.y, contact.normal.z, slope,
				contact.ownerRefID, contact.ownerBaseID, contact.layer, probes + 1, misses + (centreHit ? 0 : 1));
		}
		SceneQueries::RestoreTelemetry(stats, rejects);
		s_updates = s_fallback = s_unsolved = 0;
		for (auto& count : s_status) count = 0;
		s_minimum[0] = s_minimum[1] = 999;
	}
}
