#include "internal/prefix.h"
#include "nvse/PluginAPI.h"
#include "drivables/Config.h"
#include "dynamics/TumbleCore.h"
#include "dynamics/SkidMarks.h"
#include "drivables/CoreState.h"
#include "drivables/BicycleGroundFit.h"
#include "drivables/BicycleGroundSurface.h"
#include "drivables/SuspensionRuntime.h"
#include "drivables/SceneApi.h"
#include "drivables/WheelClearanceQueries.h"
#include "drivables/PuncturedTyre.h"
#include "drivables/HavokPhysics.h"
#include "drivables/Log.h"
#include "dynamics/BicycleGroundFit.h"

namespace Drivables::BicyclePresentation {
	constexpr uint32_t kMountingPhase = 1;

	bool Correct(WheelClearance::State& history, const Config& config,
		const WheelClearance::Scene& scene, const WheelClearance::Motion& motion,
		const SuspensionWheelVisualFrame& wheels, const float* radius,
		BicycleGroundDiagnostics::Result* trace)
	{
		auto drop = [&]() {
			history.bicycleFitPitch = history.bicycleFitLift = 0;
			history.bicycleFitShown = false;
			return false;
		};
		if (!scene.vehicle || !scene.root || !config.bicycleGroundFit
			|| !config.bicycle || config.motorcycle || !config.oneBody
			|| s_cur != &s_playerSession || s_cur->passiveMotion || !HkActive()
			|| (s_mountPhase && s_mountPhase != kMountingPhase)
			|| s_jumpGrace > 0 || s_cur->cyclePresentation.wheelieTime > 0
			|| motion.airborne || motion.flight || motion.rollover || motion.rolloverActive
			|| motion.havokRollover || wheels.count < 3) return drop();
		BicycleGroundFit::Wheel sampled[2] = {};
		uint32_t supported = 0;
		for (int i = 0; i < 2; ++i) {
			int w = i * 2;
			auto* wheel = (NiAVObject*)wheels.node[w];
			if (trace) {
				trace->stage = !wheel ? "node" : !wheels.hit[w] ? "hit"
																: "support";
				trace->wheel = w;
			}
			if (!wheel || !wheels.hit[w] || !(wheels.support[w] >= 0.5f)) continue;
			auto& sample = sampled[i];
			if (trace) trace->stage = "axis";
			if (!WheelAxis(wheel, sample.axis.x, sample.axis.y, sample.axis.z, sample.scale)) continue;
			const auto& position = wheel->m_transformWorld.translate;
			sample.centre = {position.x, position.y, position.z};
			sample.radius = radius[w];
			sample.halfWidth = PuncturedTyre::HalfWidth(PuncturedTyre::Find(wheel));
			supported |= 1u << i;
		}
		if (!supported) return drop();
		BicycleGroundSurface::Probe surface(scene);
		//a landing or a fresh ride has no drawn fit to ease from and takes the solve whole
		bool fresh = !history.bicycleFitShown;
		auto fit = BicycleGroundFit::Resolve(
			sampled, supported, [&](float x, float y, float z, float& ground) { return surface(x, y, z, ground); },
			[&](float target, float halfBase) { return fresh ? target : BicycleGroundFit::Eased(history.bicycleFitPitch, target, halfBase, scene.dt); });
		if (fit.valid) {
			BicycleGroundFit::Settle(fit, history.bicycleFitLift, fresh, scene.dt);
			history.bicycleFitPitch = fit.pitch;
			history.bicycleFitShown = true;
		}
		if (trace) {
			trace->stage = "fit";
			trace->wheel = -1;
			trace->solved = true;
			trace->fit = fit;
		}
		if (!fit.valid) return drop();
		if (fit.pitch != 0 || fit.lift != 0) {
			auto* lean = (NiAVObject*)FindWheelNode(scene.root, "##DrvLean");
			if (trace) trace->stage = "lean";
			if (!lean || !lean->m_parent
				|| fabsf(lean->m_parent->m_transformWorld.scale) < 0.001f) return drop();
			NiMatrix33 world(lean->m_transformWorld.rotate);
			for (int column = 0; column < 3; ++column) {
				auto v = BicycleGroundFit::Rotate({world.cr[0][column], world.cr[1][column], world.cr[2][column]}, fit);
				world.cr[0][column] = v.x;
				world.cr[1][column] = v.y;
				world.cr[2][column] = v.z;
			}
			NiTransform inverse;
			lean->m_parent->m_transformWorld.GetInverse(inverse);
			NiMatrix33 local(inverse.rotate);
			local.MultiplyMatrices(world);
			const auto position = lean->m_transformWorld.translate;
			auto moved = BicycleGroundFit::Point({position.x, position.y, position.z}, fit);
			NiVector3 delta = WorldDeltaToLocal(lean->m_parent,
				{moved.x - position.x, moved.y - position.y, moved.z - position.z});
			lean->m_transformLocal.rotate = local;
			lean->m_transformLocal.translate.x += delta.x;
			lean->m_transformLocal.translate.y += delta.y;
			lean->m_transformLocal.translate.z += delta.z;
			UpdateSceneObject((uint8_t*)lean);
		}
		if (trace) {
			trace->stage = "complete";
			trace->applied = true;
		}
		history.visualGroundLift = 0;
		if (history.wheelClipLogCooldown <= 0) {
			Log("bicycle ground: ref %08X clearance %.3f/%.3f -> %.3f/%.3f pitch %.4f lift %.3f",
				scene.refID, fit.before[0], fit.before[1], fit.after[0], fit.after[1], fit.pitch, fit.lift);
			Log("bicycle surface: ref %08X roadBounds %u roadFull %u triRead %u triTests %u maxVisualRise %.4f nearby %u limited %u",
				scene.refID, surface.Queries(), surface.FullPicks(), surface.TriangleReads(), surface.TriangleTests(), surface.Rise(), surface.Candidates(), surface.Limited() ? 1u : 0u);
			history.wheelClipLogCooldown = 1.0f;
		}
		return true;
	}
}
