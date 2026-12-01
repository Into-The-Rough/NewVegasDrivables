#include "../dynamics/SuspensionContactShadow.h"

#include <cstdio>
#include <limits>

using namespace SuspensionContactShadow;

static int failures = 0;

static void Check(bool ok, const char* name)
{
	printf("%s %s\n", ok ? "PASS" : "FAIL", name);
	if (!ok) failures++;
}

static bool Near(float a, float b, float epsilon = 0.001f)
{
	return std::fabs(a - b) <= epsilon;
}

static Candidate MakeCandidate(Sample sample, float length, std::uint32_t owner,
	std::uint32_t layer, int material, SurfaceClass surface)
{
	Candidate value;
	value.valid = true;
	value.sample = sample;
	value.requiredLength = length;
	value.identity.ownerRefID = owner;
	value.identity.layer = layer;
	value.identity.material = material;
	value.identity.surface = surface;
	return value;
}

int main()
{
	Check(Near(AxleHalfTrack(0, 60.665f, 59.439f, 61.891f), 59.439f)
		&& Near(AxleHalfTrack(1, 60.665f, 59.439f, 61.891f), 59.439f)
		&& Near(AxleHalfTrack(2, 60.665f, 59.439f, 61.891f), 61.891f)
		&& Near(AxleHalfTrack(3, 60.665f, 59.439f, 61.891f), 61.891f),
		"front and rear shadow hardpoints retain their authored tracks");
	Check(Near(AxleHalfTrack(0, 60.665f, -1.0f, -1.0f), 60.665f)
		&& Near(AxleHalfTrack(2, 60.665f, -1.0f, -1.0f), 60.665f),
		"unauthored axle tracks preserve the fleet fallback");
	{
		Vec3 samples[kSampleCount];
		bool ok = BuildLocalSamples(30.0f, 8.0f, 10.0f, 0, samples);
		Check(ok && Near(samples[kCentre].z, -30.0f)
			&& Near(samples[kFront].x, 10.0f)
			&& Near(samples[kRear].x, -10.0f)
			&& Near(samples[kLeft].y, 8.0f)
			&& Near(samples[kRight].y, -8.0f),
			"five tyre samples use shell x forward and y left");
		Check(Near(samples[kFront].z, -std::sqrt(800.0f)),
			"longitudinal samples stay on the tyre circle");
	}
	{
		float m[9] = { 1, 0, 0, 0, 1, 0, 0, 0, 1 };
		Vec3 origin{ 100, 200, 300 };
		Vec3 point = TransformPoint(origin, m, 2.0f, { 4, -3, 5 });
		Vec3 droop = DroopPerUnit(m, 2.0f);
		Check(Near(point.x, 108) && Near(point.y, 194) && Near(point.z, 310)
			&& Near(droop.x, 0) && Near(droop.y, 0) && Near(droop.z, -2),
			"full transform and scale produce world points and droop units");
	}
	{
		float m[9] = { 0, -1, 0, 1, 0, 0, 0, 0, 1 };
		Vec3 point = TransformPoint({ 0, 0, 0 }, m, 1.0f, { 120, 70, 0 });
		Check(Near(point.x, -70) && Near(point.y, 120),
			"proxy x forward and y left match the game heading-zero wheel corner");
	}
	{
		Vec3 contact, normal;
		float length = 0, normalTravel = 0;
		bool ok = SolveRequiredLength({ 0, 0, 42 }, { 0, 0, -1 },
			{ 0, 0, 5 }, { 0, 0, 2 }, length, contact, normal, normalTravel);
		Check(ok && Near(length, 37) && Near(contact.z, 5)
			&& Near(normal.z, 1) && Near(normalTravel, 1),
			"flat support solves spring length along droop");
	}
	{
		Vec3 contact, normal;
		float length = 0, normalTravel = 0;
		bool ok = SolveRequiredLength({ 0, 0, 40 }, { 0.2f, 0, -1 },
			{ 0, 0, 0 }, { -0.5f, 0, 1 }, length, contact, normal, normalTravel);
		Check(ok && length > 0 && Near(Dot(normal,
			{ contact.x, contact.y, contact.z }), 0, 0.001f),
			"tilted suspension solves against the selected contact plane");
		Check(!SolveRequiredLength({ 0, 0, 10 }, { 0, 0, 1 }, { 0, 0, 0 },
			{ 0, 0, 1 }, length, contact, normal, normalTravel),
			"a direction moving away from support fails closed");
	}
	Check(ClassifySupport(1.0f, true, true, true) == kLandscapeSupport,
		"fixed terrain is supporting landscape");
	Check(ClassifySupport(0.7f, true, true, false) == kStaticSupport,
		"fixed world geometry is supporting static");
	Check(ClassifySupport(0.7f, true, false, false) == kDynamicObstacle,
		"movable rigid bodies remain non-supporting obstacles");
	Check(ClassifySupport(0.49f, true, true, false) == kSteepObstacle,
		"the provisional normal threshold rejects steep faces");
	Check(ClassifySupport(std::numeric_limits<float>::quiet_NaN(), true, true, false)
		== kInvalid, "non-finite normals fail closed");
	{
		Candidate candidates[kSampleCount] = {
			MakeCandidate(kCentre, 32.0f, 1, 13, 2, kLandscapeSupport),
			MakeCandidate(kFront, 30.0f, 1, 13, 2, kLandscapeSupport),
			MakeCandidate(kRear, 31.0f, 1, 13, 2, kLandscapeSupport),
			MakeCandidate(kLeft, 29.0f, 1, 13, 2, kLandscapeSupport),
			MakeCandidate(kRight, 33.0f, 1, 13, 2, kLandscapeSupport)
		};
		Selection selected = Select(candidates, kSampleCount, Previous(), 0.25f);
		Check(selected.index == kLeft && selected.reason == kSelectMinimum,
			"smallest required length is the authoritative contact");
	}
	{
		Candidate candidates[kSampleCount] = {
			MakeCandidate(kCentre, 30.20f, 10, 13, 2, kLandscapeSupport),
			MakeCandidate(kFront, 30.00f, 10, 13, 2, kLandscapeSupport),
			MakeCandidate(kRear, 34.0f, 10, 13, 2, kLandscapeSupport),
			MakeCandidate(kLeft, 34.0f, 10, 13, 2, kLandscapeSupport),
			MakeCandidate(kRight, 34.0f, 10, 13, 2, kLandscapeSupport)
		};
		Selection selected = Select(candidates, kSampleCount, Previous(), 0.25f);
		Check(selected.index == kCentre && selected.reason == kSelectCentreTie,
			"centre wins a new near-tie");
		Previous previous;
		previous.valid = true;
		previous.sample = kFront;
		previous.identity = candidates[kFront].identity;
		selected = Select(candidates, kSampleCount, previous, 0.25f);
		Check(selected.index == kFront && selected.reason == kSelectRetained,
			"stable identity retains the previous near-tie candidate");
		previous.identity.material = 7;
		selected = Select(candidates, kSampleCount, previous, 0.25f);
		Check(selected.index == kCentre && selected.reason == kSelectCentreTie,
			"surface identity change resets retention");
	}
	{
		TravelSolution solved = SolveTravel(20.0f, 37.0f, 18.0f, 11.0f);
		Check(solved.valid && Near(solved.minimumLength, 26.0f)
			&& Near(solved.clampedLength, 26.0f) && Near(solved.renderTravel, 11.0f)
			&& Near(solved.unresolvedLength, 6.0f),
			"wheel-well limit exposes unresolved compression");
		solved = SolveTravel(60.0f, 37.0f, 18.0f, 11.0f);
		Check(solved.valid && Near(solved.maximumLength, 55.0f)
			&& Near(solved.clampedLength, 55.0f)
			&& Near(solved.unreachableGapLength, 5.0f),
			"maximum droop exposes unreachable ground");
	}
	{
		TravelSolution solved = SolvePhysicalTravel(20.0f, 40.0f, 15.0f, 22.0f);
		Check(solved.valid && Near(solved.minimumLength, 25.0f)
			&& Near(solved.maximumLength, 62.0f)
			&& Near(solved.clampedLength, 25.0f)
			&& Near(solved.unresolvedLength, 5.0f),
			"physical compression and droop are independent limits");
		solved = SolvePhysicalTravel(65.0f, 40.0f, 15.0f, 22.0f);
		Check(solved.valid && Near(solved.clampedLength, 62.0f)
			&& Near(solved.unreachableGapLength, 3.0f),
			"physical droop reports unreachable support");
	}
	{
		RenderTravelSolution render = ClampRenderTravel(17.31f, 8.0f, 6.0f);
		Check(render.valid && Near(render.applied, 8.0f)
			&& Near(render.penetration, 9.31f),
			"hard render clamp remains independent of the soft bump onset");
		render = ClampRenderTravel(-21.0f, 8.0f, 6.0f);
		Check(render.valid && Near(render.applied, -6.0f)
			&& Near(render.droopConflict, 15.0f),
			"visual droop remains independent of physical spring droop");
		RenderTravelSolution authority = ClampRenderTravel(-13.42f, 8.0f, 6.0f);
		RenderTravelSolution fallback = ClampRenderTravel(-27.0f - -9.0f,
			8.0f, 6.0f);
		Check(authority.valid && fallback.valid
			&& Near(authority.applied, -6.0f)
			&& Near(authority.droopConflict, 7.42f)
			&& Near(fallback.applied, -6.0f)
			&& Near(fallback.droopConflict, 12.0f),
			"authority and full-flight fallback share the visual envelope");
		Check(Near(AdvanceRenderTravel(-6.0f, 4.0f, 120.0f, 0.016f), 4.0f),
			"upward non-penetration applies immediately");
		Check(Near(AdvanceRenderTravel(4.0f, -4.0f, 120.0f, 0.025f), 1.0f),
			"downward wheel following is rate limited");
	}
	{
		RenderTravelSolution compression = ClampRenderTravel(7.87f, 4.75f, 2.5f);
		RenderTravelSolution droop = ClampRenderTravel(-6.0f, 4.75f, 2.5f);
		ContactReachSolution edge = ResolveContactReach(42.125f, 40.0f, 2.5f);
		ContactReachSolution beyond = ResolveContactReach(42.5f, 40.0f, 2.5f);
		Check(compression.valid && Near(compression.applied, 4.75f)
			&& Near(compression.penetration, 3.12f)
			&& droop.valid && Near(droop.applied, -2.5f)
			&& Near(droop.droopConflict, 3.5f)
			&& edge.valid && Near(edge.support, 0.5f)
			&& beyond.valid && Near(beyond.support, 0.0f),
			"old rusty bounds excessive compression, droop and unreachable support");
	}
	{
		ContactReachSolution compressed = ResolveContactReach(39.0f, 40.0f, 6.0f);
		ContactReachSolution ordinaryFront = ResolveContactReach(42.54f, 40.0f, 6.0f);
		ContactReachSolution ordinaryRear = ResolveContactReach(44.36f, 40.0f, 6.0f);
		ContactReachSolution fading = ResolveContactReach(45.625f, 40.0f, 6.0f);
		ContactReachSolution limit = ResolveContactReach(46.0f, 40.0f, 6.0f);
		ContactReachSolution exceptional = ResolveContactReach(49.90f, 40.0f, 6.0f);
		Check(compressed.valid && Near(compressed.support, 1.0f)
			&& ordinaryFront.valid && Near(ordinaryFront.support, 1.0f)
			&& ordinaryRear.valid && Near(ordinaryRear.support, 1.0f)
			&& fading.valid && Near(fading.support, 0.5f)
			&& limit.valid && Near(limit.support, 0.0f)
			&& exceptional.valid && Near(exceptional.support, 0.0f)
			&& Near(exceptional.excess, 3.90f),
			"recorded ordinary droop keeps support and exceptional terrain exceeds reach");
	}
	{
		Check(Near(ContactSupportForVisualReach(0.92f, 0.0f, false), 0.92f),
			"legacy physics ignores a visual-only droop conflict");
		Check(Near(ContactSupportForVisualReach(0.92f, 0.5f, true), 0.46f)
			&& Near(ContactSupportForVisualReach(0.92f, 0.0f, true), 0.0f),
			"contact authority alone binds support to visible reach");
		Check(Near(ContactSupportForVisualReach(1.2f, 1.0f, false), 0.0f)
			&& Near(ContactSupportForVisualReach(1.0f, -0.1f, true), 0.0f),
			"visual reach support rejects invalid inputs");
	}
	{
		CompressionLimitSolution front = ResolveCompressionLimit(
			40.0f - 17.31f, 40.0f, 8.0f, 1.0f);
		CompressionLimitSolution rear = ResolveCompressionLimit(
			40.0f - 18.0f, 40.0f, 8.0f, 0.955f);
		Check(front.valid && Near(front.requestedTravel, 17.31f)
			&& Near(front.excessLength, 9.31f)
			&& Near(front.penetration, 9.31f),
			"recorded front landing becomes chassis closure depth");
		Check(rear.valid && Near(rear.requestedTravel, 18.0f)
			&& Near(rear.excessLength, 10.0f)
			&& Near(rear.penetration, 9.55f),
			"recorded rear landing projects closure onto its contact normal");
		CompressionLimitSolution parentSolved = ResolveCompressionTravelLimit(
			17.31f, 8.0f, 0.95f);
		Check(parentSolved.valid && Near(parentSolved.excessLength, 9.31f)
			&& Near(parentSolved.penetration, 8.8445f),
			"final parent axis converts actual render excess to contact depth");
		CompressionLimitSolution clear = ResolveCompressionLimit(
			38.0f, 40.0f, 8.0f, 1.0f);
		Check(clear.valid && Near(clear.excessLength, 0)
			&& Near(clear.penetration, 0),
			"compression inside the arch adds no chassis constraint");
		Check(!ResolveCompressionLimit(38.0f, 40.0f, 8.0f, 0).valid,
			"degenerate compression axis fails closed");
	}
	{
		RenderTravelInvariant posed = VerifyRenderTravel(-15.0f, -9.0f,
			0.0f, -6.0f, 8.0f, 6.0f);
		RenderTravelInvariant flat = VerifyRenderTravel(-18.0f, -9.0f,
			3.0f, -6.0f, 8.0f, 6.0f);
		RenderTravelInvariant escaped = VerifyRenderTravel(-27.0f, -9.0f,
			0.0f, -18.0f, 8.0f, 6.0f);
		RenderTravelInvariant stale = VerifyRenderTravel(-10.0f, -9.0f,
			0.0f, -6.0f, 8.0f, 6.0f);
		Check(posed.valid && posed.withinBounds && posed.poseMatches
			&& flat.valid && flat.withinBounds && flat.poseMatches
			&& escaped.valid && !escaped.withinBounds
			&& Near(escaped.lowerViolation, 12.0f)
			&& stale.valid && stale.withinBounds && !stale.poseMatches
			&& Near(stale.poseError, 5.0f),
			"post-pose assertion normalizes flats and catches escape or stale writes");
	}
	{
		float delta = 0;
		Check(ParkedRootDelta(40.0f, 31.0f, 1.0f, 1.0f, delta)
			&& Near(delta, 9.0f),
			"parked root rises by the rest-contact length error");
		Check(ParkedRootDelta(40.0f, 36.0f, 0.8f, 0.8f, delta)
			&& Near(delta, 4.0f),
			"parked root correction preserves a sloped contact plane");
		Check(!ParkedRootDelta(40.0f, 36.0f, 1.0f, 0.49f, delta),
			"parked root rejects steep support");
	}

	printf("%s\n", failures ? "HARNESS FAIL" : "HARNESS PASS");
	return failures ? 1 : 0;
}
