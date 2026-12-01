#include "internal/prefix.h"
#include "nvse/PluginAPI.h"
#include "drivables/Config.h"
#include "dynamics/TumbleCore.h"
#include "dynamics/SkidMarks.h"
#include "drivables/CoreState.h"
#include "drivables/WheelchairGround.h"
#include "drivables/SuspensionRuntime.h"
#include "drivables/SceneApi.h"
#include "drivables/WheelClearanceQueries.h"
#include "drivables/HavokPhysics.h"
#include "drivables/Log.h"
#include "dynamics/BicycleGroundFit.h"

namespace Drivables::WheelchairGround {
	constexpr uint32_t kWheelchair = 0xB01;
	constexpr float kCasterHalfWidth = 1.2f, kRearHalfWidth = 5.21f;

	bool Correct(WheelClearance::State& history, const Config& config,
		const WheelClearance::Scene& scene, const WheelClearance::Motion& motion,
		const SuspensionWheelVisualFrame& wheels, const float* radius)
	{
		if (!scene.vehicle || !scene.vehicle->baseForm || !scene.root
			|| BuiltinVehicleLow(scene.vehicle->baseForm->refID) != kWheelchair
			|| !config.humanPowered || !config.rigidDeck || !config.oneBody
			|| s_cur != &s_playerSession || s_cur->passiveMotion || !HkActive()
			|| s_mountPhase || s_jumpGrace > 0 || s_cur->cyclePresentation.wheelieTime > 0
			|| motion.airborne || motion.flight || motion.rollover || motion.rolloverActive
			|| motion.havokRollover || wheels.count != 4) return false;
		BicycleGroundFit::Wheel sampled[4];
		for (int w = 0; w < 4; ++w) {
			auto* wheel = (NiAVObject*)wheels.node[w];
			if (!wheel || !wheels.hit[w] || !(wheels.support[w] >= 0.5f)) return false;
			auto& sample = sampled[w];
			if (!WheelAxis(wheel, sample.axis.x, sample.axis.y, sample.axis.z, sample.scale)) return false;
			const auto& position = wheel->m_transformWorld.translate;
			sample.centre = {position.x, position.y, position.z};
			sample.radius = radius[w];
			sample.halfWidth = w < 2 ? kCasterHalfWidth : kRearHalfWidth;
		}
		float clearance[4], minimum = 0;
		for (int w = 0; w < 4; ++w) {
			if (!BicycleGroundFit::Clearance(sampled[w], [&](float x, float y, float z, float& ground) { return ProbeVisualWheelSupport(x, y, z, scene.filterInfo, &ground,
																											 scene.vehicle, scene.ignore, nullptr); }, clearance[w])) return false;
			if (clearance[w] > 12 || clearance[w] < -12) return false;
			if (clearance[w] < minimum) minimum = clearance[w];
		}
		float lift = minimum < -0.1f ? -minimum + 0.08f : 0;
		if (lift > 0) {
			auto* lean = FindWheelNode(scene.root, "##DrvLean");
			if (!lean || !((NiAVObject*)lean)->m_parent) return false;
			AddWorldUpOffset(lean, lift);
		}
		history.visualGroundLift = 0;
		if (history.wheelClipLogCooldown <= 0) {
			Log("wheelchair ground: ref %08X clearance %.3f/%.3f/%.3f/%.3f lift %.3f",
				scene.refID, clearance[0], clearance[1], clearance[2], clearance[3], lift);
			history.wheelClipLogCooldown = 1;
		}
		return true;
	}
}
