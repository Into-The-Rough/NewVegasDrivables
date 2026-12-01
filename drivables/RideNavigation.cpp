#include "nvse/GameAPI.h"
#include "RiderJourneys.h"
#include "PatrolRoads.h"
#include "nvse/GameObjects.h"
#include "RideNavigation.h"
#include "RideNavigationAccess.h"
#include "RideContinuation.h"
#include "VehicleProfiles.h"
#include "MaterialApi.h"
#include "RideApi.h"
#include "Traffic.h"
#include "RiderBrain.h"
#include "HorseMount.h"
#include "CompanionMounts.h"
#include "OneBody.h"
#include "Racing.h"
#include "HavokBodyApi.h"
#include "SceneApi.h"
#include "RideBraking.h"
#include "AiRideEnd.h"
#include "HuntRouting.h"
#include "InsaneMode.h"
#include "dynamics/InsaneModePolicy.h"
#include "HorseGaitPolicy.h"
#include "WanderPeople.h"
#include "dynamics/FormationPeople.h"
#include "dynamics/RouteMarks.h"
#include "RideEvents.h"
#include "LaneRuntime.h"
#include "src/TrafficYield.h"
#include "Log.h"
#include <cmath>
#include <cstdio>

namespace Drivables::RideNavigation
{
	//units an aircraft with nowhere to go strays from where it began before it turns back
	constexpr float kAirWanderRange = 6000.0f;
	constexpr float kFollowGap = 150.0f; //between a leader's tail and its follower's nose in a column slot
	constexpr float kColumnGain = 0.5f; //metres a second of pace per metre a road column is out of its place
	constexpr float kColumnCatchUp = 1.25f; //share of its own cruise a column rider may run to close up
	constexpr float kFeelerGround = 0.8f; //up component of a struck face normal at and above which a wander feeler reads ground, about 37 degrees

	static float RideCruiseMS(const Config& config, Tuning tuning)
	{
		if (config.livingMount) {
			float trot = config.mountCanterThreshold > 40.0f
				? config.mountCanterThreshold - 20.0f : 200.0f;
			float free = HorseGaitPolicy::FreeTop(config, tuning.gaitLadder);
			if (config.mountStamina && free > 0 && trot > free) trot = free;
			return trot / 70.0f;
		}
		return tuning.defaultCruise > 1.0f ? tuning.defaultCruise : 12.0f;
	}

	static float OwnCruiseMS(const State& state, const Config& config, Tuning tuning)
	{
		return state.cruise > 0.5f ? state.cruise : RideCruiseMS(config, tuning);
	}

	//a journey rides at its ride's own pace, on wheels no more than this share of its top speed
	constexpr float kJourneyTopShare = 0.55f;
	static float JourneyCruiseMS(const Config& config, Tuning tuning)
	{
		float own = RideCruiseMS(config, tuning);
		return config.livingMount ? own : (std::min)(own, kJourneyTopShare * config.topSpeed / 70.0f);
	}

	//a passenger's order scales the driver's own cruise, an order to stand leaves the cruise it will move on at
	static float CruiseMS(const State& state, const Config& config, Tuning tuning)
	{
		return OwnCruiseMS(state, config, tuning) * (state.ordered > 0 ? state.ordered : 1.0f);
	}

	//what each road fan slot last read, kept for the wander telemetry: R road, x road surface the ride cannot reach, . other ground
	struct FanDiag {
		UInt32 veh = 0;
		char why[WanderSteer::kRoadFan + 1] = "?????????";
		UInt32 blocker = 0, ticks = 0;
		float blockedAt = 1;
		//the last probe among the five middle slots that struck no road
		int offSlot = -1, offMaterial = -1;
		UInt32 offTexture = 0, offBase = 0;
		bool offHit = false;
	};
	static FanDiag s_fanDiag[8];
	static FanDiag& FanDiagFor(UInt32 veh)
	{
		FanDiag* spare = &s_fanDiag[0];
		for (FanDiag& d : s_fanDiag) {
			if (d.veh == veh) return d;
			if (!d.veh) spare = &d;
		}
		*spare = {};
		spare->veh = veh;
		return *spare;
	}

	static bool RoadReachable(TESObjectREFR* veh, UInt32 filter, float bearing,
		float reach, float halfWidth, NiVector3* normal = nullptr, UInt32* blocker = nullptr, float* blockedAt = nullptr)
	{
		if (normal) *normal = {};
		if (!std::isfinite(bearing) || !std::isfinite(reach) || !(reach > 0)
			|| !std::isfinite(halfWidth) || !(halfWidth > 0)) return false;
		float s = sinf(bearing), c = cosf(bearing);
		for (float side : { -halfWidth, 0.0f, halfWidth }) {
			float x = veh->position.x+c*side, y = veh->position.y-s*side;
			float z = veh->position.z+45;
			float fraction = 1;
			bool complete = false;
			UInt32 owner = 0;
			bool hit = SceneQueries::ProbeRay(RideNavigationAccess::RayContext(),
				{{x, y, z}, {x + s * reach, y + c * reach, z}, filter, true, veh->refID, 0, true},
				{&fraction, nullptr, nullptr, nullptr, nullptr, normal, &complete, nullptr, &owner});
			if (!complete || !std::isfinite(fraction) || (hit && fraction < 1)) {
				if (blocker) *blocker = owner;
				if (blockedAt) *blockedAt = complete ? fraction : -1.0f;
				return false;
			}
		}
		return true;
	}

	static bool ProbeRoadGround(TESObjectREFR* veh, UInt32 filter, const NiVector3& at,
		float* z, bool* road, FanDiag* diag = nullptr, int slot = -1)
	{
		int material = -1;
		TESForm* base = nullptr;
		UInt32 landTexture = 0;
		SceneQueries::GroundOutputs output = {z, &material, &base};
		output.landTextureID = &landTexture;
		bool hit = SceneQueries::ProbeGroundSelected(RideNavigationAccess::GroundContext(),
			{at, filter, veh, nullptr, nullptr}, output);
		*road = hit && RoadLikeHit(material, landTexture, base);
		if (diag && !*road && slot >= 2 && slot <= 6) {
			diag->offSlot = slot;
			diag->offHit = hit;
			diag->offMaterial = material;
			diag->offTexture = landTexture;
			diag->offBase = base ? base->refID : 0;
		}
		return hit;
	}

	static void ForwardFeelers(TESObjectREFR* veh, const Config& config, Kinematics motion,
		float& left, float& centre, float& right)
	{
		left = centre = right = 1.0f;
		if (!veh) return;
		UInt32 fi = VehicleFilterInfo(veh, 37);
		float range = fabsf(motion.speed) * 0.8f;
		if (range < 200.0f) range = 200.0f;
		else if (range > 500.0f) range = 500.0f;
		float nose = EffectiveDynamicsFrontDistance(config) + 10.0f;
		float ox = veh->position.x + sinf(motion.heading) * nose;
		float oy = veh->position.y + cosf(motion.heading) * nose;
		float oz = veh->position.z + 45.0f;
		static const float kSpread[3] = { -0.35f, 0.0f, 0.35f };
		float* out[3] = { &left, &centre, &right };
		for (int i = 0; i < 3; i++) {
			float feelerHeading = motion.heading + kSpread[i];
			float fraction = 1.0f;
			UInt32 actorID = 0;
			bool hit = SceneQueries::ProbeRay(RideNavigationAccess::RayContext(),
				{ { ox, oy, oz }, {
				ox + sinf(feelerHeading) * range,
				oy + cosf(feelerHeading) * range,
				oz }, fi }, { &fraction, &actorID });
			*out[i] = hit && !actorID ? fraction : 1.0f;
		}
	}

	struct RoadGate {
		FormationFollow::State before, next;
		FormationPeople::Clearance people;
		UInt32 vehicle, blocker = 0;
		const Config& config;
		float speed, dt;
		bool enabled;

		static uint32_t Apply(void* context, DriveActions& actions)
		{
			auto& gate = *static_cast<RoadGate*>(context);
			gate.next = gate.before;
			gate.blocker = 0;
			if (gate.enabled) {
				const DriveActions planned = actions;
				bool stopped = actions.brake >= 1 && actions.throttle == 0 && actions.reverse == 0 && actions.pace == 0;
				bool reverse = actions.reverse > 0;
				FormationFollow::Command command{actions.throttle, actions.brake, actions.reverse, actions.steer, actions.pace};
				FormationPeople::GiveWay(gate.next, command, gate.people, gate.speed, PlanningBraking(gate.config), gate.dt);
				actions.throttle = command.throttle;
				actions.brake = command.brake;
				actions.reverse = command.reverse;
				actions.steer = command.steer;
				actions.pace = command.pace;
				if (stopped) {
					actions = planned;
					gate.next = gate.before;
				}
				float gap = reverse ? gate.people.behind : gate.people.ahead;
				bool limited = reverse || WanderSteer::StoppableSpeed(gap, PlanningBraking(gate.config)) < .5f;
				bool waiting = gap < FormationPeople::kClear && limited && actions.brake > 0 && actions.pace < .5f
					&& actions.throttle == 0 && actions.reverse == 0;
				if (waiting) gate.blocker = reverse ? gate.people.behindID : gate.people.aheadID;
			}
			return gate.blocker;
		}
	};

	DriveActions Controls(State& state, TESObjectREFR* veh, const Config& config,
		Ride ride, Kinematics motion, Tuning globalTuning, const char*& endReason, float dt)
	{
		DriveActions a;
		a.analogueSteer = true;
		state.trafficWaiting = false;
		UInt32 index = ride.index;
		bool held = ride.dismountStage || HorseMount::AiMountClipActive(index)
			|| HorseMount::AiDismountClipActive(index);
		bool actionActive = HorseMount::AiActionActive(index);
		//a coasting action, a pivot or a jump, runs on the steer its controller keeps giving
		const bool actionHolds = actionActive && !HorseMount::AiActionCoasts(index);
		if (Racing::Controls(veh->refID, a, dt, held || actionActive)) return a;
		auto continuation = RideContinuation::Capture();
		TrafficHorn::Observe(state.horn, veh, config, motion.heading, motion.measuredSpeed,
			!held && !actionActive && !state.chaseTargetID && state.mode != kNav_Hold, dt);
		if (!RideContinuation::Current(continuation)) return {};
		if (ride.source == kRide_Journey)
			return RiderJourneys::Controls(veh, config, motion.heading, motion.measuredSpeed, dt, held || actionHolds,
				JourneyCruiseMS(config, globalTuning));
		held = held || Traffic::HeldAtEdge(veh->refID);
		float cruise = CruiseMS(state, config, globalTuning);
		UInt32 column = 0;
		float gap = 0;
		//a column rider on its leader's road keeps its lane behind the leader, its place kept by a pace cap over the lanes'
		//own following. one that got past its leader rides its own pace until the leader is ahead again
		if (!state.chaseTargetID && state.following && state.destinationID
			&& PatrolRoads::Column(veh->refID, state.destinationID)) {
			TESForm* form = LookupForm(state.destinationID);
			auto* leader = form && form->GetIsReference() ? (TESObjectREFR*)form : nullptr;
			if (leader) column = leader->refID;
			if (leader && PatrolRoads::Gap(veh->refID, state.destinationID, &gap) && gap >= 0) {
				Config* leaderProfile = leader->baseForm ? ProfileForForm(leader->baseForm->refID) : nullptr;
				float back = state.groupBack > 0 ? state.groupBack
												 : (leaderProfile ? EffectiveDynamicsRearDistance(*leaderProfile) : 0)
						+ EffectiveDynamicsFrontDistance(config) + kFollowGap;
				auto bank = RideNavigationAccess::ReadVehicle(leader->refID);
				float leaderSpeed = bank.found ? std::hypot(bank.velocityX, bank.velocityY) : 0;
				cruise = std::fmin(leaderSpeed + (gap - back) / 70.0f * kColumnGain,
					std::fmax(cruise * kColumnCatchUp, leaderSpeed));
			}
		}
		bool patrolHeld = held || actionHolds;
		UInt32 roadSerial = PatrolRoads::Serial(veh->refID);
		bool roadPeople = config.livingMount && !patrolHeld && !state.chaseTargetID && (!state.following || column) && !PatrolRoads::Piloted(veh->refID);
		if (roadPeople) {
			state.peopleTimer -= dt;
			if (state.peopleTimer <= 0 || state.peopleVehicle != veh->refID) {
				FormationPeople::Clearance people;
				WanderPeople::Following(people, veh, motion.heading, EffectiveDynamicsFrontDistance(config),
					EffectiveDynamicsRearDistance(config), EffectiveDynamicsHalfTrack(config, 35.0f));
				if (!RideContinuation::Current(continuation) || PatrolRoads::Serial(veh->refID) != roadSerial) {
					a = {};
					a.brake = 1;
					return a;
				}
				state.people = people;
				state.peopleTimer = .1f;
				state.peopleVehicle = veh->refID;
			}
		}
		RoadGate gate{state.formation, state.formation, state.people, veh->refID, 0, config, motion.measuredSpeed, dt, roadPeople};
		if (!state.chaseTargetID && (!state.following || column)
			&& PatrolRoads::Controls(veh, config, motion.heading, motion.measuredSpeed, cruise,
				dt, patrolHeld, a, column, actionActive, {&gate, &RoadGate::Apply})) {
			if (!RideContinuation::Current(continuation) || PatrolRoads::Serial(veh->refID) != roadSerial) {
				a = {};
				a.brake = 1;
				return a;
			}
			const LaneRuntime::Outcome* lane = LaneRuntime::Last(veh->refID);
			UInt32 blocker = gate.blocker ? gate.blocker : lane ? lane->person
																: 0;
			bool stopped = !patrolHeld && !actionActive && lane && (lane->blocked || lane->waiting);
			auto yield = TrafficYield::Update(veh->refID, blocker, lane && lane->queueFront,
				stopped, motion.measuredSpeed, config, dt, roadSerial);
			if (!RideContinuation::Current(continuation) || PatrolRoads::Serial(veh->refID) != roadSerial) {
				a = {};
				a.brake = 1;
				return a;
			}
			if (roadPeople) state.formation = gate.next;
			state.trafficWaiting = PatrolRoads::Waiting(veh->refID);
			if (yield.reassess) {
				state.peopleTimer = 0;
				state.formation.personWait = FormationPeople::kPatience;
			}
			if (!state.trafficWaiting && PatrolRoads::Blocked(veh->refID)) endReason = "stuck";
			return a;
		}
		AiSteering::Command cmd;
		const ReinLaw::Turn turn = ReinLaw::Mount(config.livingMount != 0, config.mountTurnRate, config.mountTurnRelease);
		//a hunt resolves its target first, sight picks pure pursuit or road and ground routing
		AiSteering::PursuitTarget huntTarget;
		const TESObjectREFR* huntAt = nullptr;
		bool huntSeen = true;
		if (state.chaseTargetID) {
			AiSteering::PursuitTarget& target = huntTarget;
			TESForm* form = LookupForm(state.chaseTargetID);
			TESObjectREFR* targetRef = form && (form->IsActor() || form->typeID == kFormType_TESObjectREFR)
				? (TESObjectREFR*)form
				: nullptr;
			//an actor target is followed through whatever it rides, on foot, afloat or in the air
			TESObjectREFR* ridden = nullptr;
			if (targetRef && targetRef->IsActor()) {
				UInt32 rideID = targetRef->refID == 0x14 ? GetPlayerVehicle() : RideVehicleForDriver(targetRef->refID);
				TESForm* rideForm = rideID ? LookupForm(rideID) : nullptr;
				if (rideForm && rideForm->typeID == kFormType_TESObjectREFR) ridden = (TESObjectREFR*)rideForm;
			}
			const TESObjectREFR* at = ridden ? ridden : targetRef;
			auto qBank = at ? RideNavigationAccess::ReadVehicle(at->refID)
							: RideNavigationAccess::Vehicle();
			bool isVehicle = targetRef && !ridden && (IsRegisteredVehicleActor(targetRef) || OneBody::IsHull(targetRef->refID));
			//a vehicle target must be driven by someone, a parked car ends the chase,
			//an actor target just has to be alive
			if (isVehicle)
				target.valid = RideNavigationAccess::VehicleAlive(targetRef) && qBank.found && qBank.driving;
			else
				target.valid = targetRef && targetRef->parentCell && targetRef->IsActor()
					&& !((Actor*)targetRef)->GetDead();
			if (target.valid) {
				target.x = at->position.x;
				target.y = at->position.y;
				target.velX = qBank.found ? qBank.velocityX * 70.0f : 0;
				target.velY = qBank.found ? qBank.velocityY * 70.0f : 0;
			}
			huntAt = at;
			//a dead or parked target is pursuit's to end, routing has nowhere to go
			if (HuntRouting::GroundHunter(config))
				huntSeen = HuntRouting::Update(state.sight, veh, target.valid ? at : nullptr, dt) || !target.valid;
		}
		bool huntRoutes = state.chaseTargetID && !huntSeen;
		//a rider holding at its destination sits on the brakes until the brain moves it
		if (!state.chaseTargetID && state.mode == kNav_Hold) {
			a.brake = 1.0f;
			return a;
		}
		bool companionFollow = !state.chaseTargetID
			&& ride.source == kRide_Companion
			&& state.leaderID
			&& state.mode == kNav_Destination
			&& state.destinationID == state.leaderID;
		if (companionFollow || (!state.chaseTargetID && state.following
			&& state.mode == kNav_Destination && state.destinationID)) {
			CompanionMounts::FollowTarget follow;
			FormationFollow::Target target;
			if (companionFollow && CompanionMounts::GetFollowTarget(state.groupSide,
				state.groupBack, follow)) {
				target.x = follow.x;
				target.y = follow.y;
				target.velX = follow.velX;
				target.velY = follow.velY;
				target.valid = true;
			}
			if (!companionFollow) {
				TESForm* form = LookupForm(state.destinationID);
				TESObjectREFR* leader = form && form->GetIsReference()
					? (TESObjectREFR*)form : nullptr;
				//a leader who rides is followed by his ride
				TESForm* ridden = leader && leader->IsActor() ? LookupForm(RideVehicleForDriver(leader->refID)) : nullptr;
				if (ridden && ridden->GetIsReference()) leader = (TESObjectREFR*)ridden;
				if (!leader || leader->IsDeleted() || leader->GetDisabled() || !leader->parentCell
					|| !leader->GetRefNiNode() || (leader->IsActor() && ((Actor*)leader)->GetDead())) {
					//a lost leader hands the ride back to its own road or package, as the brain does, it never ends it
					Log("brain: group leader %08X gone, %08X rides on alone", state.destinationID, veh->refID);
					state.leaderMotion = {};
					state.following = false;
					state.leaderID = 0;
					state.destinationID = 0;
					a.brake = 1;
					return a;
				}
				//an unset slot sits a gap behind the leader's tail, measured from both bodies
				Config* leaderProfile = leader->baseForm ? ProfileForForm(leader->baseForm->refID) : nullptr;
				float back = state.groupBack > 0 ? state.groupBack
												 : (leaderProfile ? EffectiveDynamicsRearDistance(*leaderProfile) : 0)
						+ EffectiveDynamicsFrontDistance(config) + kFollowGap;
				target = LeaderMotion::Sample(state.leaderMotion, leader->refID,
					leader->position.x, leader->position.y, leader->rotation.z, state.groupSide, back, dt);
				//a column slot on its leader's road lies on the road that far back, not behind the leader's nose
				NiVector3 onRoad;
				float roadHeading = 0, roadProgress = 0, roadGap = 0;
				if (!state.groupSide && PatrolRoads::Gap(veh->refID, leader->refID, &roadGap)
					&& PatrolRoads::Ahead(leader->refID, -back, &onRoad, &roadHeading, &roadProgress)) {
					target.x = onRoad.x;
					target.y = onRoad.y;
				}
			}
			FormationFollow::Feelers feelers;
			if (!held) {
				ForwardFeelers(veh, config, motion, feelers.left, feelers.centre, feelers.right);
				feelers.valid = true;
			}
			FormationFollow::Tuning tuning;
			tuning.turn = turn;
			FormationFollow::Command followCommand = FormationFollow::Step(
				state.formation, veh->position.x, veh->position.y, motion.heading,
				motion.measuredSpeed, CruiseMS(state, config, globalTuning), target, feelers, tuning, dt, held, actionActive);
			if (!held && !actionHolds) {
				state.peopleTimer -= dt;
				if (state.peopleTimer <= 0 || state.peopleVehicle != veh->refID) {
					state.peopleTimer = 0.1f;
					state.peopleVehicle = veh->refID;
					state.people = {};
					WanderPeople::Following(state.people, veh, motion.heading,
						EffectiveDynamicsFrontDistance(config), EffectiveDynamicsRearDistance(config),
						EffectiveDynamicsHalfTrack(config, 35.0f));
				}
				FormationPeople::GiveWay(state.formation, followCommand, state.people,
					motion.measuredSpeed, PlanningBraking(config), dt);
			} else state.peopleTimer = 0;
			cmd.throttle = followCommand.throttle;
			cmd.brake = followCommand.brake;
			cmd.reverse = followCommand.reverse;
			cmd.steer = followCommand.steer;
			cmd.pace = followCommand.pace;
			state.telemetry -= dt;
			if (companionFollow && state.telemetry <= 0) {
				state.telemetry = 1.0f;
				float gap = target.valid ? sqrtf((target.x - veh->position.x)
					* (target.x - veh->position.x) + (target.y - veh->position.y)
					* (target.y - veh->position.y)) : -1.0f;
				Log("follow: gap %.0f trail %u phase %d v %.1f cruise %.1f thr %.2f brk %.2f rev %.2f steer %+.2f recoveries %u horse %08X held %u action %u",
					gap, follow.trail ? 1u : 0u, (int)state.formation.phase,
					motion.measuredSpeed, CruiseMS(state, config, globalTuning), cmd.throttle, cmd.brake,
					cmd.reverse, cmd.steer, state.formation.recoveries, veh->refID,
					held ? 1u : 0u, actionActive ? 1u : 0u);
			}
		} else if (state.chaseTargetID && huntSeen) {
			AiSteering::PursuitTarget target = huntTarget;
			AiSteering::PursuitFeelers feelers;
			ForwardFeelers(veh, config, motion, feelers.left, feelers.centre, feelers.right);
			if (HuntRouting::GroundHunter(config)) HuntRouting::FoldGround(veh, motion.heading, feelers);
			feelers.valid = true;
			bool insane = InsaneMode::OwnsVehicle(veh->refID);
			AiSteering::PursuitTuning tuning = insane
				? InsaneModePolicy::PursuitTuning(turn, UsesRotorcraftPresentation(config))
				: AiSteering::PursuitTuning();
			if (!insane) {
				float leash = state.leashOverride > 100.0f ? state.leashOverride : globalTuning.chaseLeash;
				tuning.leash = leash > 100.0f ? leash : 3000.0f;
				tuning.turn = turn;
				//a rotorcraft hovers and turns on the spot by design, a car's wedge rule would end its chase
				if (UsesRotorcraftPresentation(config)) {
					tuning.stuckSpeed = 0;
					tuning.maxStrikes = 1 << 20;
				}
			}
			cmd = AiSteering::Pursue(state.pursuit, veh->position.x, veh->position.y,
				motion.heading, motion.measuredSpeed, target, feelers, tuning, dt, held || actionActive);
			if (insane && state.pursuit.phase == AiSteering::kDriving)
				cmd.steer = AiSteering::Clamp(cmd.steer + InsaneMode::ErraticSteer(veh->refID, motion.measuredSpeed), -1.0f, 1.0f);
			if (state.pursuit.phase == AiSteering::kAborted)
				endReason = state.pursuit.abortReason;
			state.telemetry -= dt;
			if (state.telemetry <= 0) {
				state.telemetry = 1.0f;
				float gap = target.valid ? sqrtf((target.x - veh->position.x)
					* (target.x - veh->position.x) + (target.y - veh->position.y)
					* (target.y - veh->position.y)) : -1.0f;
				float bearing = target.valid ? atan2f(target.x - veh->position.x, target.y - veh->position.y) : 0;
				auto powertrain = RideNavigationAccess::ReadPowertrain();
				auto drive = RideNavigationAccess::ReadDrive();
				Log("chase: %08X gap %.0f bearing %.2f hd %.2f yaw %+.2f dyaw %+.2f/%+.0f phase %d v %.1f "
					"thr %.2f rev %.2f steer %+.2f rack %+.1f strikes %d stuck %.1f lost %.1f stall %.1f "
					"pitch %+.2f sup %.2f/%.2f/%.2f/%.2f gnd %d%d%d%d feel %.2f/%.2f/%.2f "
					"at %.0f/%.0f/%.0f gear %d rpm %.0f clutch %.2f wheel %.1f seen %d unseen %.1f",
					veh->refID, gap, bearing, motion.heading, drive.yawRate, drive.differentialTargetYaw,
					drive.differentialYawMoment, (int)state.pursuit.phase, motion.measuredSpeed,
					cmd.throttle, cmd.reverse, cmd.steer, drive.steerDegrees, state.pursuit.strikes,
					state.pursuit.stuckTime, state.pursuit.lostTime, drive.stalled, drive.pitch,
					drive.support[0], drive.support[1], drive.support[2], drive.support[3],
					drive.grounded[0] ? 1 : 0, drive.grounded[1] ? 1 : 0, drive.grounded[2] ? 1 : 0,
					drive.grounded[3] ? 1 : 0, feelers.left, feelers.centre,
					feelers.right, veh->position.x, veh->position.y, veh->position.z,
					(int)powertrain.gear, DrivingDynamics::OmegaToRPM(powertrain.engineOmega),
					powertrain.clutch, powertrain.rearWheelOmega, state.sight.seen ? 1 : 0, state.sight.unseen);
			}
		} else if (huntRoutes || state.mode == kNav_Wander
			|| state.mode == kNav_Destination) {
			WanderSteer::Inputs in;
			in.x = veh->position.x;
			in.y = veh->position.y;
			in.z = veh->position.z;
			in.heading = motion.heading;
			in.speedMS = motion.measuredSpeed;
			in.dt = dt;
			in.held = held || actionActive;
			float cruise = CruiseMS(state, config, globalTuning);
			bool fleeing = Traffic::UnderFireResponse(veh->refID) == UnderFire::kFlee;
			in.hurried = fleeing;
			//nothing on the ground bounds a wander in the air
			if (state.mode == kNav_Wander && !huntRoutes && IsVtolAircraft(config)) in.homeRange = kAirWanderRange;
			in.cruise = fleeing ? UnderFire::Pace(cruise, config.topSpeed / 70.0f,
									  HorseGaitPolicy::Rung(config.mountGallopAnimSpeed, config.mountSprintThreshold) / 70.0f, config.livingMount)
								: cruise * (state.aggression > 0.1f ? state.aggression : 1.0f);
			in.steerBand = config.bicycle ? 0.8f : 0.35f;
			in.turn = turn;
			UInt32 fi = VehicleFilterInfo(veh, 37);
			in.brakeDecel = PlanningBraking(config);
			in.feelerRange = WanderSteer::FeelerRange(fmaxf(fabsf(motion.measuredSpeed), in.cruise),
				in.brakeDecel);
			float range = in.feelerRange;
			float nose = EffectiveDynamicsFrontDistance(config) + 10.0f;
			float ox = veh->position.x + sinf(motion.heading) * nose;
			float oy = veh->position.y + cosf(motion.heading) * nose;
			float oz = veh->position.z + 45.0f;
			//heading grows clockwise, so minus is the left feeler
			static const float kSpread[3] = { -0.35f, 0.0f, 0.35f };
			WanderSteer::Probe* feelers[3] = { &in.feelerLeft, &in.feelerCentre, &in.feelerRight };
			for (int i = 0; i < 3; i++) {
				float fh = motion.heading + kSpread[i];
				float frac = 1.0f;
				UInt32 actorID = 0;
				NiVector3 normal{0, 0, 0};
				bool support = false;
				float dx = sinf(fh) * range, dy = cosf(fh) * range;
				bool hit = SceneQueries::ProbeRay(RideNavigationAccess::RayContext(),
					{{ox, oy, oz}, {ox + dx, oy + dy, oz}, fi},
					{&frac, &actorID, nullptr, nullptr, nullptr, &normal, nullptr, &support});
				feelers[i]->valid = true;
				//the chase feelers ignore actors as ram fodder, a wanderer must steer
				//round parked vehicle actors
				bool vehicleActor = false;
				if (hit && actorID) {
					TESForm* af = LookupForm(actorID);
					vehicleActor = af && af->IsActor()
						&& IsRegisteredVehicleActor((TESObjectREFR*)af);
				}
				//ground rising ahead is ridden up, the ground probes judge a climb too steep, only a face too steep to ride blocks
				float length = std::sqrt(normal.x * normal.x + normal.y * normal.y + normal.z * normal.z);
				float up = length > .001f ? (normal.x * dx + normal.y * dy > 0 ? -normal.z : normal.z) / length : 0;
				bool ground = hit && !actorID && support && up >= kFeelerGround;
				feelers[i]->obstacleFrac = (hit && !ground && (!actorID || vehicleActor)) ? frac : 1.0f;
			}
			//vehicles the sim already knows become virtual feeler hits by position,
			//a thin or short one slips clean between the three rays
			{
				auto considerObstacle = [&](UInt32 refID) {
					if (!refID || refID == veh->refID) return;
					TESForm* f = LookupForm(refID);
					TESObjectREFR* other = f && (f->IsActor()
						|| f->typeID == kFormType_TESObjectREFR)
						? (TESObjectREFR*)f : nullptr;
					if (!other || !other->parentCell) return;
					float dx = other->position.x - veh->position.x;
					float dy = other->position.y - veh->position.y;
					float dist = sqrtf(dx * dx + dy * dy);
					if (dist < 1.0f || dist > range + 130.0f) return;
					float bearing = AiSteering::WrapPi(atan2f(dx, dy) - motion.heading);
					if (fabsf(bearing) > 0.7f) return;
					float frac = dist - 130.0f;
					frac = frac < 0 ? 0 : frac / range;
					if (frac > 1.0f) frac = 1.0f;
					WanderSteer::Probe* slot = bearing < -0.15f ? &in.feelerLeft
						: bearing > 0.15f ? &in.feelerRight : &in.feelerCentre;
					if (frac < slot->obstacleFrac) slot->obstacleFrac = frac;
				};
				RideNavigationAccess::VisitObstacles([](UInt32 id, void* context) {
					(*static_cast<decltype(considerObstacle)*>(context))(id);
				}, &considerObstacle);
			}
			WanderPeople::Fold(in, veh, nose, EffectiveDynamicsRearDistance(config),
				config.probeHalfWidth > 0.5f ? config.probeHalfWidth : 35.0f);
			//ground probes splayed to match the module's road nudge of heading +-0.45,
			//plus a short row just past the nose where a kerb-height step shows up
			static const float kGroundSpread[3] = { -0.45f, 0.0f, 0.45f };
			WanderSteer::Probe* ground[3] = { &in.groundLeft, &in.groundCentre, &in.groundRight };
			WanderSteer::Probe* nearRow[3] = { &in.nearLeft, &in.nearCentre, &in.nearRight };
			float nearDist = nose + 70.0f;
			for (int i = 0; i < 3; i++) {
				float gh = motion.heading + kGroundSpread[i];
				float gx = veh->position.x + sinf(gh) * 420.0f;
				float gy = veh->position.y + cosf(gh) * 420.0f;
				float gz = 0;
				bool road = false;
				//origin z+40 biases the fixed probe window downward, a descending road
				//stays measurable to -310 instead of reading as a void
				bool hit = ProbeRoadGround(veh, fi, {gx, gy, veh->position.z + 40.0f}, &gz, &road);
				ground[i]->valid = hit;
				ground[i]->groundZ = gz;
				ground[i]->roadLike = road;
				float nx = veh->position.x + sinf(gh) * nearDist;
				float ny = veh->position.y + cosf(gh) * nearDist;
				float nz = 0;
				int nearMaterial = -1;
				bool nearHit = SceneQueries::ProbeGroundSelected(RideNavigationAccess::GroundContext(),
					{ { nx, ny, veh->position.z + 150.0f }, fi, veh, nullptr, nullptr },
					{ &nz, &nearMaterial });
				nearRow[i]->valid = nearHit;
				nearRow[i]->groundZ = nz;
			}
			{
				float z = 0;
				ProbeRoadGround(veh, fi, {in.x, in.y, in.z + 40}, &z, &in.onRoad);
			}
			//one road fan probe a tick, the module sweeps its slots and keeps the results
			{
				int slot = WanderSteer::RoadFanSlot(state.wander);
				float bearing = WanderSteer::RoadFanBearing(state.wander, motion.heading);
				float reach = WanderSteer::RoadFanDistance(motion.measuredSpeed);
				float rz = 0;
				bool road = false;
				FanDiag& diag = FanDiagFor(veh->refID);
				ProbeRoadGround(veh, fi, {veh->position.x + sinf(bearing) * reach, veh->position.y + cosf(bearing) * reach, veh->position.z + 40.0f}, &rz, &road, &diag, slot);
				in.roadSample.valid = true;
				in.roadSample.slot = slot;
				in.roadSample.bearing = bearing;
				UInt32 blocker = 0;
				float blockedAt = 1;
				in.roadSample.roadLike = road
					&& RoadReachable(veh, fi, bearing, reach,
						EffectiveDynamicsHalfTrack(config, 35.0f) + 20, nullptr, &blocker, &blockedAt);
				diag.why[slot] = in.roadSample.roadLike ? 'R' : road ? 'x'
																	 : '.';
				diag.ticks++;
				if (road && !in.roadSample.roadLike) {
					diag.blocker = blocker;
					diag.blockedAt = blockedAt;
				}
			}
			if (state.wander.roadKnown && !in.onRoad && state.wander.roadReturnTimer <= 0) {
				float dx=state.wander.roadX-in.x, dy=state.wander.roadY-in.y;
				float distance=sqrtf(dx*dx+dy*dy);
				NiVector3 normal = {};
				in.roadReturnChecked=true;
				in.roadReturnClear=distance<=WanderSteer::kRoadRejoinRange
					&& RoadReachable(veh,fi,atan2f(dx,dy),distance,
						EffectiveDynamicsHalfTrack(config,35.0f)+20,&normal);
				in.roadNormalX=normal.x; in.roadNormalY=normal.y;
			}
			if (huntRoutes) {
				in.destValid = true;
				in.destX = huntAt->position.x;
				in.destY = huntAt->position.y;
				in.arriveRadius = HuntRouting::kArriveRadius;
			} else if (state.mode == kNav_Destination && state.destinationValid) {
				in.destValid = true;
				in.destX = state.destination.x;
				in.destY = state.destination.y;
				in.arriveRadius = state.arriveRadius > 0 ? state.arriveRadius : 350.0f;
			} else if (state.mode == kNav_Destination) {
				TESForm* df = state.destinationID ? LookupForm(state.destinationID) : nullptr;
				TESObjectREFR* dest = df && (df->IsActor()
					|| df->typeID == kFormType_TESObjectREFR) ? (TESObjectREFR*)df : nullptr;
				if (dest) {
					in.destValid = true;
					in.destX = dest->position.x;
					in.destY = dest->position.y;
					in.arriveRadius = state.arriveRadius > 0 ? state.arriveRadius : 350.0f;
					if (ride.source == kRide_Companion
						&& state.destinationID == state.leaderID) {
						auto leaderBank = RideNavigationAccess::ReadVehicle(dest->refID);
						float heading = leaderBank.found ? leaderBank.heading : dest->rotation.z;
						in.destX -= sinf(heading) * state.groupBack;
						in.destY -= cosf(heading) * state.groupBack;
						in.destX += cosf(heading) * state.groupSide;
						in.destY -= sinf(heading) * state.groupSide;
						in.arriveRadius = 160.0f;
					}
				}
				else endReason = "destination gone";
			}
			int strikesBefore = state.wander.strikes;
			int goRoundsBefore = state.wander.goRounds;
			WanderSteer::Command wc = WanderSteer::Step(state.wander, in);
			if (state.wander.strikes > strikesBefore && state.wander.phase == WanderSteer::kDriving)
				Log("wander: %08X stuck at %.0f/%.0f, backing off to the %s (try %d of %d)",
					veh->refID, in.x, in.y, state.wander.escapeSide > 0 ? "right" : "left",
					state.wander.strikes, WanderSteer::kMaxStrikes);
			if (state.wander.goRounds > goRoundsBefore)
				Log("wander: %08X passing a person at %.0f/%.0f to the %s%s",
					veh->refID, in.x, in.y,
					(state.wander.passTime > 0 ? state.wander.passSide : state.wander.escapeSide) > 0 ? "right" : "left",
					state.wander.reverseTime > 0 ? " after backing off" : "");
			if (huntRoutes && state.wander.phase == WanderSteer::kDone) {
				//routing reached the unseen target, pursuit takes it from here
				state.wander.phase = WanderSteer::kDriving;
				state.sight.seen = state.sight.lastClear = true;
				state.sight.unseen = 0;
			} else if (state.wander.phase == WanderSteer::kDone) endReason = AiRideEnd::kArrivedReason;
			else if (state.wander.phase == WanderSteer::kAborted)
				endReason = state.wander.abortReason && state.wander.abortReason[0]
					? state.wander.abortReason : "wedged";
			cmd.throttle = wc.reverse ? 0 : wc.throttle;
			cmd.brake = wc.brake;
			cmd.steer = wc.steer;
			cmd.reverse = wc.reverse ? wc.throttle : 0;
			cmd.pace = wc.pace;
			state.telemetry -= dt;
			if (state.telemetry <= 0) {
				state.telemetry = 1.0f;
				if (huntRoutes)
					Log("chase: %08X route unseen %.1f dest %.0f/%.0f on %d bands %d phase %d v %.1f",
						veh->refID, state.sight.unseen, in.destX, in.destY, in.onRoad ? 1 : 0,
						state.wander.roadBands, (int)state.wander.phase, motion.measuredSpeed);
				PlayerCharacter* telemPc = PlayerCharacter::GetSingleton();
				float tpx = telemPc ? telemPc->position.x - veh->position.x : 0;
				float tpy = telemPc ? telemPc->position.y - veh->position.y : 0;
				auto powertrain = RideNavigationAccess::ReadPowertrain();
				Log("wander: v %.1f pace %.1f thr %.2f brk %.2f rev %.2f steer %+.2f road %d%d%d "
					"on %d bands %d%s%s%s "
					"dzn %+.0f/%+.0f/%+.0f dzf %+.0f clr %.2f/%.2f/%.2f rng %.0f "
					"at %.0f/%.0f/%.0f hd %.2f phase %d "
					"drive eng %d gear %d rpm %.0f clutch %.2f wheel %.1f dp %.0f",
					motion.measuredSpeed, cmd.pace, cmd.throttle, cmd.brake, cmd.reverse, cmd.steer,
					in.groundLeft.roadLike ? 1 : 0, in.groundCentre.roadLike ? 1 : 0,
					in.groundRight.roadLike ? 1 : 0,
					in.onRoad ? 1 : 0, state.wander.roadBands,
					state.wander.junction ? " junction" : "", state.wander.rejoining ? " rejoin" : "",
					state.wander.homing ? " homing" : "",
					in.nearLeft.valid ? in.nearLeft.groundZ - in.z : -999.0f,
					in.nearCentre.valid ? in.nearCentre.groundZ - in.z : -999.0f,
					in.nearRight.valid ? in.nearRight.groundZ - in.z : -999.0f,
					in.groundCentre.valid ? in.groundCentre.groundZ - in.z : -999.0f,
					in.feelerLeft.obstacleFrac, in.feelerCentre.obstacleFrac,
					in.feelerRight.obstacleFrac, in.feelerRange,
					veh->position.x, veh->position.y, veh->position.z, motion.heading,
					(int)state.wander.phase,
					powertrain.running ? 1 : 0, (int)powertrain.gear,
					DrivingDynamics::OmegaToRPM(powertrain.engineOmega), powertrain.clutch,
					powertrain.rearWheelOmega, sqrtf(tpx * tpx + tpy * tpy));
				FanDiag& diag = FanDiagFor(veh->refID);
				Log("wander fan: %08X slots %s road %+.2f held %+.2f wander %+.2f ticks %u blocked by %08X at %.2f off slot %d hit %d material %d texture %08X base %08X",
					veh->refID, diag.why,
					state.wander.roadKnown ? WanderSteer::WrapPi(state.wander.roadHeading - motion.heading) : 9.99f,
					state.wander.junction ? WanderSteer::WrapPi(state.wander.junctionHeading - motion.heading) : 9.99f,
					WanderSteer::WrapPi(state.wander.wanderHeading - motion.heading), diag.ticks, diag.blocker, diag.blockedAt,
					diag.offSlot, diag.offHit ? 1 : 0, diag.offMaterial, diag.offTexture, diag.offBase);
				diag.ticks = 0;
				diag.blocker = 0;
				diag.blockedAt = 1;
				diag.offSlot = diag.offMaterial = -1;
				diag.offTexture = diag.offBase = 0;
				diag.offHit = false;
			}
		} else {
			float cruise = CruiseMS(state, config, globalTuning);
			bool fleeing = Traffic::UnderFireResponse(veh->refID) == UnderFire::kFlee;
			if (fleeing) cruise = UnderFire::Pace(cruise, config.topSpeed / 70.0f,
							 HorseGaitPolicy::Rung(config.mountGallopAnimSpeed, config.mountSprintThreshold) / 70.0f, config.livingMount);
			cmd = AiSteering::Step(state.route, veh->position.x,
				veh->position.y, motion.heading, motion.measuredSpeed, cruise, dt, held || actionActive, turn);
			if (state.route.phase == AiSteering::kDone) endReason = AiRideEnd::kArrivedReason;
			else if (state.route.phase == AiSteering::kAborted) endReason = state.route.abortReason;
			RouteMarks::Step(state.route, dt);
			while (const RouteMarks::Mark* mark = RouteMarks::Reached(state.route)) {
				bool stands = state.route.marks.standing;
				RideEvents::QueueWaypoint(veh->refID, RideDriverForVehicle(veh->refID), mark->name, stands);
				if (!stands) Log("ai: %08X passes route mark %s", veh->refID, mark->name);
				else if (mark->wait > 0) Log("ai: %08X stands at route mark %s for %.1f s", veh->refID, mark->name, mark->wait);
				else Log("ai: %08X stands at route mark %s until it is sent on", veh->refID, mark->name);
			}
			state.telemetry -= dt;
			if (state.telemetry <= 0) {
				state.telemetry = 1.0f;
				Log("ai: cursor %u/%u phase %d v %.1f thr %.2f brk %.2f rev %.2f steer %+.2f strikes %d",
					(UInt32)state.route.cursor, (UInt32)state.route.route.size(),
					(int)state.route.phase, motion.measuredSpeed, cmd.throttle, cmd.brake, cmd.reverse,
					cmd.steer, state.route.strikes);
			}
		}
		a.throttle = cmd.throttle;
		a.brake = cmd.brake;
		a.reverse = cmd.reverse;
		a.steer = cmd.steer;
		a.pace = cmd.pace;
		return a;
	}

	bool LoadRoute(State& state, const char* name, const char* defaultRoute)
	{
		char path[192];
		if (name && name[0])
			snprintf(path, sizeof path, "Data\\config\\drivables\\routes\\%s.txt", name);
		else snprintf(path, sizeof path, "Data\\config\\drivables\\routes\\%s.txt",
			defaultRoute[0] ? defaultRoute : "recorded");
		FILE* f = nullptr;
		fopen_s(&f, path, "r");
		if (!f) {
			Log("ai: no route file (%s)", path);
			return false;
		}
		state.route = AiSteering::State();
		char line[256];
		//x y z, a marked point adds its name and the seconds the ride stands there
		while (fgets(line, sizeof line, f)) {
			AiSteering::Point p;
			char name[64] = "";
			float wait = 0;
			int read = sscanf_s(line, "%f %f %f %63s %f", &p.x, &p.y, &p.z, name, (unsigned)sizeof name, &wait);
			if (read < 3) continue;
			if (read >= 4 && RouteMarks::NameValid(name))
				RouteMarks::Add(state.route, state.route.route.size(), name, read >= 5 && std::isfinite(wait) ? wait : 0);
			state.route.route.push_back(p);
		}
		fclose(f);
		Log("ai: route loaded, %u points and %u marks from %s", (UInt32)state.route.route.size(),
			(UInt32)state.route.marks.list.size(), path);
		return state.route.route.size() >= 2;
	}

	void ApplyIntent(State& state, const RiderBrain::Intent& intent, TESObjectREFR* veh)
	{
		if (intent.mode != RiderBrain::kFollow) {
			state.following = false;
			state.leaderMotion = {};
		}
		//leaving a hunt hands the ride back to the package
		if (intent.mode != RiderBrain::kHunt && state.chaseTargetID) {
			state.chaseTargetID = 0;
			state.pursuit = AiSteering::PursuitState();
			state.sight = HuntRouting::Sight();
		}
		auto resetWander = [&]() {
			state.wander = WanderSteer::State();
			state.wander.rng = veh->refID * 2654435761u + 1;
			state.formation = FormationFollow::State();
		};
		switch (intent.mode) {
		case RiderBrain::kWander:
			if (state.mode != kNav_Wander) {
				state.mode = kNav_Wander;
				state.destinationID = 0;
				state.destinationValid = false;
				state.holdAtDestination = false;
				resetWander();
			}
			break;
		case RiderBrain::kTravel: {
			float dx = intent.point.x - state.destination.x;
			float dy = intent.point.y - state.destination.y;
			bool same = state.destinationValid && dx * dx + dy * dy < 100.0f * 100.0f;
			if (same && (state.mode == kNav_Destination
				|| state.mode == kNav_Hold)) break;
			state.mode = kNav_Destination;
			state.destinationID = 0;
			state.destination = intent.point;
			state.destinationValid = true;
			state.arriveRadius = intent.radius > 300.0f ? intent.radius : 300.0f;
			state.holdAtDestination = true;
			resetWander();
			break;
		}
		case RiderBrain::kFollow: {
			bool sameTarget = state.following && state.destinationID == intent.targetRefID
				&& state.mode == kNav_Destination;
			state.following = true;
			state.mode = kNav_Destination;
			state.destinationID = intent.targetRefID;
			state.destinationValid = false;
			state.holdAtDestination = false;
			if (!sameTarget) {
				state.leaderMotion = {};
				resetWander();
			}
			break;
		}
		case RiderBrain::kPatrol: {
			bool sameRoute = state.mode != kNav_Wander && intent.routeCount
				&& state.route.route.size() == intent.routeCount + 1
				&& fabsf(state.route.route[0].x - intent.route[0].x) < 1.0f
				&& fabsf(state.route.route[0].y - intent.route[0].y) < 1.0f;
			if (sameRoute && state.route.phase == AiSteering::kDriving) break;
			state.route = AiSteering::State();
			for (UInt32 i = 0; i < intent.routeCount; i++)
				state.route.route.push_back({ intent.route[i].x, intent.route[i].y, intent.route[i].z });
			//a patrol loops, the chain closes on its first marker
			state.route.route.push_back({ intent.route[0].x, intent.route[0].y, intent.route[0].z });
			size_t nearest = 0;
			float best = 1e9f;
			for (size_t i = 0; i + 1 < state.route.route.size(); i++) {
				float d = AiSteering::Dist2D(state.route.route[i], veh->position.x, veh->position.y);
				if (d < best) { best = d; nearest = i; }
			}
			state.route.cursor = nearest;
			state.route.phase = AiSteering::kDriving;
			state.mode = kNav_Route;
			state.destinationValid = false;
			state.holdAtDestination = true;
			break;
		}
		case RiderBrain::kHunt:
			if (state.chaseTargetID != intent.targetRefID) {
				state.chaseTargetID = intent.targetRefID;
				state.pursuit = AiSteering::PursuitState();
				state.pursuit.phase = AiSteering::kDriving;
				state.sight = HuntRouting::Sight();
				resetWander();
			}
			break;
		default:
			break;
		}
	}
}
