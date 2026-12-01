#include "../dynamics/HopperDynamics.h"

#include <cmath>
#include <cstdio>
#include <limits>

static int failures = 0;

static void Check(bool value, const char* name)
{
	if (!value) {
		std::printf("FAIL: %s\n", name);
		failures++;
	}
}

int main()
{
	Check(HopperDynamics::CommandIntent(0) == 0, "rest has no intent");
	Check(HopperDynamics::CommandIntent(1) == 1, "throttle supplies intent");
	Check(HopperDynamics::CommandIntent(-0.5f) == 0.5f, "reverse throttle supplies intent");
	Check(HopperDynamics::CommandIntent(
		std::numeric_limits<float>::quiet_NaN()) == 0,
		"invalid throttle is bounded");
	HopperDynamics::State wedged;
	HopperDynamics::Launch(wedged);
	bool released = false;
	for (int i = 0; i < 30 && !released; i++)
		released = HopperDynamics::ReleaseStalledFlight(wedged, true, true, 1.0f / 60.0f);
	Check(!released && wedged.flightActive, "a fresh launch keeps its flight through the stall window");
	for (int i = 0; i < 12 && !released; i++)
		released = HopperDynamics::ReleaseStalledFlight(wedged, true, true, 1.0f / 60.0f);
	Check(released && !wedged.flightActive, "a flight that never lifts is landed while grounded and still");
	HopperDynamics::Launch(wedged);
	for (int i = 0; i < 120; i++)
		HopperDynamics::ReleaseStalledFlight(wedged, i % 20 != 0, true, 1.0f / 60.0f);
	Check(wedged.flightActive, "lost support restarts the stall window");
	for (int i = 0; i < 120; i++)
		HopperDynamics::ReleaseStalledFlight(wedged, true, false, 1.0f / 60.0f);
	Check(wedged.flightActive, "a moving hopper is not stalled");
	Check(HopperDynamics::Still(0.3f, 0.3f, 0.5f) && !HopperDynamics::Still(0.4f, 0.4f, 0)
		&& !HopperDynamics::Still(0, 0, 1.0f)
		&& !HopperDynamics::Still(std::numeric_limits<float>::quiet_NaN(), 0, 0),
		"stillness bounds planar and vertical speed");
	Check(HopperDynamics::RoutineLanding(4.2f, -8.4f) && HopperDynamics::RoutineLanding(4.2f, 10.0f)
		&& !HopperDynamics::RoutineLanding(4.2f, 11.0f)
		&& !HopperDynamics::RoutineLanding(4.2f, std::numeric_limits<float>::quiet_NaN()),
		"routine landings span the fullest charged hop");
	float ceiling = HopperDynamics::RoutineLandingSpeed(4.2f);
	Check(HopperDynamics::QuietContact(5.0f, 1.0f, ceiling) && HopperDynamics::QuietContact(5.0f, -0.9f, ceiling),
		"a routine landing on either body's side is quiet");
	Check(!HopperDynamics::QuietContact(5.0f, 0.3f, ceiling), "a wall contact keeps its native sound");
	Check(!HopperDynamics::QuietContact(ceiling + 0.5f, 1.0f, ceiling), "a fall beyond any hop keeps its native sound");
	Check(!HopperDynamics::QuietContact(1.0f, 1.0f, 0), "an unleased body is never quiet");
	Check(!HopperDynamics::QuietContact(std::numeric_limits<float>::quiet_NaN(), 1.0f, ceiling),
		"invalid speed keeps the native sound");
	Check(HopperDynamics::ChargedLaunch(4.0f, 0) == 4.0f * 0.7f
		&& HopperDynamics::ChargedLaunch(4.0f, 1) == 4.0f * 2.0f, "charge spans 0.7 to 2 launches");
	HopperDynamics::State flight;
	HopperDynamics::Launch(flight);
	flight.commanded = true;
	Check(flight.flightActive && !flight.airborneSeen, "launch starts a fresh flight");
	Check(!HopperDynamics::ObserveCarrierState(flight, false, true) && flight.flightActive,
		"stale support does not end flight");
	Check(!HopperDynamics::ObserveCarrierState(flight, true, false) && flight.airborneSeen,
		"controller air state arms landing");
	Check(!HopperDynamics::ObserveCarrierState(flight, false, false) && flight.flightActive,
		"descent without ground state stays in flight");
	Check(HopperDynamics::ObserveCarrierState(flight, false, true) && !flight.flightActive,
		"controller ground state ends flight");
	HopperDynamics::Launch(flight);
	Check(!HopperDynamics::ReboundOnContact(flight, false, true, true, 0) && flight.flightActive,
		"stale support cannot rebound");
	Check(!HopperDynamics::ReboundOnContact(flight, true, false, false, 0) && flight.airborneSeen,
		"air state arms contact rebound");
	Check(!HopperDynamics::ReboundOnContact(flight, false, true, false, 0)
			&& flight.flightActive && flight.airborneSeen,
		"grazing support cannot rebound before landing commits");
	Check(HopperDynamics::ReboundOnContact(flight, false, true, true, 0.5f)
			&& flight.flightActive && !flight.airborneSeen && flight.cooldown == 0.5f,
		"committed ground contact starts the next flight and restarts the cooldown");
	flight.airborneSeen = true;
	Check(!HopperDynamics::ReboundOnContact(flight, false, true, true, 0.5f)
			&& !flight.flightActive && flight.cooldown == 0.5f,
		"a touchdown inside the cooldown lands and waits");
	bool paced = false;
	int pacedFrames = 0;
	for (; pacedFrames < 120 && !paced; pacedFrames++)
		paced = HopperDynamics::Advance(flight, true, true, 1.0f, 1.0f / 60.0f, 0.5f);
	Check(paced && pacedFrames >= 28 && pacedFrames <= 32,
		"the waiting hop launches when the cooldown expires");
	flight.cooldown = 0;
	HopperDynamics::Launch(flight);
	flight.commanded = false;
	flight.airborneSeen = true;
	Check(!HopperDynamics::ReboundOnContact(flight, false, true, true, 0)
			&& !flight.flightActive,
		"released input lets contact settle");
	Check(HopperDynamics::RiseGrace(7.0f) > 0.81f
		&& HopperDynamics::RiseGrace(7.0f) < 0.82f, "rise grace protects the launch");
	Check(HopperDynamics::RiseGrace(std::numeric_limits<float>::quiet_NaN()) == 0.18f,
		"invalid launch speed has bounded grace");
	Check(HopperDynamics::RiseGrace(2.8f, 0.5f) > HopperDynamics::RiseGrace(2.8f, 1.0f)
			&& HopperDynamics::RiseGrace(2.8f, 0) == HopperDynamics::RiseGrace(2.8f, 1.0f),
		"lighter gravity lengthens the rise grace, an invalid scale falls back");
	HopperDynamics::TouchState touch;
	Check(!HopperDynamics::ObserveContact(touch, 1, 1.0f),
		"the first contact on the ground is not a touchdown");
	Check(!HopperDynamics::ObserveContact(touch, 2, 1.0f),
		"contacts while rolling are not touchdowns");
	Check(!HopperDynamics::ObserveContact(touch, 2, 20.0f)
			&& !HopperDynamics::ObserveContact(touch, 2, 30.0f),
		"leaving the ground is not a touchdown");
	Check(HopperDynamics::ObserveContact(touch, 3, 1.0f),
		"the first contact after leaving the ground is the touchdown");
	Check(!HopperDynamics::ObserveContact(touch, 4, 1.0f),
		"a second contact on the same landing is not another touchdown");
	Check(!HopperDynamics::ObserveContact(touch, 4, 5.0f)
			&& !HopperDynamics::ObserveContact(touch, 5, 1.0f),
		"a dribble under the lift gap does not count as leaving");
	HopperDynamics::State pumped;
	pumped.commanded = true;
	HopperDynamics::Launch(pumped);
	Check(HopperDynamics::PumpOnTouchdown(pumped, 0.1f) && pumped.flightActive
			&& pumped.cooldown == 0.1f,
		"a commanded touchdown outside the cooldown pumps the next hop");
	pumped.cooldown = 0.3f;
	Check(!HopperDynamics::PumpOnTouchdown(pumped, 0.1f) && !pumped.flightActive
			&& pumped.cooldown == 0.3f,
		"a touchdown inside the cooldown lands and leaves the body to bounce");
	pumped.cooldown = 0;
	pumped.commanded = false;
	Check(!HopperDynamics::PumpOnTouchdown(pumped, 0.1f) && !pumped.flightActive,
		"a touchdown without command lands");
	Check(HopperDynamics::TouchdownVolume(0) == 0.45f && HopperDynamics::TouchdownVolume(8.0f) == 0.9f
			&& HopperDynamics::TouchdownVolume(20.0f) == 0.9f,
		"touchdown volume follows contact speed inside the authored band");
	Check(HopperDynamics::JumpHeight(7.0f) > 2.49f
		&& HopperDynamics::JumpHeight(7.0f) < 2.50f,
		"jump height preserves configured launch speed");
	Check(HopperDynamics::JumpHeight(-1.0f) == 0,
		"invalid launch speed has no jump height");
	HopperDynamics::State motionState;
	HopperDynamics::PlanarMotion motion = HopperDynamics::AdvancePlanar(motionState,
		0, 0, 1, 0, 0, 0, 0.1f, 6, 2, 6, 5.5f, 0.78f);
	Check(motion.forward > 0.29f && motion.forward < 0.31f,
		"frame clamp bounds hopper acceleration");
	motion = HopperDynamics::AdvancePlanar(motionState,
		motion.forward, 0, 1, 0, 0, 0.4f, 0.05f, 6, 2, 6, 5.5f, 0.78f);
	Check(motion.forward > 0.59f && motion.forward < 0.61f,
		"hopper accelerates without tyre support");
	Check(motion.yawRate < 0 && motion.headingDelta > 0,
		"steering turns moving hopper");
	HopperDynamics::State pivotState;
	HopperDynamics::PlanarMotion pivot;
	for (int i = 0; i < 60; i++)
		pivot = HopperDynamics::AdvancePlanar(pivotState,
			0, 0, 0, 0, 0, 0.42f, 1.0f / 60.0f, 6, 2, 6, 5.5f, 0.78f);
	Check(pivot.yawRate < -0.6f && pivot.headingDelta > 0 && pivot.forward == 0,
		"full lock at rest turns on the spot without moving");
	for (int i = 0; i < 60; i++)
		pivot = HopperDynamics::AdvancePlanar(pivotState,
			0, 0, 0, 0, 0, -0.42f, 1.0f / 60.0f, 6, 2, 6, 5.5f, 0.78f);
	Check(pivot.yawRate > 0.6f, "opposite lock pivots the other way");
	HopperDynamics::State fadeState;
	HopperDynamics::PlanarMotion fade;
	for (int i = 0; i < 120; i++)
		fade = HopperDynamics::AdvancePlanar(fadeState,
			3.0f, 0, 1, 0, 0, 0.1f, 1.0f / 60.0f, 6, 2, 6, 5.5f, 0.78f);
	float rolling = -fade.forward / HopperDynamics::kMinimumSteeringWheelbase * std::tan(0.1f);
	Check(std::fabs(fade.yawRate - rolling) < 0.01f, "rolling speed hands the turn to steering geometry");
	HopperDynamics::State shortWheelbase;
	HopperDynamics::PlanarMotion shortTurn;
	for (int i = 0; i < 60; i++)
		shortTurn = HopperDynamics::AdvancePlanar(shortWheelbase,
			4.3f, 0, 1, 0, 0, 1, 1.0f / 60.0f, 6, 2, 6, 5.5f, 0.28f);
	Check(shortTurn.yawRate < 0 && shortTurn.yawRate >= -HopperDynamics::kMaximumYawRate,
		"pogo wheelbase cannot saturate steering beyond the rideable cap");
	HopperDynamics::State quickPivot;
	HopperDynamics::PlanarMotion quick;
	for (int i = 0; i < 60; i++)
		quick = HopperDynamics::AdvancePlanar(quickPivot,
			0, 0, 0, 0, 0, 1.0f, 1.0f / 60.0f, 6, 2, 6, 5.5f, 0.78f, 1.8f, 6.0f);
	Check(quick.yawRate < -1.79f && quick.yawRate >= -1.8f,
		"authored yaw cap turns on the spot faster than the default");
	HopperDynamics::State fastRamp;
	float ramped = HopperDynamics::AdvancePlanar(fastRamp,
		0, 0, 0, 0, 0, 0.42f, 1.0f / 60.0f, 6, 2, 6, 5.5f, 0.78f, 1.8f, 6.0f)
					   .yawRate;
	Check(ramped < -0.09f && ramped > -0.11f, "yaw acceleration sets the ramp per frame");
	HopperDynamics::State badYaw;
	Check(HopperDynamics::AdvancePlanar(badYaw,
			  0, 0, 0, 0, 0, 0.42f, 1.0f / 60.0f, 6, 2, 6, 5.5f, 0.78f,
			  std::numeric_limits<float>::quiet_NaN(), -1.0f)
				.yawRate
			< 0,
		"invalid yaw tunables fall back to the defaults");
	HopperDynamics::State pogoSteering;
	HopperDynamics::PlanarMotion pogoTurn;
	Check(HopperDynamics::SteeringScale(0.78f) == 1.0f
		&& HopperDynamics::SteeringScale(0.28f) == HopperDynamics::kMaximumSteeringScale
		&& HopperDynamics::SteeringScale(std::numeric_limits<float>::quiet_NaN()) == 1.0f,
		"physical wheelbase preserves hopper steering and tightens pogo steering");
	for (int i = 0; i < 60; i++)
		pogoTurn = HopperDynamics::AdvancePlanar(pogoSteering,
			4.3f, 0, 1, 0, 0, 5.7f * 0.0174532925f, 1.0f / 60.0f,
			4.3f, 2, 6, 5.5f, 0.28f);
	Check(pogoTurn.yawRate < -0.72f && pogoTurn.yawRate > -0.74f,
		"pogo profile lock produces a tight bounded turn");
	float coast = HopperDynamics::AdvancePlanar(motionState,
		3, 0, 0, 0, 0, 0, 0.05f, 6, 2, 6, 5.5f, 0.78f).forward;
	float braked = HopperDynamics::AdvancePlanar(motionState,
		3, 0, 0, 1, 0, 0, 0.05f, 6, 2, 6, 5.5f, 0.78f).forward;
	Check(coast > braked, "service brake stops faster than coasting");
	Check(HopperDynamics::AdvancePlanar(motionState,
		0, 0, -1, 0, 0, 0, 0.05f, 6, 2, 6, 5.5f, 0.78f).forward < 0,
		"reverse input moves backward");
	HopperDynamics::AngularMotion angular;
	Check(HopperDynamics::StabilizeAngular(0, 0, 1, 3, -4, 0.6f, angular)
		&& angular.x == 0 && angular.y == 0 && angular.z == 0.6f,
		"upright hopper rejects tilt motion and preserves steering yaw");
	Check(HopperDynamics::StabilizeAngular(0.5f, 0, 0.8660254f,
		0, 0, -0.4f, angular) && angular.y < -2.4f && angular.z == -0.4f,
		"tilted hopper commands the shortest upright rotation");
	Check(HopperDynamics::StabilizeAngular(1, 0, 0, 0, 0, 0, angular)
		&& std::fabs(angular.y) == HopperDynamics::kRightingRate,
		"hopper righting rate is bounded");
	Check(!HopperDynamics::StabilizeAngular(0, 0, 0, 0, 0, 0, angular)
		&& !HopperDynamics::StabilizeAngular(0, 0, 1,
			std::numeric_limits<float>::quiet_NaN(), 0, 0, angular),
		"invalid hopper attitude fails without a body write");
	HopperDynamics::State state;
	Check(!HopperDynamics::Advance(state, true, true, 0, 0.016f, 0.18f),
		"rest does not launch");
	Check(HopperDynamics::Advance(state, true, true, 1, 0.016f, 0.18f),
		"command edge launches");
	HopperDynamics::Launch(state);
	Check(!HopperDynamics::Advance(state, true, true, 1, 0.04f, 0.18f),
		"stale ground contact cannot relaunch an active flight");
	Check(!HopperDynamics::Advance(state, true, false, 1, 0.40f, 0.18f),
		"flight does not launch");
	HopperDynamics::Land(state);
	Check(!HopperDynamics::Advance(state, true, true, 1, 1.0f, 0.18f),
		"first landing frame waits through a hitch");
	Check(!HopperDynamics::Advance(state, true, true, 1, 0.04f, 0.18f),
		"landing waits for continuous support");
	Check(HopperDynamics::Advance(state, true, true, 1, 0.04f, 0.18f),
		"settled landing launches under held command");
	HopperDynamics::Launch(state);
	Check(!HopperDynamics::Advance(state, true, true, 1, 0.40f, 0.18f),
		"active flight cannot retry after cooldown");
	Check(!HopperDynamics::Advance(state, true, false, 1,
		std::numeric_limits<float>::quiet_NaN(), 0.18f),
		"invalid delta is bounded");
	Check(!HopperDynamics::Advance(state, false, true, 1, 1, 0.18f),
		"disabled mode resets without launch");
	Check(HopperDynamics::Advance(state, true, true, 1, 0.016f, -1),
		"negative cooldown is clamped");
	HopperDynamics::State touchdown;
	HopperDynamics::Launch(touchdown);
	Check(HopperDynamics::LaunchPending(touchdown), "a fresh launch owns its touchdown");
	HopperDynamics::ObserveCarrierState(touchdown, true, false);
	Check(!HopperDynamics::LaunchPending(touchdown), "leaving the ground frees the next touchdown");
	HopperDynamics::State hop;
	HopperDynamics::Locomotion kick;
	kick.kick = true;
	HopperDynamics::PlanarMotion thrown = HopperDynamics::AdvancePlanar(hop, 0, 1.0f, 1.0f, 0, 0, 0,
		1.0f / 60.0f, 6.0f, 2.0f, 6.0f, 5.5f, 0.78f, 1.8f, 6.0f, &kick);
	Check(std::fabs(thrown.forward - 3.6f) < 1e-4f, "a kick throws the body towards the commanded speed");
	Check(std::fabs(thrown.left - 0.4f) < 1e-4f, "a kick realigns most of the sideways drift");
	Check(std::fabs(hop.kickDeltaV - 3.6f) < 1e-4f, "the kick records its delta for the rider");
	HopperDynamics::Locomotion air;
	HopperDynamics::PlanarMotion coasting = HopperDynamics::AdvancePlanar(hop, 3.6f, 0.4f, 0, 0, 0, 0,
		1.0f / 60.0f, 6.0f, 2.0f, 6.0f, 5.5f, 0.78f, 1.8f, 6.0f, &air);
	Check(coasting.forward == 3.6f && coasting.left == 0.4f, "flight keeps its velocity with the throttle released");
	HopperDynamics::Locomotion ground;
	ground.contact = true;
	HopperDynamics::PlanarMotion contact = HopperDynamics::AdvancePlanar(hop, 3.6f, 0, 1.0f, 0, 0, 0,
		0.04f, 6.0f, 2.0f, 6.0f, 5.5f, 0.78f, 1.8f, 6.0f, &ground);
	Check(std::fabs(contact.forward - 2.6f) < 1e-4f, "contact bleeds speed at the ground friction");
	HopperDynamics::Locomotion landing;
	landing.touchdown = true;
	HopperDynamics::PlanarMotion touched = HopperDynamics::AdvancePlanar(hop, 6.0f, 0, 0, 0, 0, 0,
		1.0f / 60.0f, 6.0f, 2.0f, 6.0f, 5.5f, 0.78f, 1.8f, 6.0f, &landing);
	Check(touched.forward < 6.0f * 0.65f + 1e-4f && touched.forward > 6.0f * 0.65f - 0.5f,
		"a touchdown without a pump grips away a share of the speed");
	HopperDynamics::Locomotion reverse;
	reverse.kick = true;
	HopperDynamics::PlanarMotion back = HopperDynamics::AdvancePlanar(hop, 0, 0, -1.0f, 0, 0, 0,
		1.0f / 60.0f, 6.0f, 2.0f, 6.0f, 5.5f, 0.78f, 1.8f, 6.0f, &reverse);
	Check(std::fabs(back.forward + 1.2f) < 1e-4f, "a reverse kick throws the body backwards");
	HopperDynamics::State flagged;
	HopperDynamics::Launch(flagged);
	Check(flagged.kick, "a launch flags the kick");
	HopperDynamics::PumpOnTouchdown(flagged, 0.1f);
	Check(flagged.touchdown, "a touchdown flags the grip");
	Check(HopperDynamics::LowExitHeight(true, 41.2f)
			&& HopperDynamics::LowExitHeight(true, 199.9f)
			&& !HopperDynamics::LowExitHeight(true, 200.0f)
			&& !HopperDynamics::LowExitHeight(false, 20.0f)
			&& !HopperDynamics::LowExitHeight(true, std::numeric_limits<float>::quiet_NaN()),
		"low exit height keeps routine hops out of freefall while preserving genuine drops");
	Check(!HopperDynamics::NeedsExitSettle(false, false, false, false, true, 4.6f, true),
		"still hopper resting on flat ground stays parked in place");
	Check(!HopperDynamics::NeedsExitSettle(false, false, false, false, true, 0.0f, true),
		"still hopper resting on a slope stays parked in place");
	Check(HopperDynamics::NeedsExitSettle(true, false, false, false, true, 30.3f, false),
		"hopper exited mid-hop after false landing commits to dynamic settle");
	Check(HopperDynamics::NeedsExitSettle(false, false, false, false, true, 15.0f, true),
		"stationary hopper floating above ground gap settles under physics");
	Check(HopperDynamics::NeedsExitSettle(false, false, false, false, false, 0.0f, true),
		"hopper without ground evidence settles under physics");
	Check(HopperDynamics::NeedsExitSettle(false, false, false, false, true, 4.6f, false),
		"moving hopper on ground finishes settling under physics");
	Check(HopperDynamics::NeedsExitSettle(false, false, false, true, true, 4.6f, true),
		"hopper with pending launch settles under physics");
	Check(HopperDynamics::NeedsExitSettle(false, false, false, false, true,
			  std::numeric_limits<float>::quiet_NaN(), true),
		"nonfinite ground gap fails safe to dynamic settle");
	std::printf("hopper dynamics %s\n", failures ? "failed" : "passed");
	return failures ? 1 : 0;
}
