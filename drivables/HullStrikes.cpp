#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "drivables/Config.h"
#include "dynamics/TumbleCore.h"
#include "dynamics/TyrePatch.h"
#include "dynamics/SkidMarks.h"
#include "audio/FnvImpactBackend.h"
#include "drivables/CoreState.h"
#include "drivables/HavokPhysics.h"
#include "drivables/Log.h"
#include "drivables/BumperContacts.h"
#include "drivables/HullStrikes.h"
#include "drivables/SupportRide.h"
#include "drivables/EasyBikes.h"
#include "drivables/VehicleProfiles.h"
#include "dynamics/HullStrike.h"

namespace Drivables::HullStrikes {
	static HullStrike::Windows s_windows;

	bool Eligible(const Config& c)
	{
		return !c.fixedWing && !c.vtol && !c.hopper && !c.hoverBike && !c.boat
			&& !c.motorcycle && !c.bicycle && !c.balanceSteering && !c.livingMount;
	}

	static hkpRigidBody* Body(const HullStrike::Window& w, float& limit)
	{
		auto vehicle = BumperContacts::ResolveCurrent(w.vehicle);
		auto config = vehicle ? ProfileForVehicle(vehicle) : nullptr;
		//the player's bike takes arcade's allowance with easy roads on
		bool easyBike = (UInt8*)w.vehicle.body == s_hkBody && EasyBikes::Active();
		if (!config || (!Eligible(*config) && !easyBike)) return nullptr;
		limit = HullStrike::TiltLimit(easyBike ? (UInt32)DrivingDynamics::kHandlingArcade : config->handlingPreset);
		//ResolveCurrent proved the bound body is the hull's live one
		return limit > 0 || s_cfgGlobal.easyRoads ? (hkpRigidBody*)w.vehicle.body : nullptr;
	}

	static void Close(HullStrike::Window& w, unsigned now)
	{
		float units = HavokBody::kVelScale * 70.0f * s_hkImpScale;
		if (w.trimmed > 0 && units > 0)
			Log("hull strike: veh %08X closing %.2f tilt kept %.2f/%.2f/%.2f rad/s, %.2f taken out over %u ms",
				w.vehicle.refID, w.closing / units, w.gained[0], w.gained[1], w.gained[2], w.trimmed, now - w.opened);
		if (w.lift.trimmed > 0 && units > 0)
			Log("hull strike: veh %08X closing %.2f lift kept %.2f m/s, %.2f taken out over %u ms",
				w.vehicle.refID, w.closing / units, w.lift.gained / units, w.lift.trimmed / units, now - w.opened);
		w = {};
	}

	void Limit()
	{
		unsigned now = GetTickCount();
		HullStrike::Strike pending[HullStrike::kPending];
		unsigned count = BumperContacts::Strikes().Drain(pending);
		for (unsigned i = 0; i < count; ++i)
			if (now - pending[i].tick <= HullStrike::kMaxAgeMs) s_windows.Open(pending[i]);
		count = BumperContacts::ForeignHits().Drain(pending);
		for (unsigned i = 0; i < count; ++i)
			if (now - pending[i].tick <= HullStrike::kMaxAgeMs) s_windows.Release(pending[i]);
		for (auto& w : s_windows) {
			if (!w.vehicle.refID) continue;
			float limit = 0;
			auto body = now - w.tick <= HullStrike::kHoldMs ? Body(w, limit) : nullptr;
			if (!body) {
				Close(w, now);
				continue;
			}
			//column 2 is the body's up
			const auto& rotation = body->motion.motionState.transform.rotation;
			float up[3] = {rotation.cr[2][0], rotation.cr[2][1], rotation.cr[2][2]};
			if (!HullStrike::Upright(up)) {
				Close(w, now);
				continue;
			}
			const hkVector4& angular = body->motion.angVelocity;
			float spin[3] = {angular.x, angular.y, angular.z}, result[3];
			bool foreign = w.foreign;
			if (HullStrike::Limit(w, up, spin, limit, result)) {
				hkVector4 held(result[0], result[1], result[2], 0);
				body->motion.SetAngularVelocity(&held);
			}
			const hkVector4& linear = body->motion.linVelocity;
			float level = foreign ? 0 : SupportRide::EasyLevel(body), rise;
			float allowance = EasyRoads::kLiftAllowance * HavokBody::kVelScale * 70.0f * s_hkImpScale;
			if (level > 0 && EasyRoads::Limit(w.lift, linear.z, allowance / level, rise)) {
				hkVector4 held(linear.x, linear.y, rise, 0);
				body->motion.SetLinearVelocity(&held);
			}
		}
	}

	void Sample()
	{
		for (auto& w : s_windows) {
			if (!w.vehicle.refID) continue;
			float limit = 0;
			auto body = Body(w, limit);
			if (!body) {
				Close(w, GetTickCount());
				continue;
			}
			const hkVector4& angular = body->motion.angVelocity;
			w.reference[0] = angular.x;
			w.reference[1] = angular.y;
			w.reference[2] = angular.z;
			w.lift.reference = body->motion.linVelocity.z;
		}
	}
}
