#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameData.h"
#include "BoatRuntime.h"
#include "BoatRuntimeAccess.h"
#include "BoatSpray.h"
#include "Config.h"
#include "HavokMotionApi.h"
#include "SceneApi.h"
#include "SceneQueries.h"
#include "Log.h"

namespace Drivables
{
	static bool SprayWater(TESObjectREFR* vehicle, float x, float y, float& height)
	{
		NiVector3 at = {x, y, vehicle->position.z};
		return SceneQueries::ProbeWaterHeight(at, vehicle->parentCell, height);
	}

	bool BoatRuntime::Step(BoatDynamics::State& state, const Config& config,
		TESObjectREFR* veh, float dt, float throttle, float steer)
	{
		using namespace BoatDynamics;
		if (!veh || !HkActive() || !std::isfinite(dt) || dt <= 0) return true;
		dt = Clamp(dt, 0, 0.05f);
		auto physics = BoatRuntimeAccess::ReadPhysics();
		hkpRigidBody* body = physics.body;
		float inverseMass = body->motion.bodyMassInv;
		float pub = kHavokPerGameVel * 70.0f * physics.impulseScale;
		if (!std::isfinite(inverseMass) || inverseMass <= 0 || !std::isfinite(pub) || pub <= 0) return true;
		const NiTransform& transform = physics.root->m_transformWorld;
		const float* r = transform.rotate;
		Vec forward = { r[0], r[3], r[6] };
		Vec left = { r[1], r[4], r[7] };
		Vec up = { r[2], r[5], r[8] };
		const hkVector4& com = body->motion.motionState.sweptTransform.centerOfMass1;
		const hkVector4& lv = body->motion.linVelocity;
		const hkVector4& av = body->motion.angVelocity;
		auto sample = [&](float x, float y, float z) {
			Sample s;
			Vec local = Scale(Add(Add(Scale(forward, x), Scale(left, y)), Scale(up, z)), transform.scale);
			NiVector3 world = { transform.translate.x + local.x, transform.translate.y + local.y, transform.translate.z + local.z };
			s.lever = { world.x / kGameUnitsPerHavok - com.x, world.y / kGameUnitsPerHavok - com.y, world.z / kGameUnitsPerHavok - com.z };
			s.velocity = Scale(Add({ lv.x, lv.y, lv.z }, Cross({ av.x, av.y, av.z }, s.lever)), 1.0f / pub);
			float height = 0;
			s.water = SceneQueries::ProbeWaterHeight(world, veh->parentCell, height);
			s.depth = s.water ? height - world.z : 0;
			return s;
		};
		Sample samples[4] = {
			sample(kFloatForward, kFloatSide, kFloatHeight), sample(kFloatForward, -kFloatSide, kFloatHeight),
			sample(-kFloatForward, kFloatSide, kFloatHeight), sample(-kFloatForward, -kFloatSide, kFloatHeight)
		};
		Sample prop = sample(kPropForward, 0, kPropHeight);
		bool powered = BoatRuntimeAccess::Powered();
		state.throttle = powered ? BoatDynamics::Approach(state.throttle, Clamp(throttle, -1, 1), 1.5f, dt) : 0;
		state.steer = BoatDynamics::Approach(state.steer, Clamp(steer, -1, 1), 2.5f, dt);
		Wrench force = Forces(samples, prop, forward, left, up.z, state.throttle, state.steer,
			config.topSpeed / 70.0f, config.reverseMax / 70.0f,
			{config.boatSideGrip, config.boatSlipRoll, powered ? config.boatCushion : 0, config.boatCushionHeight, config.boatAirFan != 0});
		float impulseScale = pub * dt / inverseMass;
		Vec linear = Scale(force.acceleration, impulseScale);
		Vec angular = Scale(force.moment, impulseScale);
		HkApplyBodyImpulse(hkVector4(linear.x, linear.y, linear.z, 0), hkVector4(angular.x, angular.y, angular.z, 0));
		auto motion = BoatRuntimeAccess::ReadMotion();
		BoatRuntimeAccess::Feedback feedback;
		feedback.forward = motion.forward;
		feedback.left = motion.left;
		feedback.yawRate = motion.yawRate;
		feedback.direction = state.throttle < -0.01f ? -1 : state.throttle > 0.01f ? 1 : motion.direction;
		feedback.engineOmega = DrivingDynamics::RPMToOmega(powered ? config.engineIdleRPM
			+ fabsf(state.throttle) * (config.engineRedlineRPM - config.engineIdleRPM) : 0);
		feedback.rpm = DrivingDynamics::OmegaToRPM(feedback.engineOmega);
		feedback.speed = feedback.forward * 70.0f;
		feedback.torque = fabsf(state.throttle);
		feedback.heading = motion.heading;
		feedback.airborne = force.wet == 0;
		BoatRuntimeAccess::Publish(feedback);
		float wakeSize = WakeSize(state, sqrtf(lv.x * lv.x + lv.y * lv.y) / pub, dt, force.wet > 0 && up.z > 0.45f);
		if (wakeSize > 0) {
			TES* tes = TES::GetSingleton();
			WaterSurfaceManager* manager = tes ? tes->waterManager : nullptr;
			constexpr int kDisplacementWaterDetail = 2;
			//the renderer only consumes displacement stamps at this water detail
			if (manager && PlayerCharacter::GetSingleton() && WaterSurfaceManager::GetWaterWade()
				&& CdeclCall<int>(0x4DC060, 0) >= kDisplacementWaterDetail) {
				WakeStamp points[6];
				int count = WakePattern(points, wakeSize, Dot({ lv.x, lv.y, 0 }, forward) / pub,
					state.throttle, state.steer, prop.water && prop.depth > 0);
				for (int i = 0; i < count; ++i) {
					const auto& point = points[i];
					Vec local = Scale(Add(Add(Scale(forward, point.x), Scale(left, point.y)), Scale(up, kWaterline)), transform.scale);
					NiVector3 world = { transform.translate.x + local.x, transform.translate.y + local.y, transform.translate.z + local.z };
					float height = 0;
					if (Finite({ world.x, world.y, world.z }) && SceneQueries::ProbeWaterHeight(world, veh->parentCell, height)
						&& fabsf(world.z - height) < 40.0f)
						//thiscall(manager, x, y, height, diameter), ret 0x10
						ThisCall(0x4E8510, manager, world.x, world.y, height, point.size);
				}
			}
		}
		//spray needs the floats under it, a hull up the bank would spray from under the ground
		if (config.boatSpray > 0 && force.wet >= 2 && up.z > 0.45f) {
			BoatSpray::Hull hull = {transform.translate.x, transform.translate.y, forward.x, forward.y, left.x, left.y,
				lv.x / pub, lv.y / pub, state.throttle, config.boatSpray};
			BoatSpray::Emit(veh, physics.root, hull, SprayWater, dt);
		}
		if (!HkFollowerUpdate(veh, dt)) return false;
		HkPoseVehicle(veh);
		state.logTime -= dt;
		state.propAngle = fmodf(state.propAngle + SpinFan(state, (powered ? kPropIdle : 0) + state.throttle, dt) * 30.0f * dt, 6.2831853f);
		static NiFixedString propName = NiFixedString::Intern("BoatPropeller");
		static NiFixedString rudderName = NiFixedString::Intern("BoatRudder");
		NiAVObject* propNode = BoatRuntimeAccess::Root()->GetObjectByName(&propName);
		NiAVObject* rudderNode = BoatRuntimeAccess::Root()->GetObjectByName(&rudderName);
		NiAVObject* helmNode = nullptr;
		if (config.helmTurn != 0) {
			static NiFixedString helmName = NiFixedString::Intern("BoatHelm");
			helmNode = BoatRuntimeAccess::Root()->GetObjectByName(&helmName);
		}
		NiUpdateData update;
		if (propNode) {
			ThisCall(kAddr_MakeZRotation, &propNode->m_transformLocal.rotate, state.propAngle);
			propNode->UpdateDownwardPass(update, 0);
		}
		if (rudderNode) {
			ThisCall(kAddr_MakeZRotation, &rudderNode->m_transformLocal.rotate, state.steer * 0.5f);
			rudderNode->UpdateDownwardPass(update, 0);
		}
		if (helmNode) {
			//the bar follows the steer pose across the engine's 0.2 s idle crossfade
			float turn = config.helmTurn * 0.017453293f;
			state.helmAngle = Approach(state.helmAngle, turn * BoatRuntimeAccess::HelmSide(veh->refID), fabsf(turn) / 0.2f, dt);
			ThisCall(kAddr_MakeZRotation, &helmNode->m_transformLocal.rotate, state.helmAngle);
			helmNode->UpdateDownwardPass(update, 0);
		}
		if (state.logTime <= 0) {
			state.logTime = 5.0f;
			auto logged = BoatRuntimeAccess::ReadLogMotion();
			Log("boat: %08X wet %d depth %.1f speed %.2f vz %.2f throttle %.2f steer %.2f up %.2f lift %.2f",
				veh->refID, force.wet, samples[0].depth, logged.forward, logged.vertical,
				state.throttle, state.steer, up.z, force.acceleration.z);
		}
		return true;
	}
}
