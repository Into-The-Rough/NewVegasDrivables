#include "../dynamics/LandingFootprint.h"
#include <cstdio>
#include <limits>

using namespace LandingFootprint;
static int failures = 0;
static void Check(bool ok, const char* text)
{
	std::printf("%s %s\n", ok ? "PASS" : "FAIL", text);
	if (!ok) failures++;
}
static void Ground(Sample (&samples)[kWheelCount], const Pose& pose, float gx = 0, float gy = 0)
{
	for (unsigned i = 0; i < kWheelCount; i++) {
		samples[i] = Sample();
		samples[i].valid = samples[i].support = true;
		Vec3 offset = WheelOffset(pose, i);
		samples[i].groundZ = gx * offset.x + gy * offset.y;
		samples[i].normal = { -gx, -gy, 1 };
	}
}
int main()
{
	Pose pose;
	pose.position.z = 100;
	Sample samples[kWheelCount];
	Ground(samples, pose);
	Result flat = Evaluate(pose, samples);
	Check(flat.status == kSafe && flat.supportedWheels == 4 && std::fabs(flat.gap - 100) < 0.001f
		&& std::fabs(flat.restOriginZ - 32) < 0.001f, "flat terrain preserves the measured 32-unit landing datum");
	Check(flat.wheelSpreadGu < 5.3f && flat.unevenGu == 0, "native unloaded wheel-height differences are accepted");
	Ground(samples, pose, 0.03f);
	Result gentle = Evaluate(pose, samples);
	Check(gentle.status == kSafe && gentle.slopeDegrees > 1.7f && gentle.slopeDegrees < 1.8f,
		"a gentle continuous slope supports all four wheel patches");
	for (unsigned i = 0; i < kWheelCount; i++)
		Check(gentle.restOriginZ + WheelOffset(pose, i).z > samples[i].groundZ,
			"accepted landing height keeps each deployed wheel above its own terrain");
	Ground(samples, pose, 0.2f);
	Check(Evaluate(pose, samples).status == kSlope, "steep ramps cannot certify a landing");
	Ground(samples, pose);
	samples[2].normal = { 0.5f,0,1 };
	Check(Evaluate(pose, samples).status == kSlope, "local steep geometry is rejected even with four level hit heights");
	Ground(samples, pose);
	samples[0].groundZ += 30;
	Check(Evaluate(pose, samples).status == kUneven, "a wheel-sized rock fails the nonplanar footprint test");
	Ground(samples, pose);
	samples[3].support = false;
	Result edge = Evaluate(pose, samples);
	Check(edge.status == kEdge && edge.supportedWheels == 3, "one wheel beyond a ledge cannot inherit central hull support");
	samples[3].valid = false;
	Check(Evaluate(pose, samples).status == kUnknown, "an unexecuted or failed query is unknown, never a safe edge");
	Ground(samples, pose);
	samples[1].obstructed = true;
	Check(Evaluate(pose, samples).status == kObstructed, "actors vehicles and clutter above support block landing assistance");
	const float scales[] = { 0.5f, 2.0f };
	for (float scale : scales) {
		Pose scaled = pose;
		scaled.scale = scale;
		Ground(samples, scaled);
		Check(std::fabs(Evaluate(scaled, samples).restOriginZ - 32 * scale) < 0.001f,
			"landing datum follows loaded model scale");
	}
	Pose turned = pose;
	turned.basis[0] = turned.basis[4] = 0;
	turned.basis[1] = 1; turned.basis[3] = -1;
	Vec3 front = WheelOffset(turned, 3);
	Check(std::fabs(front.x + kWheels[3].y) < 0.001f && std::fabs(front.y - kWheels[3].x) < 0.001f,
		"native column-major basis moves the forward wheel correctly through a quarter turn");
	Check(!Current(pose, turned, 0.01f), "yaw invalidates an old footprint before it can certify another surface");
	Pose changed = pose;
	changed.position.x += 25;
	Check(!Current(pose, changed, 0.01f), "moving off a narrow ledge expires old wheel samples");
	changed = pose; changed.position.z -= 70;
	Check(Current(pose, changed, 0.1f), "ordinary descent retains a current ground datum");
	changed.position.z -= 1000;
	Check(!Current(pose, changed, 0.1f), "vertical warp cannot preserve a landing site");
	Check(!Current(pose, pose, 0.5f), "stale support expires while query scheduling is delayed");
	FlightShell::CastResult cast;
	cast.valid = cast.hasSupport = cast.hasObstruction = true;
	cast.supportNormal = { 0,0,1 };
	cast.supportFraction = cast.obstructionFraction = 0.5f;
	Sample classified = Classify(cast, 101.35f, 200, 1);
	Check(classified.valid && classified.support && !classified.obstructed
		&& std::fabs(classified.groundZ) < 0.0001f, "Havok fraction removes box half height and convex radius exactly once");
	cast.trafficVeto = true; cast.trafficFraction = 0.25f;
	Check(Classify(cast, 101.35f, 200, 1).obstructed, "traffic above the candidate surface vetoes landing");
	cast.trafficFraction = 0.75f;
	Check(!Classify(cast, 101.35f, 200, 1).obstructed, "traffic beneath a solid roof does not invalidate that roof");
	cast.trafficVeto = false; cast.obstructionFraction = 0.25f;
	Check(Classify(cast, 101.35f, 200, 1).obstructed, "closer movable clutter cannot masquerade as the static ground below it");
	cast.supportFraction = std::numeric_limits<float>::quiet_NaN();
	Check(!Classify(cast, 101.35f, 200, 1).valid, "nonfinite engine output cannot certify support");
	Ground(samples, pose); samples[2].groundZ = std::numeric_limits<float>::infinity();
	Check(Evaluate(pose, samples).status == kUnknown, "invalid terrain heights fail closed");
	Vec3 centre = SearchOffset(0);
	Check(centre.x == 0 && centre.y == 0 && kSearchSites == 41, "a search starts at its centre and has five rings of eight");
	bool rings = true, apart = true;
	for (unsigned site = 1; site < kSearchSites; ++site) {
		Vec3 at = SearchOffset(site);
		float radius = std::sqrt(at.x * at.x + at.y * at.y);
		float ring = (1 + (site - 1) / kSearchSpokes) * kSearchStepGu;
		rings = rings && at.z == 0 && std::fabs(radius - ring) < 0.01f;
		for (unsigned other = 0; other < site; ++other) {
			Vec3 to = SearchOffset(other);
			//the tightest pair is neighbours on the first ring
			apart = apart && std::sqrt((at.x - to.x) * (at.x - to.x) + (at.y - to.y) * (at.y - to.y)) > 0.75f * kSearchStepGu;
		}
	}
	Check(rings, "each ring of the search lies a step further out than the last");
	Check(apart, "no two sites of the search crowd one another");
	Vec3 past = SearchOffset(kSearchSites);
	Check(past.x == 0 && past.y == 0, "a site past the last ring is the centre");
	return failures ? 1 : 0;
}
