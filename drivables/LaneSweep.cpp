#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "drivables/LaneSweep.h"
#include "drivables/Config.h"
#include "dynamics/LooseBody.h"
#include "drivables/FlightQuery.h"
#include "drivables/HavokBodyApi.h"
#include "drivables/Hostility.h"
#include "drivables/JourneyNavigation.h"
#include "drivables/JourneyPair.h"
#include "drivables/OneBody.h"
#include "drivables/RideApi.h"
#include "drivables/RideContinuation.h"
#include "drivables/RideNavigationAccess.h"
#include "drivables/SceneApi.h"
#include "drivables/Traffic.h"
#include "dynamics/RecoveryPlacement.h"
#include <cmath>

namespace Drivables {
	extern Config s_cfgGlobal;
}

namespace Drivables::LaneSweep {
	constexpr float kClearanceMargin = 5.0f;
	constexpr float kGroundNormal = .65f;
	constexpr float kGroundReach = 120.0f;
	//a cast leaves a contact it starts in only by turning at least this share of its run away from it
	constexpr float kPeel = .08f;
	//a point is asked of the navmesh this far over the ground reckoned for it
	constexpr float kFloorLift = 60.0f;
	//the ground a piloted body stands on is read this far short of a contact and a thing's top this far past it, a rise under kStepSkin is none, a cast takes its ground afresh this many times
	constexpr float kStepBack = 8, kStepSkin = 2;
	constexpr unsigned kSteps = 12;
	//ground or a top is a tread to stand on where it runs this far on rising no more than this, the steepest a ride walks over that run
	constexpr float kTread = 20, kTreadRise = 12.4f;

	static bool Listed(const uint32_t* known, uint32_t count, uint32_t ref)
	{
		for (uint32_t i = 0; ref && i < count; ++i)
			if (known[i] == ref) return true;
		return false;
	}

	//a ride the lanes place, or someone riding one
	static bool Known(const uint32_t* known, uint32_t count, uint32_t ref)
	{
		if (!ref) return false;
		if (Listed(known, count, ref)) return true;
		uint32_t ride = ref == 0x14 ? GetPlayerVehicle() : RideVehicleForDriver(ref);
		return Listed(known, count, ride) || Listed(known, count, Traffic::RideOfRider(ref));
	}

	uint32_t Floor(TESObjectREFR* vehicle, const Lanes::Point* points, uint32_t count, bool started)
	{
		TESObjectCELL* cell = vehicle ? vehicle->parentCell : nullptr;
		if (!cell || !points) return count;
		bool on = started;
		for (uint32_t i = 0; i < count; ++i) {
			if (SceneQueries::ProbeNavmesh(NiVector3(points[i].x, points[i].y, points[i].z + kFloorLift), cell)) on = true;
			else if (on) return i;
		}
		return count;
	}

	static bool Sweep(TESObjectREFR* vehicle, uint32_t rider, const Config& config, float halfWidth, const uint32_t* known,
		uint32_t knownCount, const Lanes::Point* from, const Lanes::Point& target, bool backward, Hit& out, bool startContacts, unsigned depth)
	{
		out = {};
		if (!vehicle || !vehicle->baseForm || !(halfWidth > 0)) return false;
		const float asked = halfWidth;
		const bool horse = config.livingMount;
		//a mount swept for the lanes and trip riders is felt for with rays, one swept as its pilot rides is cast as its own body
		const bool rays = horse && !startContacts;
		const auto token = RideContinuation::Capture();
		const auto identity = JourneyPair::Capture(vehicle->refID, vehicle->baseForm->refID);
		auto current = [&]() {
			return RideContinuation::Current(token) && JourneyPair::Resolve(identity) == vehicle;
		};
		const NiVector3 at = from ? NiVector3(from->x, from->y, from->z) : vehicle->position;
		float dx = target.x - at.x, dy = target.y - at.y, run = std::hypot(dx, dy);
		out.end = {at.x, at.y, at.z};
		if (!std::isfinite(run) || run <= 1) {
			out.complete = true;
			return true;
		}
		const float ux = dx / run, uy = dy / run;
		FlightQuery::Params params;
		params.excludeRefID[0] = rider;
		for (uint32_t i = 0, slot = 1; i < knownCount && slot < FlightQuery::Params::kExcludeSlots; ++i)
			if (known[i] && known[i] != vehicle->refID) params.excludeRefID[slot++] = known[i];
		params.driveSurface = true;
		//how far short of its start and past its end a piloted body's cast runs
		float trail = 0, lead = 0;
		if (horse) {
			//a piloted body is cast as a slice of itself, flank to flank and from what it steps or rolls up to its top, no longer than it is wide: cast level from where
			//its tail stands to where its nose comes it sweeps the room its whole body takes, and no nose of a long box meets the ground where the grade breaks
			const float front = EffectiveDynamicsFrontDistance(config), rear = EffectiveDynamicsRearDistance(config), half = (std::min)(halfWidth, (std::min)(front, rear));
			params.driveMin = {-half, -halfWidth, 0};
			params.driveMax = {half, halfWidth, JourneyNavigation::kMountTop - JourneyNavigation::kMountClimb};
			params.characterController = true;
			if (!rays) {
				trail = (backward ? front : rear) - half;
				lead = (backward ? rear : front) - half;
			}
		} else {
			bool shape = FlightQuery::ReadShapeAabb(vehicle, params.driveMin, params.driveMax);
			if (!current()) return false;
			if (!shape) return true;
			out.halfWidth = std::fmax(std::fabs(params.driveMin.y), std::fabs(params.driveMax.y));
			halfWidth = std::fmax(halfWidth, out.halfWidth);
			if (startContacts) {
				const float front = std::fmax(0.0f, params.driveMax.x), rear = std::fmax(0.0f, -params.driveMin.x), half = (std::min)(halfWidth, (std::min)(front, rear));
				trail = (backward ? front : rear) - half;
				lead = (backward ? rear : front) - half;
				params.driveMin.x = -half;
				params.driveMax.x = half;
				params.driveMin.z = std::fmax(0.0f, params.driveMin.z);
			}
		}
		unsigned filter = VehicleFilterInfo(vehicle, 37);
		GroundProbePolicy policy;
		policy.above = 160;
		policy.below = 240;
		policy.ignoreWater = true;
		float floors[2] = {target.z, target.z};
		//a piloted body's ground at the cast's end is looked for about the level it stands at, the ground it comes to by riding there, a deck it is on and never what lies under it
		const float level = startContacts ? at.z : target.z;
		for (unsigned i = 0; i < 2; ++i) {
			float side = i ? halfWidth : -halfWidth;
			NiVector3 point(target.x + uy * side, target.y - ux * side, level);
			NiVector3 normal;
			float floor = 0;
			bool supported = SceneQueries::ProbeGroundSelected(RideNavigationAccess::GroundContext(),
				{point, filter, vehicle, nullptr, &policy}, {&floor, nullptr, nullptr, nullptr, nullptr, &normal});
			if (!current()) return false;
			if (supported && std::isfinite(floor) && normal.z > kGroundNormal && std::fabs(floor - point.z) < kGroundReach) floors[i] = floor;
		}
		//a piloted hull's own rest height counts toward what its wheels roll up
		const float climb = horse ? JourneyNavigation::kMountClimb : JourneyNavigation::ClimbAllowance(config);
		const float lift = rays ? JourneyNavigation::kMountSweepLift
								: std::fmax(0.0f, climb - std::fmax(0.0f, params.driveMin.z) - (startContacts ? OneBody::kRestClearance : 0.0f));
		//a piloted body stands at the ground under its own line: a flank floor further off that than the steepest bank a ride walks is a drop or a thing beside it, no bank of the road
		const float bank = kTreadRise / kTread * halfWidth;
		if (startContacts && std::fabs(floors[0] - floors[1]) > bank) {
			NiVector3 point(target.x, target.y, level), normal;
			float floor = 0;
			const bool supported = SceneQueries::ProbeGroundSelected(RideNavigationAccess::GroundContext(),
				{point, filter, vehicle, nullptr, &policy}, {&floor, nullptr, nullptr, nullptr, nullptr, &normal});
			if (!current()) return false;
			const float mid = supported && std::isfinite(floor) && normal.z > kGroundNormal && std::fabs(floor - point.z) < kGroundReach ? floor : (floors[0] + floors[1]) * .5f;
			for (float& side : floors)
				if (std::fabs(side - mid) > bank) side = mid;
		}
		const float groundNow = at.z - OneBody::kRestClearance, groundThen = (floors[0] + floors[1]) * .5f;
		//a cast that runs on past its target has its ground read where it ends, about the level found at the target
		float groundLast = groundThen;
		if (lead > 0) {
			NiVector3 point(target.x + ux * lead, target.y + uy * lead, groundThen + OneBody::kRestClearance), normal;
			float floor = 0;
			const bool supported = SceneQueries::ProbeGroundSelected(RideNavigationAccess::GroundContext(),
				{point, filter, vehicle, nullptr, &policy}, {&floor, nullptr, nullptr, nullptr, nullptr, &normal});
			if (!current()) return false;
			if (supported && std::isfinite(floor) && normal.z > kGroundNormal && std::fabs(floor - point.z) < kGroundReach) groundLast = floor;
		}
		const float slope = (groundLast - groundNow) / (run + lead), span = run + trail + lead;
		FlightShell::CastRequest request;
		request.kind = FlightShell::kCastRouteSegment;
		request.startPos = {at.x - ux * trail, at.y - uy * trail, at.z + lift - slope * trail};
		request.endPos = {target.x + ux * lead, target.y + uy * lead, groundLast + OneBody::kRestClearance + lift};
		const float rise = request.endPos.z - request.startPos.z;
		//how far the body itself has come when its cast has come this share of its way: a mount's nose meets a thing its body's length before its slice has run on to it
		auto came = [&](float share) {
			return std::clamp(share * span - trail - lead, 0.0f, run);
		};
		out.end = {target.x, target.y, groundThen + OneBody::kRestClearance};
		FlightShell::CastResult result;
		bool complete = false;
		if (rays) {
			struct Check {
				decltype(current)* current;
				const uint32_t* known;
				uint32_t count;
			} check{&current, known, knownCount};
			JourneyNavigation::MountSweep mount;
			if (!JourneyNavigation::SweepMount(NiVector3(request.startPos.x, request.startPos.y, request.startPos.z), NiVector3(request.endPos.x, request.endPos.y, request.endPos.z), halfWidth, backward ? EffectiveDynamicsRearDistance(config) : EffectiveDynamicsFrontDistance(config), filter, vehicle, rider, [](void* context, unsigned owner) { return Known(static_cast<Check*>(context)->known, static_cast<Check*>(context)->count, owner); }, [](void* context) { return (*static_cast<Check*>(context)->current)(); }, &check, mount, lift))
				return false;
			complete = result.valid = mount.complete;
			if (mount.hit) {
				result.hasObstruction = true;
				result.obstructionFraction = mount.share;
				result.obstructionRefID = mount.owner;
				result.obstructionPoint = {mount.point.x, mount.point.y, mount.point.z};
			}
		} else {
			hkMatrix3x4 roadPose;
			float columns[3][4];
			//backing, the hull's left is the left of its travel turned about
			float roll = std::atan((floors[0] - floors[1]) / (2 * halfWidth)) * (backward ? -1 : 1);
			float pitch = startContacts ? 0.0f : std::atan((groundThen - groundNow) / run) * (backward ? -1 : 1);
			float yaw = std::atan2(dx, dy) + (backward ? 3.14159265f : 0.0f);
			params.driveOrigin = request.startPos;
			params.driveDirection = {request.endPos.x - request.startPos.x, request.endPos.y - request.startPos.y, rise};
			//the hull is swept in the pose the road gives it, the live pitch and yaw belong to where it stands
			request.useLiveOrientation = !RecoveryPlacement::GroundRotation(yaw, pitch, roll, columns);
			if (!request.useLiveOrientation)
				for (unsigned axis = 0; axis < 3; ++axis)
					for (unsigned j = 0; j < 4; ++j) roadPose.cr[axis][j] = columns[axis][j];
			params.rotation = request.useLiveOrientation ? nullptr : &roadPose;
			params.predictedAttitude = !request.useLiveOrientation;
			params.liveStart = startContacts && !from;
			params.piloted = startContacts;
			params.stepLimit = climb;
			params.looseRatio = startContacts ? s_cfgGlobal.looseBodyMassRatio : 0.0f;
			params.looseLimit = startContacts && horse ? LooseBody::Limit(1 / (std::max)(1.0f, config.mass), params.looseRatio) : 0.0f;
			params.driveMargin = kClearanceMargin;
			request.shape = FlightShell::kShapeDriveEnvelope;
			complete = FlightQuery::Execute(vehicle, request, result, params);
			if (!current()) return false;
			if (complete && result.valid && (result.startOverlap || result.hasObstruction || result.trafficVeto)) {
				//padding can request an exact check but cannot create an obstacle. a piloted body's is its own slice unpadded, the lanes' the live hull
				request.shape = startContacts ? FlightShell::kShapeDriveEnvelope : FlightShell::kShapeExactLive;
				params.driveMargin = 0;
				complete = FlightQuery::Execute(vehicle, request, result, params);
				if (!current()) return false;
			}
		}
		out.complete = complete && result.valid && !(result.rejectMask & (FlightShell::kReject_NonFinite | FlightShell::kReject_OutOfRange));
		if (!out.complete) return true;
		auto runDown = [&](uint32_t targetID) {
			return targetID && Hostility::RunDown(rider, targetID);
		};
		if (result.trafficVeto && runDown(result.trafficRefID)) {
			const uint32_t ignored = result.trafficRefID;
			result.trafficVeto = false;
			if (result.startOverlap && result.startRefID == ignored) {
				result.startOverlap = false;
				result.startRefID = 0;
			}
			if (result.hasObstruction && result.obstructionRefID == ignored) {
				result.hasObstruction = false;
				result.obstructionRefID = 0;
				result.obstructionFraction = 1;
			}
		}
		if (result.startOverlap && runDown(result.startRefID)) {
			result.startOverlap = false;
			result.startRefID = 0;
		}
		if (result.hasObstruction && runDown(result.obstructionRefID)) {
			result.hasObstruction = false;
			result.obstructionRefID = 0;
			result.obstructionFraction = 1;
		}
		if (!current()) return false;
		//a piloted body that meets a thing takes its ground afresh there and is cast on from it: from the ground it stands on short of the contact where that
		//stands over where the cast has it, or from the thing's own top where that is a tread a step up from there. anything taller stands in its way,
		//as does a thing whose top lies under where it was met
		if (startContacts) {
			const bool pressed = result.startOverlap && dx * result.startNormal.x + dy * result.startNormal.y < kPeel * run;
			const uint32_t ref = pressed ? result.startRefID : result.obstructionRefID;
			const float w = pressed ? 0 : came(result.obstructionFraction) / run;
			//where along the cast from its start what met the thing stands, and where the cast has the ground there
			const float along = (pressed ? 0 : result.obstructionFraction * span) - trail, line = groundNow + slope * along;
			if ((pressed || result.hasObstruction) && !OneBody::IsHull(ref) && !(result.trafficVeto && (ref == result.trafficRefID || came(result.trafficFraction) <= w * run))) {
				const auto point = pressed ? result.startPoint : result.obstructionPoint;
				//a thing's top is read from well over it, the ground the body stands on from as high over the swept box's bottom there as the cast lets ground pass under it: what lies higher is no ground of its own, and the cast's own line says nothing of how high the ground short of a contact stands
				GroundProbePolicy over, under;
				over.above = 400;
				under.above = climb + kStepSkin;
				over.below = under.below = 240;
				over.ignoreWater = under.ignoreWater = true;
				bool gone = false;
				//walkable ground or a walkable top this far along the cast from the contact, looked for about this height
				auto walked = [&](float ahead, float about, GroundProbePolicy& how, float& height) {
					NiVector3 normal;
					const bool found = !gone && SceneQueries::ProbeGroundSelected(RideNavigationAccess::GroundContext(), {NiVector3(point.x + ux * ahead, point.y + uy * ahead, about), filter, vehicle, nullptr, &how}, {&height, nullptr, nullptr, nullptr, nullptr, &normal});
					gone = gone || !current();
					return found && !gone && std::isfinite(height) && normal.z > kGroundNormal;
				};
				float nearer = 0, further = 0, top = 0, tread = 0;
				const float bottom = request.startPos.z + rise * (pressed ? 0 : result.obstructionFraction) + params.driveMin.z;
				const bool stands = walked(-kStepBack, bottom, under, nearer), behind = walked(-kStepBack - kTread, bottom, under, further);
				const bool topped = walked(kStepBack, point.z, over, top), trod = walked(kStepBack + kTread, point.z, over, tread);
				if (gone) return false;
				//short of the contact it stands on the nearer ground, or where that is no ground to stand on or no tread it walked onto, a thing's own bevel or a ledge of it, on the ground before it.
				//where neither is ground, the faces of a heap, it stands where the cast has the ground it rode in on
				const float floor = stands && !(behind && nearer - further > kTreadRise) ? nearer : behind ? further
																										   : line;
				const bool step = topped && trod && top >= point.z - kStepSkin && top - floor <= climb && tread - top <= kTreadRise;
				const float stood = (step ? top : floor) - line;
				if (depth < kSteps && stood > kStepSkin) {
					const float before = (std::max)(0.0f, w * run - kStepBack);
					const Lanes::Point on{at.x + ux * before, at.y + uy * before, stood + line - slope * (along - before) + OneBody::kRestClearance};
					Hit rest;
					if (!Sweep(vehicle, rider, config, asked, known, knownCount, &on, target, backward, rest, true, depth + 1)) return false;
					rest.halfWidth = out.halfWidth;
					if (rest.swept < Lanes::kFar) rest.swept += before;
					if (!rest.passed) {
						rest.passed = ref;
						rest.passedBy = 1;
						rest.passedAt = {point.x, point.y, point.z};
						rest.passedRise = stood;
					}
					out = rest;
					return true;
				}
				out.metFloor = floor;
				out.metTop = topped ? top : -1;
				out.metTread = trod ? tread : -1;
				out.metLine = line;
				out.metClimb = climb;
				out.steps = uint8_t(depth);
			}
		}
		//a contact it starts in stands in its way only when the cast presses into it, moving along its normal separates
		const bool pressing = result.startOverlap && dx * result.startNormal.x + dy * result.startNormal.y < (startContacts ? kPeel * run : 0.0f);
		if (result.startOverlap && !pressing) {
			out.passed = result.startRefID;
			out.passedBy = 2;
		}
		if (pressing || result.hasObstruction) {
			uint32_t ref = pressing ? result.startRefID : result.obstructionRefID;
			float w = pressing ? 0 : startContacts ? came(result.obstructionFraction) / run
												   : result.obstructionFraction;
			auto point = pressing ? result.startPoint : result.obstructionPoint;
			bool climbed = false;
			//to the lanes a road piece's edge, a seam or a cap is a wall only when its top stands above what the wheels climb
			if (!rays && !startContacts && !OneBody::IsHull(ref) && !(result.trafficVeto && ref == result.trafficRefID)) {
				JourneyNavigation::Strike strike;
				if (!JourneyNavigation::Climbs(NiVector3(point.x, point.y, point.z), ux, uy, request.startPos.z + rise * w - lift - OneBody::kRestClearance,
						climb, filter, vehicle, [](void* check) { return (*static_cast<decltype(current)*>(check))(); }, &current, strike))
					return false;
				climbed = strike.climbed;
			}
			//ground with no reference is the landscape the road is baked on, never something in its way. a living thing is a
			//person to hoot at and press past, a wild animal never a thing to wait for, the push at contact moves it aside. to a piloted ride a carcass is a body lying in the way
			if (climbed) {
				out.passed = ref;
				out.passedBy = 1;
			} else if (ref && !Known(known, knownCount, ref)) {
				TESForm* form = LookupForm(ref);
				const bool living = form && form->IsActor() && !(startContacts && static_cast<Actor*>(form)->GetDead());
				if (!(living && form->typeID == kFormType_Creature && !IsDrivableRef(ref))) {
					out.swept = w * run;
					out.ref = ref;
					out.person = living ? ref : 0;
					out.point = {point.x, point.y, point.z};
				} else {
					out.passed = ref;
					out.passedBy = 3;
				}
			}
		}
		const float share = startContacts ? came(result.trafficFraction) / run : result.trafficFraction;
		if (result.trafficVeto && !Known(known, knownCount, result.trafficRefID) && share * run < out.swept) {
			TESForm* form = LookupForm(result.trafficRefID);
			if (!(form && form->typeID == kFormType_Creature && !IsDrivableRef(result.trafficRefID))) {
				out.swept = share * run;
				out.ref = result.trafficRefID;
				out.person = form && form->IsActor() ? result.trafficRefID : 0;
				out.point = {at.x + dx * share, at.y + dy * share, at.z};
			}
		}
		return true;
	}

	bool Cast(TESObjectREFR* vehicle, uint32_t rider, const Config& config, float halfWidth, const uint32_t* known,
		uint32_t knownCount, const Lanes::Point* from, const Lanes::Point& target, bool backward, Hit& out, bool startContacts)
	{
		return Sweep(vehicle, rider, config, halfWidth, known, knownCount, from, target, backward, out, startContacts, 0);
	}
}
