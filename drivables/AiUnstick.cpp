#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "drivables/AiUnstick.h"
#include "drivables/CompanionMountCatchup.h"
#include "drivables/OneBody.h"
#include "drivables/PatrolRoads.h"
#include "drivables/RiderJourneys.h"
#include "drivables/SceneApi.h"
#include "drivables/SpawnSafety.h"
#include "drivables/VehicleDelivery.h"
#include "drivables/VehicleRecovery.h"
#include "drivables/Log.h"
#include <cmath>
#include <cstring>

namespace Drivables::AiUnstick {
	constexpr UInt32 kBanks = 16;
	constexpr float kProgress = 300.0f; //units from the anchor that count as headway
	constexpr float kStuckTime = 10.0f; //seconds of asking to move without headway
	constexpr float kIdleReset = 1.5f; //seconds without asking to move that forgive the wait
	constexpr float kJump = 100.0f; //units of height a ride cannot gain or lose in one frame on its own
	constexpr float kDemand = 0.3f;
	constexpr float kDemandPace = 0.5f; //metres per second a ride asks for, a creep counts as asking to move
	constexpr float kCooldown = 12.0f;
	constexpr int kRepairBudget = 3; //repairs inside the window before a wedge may end the ride
	constexpr float kRepairWindow = 180.0f;
	constexpr float kRoadReach = 3000.0f; //the last road point is used while it is this near
	constexpr float kRoadAhead = 600.0f; //along the road towards where the ride is going
	constexpr float kClearSearch = 600.0f;
	constexpr float kPatrolClearSearch = 150.0f; //a patrol footprint stays on its road strip
	constexpr float kClearAvoid = 500.0f; //no footprint this close to the player
	constexpr float kMinShift = 150.0f; //beyond the footprint, a repair must leave the stuck spot
	constexpr float kViewPatience = 90.0f; //seconds a stuck ride waits for the player to look away before it is repaired in view
	constexpr float kSettleTime = 3.0f; //seconds a mount put back stands braked for its rider to settle in the saddle

	struct Watch {
		UInt32 vehID = 0;
		float anchorX = 0, anchorY = 0;
		float stuck = 0, idle = 0, cooldown = 0;
		float clock = 0, windowStart = 0;
		float lastZ = 0;
		float viewWait = 0;
		float settle = 0;
		int repairs = 0;
		bool waiting = false;
		//a mount put back whose rider is settling, a stuck mount no repair answered whose wedge ends the ride
		bool settling = false, unanswered = false;
	};

	static Watch s_watch[kBanks];

	static bool Wedge(const char* reason)
	{
		return reason && (!strcmp(reason, "wedged") || !strcmp(reason, "stuck"));
	}

	bool Repairs(TESObjectREFR* veh, const Config& c)
	{
		return !c.fixedWing && !c.boat && !IsVtolAircraft(c) && (c.livingMount ? veh->IsActor() : OneBody::IsHull(veh->refID))
			&& !RiderJourneys::Owns(veh->refID);
	}

	const char* GiveUpAnswer(TESObjectREFR* veh, const Config& c, bool reseated)
	{
		bool mount = c.livingMount;
		if (reseated) return mount ? "again after being put back, its rider gets off" : "again after being put back, its rider gets out";
		if (!Repairs(veh, c)) return mount ? "no repair puts it back, its rider gets off" : "no repair puts it back, its rider gets out";
		return mount ? "put back further along unseen with its rider, its rider gets off where that cannot be done"
					 : "put back further along unseen, else freed where it stands";
	}

	static float LeastShift(TESObjectREFR* veh)
	{
		return VehicleDelivery::FootprintRadius(veh->baseForm) + kMinShift;
	}

	static float WrapPi(float a)
	{
		while (a > 3.14159265f) a -= 6.28318531f;
		while (a < -3.14159265f) a += 6.28318531f;
		return a;
	}

	static bool AtTarget(TESObjectREFR* veh, const RideNavigation::State& nav)
	{
		TESForm* form = nav.chaseTargetID ? LookupForm(nav.chaseTargetID) : nullptr;
		TESObjectREFR* target = form && (form->IsActor() || form->typeID == kFormType_TESObjectREFR)
			? (TESObjectREFR*)form
			: nullptr;
		if (!target || !target->parentCell) return false;
		float dx = target->position.x - veh->position.x, dy = target->position.y - veh->position.y;
		return dx * dx + dy * dy < 2 * kProgress * 2 * kProgress;
	}

	//where the ride is going: its chase target, its destination, else straight on
	static float Goal(TESObjectREFR* veh, const RideNavigation::State& nav, float fallback)
	{
		TESForm* form = nav.chaseTargetID ? LookupForm(nav.chaseTargetID) : nullptr;
		TESObjectREFR* target = form && (form->IsActor() || form->typeID == kFormType_TESObjectREFR)
			? (TESObjectREFR*)form
			: nullptr;
		if (target && target->parentCell)
			return atan2f(target->position.x - veh->position.x, target->position.y - veh->position.y);
		if (nav.destinationValid)
			return atan2f(nav.destination.x - veh->position.x, nav.destination.y - veh->position.y);
		return fallback;
	}

	//a footprint for the ride at the point, clear of where it stuck and out of view
	static bool Fit(TESObjectREFR* veh, const Config& c, float search, NiVector3& at, float heading, float& pitch,
		float& roll, bool seen, float tilt = 0)
	{
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		float plane = 0;
		if (!pc || !VehicleDelivery::ClearGround(pc, veh->baseForm, c, at, heading, search, kClearAvoid, &pitch, &roll, &plane, tilt))
			return false;
		at.z = VehicleDelivery::RestZ(veh->baseForm, c, plane, OneBody::IsHull(veh->refID) ? veh : nullptr);
		float shift = LeastShift(veh);
		float sx = at.x - veh->position.x, sy = at.y - veh->position.y;
		return sx * sx + sy * sy > shift * shift && (seen || !SpawnSafety::PointInView(at));
	}

	//a patrol ride's own road ahead of it, else the road the ride last stood on, a little along it towards the goal
	static bool OnRoad(TESObjectREFR* veh, const Config& c, const RideNavigation::State& nav, NiVector3& at,
		float& heading, float& pitch, float& roll, float& progress, bool seen)
	{
		progress = -1;
		if (PatrolRoads::Ahead(veh->refID, kRoadAhead, &at, &heading, &progress)) {
			if (Fit(veh, c, kPatrolClearSearch, at, heading, pitch, roll, seen, PatrolRoads::kGroundTilt)) return true;
			progress = -1;
		}
		const WanderSteer::State& w = nav.wander;
		if (!w.roadKnown) return false;
		float rx = w.roadX - veh->position.x, ry = w.roadY - veh->position.y;
		if (rx * rx + ry * ry > kRoadReach * kRoadReach) return false;
		float goal = Goal(veh, nav, w.roadHeading);
		heading = fabsf(WrapPi(w.roadHeading - goal)) <= 1.5707963f ? w.roadHeading : WrapPi(w.roadHeading + 3.14159265f);
		at = NiVector3(w.roadX + sinf(heading) * kRoadAhead, w.roadY + cosf(heading) * kRoadAhead, veh->position.z);
		return Fit(veh, c, kClearSearch, at, heading, pitch, roll, seen);
	}

	static void Resume(RideNavigation::State& nav)
	{
		WanderSteer::State& w = nav.wander;
		w.phase = WanderSteer::kDriving;
		w.strikes = 0;
		w.stuckTime = w.reverseTime = w.escapeTime = 0;
		w.refused = w.rejoining = false;
		w.abortReason = "";
		if (nav.chaseTargetID) {
			AiSteering::PursuitState& p = nav.pursuit;
			p.phase = AiSteering::kDriving;
			p.strikes = 0;
			p.stuckTime = p.reverseTime = p.lostTime = 0;
			p.abortReason = "";
		}
		nav.route.strikes = 0;
		nav.route.stuckTime = nav.route.reverseTime = 0;
	}

	//a mount and its rider move as a pair from the player, the anchor a traffic horse is placed from
	static CompanionMountCatchup::PairMove MovePair(TESObjectREFR* veh, const Config& c, UInt32 bank, const NiVector3& at, float heading)
	{
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		TESObjectCELL* cell = pc ? pc->parentCell : nullptr;
		if (!cell || !cell->worldSpace || !veh->parentCell || veh->parentCell->worldSpace != cell->worldSpace)
			return CompanionMountCatchup::PairMove::Refused;
		return CompanionMountCatchup::MovePair(c, bank, (Actor*)veh, pc->refID, at, heading);
	}

	static void Hold(DriveActions& actions)
	{
		actions = DriveActions();
		actions.brake = 1;
	}

	void Frame(TESObjectREFR* veh, const Config& c, UInt32 bank, RideNavigation::State& nav,
		DriveActions& actions, float dt, const char*& endReason, bool unsupported)
	{
		if (!veh || bank >= kBanks || !std::isfinite(dt) || dt <= 0 || !Repairs(veh, c)) return;
		Watch& w = s_watch[bank];
		if (w.vehID != veh->refID) {
			w = Watch();
			w.vehID = veh->refID;
			w.anchorX = veh->position.x;
			w.anchorY = veh->position.y;
			w.lastZ = veh->position.z;
		}
		if (std::fabs(veh->position.z - w.lastZ) > kJump)
			Log("unstick: %08X jumped from %.0f to %.0f at %.0f/%.0f in one frame, unsupported %d", veh->refID, w.lastZ,
				veh->position.z, veh->position.x, veh->position.y, unsupported);
		w.lastZ = veh->position.z;
		if (w.settling && w.settle >= kSettleTime) {
			w.settling = false;
			Log("unstick: %08X rider not settled after %.0fs, it rides on", w.vehID, kSettleTime);
		} else if (w.settling) {
			w.settle += dt;
			//the pair check can re-enter, only the watch is touched until it says the pair is current and stable
			if (!CompanionMountCatchup::PairReady(bank, (Actor*)veh)) {
				Hold(actions);
				if (Wedge(endReason)) endReason = nullptr;
				return;
			}
			w.settling = false;
			w.anchorX = veh->position.x;
			w.anchorY = veh->position.y;
			w.stuck = 0;
			Log("unstick: %08X rider settled after %.1fs", veh->refID, w.settle);
		}
		if (nav.trafficWaiting && !unsupported) {
			w.anchorX = veh->position.x;
			w.anchorY = veh->position.y;
			w.stuck = w.viewWait = w.idle = 0;
			w.waiting = false;
			return;
		}
		//the window counts the time a repair had to hold, not the wait for the player to look away
		if (!w.waiting) w.clock += dt;
		if (w.cooldown > 0) w.cooldown -= dt;
		//a hunter pressed against its target has arrived, it is not stuck
		bool demand = ((actions.throttle > kDemand || actions.reverse > kDemand
						   || (actions.pace > kDemandPace && actions.brake < kDemand))
						  && !AtTarget(veh, nav))
			|| unsupported;
		float ax = veh->position.x - w.anchorX, ay = veh->position.y - w.anchorY;
		if (!demand) {
			w.idle += dt;
			if (w.idle > kIdleReset) w.stuck = 0;
		} else w.idle = 0;
		if (ax * ax + ay * ay > kProgress * kProgress) {
			w.anchorX = veh->position.x;
			w.anchorY = veh->position.y;
			w.stuck = 0;
			w.viewWait = 0;
			w.waiting = false;
			w.unanswered = false;
		} else if (demand) w.stuck += dt;
		bool wedged = Wedge(endReason);
		if (!wedged && w.stuck < kStuckTime) {
			w.viewWait = 0;
			return;
		}
		if (w.clock - w.windowStart > kRepairWindow) {
			w.windowStart = w.clock;
			w.repairs = 0;
		}
		if (w.repairs >= kRepairBudget) {
			if (wedged) Log("unstick: %08X repaired %d times in %.0fs, the wedge ends the ride", veh->refID, w.repairs,
				kRepairWindow);
			return;
		}
		if (w.unanswered) return;
		bool seen = SpawnSafety::InView(veh);
		if (seen && w.cooldown <= 0) w.viewWait += dt;
		if (w.cooldown > 0 || (seen && w.viewWait < kViewPatience)) {
			if (!w.waiting) Log("unstick: %08X stuck at %.0f/%.0f, waits for the player to look away", veh->refID,
				veh->position.x, veh->position.y);
			w.waiting = true;
			if (wedged) {
				Resume(nav);
				endReason = nullptr;
			}
			return;
		}
		//a mount settles with its rider over frames and is never moved in view, nor freed off its road without its rider
		const bool pair = c.livingMount;
		NiVector3 from = veh->position;
		NiVector3 at;
		float heading = 0, pitch = 0, roll = 0;
		bool repaired = false;
		float progress = -1;
		w.cooldown = kCooldown;
		w.stuck = 0;
		w.viewWait = 0;
		w.waiting = false;
		if (!(pair && seen) && OnRoad(veh, c, nav, at, heading, pitch, roll, progress, seen)) {
			if (pair) {
				CompanionMountCatchup::PairMove placed = MovePair(veh, c, bank, at, heading);
				if (placed == CompanionMountCatchup::PairMove::Lost) return;
				repaired = placed == CompanionMountCatchup::PairMove::Moved;
			} else repaired = RelocateDrivenVehicle(veh, at, heading, pitch, roll);
		}
		if (repaired)
			Log("unstick: %08X stuck at %.0f/%.0f, put back on the road at %.0f/%.0f%s%s", veh->refID, from.x, from.y,
				at.x, at.y, pair ? " with its rider" : "", seen ? " in view" : "");
		else if (!pair && RecoverVehicle(LeastShift(veh))) {
			repaired = true;
			progress = -1;
			Log("unstick: %08X stuck at %.0f/%.0f, freed on clear ground at %.0f/%.0f", veh->refID, from.x, from.y,
				veh->position.x, veh->position.y);
		}
		w.anchorX = veh->position.x;
		w.anchorY = veh->position.y;
		w.lastZ = veh->position.z;
		if (!repaired && pair) {
			w.unanswered = true;
			Log("unstick: %08X stuck at %.0f/%.0f %s, it is not put back with its rider, the wedge ends the ride", veh->refID,
				from.x, from.y, seen ? "in view" : "with no road out of view");
			return;
		}
		if (!repaired) {
			Log("unstick: %08X stuck at %.0f/%.0f, no clear ground out of view", veh->refID, from.x, from.y);
			if (wedged) {
				Resume(nav);
				endReason = nullptr;
			}
			return;
		}
		PatrolRoads::Reseat(veh->refID, progress);
		w.repairs++;
		Resume(nav);
		endReason = nullptr;
		if (!pair) return;
		w.settling = true;
		w.settle = 0;
		Hold(actions);
	}
}
