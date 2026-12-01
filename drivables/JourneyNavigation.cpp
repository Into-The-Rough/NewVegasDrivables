#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "JourneyNavigation.h"
#include "Traffic.h"
#include "PatrolRoads.h"
#include "LaneRuntime.h"
#include "HorseGaitPolicy.h"
#include "RideNavigationAccess.h"
#include "RideContinuation.h"
#include "RideBraking.h"
#include "HavokBodyApi.h"
#include "FlightQuery.h"
#include "Config.h"
#include "JourneyPair.h"
#include "AiRideEnd.h"
#include "OneBody.h"
#include "dynamics/DynamicsCore.h"
#include "dynamics/TravelStopCore.h"
#include "dynamics/RecoveryPlacement.h"
#include "RideApi.h"
#include "SceneApi.h"
#include "Hostility.h"
#include "WanderPeople.h"
#include "TrafficLeftovers.h"
#include "RiderStepsAside.h"
#include "MineHazards.h"
#include "RoadsideGround.h"
#include "RiderJourneys.h"
#include "PatrolDetour.h"
#include "RoadWetness.h"
#include <chrono>

namespace Drivables::JourneyNavigation
{
	bool GroundedPosition(TESObjectREFR* bicycle, Actor* rider, const Config& config, float heading, NiVector3& at)
	{
		if (!bicycle || !rider || !bicycle->baseForm || !rider->baseForm) return false;
		auto identity = JourneyPair::Capture(bicycle->refID, bicycle->baseForm->refID);
		auto riderIdentity = JourneyPair::Capture(rider->refID, rider->baseForm->refID);
		float floor[3] = {};
		float offset[3] = {0, EffectiveDynamicsFrontDistance(config), -EffectiveDynamicsRearDistance(config)};
		GroundProbePolicy policy;
		policy.ignoreWater = true;
		unsigned filter = VehicleFilterInfo(bicycle, 37);
		for (unsigned i = 0; i < 3; ++i) {
			NiVector3 point(at.x+std::sin(heading)*offset[i], at.y+std::cos(heading)*offset[i], at.z);
			NiVector3 normal;
			bool supported = SceneQueries::ProbeGroundSelected(RideNavigationAccess::GroundContext(),
				{point, filter, bicycle, rider, &policy}, {&floor[i], nullptr, nullptr, nullptr, nullptr, &normal});
			if (!JourneyPair::Resolve(identity) || !JourneyPair::Resolve(riderIdentity)
				|| !supported || !std::isfinite(floor[i]) || !std::isfinite(normal.z) || normal.z < .65f
				|| std::fabs(floor[i]-at.z) > 120) return false;
		}
		if (std::fabs(floor[1]-floor[2]) > 40 || std::fabs(floor[0]-(floor[1]+floor[2])*.5f) > 20) return false;
		//generated road heights describe the route; the loaded surface owns the starting ride datum
		at.z = (floor[1]+floor[2])*.5f + OneBody::kRestClearance;
		return true;
	}
	//a rider in the saddle is the ride it sits on, a ridden mount and a ride the lanes place are rides themselves, 0 for anyone on foot
	static UInt32 TrafficRide(UInt32 ref)
	{
		if (!ref) return 0;
		if (LaneRuntime::Located(ref) || RideVehicleRidden(ref)) return ref;
		if (UInt32 driven = RideVehicleForDriver(ref)) return driven;
		UInt32 ride = Traffic::RideOfRider(ref);
		return ride && LaneRuntime::Located(ride) ? ride : 0;
	}

	//a ride its own road has seen stand still, a hull nobody rides, and any other thing that is no actor: a wreck, a barrel, a barrier, collision no reference owns
	bool Stands(unsigned ref)
	{
		if (LaneRuntime::Standing(ref) || RiderJourneys::Stood(ref) || PatrolDetour::Stood(ref)) return true;
		if (OneBody::IsHull(ref)) return !RideVehicleRidden(ref) && RideStateForVehicle(ref) == kState_None;
		TESForm* form = ref ? LookupForm(ref) : nullptr;
		return !form || !form->GetIsReference() || !static_cast<TESObjectREFR*>(form)->IsActor();
	}

	//a flank ray starts this far short of what lies beside the ride
	constexpr float kFlankSkin = 8;
	//an obstruction's top is read from this high above the level the low line runs over, a little way past the hit
	constexpr float kTopProbeAbove = 400, kTopProbeBelow = 120, kTopProbeInset = 8;

	bool Climbs(const NiVector3& point, float ux, float uy, float ground, float climb, unsigned filter, TESObjectREFR* vehicle,
		bool (*live)(void*), void* context, Strike& out)
	{
		out = {};
		GroundProbePolicy top;
		top.above = kTopProbeAbove;
		top.below = kTopProbeBelow;
		top.ignoreWater = true;
		NiVector3 normal;
		out.found = SceneQueries::ProbeGroundSelected(RideNavigationAccess::GroundContext(),
			{NiVector3(point.x + ux * kTopProbeInset, point.y + uy * kTopProbeInset, ground), filter, vehicle, nullptr, &top},
			{&out.top, nullptr, nullptr, nullptr, nullptr, &normal});
		++out.probes;
		if (!live(context)) return false;
		out.topNormal = normal.z;
		out.climbed = out.found && std::isfinite(out.top) && normal.z > .65f && out.top - ground <= climb;
		if (!out.found || out.climbed || !std::isfinite(out.top) || normal.z < RoadsideGround::kRollingNormal) return true;
		//ground rolled or walked up on both sides of the hit is rising ground, a face is a wall
		GroundProbePolicy policy;
		policy.above = 160;
		policy.below = 240;
		policy.ignoreWater = true;
		float floor = 0;
		NiVector3 before;
		const bool found = SceneQueries::ProbeGroundSelected(RideNavigationAccess::GroundContext(),
			{NiVector3(point.x - ux * kTopProbeInset, point.y - uy * kTopProbeInset, point.z), filter, vehicle, nullptr, &policy},
			{&floor, nullptr, nullptr, nullptr, nullptr, &before});
		++out.probes;
		if (!live(context)) return false;
		out.climbed = out.rolling = found && std::isfinite(floor) && before.z >= RoadsideGround::kRollingNormal && std::fabs(out.top - floor) <= climb;
		return true;
	}

	bool SweepMount(const NiVector3& from, const NiVector3& to, float halfWidth, float nose, unsigned filter, TESObjectREFR* vehicle, unsigned rider,
		bool (*disregard)(void*, unsigned), bool (*live)(void*), void* context, MountSweep& out, float climb)
	{
		out = {};
		const float dx = to.x - from.x, dy = to.y - from.y, run = std::hypot(dx, dy);
		if (!(run > 1)) return true;
		if (!vehicle) {
			out.complete = false;
			return true;
		}
		const unsigned self = vehicle->refID;
		const float ux = dx / run, uy = dy / run;
		//people use the separate give-way sensor, these rays cover scenery and rigid vehicles
		auto ray = [&](const NiVector3& a, const NiVector3& b, float& fraction, UInt32& owner, NiVector3& normal) {
			bool finished = false;
			fraction = 1;
			owner = 0;
			bool hit = SceneQueries::ProbeRay(RideNavigationAccess::RayContext(), {a, b, filter, true, self, rider, true},
				{&fraction, nullptr, nullptr, nullptr, nullptr, &normal, &finished, nullptr, &owner});
			++out.rays;
			if (!finished || !std::isfinite(fraction) || fraction < 0 || fraction > 1) out.complete = false;
			return hit && !(disregard && disregard(context, owner));
		};
		struct Met {
			bool hit = false;
			float share = 1;
			UInt32 owner = 0;
			NiVector3 point, normal;
		};
		//the centre's and each flank's nearest strike along the low line and along the top line
		Met low[3], high[3];
		//from stands climb over the ground: the low line there, the top line under the body's top
		const float lines[2] = {0, kMountSweepTop - climb};
		unsigned lane = 0;
		for (float side : {-halfWidth, 0.0f, halfWidth}) {
			float fraction = 1, reach = side;
			UInt32 owner = 0;
			NiVector3 normal;
			//what stands between the centre line and a flank at either line of the body is beside the ride, that flank starts on its near side
			if (side) {
				for (unsigned line = 0; line < 2; ++line) {
					const float rise = lines[line];
					bool beside = ray(NiVector3(from.x, from.y, from.z + rise), NiVector3(from.x + uy * side, from.y - ux * side, from.z + rise), fraction, owner, normal);
					if (!live(context)) return false;
					if (!out.complete) return true;
					if (beside) reach = std::copysign((std::min)(std::fabs(reach), std::fmax(0.0f, fraction * halfWidth - kFlankSkin)), side);
				}
			}
			for (unsigned line = 0; line < 2; ++line) {
				const float rise = lines[line];
				NiVector3 a(from.x + uy * reach, from.y - ux * reach, from.z + rise);
				NiVector3 b(to.x + uy * reach + ux * nose, to.y - ux * reach + uy * nose, to.z + rise + (to.z - from.z) * nose / run);
				bool hit = ray(a, b, fraction, owner, normal);
				if (!live(context)) return false;
				if (!out.complete) return true;
				if (!hit) continue;
				Met& met = line ? high[lane] : low[lane];
				const float share = std::fmax(0.0f, fraction * (run + nose) - nose) / run;
				if (met.hit && met.share <= share) continue;
				met.hit = true;
				met.share = share;
				met.owner = owner;
				met.point = NiVector3(a.x + (b.x - a.x) * fraction, a.y + (b.y - a.y) * fraction, a.z + (b.z - a.z) * fraction);
				met.normal = normal;
			}
			++lane;
		}
		auto take = [&](const Met& met) {
			out.hit = true;
			out.share = met.share;
			out.owner = met.owner;
			out.point = {met.point.x, met.point.y, met.point.z};
			out.normal = {met.normal.x, met.normal.y, met.normal.z};
		};
		for (const Met& met : high)
			if (met.hit && (!out.hit || met.share < out.share)) take(met);
		//a low strike nearer than every top one is judged nearest first, the first the body does not step over stands
		unsigned order[3] = {0, 1, 2};
		std::sort(order, order + 3, [&](unsigned i, unsigned j) { return low[i].share < low[j].share; });
		for (unsigned i : order) {
			const Met& met = low[i];
			if (!met.hit || (out.hit && met.share >= out.share)) continue;
			Strike strike;
			const bool alive = Climbs(met.point, ux, uy, met.point.z - climb - OneBody::kRestClearance, climb, filter, vehicle, live, context, strike);
			out.probes += strike.probes;
			if (!alive) return false;
			if (strike.climbed) {
				++out.steps;
				continue;
			}
			take(met);
			break;
		}
		return true;
	}

	//the share of the way before the nose meets the nearest body within halfWidth of it, its end reached past by the nose as the rays reach
	static bool InWay(const WanderPeople::Body* bodies, unsigned count, const NiVector3& from, const NiVector3& to, float halfWidth, float nose, float& share, unsigned& ref)
	{
		share = 1;
		ref = 0;
		const float dx = to.x - from.x, dy = to.y - from.y, run = std::hypot(dx, dy);
		if (!(run > 1)) return false;
		const float ux = dx / run, uy = dy / run;
		for (unsigned i = 0; i < count; ++i) {
			const auto& body = bodies[i];
			const float bx = body.x - from.x, by = body.y - from.y;
			const float along = bx * ux + by * uy, across = bx * uy - by * ux;
			if (along + body.radius < 0 || along - body.radius > run + nose || std::fabs(across) > halfWidth + body.radius) continue;
			const float level = from.z + (to.z - from.z) * (std::clamp)(along / run, 0.0f, 1.0f);
			if (std::fabs(body.z - level) > WanderPeople::kHeightBand) continue;
			const float at = std::fmax(0.0f, along - body.radius - nose) / run;
			if (ref && at >= share) continue;
			share = at;
			ref = body.ref;
		}
		return ref != 0;
	}
	//maxRise is the height the ground may change by on the way, a parking step unless a ride drives the grade
	//sweep casts the vehicle's rigid hull, a living mount has none and its rider steps off and on beside it
	static bool ClearTo(TESObjectREFR* bicycle, Actor* rider, NiVector3 destination, float maxRise = 40, bool sweep = true, Refusal* refusal = nullptr)
	{
		auto refuse = [&](const char* why, unsigned ref = 0) {
			if (refusal) *refusal = {why, ref};
			return false;
		};
		if (!bicycle || !rider || !bicycle->baseForm) return refuse("the pair is gone");
		auto identity = JourneyPair::Capture(bicycle->refID, bicycle->baseForm->refID);
		auto riderIdentity = JourneyPair::Capture(rider->refID, rider->baseForm ? rider->baseForm->refID : 0);
		auto current = [&]() { return JourneyPair::Resolve(identity) && JourneyPair::Resolve(riderIdentity); };
		NiVector3 start = bicycle->position;
		float floor[2] = {};
		GroundProbePolicy policy;
		policy.ignoreWater = true;
		unsigned filter = VehicleFilterInfo(bicycle, 37);
		for (unsigned i = 0; i < 2; ++i) {
			NiVector3 normal;
			const NiVector3& point = i ? destination : start;
			bool supported = SceneQueries::ProbeGroundSelected(RideNavigationAccess::GroundContext(),
				{point, filter, bicycle, rider, &policy}, {&floor[i], nullptr, nullptr, nullptr, nullptr, &normal});
			if (!current() || !supported || !std::isfinite(floor[i]) || !std::isfinite(normal.z) || normal.z < .65f
				|| std::fabs(floor[i] - point.z) > 120) return refuse(i ? "no level ground where the rider would step off" : "no level ground under the ride");
		}
		if (std::fabs(floor[1] - floor[0]) > maxRise) return refuse("the step off is too high");
		if (!sweep) return current();
		UInt8* wrapper = nullptr; NiAVObject* root = nullptr;
		auto body = reinterpret_cast<hkpRigidBody*>(HkResolveBody(bicycle, &wrapper, &root));
		if (!body) return refuse("the ride has no body");
		hkMatrix3x4 rotation(body->motion.motionState.transform.rotation);
		FlightQuery::Params params;
		params.strictRecovery = params.parkedRighting = true;
		params.rotation = &rotation;
		params.excludeRefID[0] = bicycle->refID; params.excludeRefID[1] = rider->refID;
		FlightShell::CastRequest request;
		request.useLiveOrientation = false;
		//lift the clearance hull off its resting contact; retain its origin-to-ground offset at the other end
		request.startPos = {start.x, start.y, start.z+10};
		request.endPos = {destination.x, destination.y, start.z+floor[1]-floor[0]+10};
		FlightShell::CastResult result;
		bool clear = FlightQuery::Execute(bicycle, request, result, params);
		if (!current()) return false;
		if (!clear || !result.valid) return refuse("the sweep to the step off failed");
		if (result.startOverlap) return refuse("the ride overlaps", result.startRefID);
		if (result.hasObstruction) return refuse("the step off is blocked by", result.obstructionRefID);
		if (result.trafficVeto) return refuse("someone stands at the step off", result.trafficRefID);
		if (result.rejectMask & (FlightShell::kReject_NonFinite | FlightShell::kReject_OutOfRange | FlightShell::kReject_ClutterRoot))
			return refuse("the sweep to the step off was rejected");
		return true;
	}
	bool BoardingClear(TESObjectREFR* bicycle, Actor* rider, const Config& config)
	{
		return rider && ClearTo(bicycle, rider, rider->position, 40, !config.livingMount);
	}
	bool DismountClear(TESObjectREFR* bicycle, Actor* rider, const Config& config, Refusal* refusal, bool otherSide)
	{
		if (refusal) *refusal = {"the ride is not being ridden", 0};
		if (!bicycle || !rider || !bicycle->baseForm || !rider->baseForm) return false;
		auto bikeIdentity = JourneyPair::Capture(bicycle->refID, bicycle->baseForm->refID);
		auto riderIdentity = JourneyPair::Capture(rider->refID, rider->baseForm->refID);
		auto vehicle = RideNavigationAccess::ReadVehicle(bicycle->refID);
		if (!vehicle.found || !vehicle.driving) return false;
		auto exit = AiRideEnd::Place(rider, bicycle, config, bicycle->position, vehicle.heading, vehicle.mountRight, false, otherSide);
		return JourneyPair::Resolve(bikeIdentity) && JourneyPair::Resolve(riderIdentity)
			&& ClearTo(bicycle, rider, NiVector3(exit.at.x, exit.at.y, exit.at.z), 40, !config.livingMount, refusal);
	}
	float TurnedFrom(TESObjectREFR* bicycle, float heading)
	{
		NiNode* root = bicycle ? bicycle->GetRefNiNode() : nullptr;
		if (!root) return 0;
		//a hull's nose is its model x
		float faces = atan2f(root->WorldRotate().cr[0][0], root->WorldRotate().cr[1][0]);
		return std::fabs(std::remainder(heading - faces, 6.28318530718f));
	}
	bool VergeOther(unsigned vehicle, const Config& config)
	{
		return config.livingMount ? !RideNavigationAccess::ReadVehicle(vehicle).mountRight : config.exitSideOffset > 0;
	}
	float ClimbAllowance(const Config& config)
	{
		float wheel = (std::min)(config.wheelRadF, config.wheelRadR);
		float travel = (std::min)(config.travelF, config.travelR);
		if (!(wheel > 0) || !(travel >= 0)) return 0;
		float climb = travel + TravelStopCore::kClimbShare * wheel;
		return std::isfinite(climb) ? climb : 0;
	}
	float RideHalfWidth(const Config& config)
	{
		//inline wheels have zero track, but the rider and handlebars still need road clearance
		return std::fmax(35.0f, EffectiveDynamicsHalfTrack(config, 35.0f));
	}
	float TurnRadius(const Config& config)
	{
		if (config.livingMount) return 0;
		const float lock = std::tan(DrivingDynamics::Clamp(config.steerMax, 1.0f, 89.0f) * .0174532925f);
		return (EffectiveDynamicsFrontDistance(config) + EffectiveDynamicsRearDistance(config)) / lock;
	}
	float MountCircle(const Config& config, float units)
	{
		const float gallop = config.mountGallopTurnScale > 0 ? DrivingDynamics::Clamp(config.mountGallopTurnScale, .1f, 1.0f) : 1.0f;
		const float pace = config.topSpeed > 0 ? DrivingDynamics::Clamp(units / config.topSpeed, 0.0f, 1.0f) : 1.0f;
		const float rate = config.mountTurnRate * (1 - (1 - gallop) * pace) * .0174532925f;
		return rate > 0 && units > 0 ? units / rate : 0.0f;
	}
	//the spot beside the road nearest a point on it, a body's room clear of the strip's edge on the side the point is nearer
	static NiVector3 Verge(const RoadSectionFollow::Route& road, float progress, const NiVector3& at)
	{
		constexpr float kBeyond = 60;
		using namespace RoadSectionFollow;
		Point p{at.x, at.y, at.z}, nearest = p;
		unsigned first = Segment(road, progress), best = first;
		float gap = 1.0e9f;
		for (unsigned i = first; i < first + 4 && i + 1 < road.nodes.size(); ++i) {
			Point on = Lerp(road.nodes[i].point, road.nodes[i + 1].point, Project(p, road.nodes[i].point, road.nodes[i + 1].point));
			if (Distance(p, on) >= gap) continue;
			gap = Distance(p, on);
			best = i;
			nearest = on;
		}
		Point a = road.nodes[best].point, b = road.nodes[best + 1].point;
		float length = (std::max)(1.0f, Distance(a, b));
		//the right of the road's way, the left when the point stands left of the centre line
		float rx = (b.y - a.y) / length, ry = -(b.x - a.x) / length;
		float side = (p.x - nearest.x) * rx + (p.y - nearest.y) * ry < 0 ? -1.0f : 1.0f;
		float reach = (std::min)(road.nodes[best].halfWidth, road.nodes[best + 1].halfWidth) + kBeyond;
		return NiVector3(nearest.x + rx * side * reach, nearest.y + ry * side * reach, at.z);
	}
	RoadSectionFollow::Command Controls(const RoadSectionFollow::Route& road, RoadSectionFollow::State& state,
		TESObjectREFR* vehicle, unsigned rider, const Config& config, float heading, float speed, float dt, bool held, Trace* trace,
		float cruise, unsigned, float roadPace)
	{
		using namespace RoadSectionFollow;
		const bool livingMount = config.livingMount;
		const float climbAllowance = ClimbAllowance(config);
		const unsigned vehicleID = vehicle->refID;
		auto token = RideContinuation::Capture();
		auto identity = JourneyPair::Capture(vehicleID, vehicle->baseForm ? vehicle->baseForm->refID : 0);
		auto generation = PatrolRoads::Generation();
		auto current = [&]() {
			return RideContinuation::Current(token) && PatrolRoads::Generation() == generation && JourneyPair::Resolve(identity);
		};
		Input input;
		input.pose = { {vehicle->position.x, vehicle->position.y, vehicle->position.z}, heading };
		if (trace) { *trace = {}; trace->at = input.pose.point; }
		input.speed = speed;
		input.dt = dt;
		input.held = held;
		input.hurried = Traffic::UnderFireResponse(vehicle->refID) == UnderFire::kFlee;
		input.cruise = input.hurried ? UnderFire::Pace(cruise, config.topSpeed / 70.0f,
										   HorseGaitPolicy::Rung(config.mountGallopAnimSpeed, config.mountSprintThreshold) / 70.0f, livingMount)
									 : cruise;
		input.limitScale = roadPace > 0 ? cruise / roadPace : 1.0f;
		input.brakeDecel = PlanningBraking(config);
		//inline wheels have zero track, but the rider and handlebars still need road clearance
		input.halfWidth = RideHalfWidth(config);
		input.wheelbase = EffectiveDynamicsFrontDistance(config) + EffectiveDynamicsRearDistance(config);
		float grip = DrivingDynamics::Clamp(config.lateralGripScale, .5f, 1.5f) * RoadWetness::SteeringGrip(UsesTyreContact(config));
		auto envelope = DrivingDynamics::ResolveSteeringEnvelope(std::fabs(speed), config.steerLateralG * grip,
			config.steerHighSpeedG * grip, config.steerBlendStart, config.steerBlendEnd, config.steerHighSpeedRate);
		input.steerLimit = DrivingDynamics::SpeedSensitiveSteeringLimit(std::fabs(speed), input.wheelbase / 70,
			envelope.lateralG, config.steerMax, config.steerMin) * .0174532925f;
		input.turn = ReinLaw::Mount(livingMount, config.mountTurnRate, config.mountTurnRelease);
		FlightQuery::Params params;
		params.excludeRefID[0] = rider;
		params.driveSurface = true;
		params.driveOrigin = {input.pose.point.x, input.pose.point.y, input.pose.point.z};
		bool shapeReady = livingMount;
		if (!held && !livingMount) {
			shapeReady = FlightQuery::ReadShapeAabb(vehicle, params.driveMin, params.driveMax);
			if (!current()) return {};
			if (shapeReady) input.halfWidth = std::fmax(input.halfWidth, std::fmax(std::fabs(params.driveMin.y), std::fabs(params.driveMax.y)));
		}
		input.mayBorrow = true;
		input.squeeze = false;
		Frame frame = Plan(road, state, input);
		if (trace) {
			trace->heading = heading; trace->nearestGap = frame.nearestGap;
			trace->heightError = frame.heightError; trace->rejection = frame.rejection;
		}
		Probes probes;
		unsigned parkedBlocker = 0;
		bool solid = false;
		auto finish = [&]() {
			auto command = Step(state, frame, input, probes);
			if (trace) {
				trace->selectedLane = state.side >= -1 && state.side <= 1 ? state.side + 1 : 1;
				trace->parkedPass = state.parkedPass && state.side == -1;
				trace->parkedBlocker = parkedBlocker;
				trace->sensed = probes;
				trace->target = frame.courses[trace->selectedLane].target;
			}
			return command;
		};
		if (held || !frame.valid || !shapeReady) return finish();
		constexpr float kClearanceMargin = 5;
		//kerbs, slab seams and rubble below the climb allowance belong to the wheels, the swept hull
		//starts above them so the road's own edges never read as walls
		float lift = livingMount ? kMountSweepLift
								 : std::fmax(0.0f, climbAllowance - std::fmax(0.0f, params.driveMin.z));
		constexpr float kRoughGrade = .25f;
		constexpr float kVehicleFloorInset = 60.0f; //short of a sample that landed on a vehicle, where its body begins
		params.driveMargin = kClearanceMargin;
		unsigned filter = VehicleFilterInfo(vehicle, 37);
		//world queries are timed into the trace, the follower's own planning is not
		auto timed = [&](float* micros, unsigned* count, auto&& query) {
			auto began = std::chrono::steady_clock::now();
			auto answer = query();
			if (trace) {
				*micros += std::chrono::duration<float, std::micro>(std::chrono::steady_clock::now() - began).count();
				++*count;
			}
			return answer;
		};
		float scratchMicros = 0;
		unsigned scratchCount = 0;
		float* sweepMicros = trace ? &trace->sweepMicros : &scratchMicros;
		unsigned* sweeps = trace ? &trace->sweeps : &scratchCount;
		float* probeMicros = trace ? &trace->probeMicros : &scratchMicros;
		unsigned* probeCount = trace ? &trace->probes : &scratchCount;
		using Alive = decltype(current);
		auto mountRays = [&](const NiVector3& from, const NiVector3& to, float nose, MountSweep& rays) {
			auto began = std::chrono::steady_clock::now();
			bool live = SweepMount(from, to, input.halfWidth, nose, filter, vehicle, rider, nullptr, [](void* check) { return (*static_cast<Alive*>(check))(); }, &current, rays);
			if (trace) {
				*probeMicros += std::chrono::duration<float, std::micro>(std::chrono::steady_clock::now() - began).count();
				*probeCount += rays.rays + rays.probes;
			}
			return live;
		};
		//room straight behind, read for a slow ride with something standing ahead of it or pinned where its lane reads clear
		constexpr float kBackReach = 150, kBackProbeSpeed = 1.5f;
		//a living mount has no hull to meet people with, the bodies about it are read once an update for all its lanes
		constexpr unsigned kMaxBodies = 64;
		WanderPeople::Body bodies[kMaxBodies];
		unsigned bodyCount = 0;
		bool bodiesRead = false;
		auto people = [&]() {
			if (bodiesRead) return true;
			bodiesRead = true;
			float reach = kBackReach;
			for (const Course& course : {frame.courses[0], frame.courses[1], frame.courses[2], frame.parkedCourse})
				reach = (std::max)(reach, Distance(input.pose.point, course.probeTarget));
			bodyCount = timed(probeMicros, probeCount, [&] {
				return WanderPeople::Bodies(bodies, kMaxBodies, vehicle, rider, reach + EffectiveDynamicsFrontDistance(config));
			});
			return current();
		};
		//what of those stands in the way, on the ground beneath the rays
		auto mountPeople = [&](const NiVector3& from, const NiVector3& to, float nose, FlightShell::CastResult& result) {
			float share = 1;
			unsigned met = 0;
			if (!people()) return false;
			if (InWay(bodies, bodyCount, NiVector3(from.x, from.y, from.z - lift), NiVector3(to.x, to.y, to.z - lift), input.halfWidth, nose, share, met)) {
				result.trafficVeto = true;
				result.trafficFraction = share;
				result.trafficRefID = met;
			}
			return true;
		};
		auto cast = [&](unsigned part, NavigationQueryMetrics::Shape shape, unsigned lane, const FlightShell::CastRequest& request, FlightShell::CastResult& result) {
			float before = *sweepMicros;
			bool complete = timed(sweepMicros, sweeps, [&] { return FlightQuery::Execute(vehicle, request, result, params); });
			if constexpr (BuildMode::Developer) {
				if (trace) {
					unsigned blocker = result.startOverlap ? result.startRefID : result.hasObstruction ? result.obstructionRefID
																									   : result.trafficRefID;
					trace->queries.sweeps[part][shape].Record(*sweepMicros - before, blocker, lane);
					if (shape == NavigationQueryMetrics::Exact) {
						bool valid = complete && result.valid && !(result.rejectMask & (FlightShell::kReject_NonFinite | FlightShell::kReject_OutOfRange));
						++trace->queries.refinement[!valid                                           ? NavigationQueryMetrics::Invalid
								: result.startOverlap || result.hasObstruction || result.trafficVeto ? NavigationQueryMetrics::Confirmed
																									 : NavigationQueryMetrics::Cleared];
					}
				}
			}
			return complete;
		};
		//the far half of a lane is swept this often, each ride on its own phase so a column never sweeps in step, and
		//kept only while the ride holds its lane and has not jumped along the road
		constexpr float kDistantRefresh = 1.0f / 15, kDistantDrift = 300, kDistantGrowth = 100;
		for (auto& distant : state.distant) distant.age += input.dt;
		//the centre lane first: a side lane only decides a pass round what blocks the centre, or carries one under way
		static constexpr unsigned kOrder[3] = {1, 0, 2};
		unsigned terrainBudget = 2;
		bool parkedPass = state.parkedPass;
		for (unsigned i : kOrder) {
			if (i == 0 && !state.side && parkedBlocker && frame.parkedCourse.allowed && !frame.searching) {
				//road storage may be replaced during a query, the spare course is a value
				frame.courses[0] = frame.parkedCourse;
				parkedPass = true;
			}
			if (!frame.courses[i].allowed) continue;
			bool needed = i == 1
				|| (state.side                   ? int(i) == state.side + 1
						: Clear(probes.lanes[1]) ? (std::min)(probes.lanes[1].solid, probes.lanes[1].person) < frame.range || state.snagged >= kSnagPatience
												 : !probes.lanes[1].supported);
			if (!needed) {
				if constexpr (BuildMode::Developer) {
					if (trace) ++trace->queries.skippedSides;
				}
				if (trace) trace->lanes[i].allowed = true;
				continue;
			}
			auto target = frame.courses[i].probeTarget;
			auto mid = frame.courses[i].probeMid;
			float range = std::hypot(target.x-input.pose.point.x, target.y-input.pose.point.y);
			for (unsigned terrainAttempt = 0;; ++terrainAttempt) {
				LaneTrace detail;
				detail.allowed = detail.swept = true;
				detail.terrainRetries = terrainAttempt;
				detail.lift = lift;
				auto& lane = probes.lanes[i];
				lane.supported = true;
				float floor[3] = {};
				UInt32 vehicleFloor = 0;
				float vehicleAt = 0;
				GroundProbePolicy policy;
				policy.above = 160;
				policy.below = 240;
				policy.ignoreWater = true;
				for (unsigned attempt = 0; attempt < 3; ++attempt) {
					lane.supported = true;
					for (unsigned sample = 0; sample < 3 && lane.supported; ++sample) {
						float side = sample == 0 ? 0 : sample == 1 ? -input.halfWidth
																   : input.halfWidth;
						auto at = sample == 0 ? mid : target;
						NiVector3 point(at.x + std::cos(frame.courses[i].heading) * side, at.y - std::sin(frame.courses[i].heading) * side, at.z);
						NiVector3 normal;
						UInt32 owner = 0;
						bool supported = timed(probeMicros, probeCount, [&] {
							return SceneQueries::ProbeGroundSelected(RideNavigationAccess::GroundContext(),
								{point, filter, vehicle, nullptr, &policy}, {&floor[sample], nullptr, nullptr, &owner, nullptr, &normal});
						});
						if (!current()) return {};
						//a vehicle under a sample is no floor, the ground is read again beneath it and the vehicle is what stands there
						if (supported && owner && owner != vehicle->refID && OneBody::IsHull(owner)) {
							UInt32 standing = owner;
							TESForm* form = LookupForm(standing);
							TESObjectREFR* hull = form && form->GetIsReference() ? static_cast<TESObjectREFR*>(form) : nullptr;
							owner = 0;
							supported = hull && timed(probeMicros, probeCount, [&] {
								return SceneQueries::ProbeGroundSelected(RideNavigationAccess::GroundContext(),
									{point, filter, vehicle, hull, &policy}, {&floor[sample], nullptr, nullptr, &owner, nullptr, &normal});
							});
							if (!current()) return {};
							float reach = std::hypot(point.x - input.pose.point.x, point.y - input.pose.point.y);
							if (supported && (!vehicleFloor || reach < vehicleAt)) {
								vehicleFloor = standing;
								vehicleAt = reach;
							}
						}
						lane.supported = supported && std::isfinite(floor[sample])
							&& std::fabs(floor[sample] - point.z) < 120 && normal.z > .65f;
						if (!lane.supported) {
							detail.groundRef = owner;
							detail.groundSample = sample + 1;
							detail.groundHeight = floor[sample];
							detail.groundNormal = normal.z;
							detail.groundExpected = point.z;
						}
						if (sample == 0) detail.midExpected = point.z;
						detail.floorRefs[sample] = owner;
						detail.floorNormals[sample] = normal.z;
					}
					const bool beyond = frame.courses[i].beyond > 0;
					if (lane.supported && beyond) {
						//no road vouches for this ground: it is rolling ground all the way, near the road's level and dry
						float last[2] = {input.pose.point.z - OneBody::kRestClearance, input.pose.point.z - OneBody::kRestClearance};
						Point from = input.pose.point;
						from.z = last[0];
						for (const Point& to : {mid, target}) {
							float length = Distance(from, to);
							unsigned count = unsigned(std::ceil(length / RoadsideGround::kStep));
							for (unsigned step = 1; step <= count && lane.supported; ++step) {
								Point centre = Lerp(from, to, float(step) / count);
								for (unsigned flank = 0; flank < 2 && lane.supported; ++flank) {
									float side = flank ? input.halfWidth : -input.halfWidth;
									NiVector3 point(centre.x + (to.y - from.y) / length * side, centre.y - (to.x - from.x) / length * side, centre.z);
									float height = 0, up = 0;
									bool found = timed(probeMicros, probeCount, [&] {
										return RoadsideGround::Floor(point, filter, vehicle, &policy, height, up);
									});
									if (!current()) return {};
									lane.supported = RoadsideGround::Rideable(found, height, up, point.z, last[flank], length / count)
										&& !RoadsideGround::Wet(point, vehicle->parentCell, height);
									last[flank] = height;
								}
							}
							from = to;
						}
					}
					//a course beyond the edge stands or falls by its whole length, no shorter one is tried in its place
					if (lane.supported || attempt == 2 || beyond) break;
					++detail.groundRetries;
					if constexpr (BuildMode::Developer) {
						if (trace) ++trace->queries.groundRetries;
					}
					target = Lerp(input.pose.point, target, .5f);
					mid = Lerp(input.pose.point, target, .5f);
					range = Distance(input.pose.point, target);
				}
				frame.courses[i].range = range;
				detail.range = range;
				detail.probeTarget = target;
				if (i == 1) frame.range = range;
				//ground falling away inside the probe span is ridden at walking pace, rising ground keeps the speed that carries a ride up it
				if (lane.supported && range > 1) {
					float groundNow = input.pose.point.z - OneBody::kRestClearance;
					float ahead = (floor[1] + floor[2]) * .5f;
					float bend = (ahead - floor[0]) - (floor[0] - groundNow);
					detail.grade = std::fabs(bend) / (range * .5f);
					detail.rough = detail.grade > kRoughGrade;
					if (i == 1 && detail.rough && bend < 0) frame.speedLimit = (std::min)(frame.speedLimit, 1.5f);
				}
				//route heights select the road; loaded ground determines the hull's cast height
				FlightShell::Vec3 ends[2] = {
					{mid.x, mid.y, floor[0] + OneBody::kRestClearance + lift},
					{target.x, target.y, (floor[1] + floor[2]) * .5f + OneBody::kRestClearance + lift}};
				lane.complete = lane.supported;
				lane.solid = lane.person = range;
				FlightShell::CastRequest request;
				request.kind = FlightShell::kCastRouteSegment;
				request.startPos = {input.pose.point.x, input.pose.point.y, input.pose.point.z + lift};
				//the hull is swept in the pose the road gives it along each part, the live pitch and yaw belong to where it stands
				float cross = std::atan((floor[1] - floor[2]) / (2 * input.halfWidth));
				for (unsigned sample = 0; sample < 3; ++sample) detail.floors[sample] = floor[sample];
				detail.roll = cross;
				hkMatrix3x4 roadPose;
				auto& distant = state.distant[i];
				bool sameLane = distant.side == state.side && distant.offset == frame.courses[i].offset
					&& distant.midOffset == frame.courses[i].midOffset && !(parkedPass && i == 0);
				//each half of the sweep counts for its own share of the way, a ride backed off its place has the longer near half
				float nearRange = range * .5f;
				{
					float nearLength = Distance(input.pose.point, mid), farLength = Distance(mid, target);
					if (nearLength + farLength > 0) nearRange = range * nearLength / (nearLength + farLength);
				}
				//a far half that never completed is no result to keep
				bool keepDistant = distant.complete && !terrainAttempt && !detail.groundRetries && distant.age < kDistantRefresh && sameLane
					&& frame.progress >= distant.progress && frame.progress - distant.progress < kDistantDrift
					&& frame.progress + range <= distant.reach + kDistantGrowth;
				for (unsigned part = 0; part < 2 && lane.complete; ++part) {
					if constexpr (BuildMode::Developer) {
						if (part == 1 && trace) {
							using namespace NavigationQueryMetrics;
							//count the first failed condition only when the far half is reached
							++trace->queries.cache[keepDistant ? Kept : terrainAttempt     ? Terrain
									: detail.groundRetries                                 ? Ground
									: !(distant.age < kDistantRefresh)                     ? Expired
									: !sameLane                                            ? Side
									: !(frame.progress >= distant.progress)                ? Backtrack
									: !(frame.progress - distant.progress < kDistantDrift) ? Drift
																						   : Growth];
						}
					}
					if (part == 1 && keepDistant) {
						//a kept far half reads from where the ride is now, the near half just swept stands for anything closer
						detail.parts[1].cast = 3;
						lane.complete = distant.complete;
						if (distant.solid) lane.solid = (std::min)(lane.solid, (std::max)(nearRange, (std::min)(range, distant.solidAt - frame.progress)));
						if (distant.person) lane.person = (std::min)(lane.person, (std::max)(nearRange, (std::min)(range, distant.personAt - frame.progress)));
						if (!detail.hit && (distant.solid || distant.person)) detail.hit = distant.hit;
						break;
					}
					request.shape = FlightShell::kShapeDriveEnvelope;
					request.endPos = ends[part];
					params.driveOrigin = request.startPos;
					params.driveDirection = {request.endPos.x - request.startPos.x, request.endPos.y - request.startPos.y,
						request.endPos.z - request.startPos.z};
					float run = std::hypot(params.driveDirection.x, params.driveDirection.y);
					float rise = part ? (floor[1] + floor[2]) * .5f - floor[0] : floor[0] - (input.pose.point.z - OneBody::kRestClearance);
					float columns[3][4];
					request.useLiveOrientation = !(run > 1 && RecoveryPlacement::GroundRotation(std::atan2(params.driveDirection.x, params.driveDirection.y), std::atan(rise / run), cross, columns));
					if (!request.useLiveOrientation)
						for (unsigned axis = 0; axis < 3; ++axis)
							for (unsigned j = 0; j < 4; ++j) roadPose.cr[axis][j] = columns[axis][j];
					params.rotation = request.useLiveOrientation ? nullptr : &roadPose;
					params.predictedAttitude = !request.useLiveOrientation;
					auto& sweep = detail.parts[part];
					sweep.live = request.useLiveOrientation;
					sweep.pitch = std::atan(rise / run);
					sweep.start = request.startPos.z;
					sweep.end = request.endPos.z;
					sweep.cast = 1;
					FlightShell::CastResult result;
					bool complete = false;
					if (livingMount && run > 1) {
						MountSweep rays;
						const NiVector3 from(request.startPos.x, request.startPos.y, request.startPos.z), to(request.endPos.x, request.endPos.y, request.endPos.z);
						if (!mountRays(from, to, EffectiveDynamicsFrontDistance(config), rays) || !mountPeople(from, to, EffectiveDynamicsFrontDistance(config), result))
							return {};
						complete = result.valid = rays.complete;
						detail.steps += rays.steps;
						if (rays.hit) {
							result.hasObstruction = true;
							result.obstructionFraction = rays.share;
							result.obstructionRefID = rays.owner;
							result.obstructionNormal = {rays.normal.x, rays.normal.y, rays.normal.z};
							result.obstructionPoint = {rays.point.x, rays.point.y, rays.point.z};
						}
					} else if (livingMount)
						//a part of no length has nothing in it to sweep
						complete = result.valid = true;
					else
						complete = cast(part, NavigationQueryMetrics::Envelope, i, request, result);
					if (!current()) return {};
					unsigned broadHit = result.startOverlap ? result.startRefID : result.obstructionRefID;
					if (!detail.broadHit) detail.broadHit = broadHit;
					if (!livingMount && complete && result.valid && (result.startOverlap || result.hasObstruction || result.trafficVeto)) {
						//padding can request an exact check but cannot create an obstacle
						detail.refined = true;
						sweep.cast = 2;
						request.shape = FlightShell::kShapeExactLive;
						params.driveMargin = 0;
						complete = cast(part, NavigationQueryMetrics::Exact, i, request, result);
						params.driveMargin = kClearanceMargin;
						if (!current()) return {};
					}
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
					if (!current()) return {};
					detail.rejectMask |= result.rejectMask;
					sweep.rejectMask = result.rejectMask;
					sweep.failed = !complete || !result.valid;
					sweep.stage = unsigned(result.stage);
					sweep.overlap = result.startOverlap;
					sweep.obstruction = result.hasObstruction;
					sweep.veto = result.trafficVeto;
					sweep.traffic = result.trafficRefID;
					sweep.hit = result.startOverlap ? result.startRefID : result.obstructionRefID;
					sweep.fraction = result.startOverlap ? 0 : result.hasObstruction ? result.obstructionFraction
																					 : 1;
					sweep.hitZ = result.startOverlap ? result.startPoint.z : result.obstructionPoint.z;
					sweep.normalZ = result.startOverlap ? result.startNormal.z : result.obstructionNormal.z;
					lane.complete = complete && result.valid
						&& !(result.rejectMask & (FlightShell::kReject_NonFinite | FlightShell::kReject_OutOfRange));
					float begin = part ? nearRange : 0, span = part ? range - nearRange : nearRange;
					float solid = begin + (result.startOverlap ? 0 : result.hasObstruction ? result.obstructionFraction
																						   : 1)
							* span;
					float person = begin + (result.trafficVeto ? result.trafficFraction : 1) * span;
					//a road piece's edge, a seam or a cap is a wall only when its top stands above what the wheels climb
					unsigned blocker = result.startOverlap ? result.startRefID : result.obstructionRefID;
					if (!livingMount && (result.startOverlap || result.hasObstruction)
						&& !OneBody::IsHull(blocker) && !(result.trafficVeto && blocker == result.trafficRefID)) {
						float w = result.startOverlap ? 0 : result.obstructionFraction;
						auto point = result.startOverlap ? result.startPoint : result.obstructionPoint;
						float ux = request.endPos.x - request.startPos.x, uy = request.endPos.y - request.startPos.y;
						float length = std::hypot(ux, uy);
						float road = request.startPos.z + (request.endPos.z - request.startPos.z) * w - lift - OneBody::kRestClearance;
						Strike strike;
						auto began = std::chrono::steady_clock::now();
						bool alive = Climbs(NiVector3(point.x, point.y, point.z), length > 1 ? ux / length : 0, length > 1 ? uy / length : 0, road, ClimbAllowance(config), filter, vehicle, [](void* check) { return (*static_cast<Alive*>(check))(); }, &current, strike);
						if (trace) {
							*probeMicros += std::chrono::duration<float, std::micro>(std::chrono::steady_clock::now() - began).count();
							*probeCount += strike.probes;
						}
						if (!alive) return {};
						sweep.topFound = strike.found;
						sweep.topZ = strike.top;
						sweep.topNormal = strike.topNormal;
						sweep.topRoad = road;
						sweep.rolling = strike.rolling;
						if (strike.climbed) {
							++detail.steps;
							sweep.climbed = true;
						}
					}
					if ((result.startOverlap || result.hasObstruction) && !sweep.climbed && solid < lane.solid) {
						lane.solid = solid;
						detail.hit = result.startOverlap ? result.startRefID : result.obstructionRefID;
						detail.normalZ = result.startOverlap ? result.startNormal.z : result.obstructionNormal.z;
						auto point = result.startOverlap ? result.startPoint : result.obstructionPoint;
						detail.contact = {point.x, point.y, point.z};
						detail.overlap = result.startOverlap;
						detail.hitPart = part;
					}
					//traffic is a body in the way to queue behind or pass, never a person to wait on
					UInt32 trafficRide = result.trafficVeto ? TrafficRide(result.trafficRefID) : 0;
					if (trafficRide && person < lane.solid) {
						lane.solid = person;
						detail.hit = trafficRide;
						detail.hitPart = part;
					}
					if (result.trafficVeto && !trafficRide) lane.person = (std::min)(lane.person, person);
					if (result.trafficVeto && !trafficRide && lane.person <= lane.solid) detail.hit = result.trafficRefID;
					request.startPos = request.endPos;
					if (part == 1 && !terrainAttempt && !detail.groundRetries) {
						distant.age = kDistantRefresh * float((vehicle->refID * 2654435761u) >> 30) * .25f;
						distant.progress = frame.progress;
						distant.reach = frame.progress + range;
						distant.side = state.side;
						distant.offset = frame.courses[i].offset;
						distant.midOffset = frame.courses[i].midOffset;
						distant.complete = lane.complete;
						distant.solid = lane.solid < range;
						distant.person = lane.person < range;
						distant.solidAt = frame.progress + lane.solid;
						distant.hit = detail.hit;
						distant.personAt = frame.progress + lane.person;
					}
					if (lane.solid < range || lane.person < range) break;
				}
				//a live mine's keep-out stands in the lane like a thing on the road, the mine itself mostly lies under the swept hull
				auto mine = MineHazards::Nearest(vehicle, input.pose.point, mid, target, input.halfWidth);
				if (mine.refID && mine.room < lane.solid) {
					lane.solid = mine.room;
					detail.hit = mine.refID;
					detail.contact = {mine.mine.x, mine.mine.y, mine.mine.z};
					detail.normalZ = 0;
					detail.overlap = false;
				}
				if (vehicleFloor && lane.supported && vehicleAt - kVehicleFloorInset < lane.solid) {
					lane.solid = (std::max)(0.0f, vehicleAt - kVehicleFloorInset);
					detail.hit = vehicleFloor;
				}
				detail.complete = lane.complete;
				detail.supported = lane.supported;
				detail.room = lane.solid;
				detail.person = lane.person;
				lane.ride = lane.solid < range && lane.solid < lane.person && (TrafficRide(detail.hit) || OneBody::IsHull(detail.hit));
				if (trace) trace->lanes[i] = detail;
				const auto& obstacle = detail.parts[detail.hitPart];
				bool retry = terrainBudget && state.phase == Phase::Driving && !livingMount
					&& std::hypot(params.driveDirection.x, params.driveDirection.y) > 1 && lane.complete && detail.refined
					&& !OneBody::IsHull(detail.hit) && !detail.overlap && lane.solid < range && lane.person >= range
					&& detail.normalZ > 0 && obstacle.topFound && obstacle.topNormal > .65f
					&& !(detail.rejectMask & (FlightShell::kReject_ClutterRoot | FlightShell::kReject_NonFinite | FlightShell::kReject_OutOfRange))
					&& Distance(input.pose.point, mid) >= (std::max)(160.0f, input.wheelbase);
				if (retry) {
					float dx = params.driveDirection.x, dy = params.driveDirection.y;
					float length = std::hypot(dx, dy);
					NiVector3 before(detail.contact.x - dx / length * kTopProbeInset,
						detail.contact.y - dy / length * kTopProbeInset, detail.contact.z);
					float floorBefore = 0;
					NiVector3 normal;
					bool found = timed(probeMicros, probeCount, [&] {
						return SceneQueries::ProbeGroundSelected(RideNavigationAccess::GroundContext(),
							{before, filter, vehicle, nullptr, &policy}, {&floorBefore, nullptr, nullptr, nullptr, nullptr, &normal});
					});
					if (!current()) return {};
					retry = found && std::isfinite(floorBefore) && normal.z > .65f
						&& std::fabs(obstacle.topZ - floorBefore) <= climbAllowance;
				}
				if (!retry) {
					const bool keepOut = mine.refID && detail.hit == mine.refID;
					bool stands = i == 1 && lane.complete && lane.supported && lane.solid < range && (keepOut || Stands(detail.hit));
					if (stands) probes.stands = true;
					if (stands && lane.person >= range) {
						solid = !lane.ride;
						//the near side of what stands in the lane, read off its body across the road, an unmeasured body is not passed
						FlightShell::Vec3 corners[8];
						bool body = keepOut;
						if (keepOut) {
							for (unsigned c = 0; c < 8; ++c) corners[c] = {mine.corners[c].x, mine.corners[c].y, mine.corners[c].z};
						} else if (lane.ride && !OneBody::IsHull(detail.hit)) {
							//a ridden mount is measured by the bounds of its body among the people, the planner's rays pass through it
							if (!people()) return {};
							for (unsigned b = 0; b < bodyCount && !body; ++b) {
								const auto& met = bodies[b];
								if (met.ref != detail.hit) continue;
								body = true;
								for (unsigned c = 0; c < 8; ++c) corners[c] = {met.x + (c & 1 ? met.radius : -met.radius), met.y + (c & 2 ? met.radius : -met.radius), met.z};
								if (trace) {
									trace->standing = {met.x, met.y, met.z};
									trace->standingRadius = met.radius;
								}
							}
						} else {
							TESForm* form = detail.hit ? LookupForm(detail.hit) : nullptr;
							body = form && form->GetIsReference() && FlightQuery::ReadShapeCorners(static_cast<TESObjectREFR*>(form), corners);
							if (!current()) return {};
						}
						//measured from the pass course where it runs beside the ride, road storage may have been replaced by now
						auto from = frame.parkedCourse.probeMid, to = frame.parkedCourse.probeTarget;
						float length = Distance(from, to);
						if (body && length > 1) {
							float ux = (to.x - from.x) / length, uy = (to.y - from.y) / length, nearSide = INFINITY;
							for (const auto& corner : corners)
								nearSide = (std::min)(nearSide, (corner.x - from.x) * uy - (corner.y - from.y) * ux);
							if (std::isfinite(nearSide)) {
								parkedBlocker = detail.hit;
								probes.parked = true;
								probes.parkedGap = nearSide - input.halfWidth;
							}
						}
						//the same from each side course, what stands in the centre lying on the centre's side of it
						for (int side : {-1, 1}) {
							auto begin = frame.courses[side + 1].probeMid, end = frame.courses[side + 1].probeTarget;
							float span = Distance(begin, end), nearest = INFINITY;
							if (!body || span <= 1) continue;
							for (const auto& corner : corners)
								nearest = (std::min)(nearest, -side * ((corner.x - begin.x) * (end.y - begin.y) - (corner.y - begin.y) * (end.x - begin.x)) / span);
							if (std::isfinite(nearest)) probes.sideGap[side + 1] = nearest - input.halfWidth;
						}
					} else if (i == 1 && lane.complete && lane.supported && lane.person < range && lane.person <= lane.solid) {
						//a person standing in the lane is gone round like a parked ride, by their place across the pass course
						probes.afoot = TrafficLeftovers::Tracks(detail.hit);
						TESForm* form = LookupForm(detail.hit);
						auto from = frame.parkedCourse.probeMid, to = frame.parkedCourse.probeTarget;
						float length = Distance(from, to);
						TESObjectREFR* stander = form && form->GetIsReference() ? static_cast<TESObjectREFR*>(form) : nullptr;
						//one who is not about to walk on is sent to the verge, the ride goes round them meanwhile
						if ((probes.afoot || state.personWait >= kPersonPatience) && stander)
							RiderStepsAside::Ask(detail.hit, Verge(road, frame.progress, stander->position));
						if (stander && stander->IsActor() && length > 1) {
							const NiVector3& stood = stander->position;
							float across = ((stood.x - from.x) * (to.y - from.y) - (stood.y - from.y) * (to.x - from.x)) / length;
							parkedBlocker = detail.hit;
							probes.parked = true;
							probes.parkedGap = across - WanderSteer::kPersonRadius - input.halfWidth;
						}
					}
					break;
				}
				//shorten the verified horizon rather than treating a long chord through rising ground as a wall
				--terrainBudget;
				if constexpr (BuildMode::Developer) {
					if (trace) ++trace->queries.terrainRetries;
				}
				target = mid;
				mid = Lerp(input.pose.point, target, .5f);
				range = Distance(input.pose.point, target);
				distant = {};
			}
		}
		if ((probes.parked || state.snagged >= RoadSectionFollow::kSnagPatience || state.backOff > 0 || (state.side && state.searched && state.solidAhead)) && std::fabs(speed) < kBackProbeSpeed) {
			float bx = -std::sin(heading), by = -std::cos(heading);
			NiVector3 rear(input.pose.point.x + bx * kBackReach, input.pose.point.y + by * kBackReach, input.pose.point.z);
			GroundProbePolicy policy;
			policy.above = 160;
			policy.below = 240;
			policy.ignoreWater = true;
			float floor = 0;
			NiVector3 normal;
			bool ground = timed(probeMicros, probeCount, [&] {
				return SceneQueries::ProbeGroundSelected(RideNavigationAccess::GroundContext(),
					{rear, filter, vehicle, nullptr, &policy}, {&floor, nullptr, nullptr, nullptr, nullptr, &normal});
			});
			if (!current()) return {};
			if (ground && std::isfinite(floor) && std::fabs(floor - rear.z) < 120 && normal.z > .65f) {
				float fraction = 0;
				if (livingMount) {
					MountSweep rays;
					FlightShell::CastResult met;
					const NiVector3 from(input.pose.point.x, input.pose.point.y, input.pose.point.z + lift), to(rear.x, rear.y, floor + OneBody::kRestClearance + lift);
					if (!mountRays(from, to, 0, rays) || !mountPeople(from, to, 0, met)) return {};
					fraction = !rays.complete ? 0 : (std::min)(rays.hit ? rays.share : 1.0f, met.trafficVeto ? met.trafficFraction : 1.0f);
				} else {
					FlightShell::CastRequest request;
					request.kind = FlightShell::kCastRouteSegment;
					request.shape = FlightShell::kShapeDriveEnvelope;
					request.startPos = {input.pose.point.x, input.pose.point.y, input.pose.point.z + lift};
					request.endPos = {rear.x, rear.y, floor + OneBody::kRestClearance + lift};
					//the corridor a ride backs through is the one it would ride through facing the other way
					hkMatrix3x4 backPose;
					float columns[3][4];
					request.useLiveOrientation = !RecoveryPlacement::GroundRotation(std::atan2(bx, by),
						std::atan((floor - (input.pose.point.z - OneBody::kRestClearance)) / kBackReach), 0, columns);
					if (!request.useLiveOrientation)
						for (unsigned axis = 0; axis < 3; ++axis)
							for (unsigned j = 0; j < 4; ++j) backPose.cr[axis][j] = columns[axis][j];
					params.driveOrigin = request.startPos;
					params.driveDirection = {request.endPos.x - request.startPos.x, request.endPos.y - request.startPos.y,
						request.endPos.z - request.startPos.z};
					params.rotation = request.useLiveOrientation ? nullptr : &backPose;
					params.predictedAttitude = !request.useLiveOrientation;
					FlightShell::CastResult result;
					bool complete = cast(0, NavigationQueryMetrics::Envelope, 1, request, result);
					if (!current()) return {};
					if (complete && result.valid && !(result.rejectMask & (FlightShell::kReject_NonFinite | FlightShell::kReject_OutOfRange)))
						fraction = result.startOverlap ? 0 : (std::min)(result.hasObstruction ? result.obstructionFraction : 1.0f, result.trafficVeto ? result.trafficFraction : 1.0f);
				}
				probes.behind = fraction * kBackReach;
			}
		}
		if (!state.side) state.solidAhead = solid;
		state.parkedPass = parkedPass;
		return finish();
	}
}
