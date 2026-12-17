#include "../drivables/LivingMount.h"
#include "../drivables/HorseStamina.h"

#include <cstdio>
#include <initializer_list>
#include <limits>

static int failures = 0;

static bool Near(float a, float b, float tolerance = 0.001f)
{
	return std::fabs(a - b) <= tolerance;
}

static void Check(bool pass, const char* name)
{
	std::printf("%s %s\n", pass ? "PASS" : "FAIL", name);
	if (!pass) failures++;
}

//the stick angle before the trigger became speed only, kept to pin the keyboard
static float AnalogueViewSteer(float viewYaw, float heading, float forward, float keySteer, float coneDegrees)
{
	if (!std::isfinite(viewYaw) || !std::isfinite(heading)) return 0;
	float f = std::isfinite(forward) ? LivingMount::Clamp(forward, 0, 1) : 0;
	float k = std::isfinite(keySteer) ? LivingMount::Clamp(keySteer, -1, 1) : 0;
	if (f < 0.05f && std::fabs(k) < 0.05f) return 0;
	float cone = std::isfinite(coneDegrees) && coneDegrees > 1.0f ? coneDegrees : 25.0f;
	float error = LivingMount::WrapAngle(viewYaw + std::atan2(k, f) - heading);
	return LivingMount::Clamp(error / (cone * 0.01745329251994329577f), -1, 1);
}

int main()
{
	LivingMount::Params params = {
		708.75f, 91.875f, 183.75f, 45.0f, 216.7685f, 140.0f,
		708.75f, 420.0f, 336.0f, 260.0f, 84.375f
	};
	LivingMount::State state = { 0, 0, false, false };
	LivingMount::Input forward = { 1, 0, 0, 0, false };
	LivingMount::Output out = LivingMount::Step(state, params, forward, 91.875f, 0.5f);
	Check(Near(state.speed, 91.875f) && Near(out.worldX, 0)
		&& Near(out.worldY, 91.875f), "forward starts at the authored walk speed");
	Check(out.animationGroup == LivingMount::kForwardGroup && Near(out.animationFrequency, 1.0f),
		"forward gait matches authored clip rate");
	out = LivingMount::Step(state, params, forward, 91.875f, 1.0f);
	Check(Near(state.speed, 216.7685f)
		&& out.animationGroup == LivingMount::kFastForwardGroup
		&& Near(out.animationFrequency, 1.0f),
		"full speed selects the authored trot gait");
	state = { 140.0f, 0, false, false };
	out = LivingMount::Step(state, params, forward, 91.875f, 0);
	Check(state.running && out.animationGroup == LivingMount::kFastForwardGroup,
		"run threshold enters the trot gait");
	state.speed = 125.0f;
	out = LivingMount::Step(state, params, forward, 91.875f, 0);
	Check(state.running && out.animationGroup == LivingMount::kFastForwardGroup,
		"trot gait holds inside the hysteresis band");
	state.speed = 122.0f;
	out = LivingMount::Step(state, params, forward, 91.875f, 0);
	Check(!state.running && out.animationGroup == LivingMount::kForwardGroup,
		"trot gait returns to walk below its exit threshold");
	LivingMount::Params noRun = {
		216.7685f, 30.0f, 183.75f, 45.0f, 216.7685f, 0, 0, 0
	};
	state = { 216.7685f, 0, true, false };
	out = LivingMount::Step(state, noRun, forward, 91.875f, 0);
	Check(!state.running && out.animationGroup == LivingMount::kForwardGroup,
		"incomplete run configuration keeps the walk gait");
	Check(Near(LivingMount::FollowYaw(0.5f, 0.25f, 0.75f), 1.0f),
		"camera retains freelook while following mount yaw");
	Check(Near(LivingMount::FollowYaw(0.5f, 3.13f, -3.13f), 0.523185f),
		"camera follows mount yaw across the angle seam");
	float visualYaw = LivingMount::VisualYaw(0.67f, -90.0f);
	Check(Near(std::cos(visualYaw), std::sin(0.67f))
		&& Near(-std::sin(visualYaw), std::cos(0.67f)),
		"x-forward horse visual aligns to movement heading");

	LivingMount::Input right = { 1, 0, 0, 1, false };
	out = LivingMount::Step(state, params, right, 91.875f, 0.2f);
	Check(state.heading > 0 && out.worldX > 0 && out.worldY > 0,
		"right steer rotates world velocity");
	//the curve clips follow the built yaw rate, so a zero-time step seeds it
	LivingMount::State walkCurve = { 100.0f, 0, false, false, false, -params.turnRateDegrees };
	LivingMount::Input left = { 1, 0, 0, -1, false };
	out = LivingMount::Step(walkCurve, params, left, 91.875f, 0);
	Check(out.animationGroup == LivingMount::kLeftGroup
		&& out.animationGroup != LivingMount::kTurnLeftGroup,
		"forward-left uses the authored walk curve rather than the pivot clip");
	walkCurve = { 100.0f, 0, false, false, false, params.turnRateDegrees };
	out = LivingMount::Step(walkCurve, params, right, 91.875f, 0);
	Check(out.animationGroup == LivingMount::kRightGroup
		&& out.animationGroup != LivingMount::kTurnRightGroup,
		"forward-right uses the authored walk curve rather than the pivot clip");
	LivingMount::State trotCurve = { 180.0f, 0, true, false, false, -params.turnRateDegrees };
	out = LivingMount::Step(trotCurve, params, left, 91.875f, 0);
	Check(out.animationGroup == LivingMount::kFastLeftGroup,
		"forward-left at a trot uses the paired fast curve");
	trotCurve = { 180.0f, 0, true, false, false, params.turnRateDegrees };
	out = LivingMount::Step(trotCurve, params, right, 91.875f, 0);
	Check(out.animationGroup == LivingMount::kFastRightGroup,
		"forward-right at a trot uses the paired fast curve");

	LivingMount::State normalTop = { 0, 0, false, false };
	out = LivingMount::Step(normalTop, params, forward, 91.875f, 10.0f);
	Check(Near(normalTop.speed, 216.7685f)
		&& out.animationGroup == LivingMount::kFastForwardGroup,
		"forward without sprint caps at the authored trot speed");
	LivingMount::Input catchup = forward;
	catchup.cap = 686.0f;
	LivingMount::State catchupTop = { 0, 0, false, false };
	out = LivingMount::Step(catchupTop, params, catchup, 91.875f, 10.0f);
	Check(Near(catchupTop.speed, 686.0f),
		"an explicit catch-up cap reaches formation speed without a sprint request");
	LivingMount::Input sprint = { 1, 0, 0, 0, true };
	LivingMount::State sprintTop = { 0, 0, false, false };
	out = LivingMount::Step(sprintTop, params, sprint, 91.875f, 10.0f);
	Check(Near(sprintTop.speed, 708.75f) && sprintTop.sprinting
		&& out.animationGroup == LivingMount::kFastBackwardGroup
		&& Near(out.animationFrequency, 1.0f),
		"sprint raises the speed target and uses the sprint alias group");
	LivingMount::State canterBand = { 260.0f, 0, true, false, false };
	out = LivingMount::Step(canterBand, params, sprint, 91.875f, 0);
	Check(canterBand.cantering && !canterBand.sprinting
		&& out.animationGroup == LivingMount::kDodgeForwardGroup
		&& Near(out.animationFrequency, 260.0f / 336.0f),
		"canter threshold enters the canter alias at the authored canter rate");
	canterBand.yawRate = params.turnRateDegrees;
	out = LivingMount::Step(canterBand, params, right, 91.875f, 0);
	Check(out.animationGroup == LivingMount::kJumpLoopRightGroup,
		"canter steering right selects the canter right alias");
	canterBand.yawRate = -params.turnRateDegrees;
	out = LivingMount::Step(canterBand, params, left, 91.875f, 0);
	Check(out.animationGroup == LivingMount::kJumpLoopLeftGroup,
		"canter steering left selects the canter left alias");
	canterBand.yawRate = 0;
	canterBand.speed = 230.0f;
	out = LivingMount::Step(canterBand, params, forward, 91.875f, 0);
	Check(canterBand.cantering
		&& out.animationGroup == LivingMount::kDodgeForwardGroup,
		"canter gait holds inside its hysteresis band");
	canterBand.speed = 226.0f;
	out = LivingMount::Step(canterBand, params, forward, 91.875f, 0);
	Check(!canterBand.cantering
		&& out.animationGroup == LivingMount::kFastForwardGroup,
		"canter gait returns to trot below its exit threshold");
	LivingMount::State sprintBand = { 420.0f, 0, true, false, true };
	out = LivingMount::Step(sprintBand, params, sprint, 91.875f, 0);
	Check(sprintBand.sprinting
		&& out.animationGroup == LivingMount::kFastBackwardGroup,
		"sprint threshold enters the sprint gait");
	sprintBand.speed = 380.0f;
	out = LivingMount::Step(sprintBand, params, sprint, 91.875f, 0);
	Check(sprintBand.sprinting
		&& out.animationGroup == LivingMount::kFastBackwardGroup,
		"sprint gait holds inside the hysteresis band");
	sprintBand.speed = 360.0f;
	out = LivingMount::Step(sprintBand, params, sprint, 91.875f, 0);
	Check(!sprintBand.sprinting && sprintBand.cantering
		&& out.animationGroup == LivingMount::kDodgeForwardGroup,
		"sprint gait returns to canter below its exit threshold");
	LivingMount::State coasting = { 400.0f, 0.3f, true, false, true };
	LivingMount::Input coast = { 0, 0, 0, 0, false, true };
	out = LivingMount::Step(coasting, params, coast, 91.875f, 0.5f);
	Check(Near(coasting.speed, 400.0f) && coasting.cantering
		&& out.animationGroup == LivingMount::kDodgeForwardGroup
		&& Near(out.worldX, std::sin(0.3f) * 400.0f)
		&& Near(out.worldY, std::cos(0.3f) * 400.0f),
		"a coasting pair keeps its takeoff speed and gait");
	LivingMount::State sprintCurve = { 400.0f, 0, true, true, false, params.turnRateDegrees };
	LivingMount::Input sprintRight = { 1, 0, 0, 1, true };
	out = LivingMount::Step(sprintCurve, params, sprintRight, 91.875f, 0);
	Check(out.animationGroup == LivingMount::kDodgeRightGroup
		&& Near(out.animationFrequency, 400.0f / 708.75f),
		"sprint steering right selects the sprint right alias at the sprint rate");
	LivingMount::Input sprintLeft = { 1, 0, 0, -1, true };
	sprintCurve.yawRate = -params.turnRateDegrees;
	out = LivingMount::Step(sprintCurve, params, sprintLeft, 91.875f, 0);
	Check(out.animationGroup == LivingMount::kDodgeLeftGroup,
		"sprint steering left selects the sprint left alias");
	LivingMount::Input sprintStraight = { 1, 0, 0, 0, true };
	sprintCurve.yawRate = 0;
	out = LivingMount::Step(sprintCurve, params, sprintStraight, 91.875f, 0);
	Check(out.animationGroup == LivingMount::kFastBackwardGroup,
		"straight sprint keeps the sprint alias");
	LivingMount::FastHoofState sprintHooves;
	unsigned sprintHits = 0;
	for (int i = 0; i < 16; i++)
		sprintHits += LivingMount::StepFastHooves(sprintHooves,
			LivingMount::kFastBackwardGroup, 1.0f, true, 1.0f / 30.0f);
	Check(sprintHits == 4, "the direct sprint cadence emits four hoof contacts per cycle");
	float sprintPhase = sprintHooves.phase;
	LivingMount::StepFastHooves(sprintHooves,
		LivingMount::kDodgeLeftGroup, 1.0f, true, 1.0f / 60.0f);
	Check(sprintHooves.phase > sprintPhase && sprintHooves.gait == 2,
		"steering within a sprint keeps the hoof cadence continuous");
	LivingMount::StepFastHooves(sprintHooves,
		LivingMount::kForwardGroup, 1.0f, true, 1.0f / 60.0f);
	Check(!sprintHooves.active && Near(sprintHooves.phase, 0),
		"leaving the fast gaits resets the direct hoof cadence");
	const unsigned canterGroups[] = { LivingMount::kDodgeForwardGroup,
		LivingMount::kJumpLoopLeftGroup, LivingMount::kJumpLoopRightGroup };
	for (unsigned group : canterGroups) {
		LivingMount::FastHoofState hooves;
		unsigned hits = 0;
		for (unsigned i = 0; i < 40; ++i)
			hits += LivingMount::StepFastHooves(hooves, group, 0.5f, true, 1.0f / 30.0f);
		Check(hits == 3, "each canter direction emits its three authored beats at half speed");
		float phase = hooves.phase;
		LivingMount::StepFastHooves(hooves, LivingMount::kJumpLoopRightGroup,
			1.0f, true, 0.01f);
		Check(Near(hooves.phase, std::fmod(phase + 0.01f, LivingMount::kCanterHoofCycleSeconds)),
			"canter steering preserves the cadence across direction changes");
		Check(LivingMount::StepFastHooves(hooves, group, 1.0f, false, 0.2f) == 0
			&& !hooves.active, "airborne and action-locked canters reset without footsteps");
		Check(LivingMount::StepFastHooves(hooves, group, 1.0f, true, 0.1f) == 0,
			"canter resumes before its first authored contact instead of replaying a backlog");
		Check(LivingMount::StepFastHooves(hooves, group, 1.0f, true, 10.0f) <= 3,
			"a canter hitch cannot replay more than one cycle");
		Check(LivingMount::StepFastHooves(hooves, group, 0.0f, true, 0.2f) == 0
			&& !hooves.active, "zero-frequency canter produces no footsteps");
	}

	LivingMount::Input stop = { 0, 0, 0, 0, false };
	LivingMount::Step(state, params, stop, 91.875f, 2.0f);
	out = LivingMount::Step(state, params, stop, 91.875f, 0.1f);
	Check(Near(state.speed, 0) && out.animationGroup == LivingMount::kIdleGroup
		&& Near(out.animationFrequency, 1.0f), "release settles into live idle");
	LivingMount::Input stationaryLeft = { 0, 0, 0, -1, false };
	float headingBeforeTurn = state.heading;
	out = LivingMount::Step(state, params, stationaryLeft, 91.875f, 0.2f);
	float pivotStep = 84.375f * 0.01745329251994329577f * 0.2f;
	Check(state.heading < headingBeforeTurn && state.heading > headingBeforeTurn - pivotStep
		&& out.pivot < 0 && out.pivot > -1.0f,
		"a stationary pivot builds instead of snapping to the authored rate");
	for (int i = 0; i < 4; i++) LivingMount::Step(state, params, stationaryLeft, 91.875f, 0.2f);
	headingBeforeTurn = state.heading;
	out = LivingMount::Step(state, params, stationaryLeft, 91.875f, 0.2f);
	Check(Near(state.heading, headingBeforeTurn - pivotStep)
		&& Near(state.speed, 0)
		&& out.animationGroup == LivingMount::kIdleGroup
		&& Near(out.pivot, -1.0f) && Near(out.animationFrequency, 1.0f),
		"a held stationary left settles at the authored pivot rate over the idle gait");
	LivingMount::Input stationaryRight = { 0, 0, 0, 0.5f, false };
	for (int i = 0; i < 5; i++) LivingMount::Step(state, params, stationaryRight, 91.875f, 0.2f);
	headingBeforeTurn = state.heading;
	out = LivingMount::Step(state, params, stationaryRight, 91.875f, 0.2f);
	Check(Near(state.heading, headingBeforeTurn + pivotStep * 0.5f)
		&& out.animationGroup == LivingMount::kIdleGroup
		&& Near(out.pivot, 0.5f),
		"analogue stationary turn settles at its share of the pivot rate");
	LivingMount::Input rolling = { 1, 0, 0, -1, false };
	LivingMount::State moving = { 100.0f, 0, false, false, false, -params.turnRateDegrees };
	out = LivingMount::Step(moving, params, rolling, 91.875f, 0);
	Check(Near(out.pivot, 0) && out.animationGroup == LivingMount::kLeftGroup,
		"a moving curve reports no pivot");
	LivingMount::Input turnDeadzone = { 0, 0, 0, 0.05f, false };
	out = LivingMount::Step(state, params, turnDeadzone, 91.875f, 0.2f);
	Check(out.animationGroup == LivingMount::kIdleGroup && out.pivot > 0 && out.pivot < 0.5f,
		"turn deadzone lets the pivot fade instead of cutting it");
	for (int i = 0; i < 3; i++) out = LivingMount::Step(state, params, turnDeadzone, 91.875f, 0.2f);
	Check(out.animationGroup == LivingMount::kIdleGroup && Near(out.pivot, 0),
		"turn deadzone releases to idle once the pivot has faded");

	LivingMount::State reverseState = { 20.0f, 0, false, false };
	LivingMount::Input reverse = { 0, 1, 0, 0, false };
	LivingMount::Step(reverseState, params, reverse, 91.875f, 0.05f);
	Check(reverseState.speed >= 0, "direction change brakes before reversing");
	LivingMount::Step(reverseState, params, reverse, 91.875f, 0.5f);
	out = LivingMount::Step(reverseState, params, reverse, 91.875f, 0.2f);
	Check(reverseState.speed < 0 && out.animationGroup == LivingMount::kBackwardGroup,
		"reverse selects the creature backward group");
	out = LivingMount::Step(reverseState, params, reverse, 91.875f, 1.0f);
	Check(Near(reverseState.speed, -91.875f)
		&& out.animationGroup == LivingMount::kBackwardGroup
		&& Near(out.animationFrequency, 1.0f),
		"full reverse matches the authored backward gait rate");

	float infinity = std::numeric_limits<float>::infinity();
	float nan = std::numeric_limits<float>::quiet_NaN();
	LivingMount::State corrupt = { nan, infinity, true, true };
	LivingMount::Params corruptParams = {
		infinity, nan, infinity, nan, nan, infinity, infinity, nan
	};
	LivingMount::Input corruptInput = { nan, infinity, nan, infinity, true };
	out = LivingMount::Step(corrupt, corruptParams, corruptInput, nan, infinity);
	Check(Near(corrupt.speed, 0) && Near(corrupt.heading, 0)
		&& !corrupt.running && !corrupt.sprinting
		&& Near(out.worldX, 0) && Near(out.worldY, 0)
		&& Near(out.animationFrequency, 1.0f),
		"non-finite input fails to a stationary finite mount");

	LivingMount::JumpState jump = {};
	LivingMount::JumpOutput jumpOut = LivingMount::StepJump(
		jump, true, true, false, 0.016f);
	Check(jumpOut.request && jumpOut.present && !jumpOut.finished && jump.active,
		"space edge requests a grounded native jump");
	jumpOut = LivingMount::StepJump(jump, true, false, true, 0.1f);
	Check(!jumpOut.request && jumpOut.present && jump.sawAirborne,
		"held space does not repeat while airborne");
	jumpOut = LivingMount::StepJump(jump, true, true, false, 0.1f);
	Check(!jumpOut.finished && jumpOut.present && jump.active,
		"a ground touch inside the launch window keeps the takeoff");
	jumpOut = LivingMount::StepJump(jump, true, true, false, 1.2f);
	Check(jumpOut.finished && !jumpOut.present && !jump.active,
		"authored recovery returns to locomotion");
	LivingMount::JumpState touchdown = {};
	LivingMount::StepJump(touchdown, true, true, false, 0.016f);
	LivingMount::StepJump(touchdown, true, false, true, 0.5f);
	jumpOut = LivingMount::StepJump(touchdown, true, true, false, 0.016f);
	Check(jumpOut.finished && !jumpOut.present && !touchdown.active,
		"touchdown ends the jump before the takeoff clip runs out");
	jumpOut = LivingMount::StepJump(jump, true, true, false, 1.0f);
	Check(!jumpOut.request && !jumpOut.present,
		"held space cannot retrigger after landing");
	LivingMount::StepJump(jump, false, true, false, 0.016f);
	jumpOut = LivingMount::StepJump(jump, true, true, false, 0.016f);
	Check(jumpOut.request, "space release rearms the next jump");
	LivingMount::JumpState failedJump = {};
	LivingMount::StepJump(failedJump, true, true, false, 0.016f);
	jumpOut = LivingMount::StepJump(failedJump, true, true, false, 0.4f);
	Check(jumpOut.finished && !jumpOut.present && !failedJump.active,
		"failed controller launch releases the jump pose and queue");
	LivingMount::JumpState missingController = { true, true, false, 0 };
	jumpOut = LivingMount::StepJump(missingController,
		true, false, false, LivingMount::kJumpStateTimeoutSeconds + 0.01f);
	Check(jumpOut.finished && !jumpOut.present && !missingController.active,
		"missing controller state cannot latch the jump pose");

	LivingMount::JumpState buffered = {};
	jumpOut = LivingMount::StepJump(buffered, true, false, true, 0.016f, true);
	Check(!jumpOut.request, "buffer never launches an airborne horse");
	jumpOut = LivingMount::StepJump(buffered, false, true, false, 0.1f, true);
	Check(jumpOut.request && buffered.buffered == 0,
		"tap released before landing still launches inside 150ms");
	jumpOut = LivingMount::StepJump(buffered, false, false, true, 0.016f, true);
	Check(!jumpOut.request, "accepted buffered press is consumed once");
	LivingMount::JumpState expired = {};
	LivingMount::StepJump(expired, true, false, true, 0.016f, true);
	jumpOut = LivingMount::StepJump(expired, true, true, false, 0.151f, true);
	Check(!jumpOut.request && expired.buffered == 0,
		"held press older than 150ms expires before grounding");
	jumpOut = LivingMount::StepJump(expired, true, true, false, 0.016f, true);
	Check(!jumpOut.request, "holding an expired press does not refill the buffer");
	LivingMount::JumpState recovering = {};
	LivingMount::StepJump(recovering, true, false, false, 0.016f, true);
	jumpOut = LivingMount::StepJump(recovering, false, false, false, 0.08f, true);
	Check(!jumpOut.request, "buffer respects an action or recovery lock");
	jumpOut = LivingMount::StepJump(recovering, false, true, false, 0.04f, true);
	Check(jumpOut.request, "buffer launches when recovery clears inside the window");
	LivingMount::JumpState poseRecovery = { false, true, true, 1.3f };
	jumpOut = LivingMount::StepJump(poseRecovery, true, true, false, 0.02f, true);
	Check(jumpOut.finished && !jumpOut.request, "a press on the touchdown frame buffers instead of launching");
	jumpOut = LivingMount::StepJump(poseRecovery, false, true, false, 0.02f, true);
	Check(jumpOut.request, "buffer survives completion of an unpaired recovery pose");
	LivingMount::JumpState plannerPress = {};
	LivingMount::StepJump(plannerPress, true, false, true, 0.016f);
	jumpOut = LivingMount::StepJump(plannerPress, false, true, false, 0.02f);
	Check(!jumpOut.request, "race planner inputs retain immediate edge semantics");
	LivingMount::JumpState invalidBuffer = {};
	invalidBuffer.buffered = nan;
	jumpOut = LivingMount::StepJump(invalidBuffer, false, true, false, 0.016f, true);
	Check(!jumpOut.request && invalidBuffer.buffered == 0,
		"invalid buffered time cannot request a jump");
	Check(!LivingMount::MeaningfulAir(true, false, false, false),
		"a minor uncommanded terrain separation does not arm landing presentation");
	Check(!LivingMount::WantsFallLoop(true, false, false),
		"air time alone cannot turn a minor drop into a fall animation");
	Check(LivingMount::MeaningfulAir(true, false, true, false)
		&& !LivingMount::WantsFallLoop(true, false, false),
		"a requested jump arms landing without skipping its takeoff clip");
	Check(!LivingMount::WantsFallLoop(true, false, false),
		"a requested jump needs measured fall evidence after its takeoff clip ends");
	Check(LivingMount::MeaningfulAir(true, true, false, false)
		&& LivingMount::WantsFallLoop(true, true, false),
		"a measured large fall owns airborne and landing presentation");
	Check(!LivingMount::WantsFallLoop(true, true, true),
		"a paired jump keeps its authored airborne action");

	//steering builds, fades, widens at speed and bends the clip with the turn the
	//horse is actually making. coast holds the speed so the gait band stays put
	LivingMount::Params turning = params;
	turning.turnRateDegrees = 90.0f;
	turning.turnAttackSeconds = 0.8f;
	turning.turnReleaseSeconds = 0.5f;
	turning.gallopTurnScale = 0.5f;
	const float walkRate = 90.0f * (1.0f - 0.5f * (100.0f / 708.75f));
	const float attackStep = walkRate * 0.1f / 0.8f;
	const float releaseStep = walkRate * 0.1f / 0.5f;
	LivingMount::State walking = { 100.0f, 0, false, false, false, 0, 0 };
	LivingMount::Input steerRight = { 0, 0, 0, 1, false, true };
	out = LivingMount::Step(walking, turning, steerRight, 91.875f, 0.1f);
	Check(Near(walking.yawRate, attackStep, 0.01f) && walking.heading > 0
		&& walking.heading < 90.0f * 0.0174533f * 0.1f,
		"a steer key builds the yaw rate over the attack time instead of snapping");
	Check(out.animationGroup == LivingMount::kForwardGroup,
		"a full steer keeps the straight clip until the turn has built");
	for (int i = 0; i < 3; i++) out = LivingMount::Step(walking, turning, steerRight, 91.875f, 0.1f);
	Check(out.animationGroup == LivingMount::kForwardGroup,
		"half the turn rate built is still inside the enter band");
	out = LivingMount::Step(walking, turning, steerRight, 91.875f, 0.1f);
	Check(out.animationGroup == LivingMount::kRightGroup,
		"the curve clip arrives as the yaw rate passes the enter band");
	for (int i = 0; i < 5; i++) LivingMount::Step(walking, turning, steerRight, 91.875f, 0.1f);
	Check(Near(walking.yawRate, walkRate, 0.01f), "held steer settles at the walk-pace turn rate");
	LivingMount::Input straight = { 0, 0, 0, 0, false, true };
	LivingMount::Step(walking, turning, straight, 91.875f, 0.1f);
	Check(Near(walking.yawRate, walkRate - releaseStep, 0.01f),
		"released steer lets the yaw rate fade over the release time");
	for (int i = 0; i < 4; i++) LivingMount::Step(walking, turning, straight, 91.875f, 0.1f);
	Check(Near(walking.yawRate, 0, 0.001f), "the yaw rate settles to zero after release");
	LivingMount::State galloping = { 708.75f, 0, true, true, false, 0, 0 };
	LivingMount::Input gallopRight = { 0, 0, 0, 1, true, true };
	for (int i = 0; i < 4; i++) LivingMount::Step(galloping, turning, gallopRight, 91.875f, 0.1f);
	Check(Near(galloping.yawRate, 45.0f * 0.5f, 0.01f),
		"a gallop takes the same seconds as a walk to build half its turn");
	for (int i = 0; i < 6; i++) LivingMount::Step(galloping, turning, gallopRight, 91.875f, 0.1f);
	Check(Near(galloping.yawRate, 45.0f, 0.01f),
		"a gallop turns at the gallop scale of the walk rate");
	LivingMount::State reversing = { 100.0f, 0, false, false, false, walkRate, 1 };
	LivingMount::Input steerLeft = { 0, 0, 0, -1, false, true };
	int rightFrames = 0, straightFrames = 0, leftFrame = 0, settled = 0;
	float previousRate = reversing.yawRate;
	bool ordered = true, gentle = true;
	for (int i = 1; i <= 30; i++) {
		out = LivingMount::Step(reversing, turning, steerLeft, 91.875f, 0.05f);
		if (std::fabs(reversing.yawRate - previousRate) > walkRate * 0.05f / 0.25f + 0.01f)
			gentle = false;
		previousRate = reversing.yawRate;
		if (out.animationGroup == LivingMount::kRightGroup) {
			if (straightFrames || leftFrame) ordered = false;
			rightFrames++;
		}
		else if (out.animationGroup == LivingMount::kForwardGroup) {
			if (leftFrame) ordered = false;
			straightFrames++;
		}
		else if (out.animationGroup == LivingMount::kLeftGroup) {
			if (!leftFrame) leftFrame = i;
		}
		else ordered = false;
		if (!settled && Near(reversing.yawRate, -walkRate, 0.01f)) settled = i;
	}
	Check(rightFrames >= 1 && straightFrames >= 2 && leftFrame > 0 && ordered,
		"a full reversal plays right, straight, then left as the yaw rate swings through zero");
	Check(gentle, "no frame of the reversal moves the yaw rate faster than the counter-steer slew");
	Check(settled > 0 && settled * 0.05f >= 0.9f && settled * 0.05f <= 0.8f + 0.25f + 0.06f,
		"the reversal takes the counter-steer release and attack times together, not a snap");
	LivingMount::State nudge = { 100.0f, 0, false, false, false, 0, 0 };
	LivingMount::Input slight = { 0, 0, 0, 0.45f, false, true };
	for (int i = 0; i < 10; i++) out = LivingMount::Step(nudge, turning, slight, 91.875f, 0.1f);
	Check(out.animationGroup == LivingMount::kForwardGroup && nudge.yawRate > 0,
		"a held steer inside the enter band turns the heading without the curve clip");
	LivingMount::Input firm = { 0, 0, 0, 0.6f, false, true };
	for (int i = 0; i < 2; i++) out = LivingMount::Step(nudge, turning, firm, 91.875f, 0.1f);
	Check(out.animationGroup == LivingMount::kRightGroup, "a firm steer enters the curve clip");
	LivingMount::Input easing = { 0, 0, 0, 0.35f, false, true };
	for (int i = 0; i < 4; i++) out = LivingMount::Step(nudge, turning, easing, 91.875f, 0.1f);
	Check(out.animationGroup == LivingMount::kRightGroup,
		"easing back inside the enter band keeps the curve clip");
	LivingMount::Input centre = { 0, 0, 0, 0.25f, false, true };
	out = LivingMount::Step(nudge, turning, centre, 91.875f, 0.1f);
	Check(out.animationGroup == LivingMount::kForwardGroup,
		"steer near centre releases the curve clip");
	Check(Near(out.turnDeadZone, LivingMount::kDefaultTurnClipExit),
		"unset clip shares fall back to the defaults and report the exit as the dead zone");
	//view steering at the shipped 35 degree cone: the neck bends past 17.5 degrees
	//of look and straightens below 10.5, the turn itself is untouched
	const float lookDeg = 0.0174533f;
	auto lookBends = [&](LivingMount::State& horse, float lookDegrees, int frames) {
		float steerCommand = LivingMount::ViewSteer(lookDegrees * lookDeg, 0, 1, 0, 35.0f);
		LivingMount::Input look = { 0, 0, 0, steerCommand, false, true };
		for (int i = 0; i < frames; i++) out = LivingMount::Step(horse, turning, look, 91.875f, 0.05f);
		return out.animationGroup == LivingMount::kRightGroup;
	};
	LivingMount::State glance = { 100.0f, 0, false, false, false, 0, 0 };
	Check(!lookBends(glance, 17.0f, 60), "a held 17 degree look turns without bending the neck");
	Check(lookBends(glance, 18.0f, 60), "an 18 degree look bends into the curve clip");
	Check(lookBends(glance, 11.0f, 60), "easing the look to 11 degrees keeps the bend");
	Check(!lookBends(glance, 10.0f, 60), "a 10 degree look straightens the neck");
	LivingMount::Params legacyBands = turning;
	legacyBands.turnClipEnter = 0.3f;
	legacyBands.turnClipExit = 0.15f;
	LivingMount::Params shippedBands = turning;
	shippedBands.turnClipEnter = 0.5f;
	shippedBands.turnClipExit = 0.3f;
	LivingMount::State circleOld = { 100.0f, 0, false, false, false, 0, 0 };
	LivingMount::State circleNew = circleOld;
	bool sameCircle = true;
	for (int i = 0; i < 200; i++) {
		float steerCommand = std::sin(i * 0.07f) * 0.9f;
		LivingMount::Input weave = { 0, 0, 0, steerCommand, false, true };
		LivingMount::Step(circleOld, legacyBands, weave, 91.875f, 1.0f / 60.0f);
		LivingMount::Step(circleNew, shippedBands, weave, 91.875f, 1.0f / 60.0f);
		if (circleOld.yawRate != circleNew.yawRate || circleOld.heading != circleNew.heading)
			sameCircle = false;
	}
	Check(sameCircle, "the clip bands change the presented clip only, the yaw and heading match");
	LivingMount::Params tuned = turning;
	tuned.turnClipEnter = 0.7f;
	tuned.turnClipExit = 0.9f;
	LivingMount::State tunedState = { 100.0f, 0, false, false, false, 0, 0 };
	out = LivingMount::Step(tunedState, tuned, firm, 91.875f, 0.1f);
	Check(Near(out.turnDeadZone, 0.7f), "an exit above the enter share is held to the enter share");
	tuned.turnClipExit = std::numeric_limits<float>::quiet_NaN();
	out = LivingMount::Step(tunedState, tuned, firm, 91.875f, 0.1f);
	Check(Near(out.turnDeadZone, 0.3f), "a corrupt exit share falls back to the default");
	LivingMount::State pivotFrom = { 0, 0, false, false, false, 60.0f, 1 };
	LivingMount::Input pivotLeft = { 0, 0, 0, -1, false, false };
	LivingMount::Step(pivotFrom, turning, pivotLeft, 91.875f, 0.1f);
	Check(pivotFrom.yawRate < 60.0f && pivotFrom.yawRate > 0,
		"a stationary pivot slews the carried yaw rate instead of dropping it");
	LivingMount::State legacy = { 100.0f, 0, false, false, false, 0, 0 };
	LivingMount::Params noKnobs = params;
	noKnobs.turnAttackSeconds = 0;
	noKnobs.turnReleaseSeconds = 0;
	noKnobs.gallopTurnScale = 0;
	LivingMount::Step(legacy, noKnobs, steerRight, 91.875f, 0.1f);
	Check(legacy.yawRate > 0 && legacy.yawRate < noKnobs.turnRateDegrees,
		"unset knobs fall back to the default attack and release");
	//view steering points the keys relative to the view and the horse closes on
	//that heading, the view only drifts back behind the horse while the mouse rests
	const float deg = 0.01745329f;
	Check(Near(LivingMount::ViewSteer(0, 0, 1, 0, 25.0f), 0),
		"view ahead with forward held asks no turn");
	Check(Near(LivingMount::ViewSteer(20.0f * deg, 0, 1, 0, 25.0f), 0.8f, 0.001f),
		"a view twenty degrees right asks 0.8 of the turn cone");
	Check(Near(LivingMount::ViewSteer(90.0f * deg, 0, 1, 0, 25.0f), 1.0f),
		"a view far right saturates the steer");
	Check(Near(LivingMount::ViewSteer(0, 0, 0, 1, 25.0f), 1.0f)
		&& Near(LivingMount::ViewSteer(0, 0, 0, -1, 25.0f), -1.0f),
		"a steer key alone points ninety degrees off the view");
	Check(Near(LivingMount::ViewSteer(-90.0f * deg, 0, 0, 1, 25.0f), 0),
		"steer right with the view ninety left cancels to straight");
	Check(Near(LivingMount::ViewSteer(90.0f * deg, 0, 0, 0, 25.0f), 0),
		"no movement key leaves the horse on its heading whatever the view");
	Check(Near(LivingMount::ViewSteer(-170.0f * deg, 170.0f * deg, 1, 0, 25.0f), 0.8f, 0.001f),
		"the view error wraps across the seam");
	Check(Near(LivingMount::ViewSteer(std::numeric_limits<float>::quiet_NaN(), 0, 1, 0, 25.0f), 0),
		"a non-finite view asks no turn");
	Check(Near(LivingMount::RecentreYaw(0, 45.0f * deg, 2.0f, 0.1f), 9.0f * deg, 0.0001f),
		"the view drifts a fifth of the way behind the horse at rate two over a tenth");
	Check(Near(LivingMount::RecentreYaw(0, 45.0f * deg, 0, 0.1f), 0),
		"a paused recentre leaves the view alone");
	Check(Near(LivingMount::RecentreYaw(170.0f * deg, -170.0f * deg, 2.0f, 10.0f), -170.0f * deg, 0.0001f),
		"a long step lands the view behind the horse across the seam");
	//forward alone makes the view the destination, it holds until the horse arrives
	Check(LivingMount::ViewAims(1, 0) && LivingMount::ViewAims(0.05f, 0.04f) && !LivingMount::ViewAims(1, 1)
			&& !LivingMount::ViewAims(1, -0.05f) && !LivingMount::ViewAims(0.04f, 0) && !LivingMount::ViewAims(0, 1),
		"only forward without a steer key makes the view the destination");
	LivingMount::Params ride = {708.75f, 91.875f, 183.75f, 75.0f, 216.7685f, 140.0f, 708.75f, 620.0f, 336.0f,
		260.0f, 84.375f, 0.8f, 0.5f, 0.65f, 507.2f, 420.0f, 0.5f, 0.3f};
	struct Flick {
		float heading, view;
		bool same;
	};
	auto flick = [&](float speed, float degrees, float fps, float forward, float keySteer, float seconds) {
		LivingMount::State horse = {speed, 0, false, false, false, 0, 0, false};
		LivingMount::State before = horse;
		float dt = 1.0f / fps, view = degrees * deg, last = 0, hold = 0;
		float oldView = view, oldLast = 0, oldHold = 0;
		bool same = true;
		bool aims = LivingMount::ViewAims(forward, keySteer);
		for (int i = 0; i < (int)std::lround(seconds * fps); i++) {
			LivingMount::Input in = {forward, 0, 0, LivingMount::ViewSteer(view, horse.heading, forward, keySteer, 35.0f), false, true};
			LivingMount::Step(horse, ride, in, 91.875f, dt);
			bool looking = std::fabs(LivingMount::WrapAngle(view - last)) > 0.0005f;
			hold = looking ? LivingMount::kViewHoldSeconds : hold > dt ? hold - dt
																	   : 0;
			view = LivingMount::RecentreYaw(view, horse.heading,
				LivingMount::ViewRecentreRate(view, horse.heading, aims, hold, 1.5f), dt);
			last = view;
			LivingMount::Input oldIn = {forward, 0, 0, LivingMount::ViewSteer(oldView, before.heading, forward, keySteer, 35.0f), false, true};
			LivingMount::Step(before, ride, oldIn, 91.875f, dt);
			bool oldLooking = std::fabs(LivingMount::WrapAngle(oldView - oldLast)) > 0.0005f;
			oldHold = oldLooking ? LivingMount::kViewHoldSeconds : oldHold > dt ? oldHold - dt
																				: 0;
			oldView = LivingMount::RecentreYaw(oldView, before.heading, oldHold > 0 ? 0 : 1.5f, dt);
			oldLast = oldView;
			same = same && view == oldView && horse.heading == before.heading && horse.yawRate == before.yawRate;
		}
		return Flick{horse.heading / deg, view / deg, same};
	};
	{
		bool lands = true;
		float worst = 0;
		for (float speed : {91.875f, 708.75f})
			for (float degrees : {45.0f, 90.0f, 135.0f})
				for (float fps : {30.0f, 60.0f, 144.0f}) {
					Flick f = flick(speed, degrees, fps, 1, 0, 8.0f);
					float miss = std::fmax(std::fabs(f.heading - degrees), std::fabs(f.view - degrees));
					if (miss > worst) worst = miss;
					lands = lands && miss <= 3.0f;
				}
		std::printf("flick worst miss %.2f degrees\n", worst);
		Check(lands, "a forward flick of 45, 90 or 135 degrees lands within 3 at walk and gallop, 30 to 144 fps");
		bool circles = true;
		for (float speed : {91.875f, 708.75f})
			for (float fps : {30.0f, 60.0f, 144.0f}) {
				circles = circles && flick(speed, 0, fps, 1, 1, 6.0f).same && flick(speed, 0, fps, 1, -0.6f, 6.0f).same
					&& flick(speed, 90.0f, fps, 1, 1, 6.0f).same && flick(speed, 90.0f, fps, 0, 0, 6.0f).same;
			}
		Check(circles, "circling with forward and a steer key and no input recentre bit for bit as before");
	}
	{
		bool constant = true, keyboard = true;
		for (float stick : {-1.0f, -0.5f, -0.2f, 0.2f, 0.5f, 1.0f}) {
			float full = LivingMount::ViewSteer(0, 0, 1, stick, 35.0f);
			for (float trigger = 0.1f; trigger <= 1.0001f; trigger += 0.05f)
				constant = constant && LivingMount::ViewSteer(0, 0, trigger, stick, 35.0f) == full;
		}
		Check(constant, "a pad trigger from 0.1 to full leaves the stick turn angle unchanged");
		unsigned seed = 7;
		for (int i = 0; i < 20000; i++) {
			seed = seed * 1103515245u + 12345u;
			float view = ((seed >> 8) % 7200) * 0.1f * deg - 360 * deg;
			float heading = ((seed >> 4) % 3600) * 0.1f * deg - 180 * deg;
			float forward = (seed & 1) ? 1.0f : 0.0f;
			float key = (float)((int)((seed >> 20) % 3) - 1);
			float cone = (seed & 2) ? 35.0f : 25.0f;
			keyboard = keyboard && LivingMount::ViewSteer(view, heading, forward, key, cone) == AnalogueViewSteer(view, heading, forward, key, cone);
		}
		Check(keyboard, "keyboard view steering matches the analogue angle bit for bit");
		Check(LivingMount::ViewSteer(0, 0, 0.04f, 0, 35.0f) == 0, "a resting trigger with no stick asks no turn");
	}
	//a gallop sits between the canter and the sprint on the free movement groups
	LivingMount::Params gallopParams = params;
	gallopParams.gallopAnimationSpeed = 507.2f;
	gallopParams.gallopThreshold = 420.0f;
	gallopParams.sprintThreshold = 620.0f;
	LivingMount::State gallopBand = { 420.0f, 0, true, false, true };
	out = LivingMount::Step(gallopBand, gallopParams, sprint, 91.875f, 0);
	Check(gallopBand.galloping && !gallopBand.sprinting
		&& out.animationGroup == LivingMount::kJumpLoopForwardGroup
		&& Near(out.animationFrequency, 420.0f / 507.2f),
		"gallop threshold enters the gallop alias at the authored gallop rate");
	gallopBand.yawRate = params.turnRateDegrees;
	out = LivingMount::Step(gallopBand, gallopParams, sprint, 91.875f, 0);
	Check(out.animationGroup == LivingMount::kDodgeBackGroup,
		"gallop steering right selects the gallop right alias");
	gallopBand.yawRate = -params.turnRateDegrees;
	out = LivingMount::Step(gallopBand, gallopParams, sprint, 91.875f, 0);
	Check(out.animationGroup == LivingMount::kJumpLoopBackwardGroup,
		"gallop steering left selects the gallop left alias");
	gallopBand.yawRate = 0;
	gallopBand.speed = 380.0f;
	out = LivingMount::Step(gallopBand, gallopParams, sprint, 91.875f, 0);
	Check(gallopBand.galloping && out.animationGroup == LivingMount::kJumpLoopForwardGroup,
		"gallop holds inside its hysteresis band");
	gallopBand.speed = 360.0f;
	out = LivingMount::Step(gallopBand, gallopParams, sprint, 91.875f, 0);
	Check(!gallopBand.galloping && gallopBand.cantering
		&& out.animationGroup == LivingMount::kDodgeForwardGroup,
		"gallop returns to the canter below its exit threshold");
	gallopBand.speed = 620.0f;
	out = LivingMount::Step(gallopBand, gallopParams, sprint, 91.875f, 0);
	Check(gallopBand.sprinting && out.animationGroup == LivingMount::kFastBackwardGroup,
		"the sprint threshold takes over from the gallop");
	LivingMount::State noGallop = { 450.0f, 0, true, false, true };
	out = LivingMount::Step(noGallop, params, sprint, 91.875f, 0);
	Check(!noGallop.galloping && out.animationGroup == LivingMount::kFastBackwardGroup,
		"no gallop authored keeps the old canter to sprint bands");
	LivingMount::FastHoofState gallopHooves;
	unsigned gallopHits = 0;
	for (int i = 0; i < 18; i++)
		gallopHits += LivingMount::StepFastHooves(gallopHooves,
			LivingMount::kJumpLoopForwardGroup, 1.0f, true, 1.0f / 30.0f);
	Check(gallopHits == 4, "the direct gallop cadence emits four hoof contacts per cycle");
	LivingMount::StepFastHooves(gallopHooves,
		LivingMount::kDodgeBackGroup, 1.0f, false, 1.0f / 60.0f);
	Check(!gallopHooves.active, "airborne or action-locked gallops silence and reset hoof contacts");
	//a turn clip dictates the yaw rate outright and the curve clips follow it
	LivingMount::State swept = { 100.0f, 0, false, false, false, 0, 0 };
	LivingMount::Input sweepLeft = { 1, 0, 0, 0, false, false, -126.5625f };
	out = LivingMount::Step(swept, turning, sweepLeft, 91.875f, 0.1f);
	Check(Near(swept.yawRate, -126.5625f) && Near(swept.heading, -126.5625f * 0.0174533f * 0.1f, 0.0001f)
		&& out.animationGroup == LivingMount::kLeftGroup,
		"a sweep sets the yaw rate outright and the curve clip follows it");
	LivingMount::State standingSweep = { 0, 0, false, false, false, 0, 0 };
	LivingMount::Input sweepStill = { 0, 0, 0, 0, false, false, 128.571f };
	out = LivingMount::Step(standingSweep, turning, sweepStill, 91.875f, 0.1f);
	Check(Near(standingSweep.heading, 128.571f * 0.0174533f * 0.1f, 0.0001f)
		&& out.animationGroup == LivingMount::kIdleGroup,
		"a standing sweep turns the heading under the idle");
	LivingMount::Input noSweep = { 1, 0, 0, 0, false, false, 0 };
	LivingMount::Step(swept, turning, noSweep, 91.875f, 0.1f);
	Check(std::fabs(swept.yawRate) < 126.0f, "no sweep hands the yaw rate back to the steer");

	HorseStamina::Params staminaParams;
	HorseStamina::State stamina;
	HorseStamina::Begin(stamina, 100.0f, 100.0f);
	Check(stamina.initialized && Near(stamina.current, 100.0f) && !stamina.exhausted,
		"the runtime stamina pool begins full");
	HorseStamina::Input staminaInput;
	staminaInput.current = 100.0f;
	staminaInput.maximum = 100.0f;
	staminaInput.speed = 700.0f;
	staminaInput.normalTop = 200.0f;
	staminaInput.sprintTop = 700.0f;
	staminaInput.walkTop = 90.0f;
	staminaInput.forward = 1.0f;
	staminaInput.dt = 0.25f;
	staminaInput.sprintRequested = true;
	staminaInput.grounded = true;
	HorseStamina::Output staminaOut = HorseStamina::Step(stamina,
		staminaParams, staminaInput);
	Check(staminaOut.valid && staminaOut.sprintAllowed
		&& Near(staminaOut.delta, -2.0f) && Near(staminaOut.current, 98.0f)
		&& Near(stamina.current, staminaOut.current),
		"full sprint drains eight percent of horse stamina per second");
	staminaInput.current = 1.0f;
	staminaOut = HorseStamina::Step(stamina, staminaParams, staminaInput);
	Check(staminaOut.becameExhausted && stamina.exhausted
		&& !staminaOut.sprintAllowed && Near(staminaOut.current, 0)
		&& Near(staminaOut.delta, -1.0f),
		"the final sprint step reaches exactly zero and exhausts the horse");
	staminaInput.current = 30.0f;
	staminaInput.dt = 0;
	staminaOut = HorseStamina::Step(stamina, staminaParams, staminaInput);
	Check(stamina.exhausted && !staminaOut.sprintAllowed,
		"holding sprint cannot rearm an exhausted horse above the threshold");
	staminaInput.sprintRequested = false;
	staminaOut = HorseStamina::Step(stamina, staminaParams, staminaInput);
	Check(staminaOut.recovered && !stamina.exhausted,
		"releasing sprint rearms the horse above twenty-five percent stamina");
	staminaInput.sprintRequested = true;
	staminaOut = HorseStamina::Step(stamina, staminaParams, staminaInput);
	Check(staminaOut.sprintAllowed, "a rearmed horse accepts a new sprint press");

	HorseStamina::State resting;
	HorseStamina::Input restInput;
	restInput.current = 50.0f;
	restInput.maximum = 100.0f;
	restInput.speed = 0;
	restInput.normalTop = 200.0f;
	restInput.sprintTop = 700.0f;
	restInput.walkTop = 90.0f;
	restInput.dt = 0.25f;
	restInput.grounded = true;
	for (int i = 0; i < 6; i++)
		staminaOut = HorseStamina::Step(resting, staminaParams, restInput);
	Check(Near(staminaOut.delta, 0) && Near(staminaOut.current, 50.0f),
		"horse stamina waits through the full recovery delay");
	staminaOut = HorseStamina::Step(resting, staminaParams, restInput);
	Check(Near(staminaOut.delta, 1.5f) && Near(staminaOut.current, 51.5f),
		"standing horse stamina restores at six percent per second");
	restInput.current = 50.0f;
	restInput.speed = 150.0f;
	staminaOut = HorseStamina::Step(resting, staminaParams, restInput);
	Check(Near(staminaOut.delta, 0.75f),
		"ordinary movement restores horse stamina at the slower moving rate");
	restInput.current = 50.0f;
	restInput.grounded = false;
	staminaOut = HorseStamina::Step(resting, staminaParams, restInput);
	Check(Near(staminaOut.delta, 0) && Near(resting.restSeconds, 0),
		"airborne horses neither recover nor retain recovery delay credit");
	Check(Near(HorseStamina::RestoredCurrent(0, 100, 0.5f, 5.0f,
		staminaParams), 24.0f),
		"an unmounted horse recovers from the same delayed idle rate");
	HorseStamina::State cueState;
	HorseStamina::Begin(cueState, 29.0f, 100.0f);
	HorseStamina::Input cueInput;
	cueInput.current = 29.0f;
	cueInput.maximum = 100.0f;
	cueInput.forward = 1.0f;
	cueInput.sprintRequested = true;
	cueInput.grounded = true;
	cueInput.dt = 0.1f;
	HorseStamina::Output cueStamina;
	cueStamina.valid = true;
	cueStamina.current = 29.0f;
	cueStamina.fraction = 0.29f;
	HorseStamina::CueOutput cue = HorseStamina::StepCues(cueState,
		cueInput, cueStamina);
	Check(cue.shortBreath && !cue.longBreath && !cue.refusal,
		"low horse stamina gives one short breathing cue");
	cue = HorseStamina::StepCues(cueState, cueInput, cueStamina);
	Check(!cue.shortBreath && !cue.refusal,
		"horse fatigue breathing is held behind its cooldown");
	for (int i = 0; i < 43; i++) {
		cueInput.dt = 0.25f;
		cue = HorseStamina::StepCues(cueState, cueInput, cueStamina);
	}
	Check(!cue.shortBreath,
		"low-stamina breathing stays silent for at least eleven seconds");
	cue = HorseStamina::StepCues(cueState, cueInput, cueStamina);
	Check(cue.shortBreath,
		"low-stamina breathing returns after its long cooldown");
	cueStamina.becameExhausted = true;
	cueStamina.current = 0;
	cueStamina.fraction = 0;
	cueState.exhausted = true;
	cue = HorseStamina::StepCues(cueState, cueInput, cueStamina);
	Check(cue.longBreath && !cue.shortBreath && !cue.refusal,
		"horse exhaustion gives one long breathing cue");
	cueStamina.becameExhausted = false;
	for (int i = 0; i < 33; i++) {
		cueInput.dt = 0.25f;
		cue = HorseStamina::StepCues(cueState, cueInput, cueStamina);
	}
	Check(!cue.refusal, "an exhausted horse does not spam refusal snorts");
	cue = HorseStamina::StepCues(cueState, cueInput, cueStamina);
	Check(cue.refusal && !cue.shortBreath,
		"continued sprint demand eventually gives one refusal snort");
	cueStamina.recovered = true;
	cueStamina.current = 25.0f;
	cueStamina.fraction = 0.25f;
	cueInput.sprintRequested = false;
	cue = HorseStamina::StepCues(cueState, cueInput, cueStamina);
	Check(!cue.shortBreath && !cue.longBreath && !cue.refusal
		&& !cueState.fatigueCues,
		"rearming horse stamina silences the fatigue cue cycle");
	HorseStamina::Input invalidStamina;
	invalidStamina.maximum = std::numeric_limits<float>::quiet_NaN();
	invalidStamina.sprintRequested = true;
	staminaOut = HorseStamina::Step(resting, staminaParams, invalidStamina);
	Check(!staminaOut.valid && staminaOut.sprintAllowed,
		"invalid horse stamina fails open without suppressing sprint");
	Check(!resting.initialized,
		"invalid stamina input clears runtime pool initialization");

	//diagonal W+D forward release ramps steer smoothly instead of jumping 0 -> 1 in one update
	{
		float forwardBlend = 0;
		const float dt = 1.0f / 60.0f;
		const float diagHeading = 0.78539816f;
		float aligned = LivingMount::ViewSteer(0, diagHeading, 1.0f, 1.0f, 35.0f, forwardBlend, dt);
		Check(Near(aligned, 0.0f) && Near(forwardBlend, 1.0f),
			"aligned W+D diagonal holds zero steer error");
		float firstRelease = LivingMount::ViewSteer(0, diagHeading, 0.0f, 1.0f, 35.0f, forwardBlend, dt);
		Check(firstRelease > 0.01f && firstRelease < 0.15f,
			"releasing forward during W+D ramps steer smoothly on the first frame");
		float lastSteer = firstRelease;
		for (int i = 0; i < 20; ++i)
			lastSteer = LivingMount::ViewSteer(0, diagHeading, 0.0f, 1.0f, 35.0f, forwardBlend, dt);
		Check(Near(lastSteer, 1.0f) && Near(forwardBlend, 0.0f),
			"sustained lateral input completes the turn after forward release");
		//gamepad trigger depth still leaves stick angle invariant
		float trigLow = LivingMount::ViewSteer(0, 0, 0.10f, 0.5f, 35.0f, forwardBlend, dt);
		float trigFull = LivingMount::ViewSteer(0, 0, 1.00f, 0.5f, 35.0f, forwardBlend, dt);
		Check(Near(trigLow, trigFull),
			"blended view steer keeps gamepad trigger depth invariant");
	}
	return failures ? 1 : 0;
}
