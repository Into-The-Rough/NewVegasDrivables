#include "../dynamics/HoverGlide.h"

#include <cmath>
#include <cstdio>
#include <limits>

static int failures = 0;

static void Check(bool value, const char* name)
{
	std::printf("%s %s\n", value ? "PASS" : "FAIL", name);
	if (!value) failures++;
}

static bool Near(float a, float b, float tolerance)
{
	return std::fabs(a - b) <= tolerance;
}

static HoverGlide::Observation Obstacle(float rise)
{
	HoverGlide::Observation observation;
	observation.toeHit = true;
	observation.topHit = true;
	observation.roadZ = 100.0f;
	observation.topZ = 100.0f + rise;
	observation.normalZ = 1.0f;
	observation.currentHover = 32.0f;
	return observation;
}

static float RunLift(float dt)
{
	HoverGlide::State state;
	HoverGlide::Classification request = HoverGlide::Classify(Obstacle(56.0f));
	float elapsed = 0;
	while (elapsed < 0.35f) {
		HoverGlide::AdvanceVirtualLift(state, request, false, true, 15.0f, dt);
		elapsed += dt;
	}
	return state.lift;
}

int main()
{
	HoverGlide::Classification passive = HoverGlide::Classify(Obstacle(24.0f));
	Check(passive.decision == HoverGlide::kPassive && passive.extraLift == 0,
		"passive boundary requests no lift");
	HoverGlide::Classification forty = HoverGlide::Classify(Obstacle(40.0f));
	Check(forty.decision == HoverGlide::kGlide && Near(forty.extraLift, 16.0f, 0.01f),
		"forty unit obstacle requests sixteen units");
	HoverGlide::Classification maximum = HoverGlide::Classify(Obstacle(320.0f));
	Check(maximum.decision == HoverGlide::kGlide && Near(maximum.extraLift, 296.0f, 0.01f),
		"maximum obstacle requests two hundred ninety six units");
	Check(HoverGlide::Classify(Obstacle(320.1f)).reason == HoverGlide::kReasonTooHigh,
		"over limit obstacle fails closed");
	Check(HoverGlide::Classify(Obstacle(104.7f)).decision == HoverGlide::kGlide
		&& HoverGlide::Classify(Obstacle(122.4f)).decision == HoverGlide::kGlide
		&& HoverGlide::Classify(Obstacle(133.2f)).decision == HoverGlide::kGlide,
		"recorded ledge, rock and last impact heights remain glidable");
	Check(HoverGlide::Classify(Obstacle(214.0f)).decision == HoverGlide::kGlide,
		"recorded fatal rock remains inside the flight envelope");
	Check(HoverGlide::Classify(Obstacle(321.0f)).reason == HoverGlide::kReasonTooHigh,
		"geometry beyond the flight envelope remains solid");
	float bandFrom = 0;
	float bandTo = 0;
	Check(HoverGlide::AddedHeightClearanceBand(4464.0f, 4535.1f, 190.6f,
		bandFrom, bandTo)
		&& Near(bandFrom, 4536.1f, 0.01f) && Near(bandTo, 4658.6f, 0.01f),
		"recorded ramp top is excluded from its own overhead band");
	Check(4560.0f > bandFrom && 4560.0f < bandTo,
		"a genuine overhang above the recorded ramp remains inside the band");
	Check(HoverGlide::AddedHeightClearanceBand(160.0f, 40.0f, 16.0f,
		bandFrom, bandTo) && Near(bandFrom, 161.0f, 0.01f),
		"a low obstacle keeps the vehicle roof as the overhead-band floor");
	Check(!HoverGlide::AddedHeightClearanceBand(160.0f, 170.0f, 0.0f,
		bandFrom, bandTo), "zero lift creates no overhead band");
	Check(!HoverGlide::AddedHeightClearanceBand(
		std::numeric_limits<float>::quiet_NaN(), 170.0f, 20.0f,
		bandFrom, bandTo), "invalid overhead geometry cannot create a band");

	HoverGlide::Observation rejected = Obstacle(40.0f);
	rejected.actor = true;
	Check(HoverGlide::Classify(rejected).reason == HoverGlide::kReasonActor,
		"actors never glide");
	rejected = Obstacle(40.0f);
	rejected.topHit = false;
	Check(HoverGlide::Classify(rejected).reason == HoverGlide::kReasonMissingTop,
		"missing top fails closed");
	rejected = Obstacle(40.0f);
	rejected.normalZ = 0.64f;
	Check(HoverGlide::Classify(rejected).decision == HoverGlide::kGlide,
		"surface normal does not reject a bounded obstacle");
	rejected = Obstacle(40.0f);
	rejected.ceilingBlocked = true;
	Check(HoverGlide::Classify(rejected).reason == HoverGlide::kReasonCeiling,
		"blocked overhead fails closed");
	Check(HoverGlide::Classify(Obstacle(19.9f)).reason
		== HoverGlide::kReasonMissingTop,
		"toe hit without a measured obstacle remains solid");

	HoverGlide::HeightEnvelope rockEnvelope;
	HoverGlide::AddHeightSample(rockEnvelope, true, 100.0f, 100.5f, 1.0f);
	HoverGlide::AddHeightSample(rockEnvelope, true, 100.0f, 132.5f, 0.51f);
	HoverGlide::AddHeightSample(rockEnvelope, true, 100.0f, 112.0f, 0.82f);
	HoverGlide::AddHeightSample(rockEnvelope, true, 100.0f, 100.0f, 1.0f);
	Check(HoverGlide::HeightEnvelopeReady(rockEnvelope, 4)
		&& Near(rockEnvelope.maximumRise, 32.5f, 0.01f)
		&& Near(rockEnvelope.peakNormalZ, 0.51f, 0.01f),
		"swept envelope retains the highest irregular rock sample");
	HoverGlide::Observation rock = Obstacle(rockEnvelope.maximumRise);
	rock.normalZ = rockEnvelope.peakNormalZ;
	Check(HoverGlide::Classify(rock).decision == HoverGlide::kGlide
		&& Near(HoverGlide::Classify(rock).extraLift, 8.5f, 0.01f),
		"recorded irregular rock requests height-based clearance");
	HoverGlide::HeightEnvelope incompleteEnvelope;
	HoverGlide::AddHeightSample(incompleteEnvelope, true, 100.0f, 132.0f, 0.8f);
	HoverGlide::AddHeightSample(incompleteEnvelope, false, 100.0f, 0.0f, 0.0f);
	Check(!HoverGlide::HeightEnvelopeReady(incompleteEnvelope, 2)
		&& incompleteEnvelope.samples == 1,
		"missing height sample invalidates the swept envelope");

	HoverGlide::State sweep;
	HoverGlide::Store(sweep, 0, forty, 0, 300.0f);
	HoverGlide::Store(sweep, 1, HoverGlide::Classify(Obstacle(321.0f)), 0, 350.0f);
	Check(HoverGlide::Aggregate(sweep).decision == HoverGlide::kBlock,
		"hard column overrides glide column");
	HoverGlide::ClearColumns(sweep);
	HoverGlide::Store(sweep, 0, forty, 0, 300.0f);
	HoverGlide::Store(sweep, 1, HoverGlide::Classify(Obstacle(321.0f)), 0, 500.0f);
	Check(HoverGlide::Aggregate(sweep).decision == HoverGlide::kGlide,
		"farther hard contact does not poison nearer ledge");
	HoverGlide::AdvanceDistance(sweep, 75.0f);
	Check(Near(HoverGlide::Aggregate(sweep).distance, 225.0f, 0.01f),
		"candidate distances age by vehicle travel");
	HoverGlide::ClearColumns(sweep);
	HoverGlide::Store(sweep, 1, forty, 0x1234, 120.0f);
	Check(HoverGlide::MatchesGlideRef(sweep, 0x1234, 125.0f),
		"recent qualified reference matches");
	Check(!HoverGlide::MatchesGlideRef(sweep, 0x5678, 125.0f),
		"different reference does not match");
	Check(!HoverGlide::MatchesGlideRef(sweep, 0x1234, 300.0f),
		"same reference at another depth does not match");
	HoverGlide::Classification corridor = HoverGlide::Aggregate(sweep);
	Check(HoverGlide::MatchesGlideCorridor(corridor, 79.0f),
		"qualified ledge covers a nearby modular wall face");
	Check(!HoverGlide::MatchesGlideCorridor(corridor, 250.0f),
		"wall outside the qualified depth band remains solid");
	Check(!HoverGlide::MatchesGlideCorridor(corridor, 150.0f),
		"wall beyond the qualified ledge remains solid");
	HoverGlide::Store(sweep, 2, HoverGlide::Classify(Obstacle(321.0f)), 0, 150.0f);
	Check(!HoverGlide::MatchesGlideCorridor(HoverGlide::Aggregate(sweep), 79.0f),
		"same-depth hard evidence closes the glide corridor");
	HoverGlide::ClearColumns(sweep);
	HoverGlide::Store(sweep, 1, forty, 0x1234, 120.0f);
	HoverGlide::Age(sweep, 0.13f);
	Check(!HoverGlide::MatchesGlideRef(sweep, 0x1234, 125.0f),
		"stale qualified reference expires");
	Check(!HoverGlide::MatchesGlideCorridor(HoverGlide::Aggregate(sweep), 79.0f),
		"stale qualification closes the glide corridor");
	HoverGlide::State traversal;
	Check(!HoverGlide::FlightWindowActive(traversal),
		"idle glide has no owned flight window");
	traversal.controllerBypass = true;
	traversal.targetLift = 48.0f;
	traversal.travel = 900.0f;
	traversal.holdUntilTravel = 1400.0f;
	Check(HoverGlide::OwnsWallTraversal(traversal, false, 104.1f, 108.0f),
		"fatal rock geometry is inside active traversal ownership");
	Check(HoverGlide::FlightWindowActive(traversal),
		"controller traversal owns its airborne flight window");
	Check(HoverGlide::AbsorbsLanding(true, traversal)
		&& !HoverGlide::AbsorbsLanding(false, traversal),
		"only a hover vehicle absorbs touchdown inside its flight window");
	Check(Near(HoverGlide::CameraLift(true, traversal), 0.0f, 0.01f),
		"flight camera has no offset before lift is published");
	Check(!HoverGlide::OwnsWallTraversal(traversal, true, 104.1f, 108.0f),
		"current hard classification wins over traversal ownership");
	Check(!HoverGlide::OwnsWallTraversal(traversal, false, 108.0f, 108.0f),
		"wall outside imminent response reach is not suppressed");
	traversal.controllerHardBlocked = true;
	Check(!HoverGlide::OwnsWallTraversal(traversal, false, 104.1f, 108.0f),
		"hard classification revokes traversal ownership");
	traversal.controllerHardBlocked = false;
	traversal.travel = traversal.holdUntilTravel;
	Check(!HoverGlide::OwnsWallTraversal(traversal, false, 104.1f, 108.0f),
		"completed travel span releases wall ownership");
	traversal.travel = 900.0f;
	traversal.targetLift = 0;
	Check(!HoverGlide::OwnsWallTraversal(traversal, false, 104.1f, 108.0f),
		"settling without a reserved crossing does not suppress a new wall");
	traversal.targetLift = 48.0f;
	traversal.travel = std::numeric_limits<float>::quiet_NaN();
	Check(!HoverGlide::OwnsWallTraversal(traversal, false, 104.1f, 108.0f),
		"invalid traversal state fails solid");
	traversal.travel = 900.0f;
	HoverGlide::Classification closeEdge = HoverGlide::Classify(Obstacle(12.1f));
	Check(HoverGlide::RetainsCommittedTraversal(traversal, closeEdge),
		"close edge uncertainty cannot cancel a committed flight corridor");
	HoverGlide::Classification belowRoad = HoverGlide::Classify(Obstacle(-9.0f));
	Check(HoverGlide::RetainsCommittedTraversal(traversal, belowRoad),
		"road-plane edge uncertainty cannot cancel a committed flight corridor");
	Check(!HoverGlide::RetainsCommittedTraversal(traversal,
		HoverGlide::Classify(Obstacle(321.0f))),
		"proven geometry beyond the envelope cancels the flight corridor");
	HoverGlide::Observation blockedCeiling = Obstacle(80.0f);
	blockedCeiling.ceilingBlocked = true;
	Check(!HoverGlide::RetainsCommittedTraversal(traversal,
		HoverGlide::Classify(blockedCeiling)),
		"blocked overhead cancels the flight corridor");
	traversal.controllerBypass = false;
	Check(!HoverGlide::RetainsCommittedTraversal(traversal, closeEdge),
		"uncertain geometry cannot create a flight corridor");
	traversal.targetLift = 0;
	traversal.lift = 24.0f;
	traversal.phase = HoverGlide::kPhaseSettling;
	Check(HoverGlide::FlightWindowActive(traversal),
		"descending lift retains its flight window until settled");
	Check(Near(HoverGlide::CameraLift(true, traversal), 24.0f, 0.01f)
		&& HoverGlide::CameraLift(false, traversal) == 0,
		"hover camera receives the published lift without affecting other vehicles");
	HoverGlide::Abort(traversal);
	Check(!HoverGlide::FlightWindowActive(traversal),
		"completed or aborted flight releases its window");
	float runwayRate = HoverGlide::RequiredRiseRate(53.0f, 35.0f * 70.0f, 558.0f);
	Check(runwayRate > 300.0f && runwayRate <= 360.0f,
		"runway approach receives enough rise rate");
	HoverGlide::Classification fatalRock = HoverGlide::Classify(Obstacle(214.0f));
	float fatalRockRate = HoverGlide::RequiredRiseRate(fatalRock.extraLift,
		35.0f * 70.0f, 775.0f);
	Check(fatalRockRate > 700.0f
		&& fatalRockRate <= HoverGlide::kMaximumRiseRate,
		"recorded fatal rock receives the flight rise rate");
	HoverGlide::State fatalRockFlight;
	float fatalRockTime = 775.0f / (35.0f * 70.0f);
	for (float elapsed = 0; elapsed < fatalRockTime;) {
		float step = fatalRockTime - elapsed < 1.0f / 60.0f
			? fatalRockTime - elapsed : 1.0f / 60.0f;
		HoverGlide::AdvanceVirtualLift(fatalRockFlight, fatalRock,
			false, true, 35.0f, step, fatalRockRate);
		elapsed += step;
	}
	Check(Near(fatalRockFlight.lift, fatalRock.extraLift, 0.1f),
		"recorded fatal rock reaches clearance before contact");
	HoverGlide::Observation runway = Obstacle(77.0f);
	HoverGlide::Classification runwayResult = HoverGlide::Classify(runway);
	Check(runwayResult.decision == HoverGlide::kGlide
		&& Near(runwayResult.extraLift, 53.0f, 0.01f),
		"recorded runway seam requests its measured lift");
	float runwayTime = (558.0f - 48.0f) / (35.0f * 70.0f);
	Check(runwayRate * runwayTime > runwayResult.extraLift,
		"recorded runway approach can finish before contact");
	Check(HoverGlide::Classify(Obstacle(57.4f)).decision == HoverGlide::kGlide,
		"recorded centre runway sample remains glidable");

	float pitch = 0.18f;
	float roll = -0.11f;
	float roadForward = HoverGlide::PredictRoadZ(500.0f, pitch, roll, 220.0f, 30.0f);
	float expectedForward = 500.0f + std::tan(pitch) * 220.0f + std::tan(roll) * 30.0f;
	float roadReverse = HoverGlide::PredictRoadZ(500.0f, pitch, roll, -220.0f, -30.0f);
	float expectedReverse = 500.0f - std::tan(pitch) * 220.0f - std::tan(roll) * 30.0f;
	Check(Near(roadForward, expectedForward, 0.001f)
		&& Near(roadReverse, expectedReverse, 0.001f),
		"road plane mirrors in reverse");

	HoverGlide::State hold;
	HoverGlide::AdvanceVirtualLift(hold, forty, false, true, 10.0f, 0.1f);
	float lifted = hold.lift;
	HoverGlide::Classification clear;
	HoverGlide::AdvanceVirtualLift(hold, clear, true, true, 10.0f, 0.1f);
	Check(hold.lift >= lifted && hold.targetLift > 0,
		"rear support holds lift after forward clear");
	HoverGlide::AdvanceVirtualLift(hold, clear, false, true, 10.0f, 0.05f);
	Check(hold.targetLift > 0, "release dwell rejects one frame miss");
	HoverGlide::AdvanceVirtualLift(hold, clear, false, true, 10.0f, 0.05f);
	HoverGlide::AdvanceVirtualLift(hold, clear, false, true, 10.0f, 0.03f);
	Check(hold.targetLift == 0 && hold.phase == HoverGlide::kPhaseSettling,
		"release begins after dwell");
	Check(HoverGlide::UsesMountedAuthority(true, true),
		"mounted hoverboard owns controller authority before flight");
	Check(!HoverGlide::UsesMountedAuthority(false, true)
		&& !HoverGlide::UsesMountedAuthority(true, false),
		"unmounted and non-hover vehicles do not inherit mounted authority");
	Check(hold.controllerBypass && hold.controllerCompletionPending,
		"active lift opens its banked flight transition");
	while (hold.lift > 0)
		HoverGlide::AdvanceVirtualLift(hold, clear, false, true, 10.0f, 0.05f);
	Check(!hold.controllerBypass && hold.controllerCompletionPending,
		"flight completion survives visual lift release for one native move");
	HoverGlide::FinishControllerTraversal(hold);
	Check(!HoverGlide::FlightWindowActive(hold)
		&& HoverGlide::UsesMountedAuthority(true, true),
		"flight completion retains mounted authority without a proxy handback");

	HoverGlide::State hardStop;
	HoverGlide::AdvanceVirtualLift(hardStop, forty, false, true, 10.0f, 0.05f);
	HoverGlide::AdvanceVirtualLift(hardStop,
		HoverGlide::Classify(Obstacle(321.0f)), false, true, 10.0f, 0.05f);
	Check(hardStop.controllerHardBlocked && !hardStop.controllerBypass
		&& !hardStop.controllerCompletionPending,
		"hard rejection cancels flight collision ownership immediately");
	HoverGlide::AdvanceVirtualLift(hardStop, clear, false, true, 10.0f, 0.02f);
	Check(hardStop.controllerHardBlocked,
		"hard rejection remains latched while lift settles");
	HoverGlide::Abort(hardStop);
	Check(!hardStop.controllerHardBlocked
		&& HoverGlide::UsesMountedAuthority(true, true),
		"flight abort cannot release mounted hoverboard authority");

	float lift30 = RunLift(1.0f / 30.0f);
	float lift60 = RunLift(1.0f / 60.0f);
	float lift75 = RunLift(1.0f / 75.0f);
	float lift120 = RunLift(1.0f / 120.0f);
	Check(Near(lift30, lift60, 0.1f) && Near(lift60, lift75, 0.1f)
		&& Near(lift75, lift120, 0.1f),
		"lift converges across frame rates");

	HoverGlide::Observation invalid = Obstacle(40.0f);
	invalid.topZ = std::numeric_limits<float>::quiet_NaN();
	Check(HoverGlide::Classify(invalid).reason == HoverGlide::kReasonInvalid,
		"nan classification fails closed");
	invalid = Obstacle(40.0f);
	invalid.valid = false;
	Check(HoverGlide::Classify(invalid).reason == HoverGlide::kReasonInvalid,
		"invalid toe fails closed");
	HoverGlide::State invalidState;
	HoverGlide::AdvanceVirtualLift(invalidState, forty, false, true, 10.0f,
		std::numeric_limits<float>::infinity());
	Check(invalidState.phase == HoverGlide::kPhaseClear && invalidState.lift == 0,
		"invalid step leaves no active lift");

	std::printf("hover glide %s\n", failures ? "failed" : "passed");
	return failures ? 1 : 0;
}
