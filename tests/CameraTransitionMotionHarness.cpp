#include "../camera/CameraTransitionMotion.h"
#include "../camera/VehicleCameraState.h"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <limits>
#include <string>

#ifdef _MSC_VER
#include "../internal/prefix.h"
using TestVector = NiVector3;
#else
struct TestVector
{
	float x, y, z;
	//make accidental reliance on a zeroing constructor fail deterministically
	TestVector() : x(54382.9f), y(151578.8f), z(4666.1f) {}
	TestVector(float a, float b, float c) : x(a), y(b), z(c) {}
};
#endif

using Correction = CameraTransitionMotion::CollisionCorrection<TestVector>;
static int failures = 0;

static void Check(bool pass, const char* name)
{
	std::printf("%s %s\n", pass ? "PASS" : "FAIL", name);
	if (!pass) failures++;
}

static float Distance(const TestVector& a, const TestVector& b)
{
	float x = a.x - b.x, y = a.y - b.y, z = a.z - b.z;
	return std::sqrt(x * x + y * y + z * z);
}

static TestVector Apply(const TestVector& base, const Correction& correction, float progress)
{
	float weight = CameraTransitionMotion::CollisionWeight(progress);
	return { base.x + correction.offset.x * weight,
		base.y + correction.offset.y * weight, base.z + correction.offset.z * weight };
}

static void CheckRate(float dt)
{
	Correction correction;
	bool bounded = true;
	for (int i = 0; i < 300; i++) {
		TestVector before = correction.offset;
		TestVector target = i % 3 == 0 ? TestVector{ 400, -300, 200 }
			: i % 3 == 1 ? TestVector{ 0, 0, 0 } : TestVector{ -300, 400, -200 };
		correction.Update(target, dt);
		bounded &= Distance(before, correction.offset)
			<= CameraTransitionMotion::kCorrectionSpeed * dt + 0.001f;
	}
	Check(bounded, "alternating hits, misses and hit directions have bounded correction speed");
	correction = {};
	for (float t = 0; t < 2.0f; t += dt) correction.Update({ 300, -400, 0 }, dt);
	Check(Distance(correction.offset, { 300, -400, 0 }) < 1.0f,
		"persistent obstruction converges at this frame rate");
	float previous = Distance(correction.offset, { 0, 0, 0 });
	bool monotonic = true;
	for (float t = 0; t < 2.0f; t += dt) {
		correction.Update({ 0, 0, 0 }, dt);
		float distance = Distance(correction.offset, { 0, 0, 0 });
		monotonic &= distance <= previous;
		previous = distance;
	}
	Check(monotonic && previous < 1.0f, "clear path releases without an outward rebound");
}

static void CheckSingleFrame(float dt)
{
	using namespace CameraTransitionMotion;
	float share = 1 - std::exp(-kCorrectionResponse * dt);
	bool bounded = true;
	for (float size : {8.0f, 40.0f, 400.0f}) {
		Correction hit;
		hit.Update({size, 0, 0}, dt);
		float moved = Distance(hit.offset, {0, 0, 0});
		bounded &= moved <= share * size + 0.001f && moved <= kCorrectionSpeed * dt + 0.001f;
		Correction miss;
		for (float t = 0; t < 2.0f; t += dt) miss.Update({size, 0, 0}, dt);
		TestVector held = miss.offset;
		miss.Update({0, 0, 0}, dt);
		moved = Distance(held, miss.offset);
		bounded &= moved <= share * size + 0.001f && moved <= kCorrectionSpeed * dt + 0.001f;
	}
	char name[160];
	std::snprintf(name, sizeof name,
		"%.0f Hz: a one-frame hit or miss moves the applied offset by at most %.0f%% of the change and %.1f units",
		1 / dt, share * 100, kCorrectionSpeed * dt);
	Check(bounded, name);
}

static void Replay(const char* path)
{
	std::ifstream input(path);
	Check(input.good(), "captured exit trace opens");
	Correction correction;
	TestVector previous, previousOld;
	unsigned current = 0, groups = 0, rows = 0, spikes = 0, endpoints = 0;
	float worst = 0, oldWorst = 0;
	std::string line;
	while (std::getline(input, line)) {
		if (line.empty() || line[0] == '#') continue;
		unsigned trace, frame;
		float dt, time;
		TestVector base, old, requested;
		int fields = std::sscanf(line.c_str(), "%u,%u,%f,%f,%f,%f,%f,%f,%f,%f,%f,%f,%f",
			&trace, &frame, &dt, &time, &base.x, &base.y, &base.z,
			&old.x, &old.y, &old.z, &requested.x, &requested.y, &requested.z);
		if (fields != 13) {
			Check(false, "captured row parses");
			return;
		}
		rows++;
		if (trace != current) {
			current = trace;
			groups++;
			correction = {};
			previous = base;
			previousOld = old;
			continue;
		}
		correction.Update(requested, dt);
		TestVector output = Apply(base, correction, time / 0.74f);
		float move = Distance(output, previous);
		float oldMove = Distance(old, previousOld);
		worst = std::max(worst, move);
		oldWorst = std::max(oldWorst, oldMove);
		if (oldMove > 100) {
			spikes++;
			std::printf("trace %u frame %u: old %.2f, filtered %.2f units\n", trace, frame, oldMove, move);
			Check(move < 40, "captured collision spike is removed");
		}
		if (time >= 0.74f) {
			endpoints++;
			Check(Distance(output, base) == 0, "final camera equals the live engine target");
		}
		previous = output;
		previousOld = old;
	}
	std::printf("replayed %u frames, %u exits: peak %.2f -> %.2f units\n",
		rows, groups, oldWorst, worst);
	Check(groups == 3 && rows == 169 && spikes == 6 && endpoints == 3,
		"all three captured exits and six snap edges were exercised");
	Check(worst < 80 && oldWorst > 400, "replay removes large camera discontinuities");
}

struct Pose {
	float p[3];
	float r[9];
};

struct Quat {
	float w, x, y, z;
};

//column 0 right, 1 forward, 2 up, pitch positive looks down
static Pose Look(float yaw, float pitch, const float* at)
{
	float sy = std::sin(yaw), cy = std::cos(yaw), sp = std::sin(pitch), cp = std::cos(pitch);
	float right[3] = {cy, -sy, 0}, forward[3] = {sy * cp, cy * cp, -sp}, up[3] = {sy * sp, cy * sp, cp};
	Pose pose;
	for (int i = 0; i < 3; i++) {
		pose.p[i] = at[i];
		pose.r[i * 3] = right[i];
		pose.r[i * 3 + 1] = forward[i];
		pose.r[i * 3 + 2] = up[i];
	}
	return pose;
}

static Pose Orbit(float yaw, float pitch, const float* pivot, float distance)
{
	Pose pose = Look(yaw, pitch, pivot);
	for (int i = 0; i < 3; i++) pose.p[i] -= pose.r[i * 3 + 1] * distance;
	return pose;
}

static Quat ToQuat(const float* m)
{
	Quat q;
	float trace = m[0] + m[4] + m[8];
	if (trace > 0) {
		float s = std::sqrt(trace + 1) * 2;
		q = {0.25f * s, (m[7] - m[5]) / s, (m[2] - m[6]) / s, (m[3] - m[1]) / s};
	} else if (m[0] > m[4] && m[0] > m[8]) {
		float s = std::sqrt(1 + m[0] - m[4] - m[8]) * 2;
		q = {(m[7] - m[5]) / s, 0.25f * s, (m[1] + m[3]) / s, (m[2] + m[6]) / s};
	} else if (m[4] > m[8]) {
		float s = std::sqrt(1 + m[4] - m[0] - m[8]) * 2;
		q = {(m[2] - m[6]) / s, (m[1] + m[3]) / s, 0.25f * s, (m[5] + m[7]) / s};
	} else {
		float s = std::sqrt(1 + m[8] - m[0] - m[4]) * 2;
		q = {(m[3] - m[1]) / s, (m[2] + m[6]) / s, (m[5] + m[7]) / s, 0.25f * s};
	}
	return q;
}

static void Blend(const Pose& a, const Pose& b, float t, Pose& out)
{
	for (int i = 0; i < 3; i++) out.p[i] = a.p[i] + (b.p[i] - a.p[i]) * t;
	Quat qa = ToQuat(a.r), qb = ToQuat(b.r);
	float dot = qa.w * qb.w + qa.x * qb.x + qa.y * qb.y + qa.z * qb.z;
	if (dot < 0) {
		qb = {-qb.w, -qb.x, -qb.y, -qb.z};
		dot = -dot;
	}
	float wa = 1 - t, wb = t;
	if (dot < 0.9995f) {
		float angle = std::acos(dot), s = std::sin(angle);
		wa = std::sin((1 - t) * angle) / s;
		wb = std::sin(t * angle) / s;
	}
	Quat q = {qa.w * wa + qb.w * wb, qa.x * wa + qb.x * wb, qa.y * wa + qb.y * wb, qa.z * wa + qb.z * wb};
	float n = std::sqrt(q.w * q.w + q.x * q.x + q.y * q.y + q.z * q.z);
	q = {q.w / n, q.x / n, q.y / n, q.z / n};
	float* m = out.r;
	m[0] = 1 - 2 * (q.y * q.y + q.z * q.z);
	m[1] = 2 * (q.x * q.y - q.w * q.z);
	m[2] = 2 * (q.x * q.z + q.w * q.y);
	m[3] = 2 * (q.x * q.y + q.w * q.z);
	m[4] = 1 - 2 * (q.x * q.x + q.z * q.z);
	m[5] = 2 * (q.y * q.z - q.w * q.x);
	m[6] = 2 * (q.x * q.z - q.w * q.y);
	m[7] = 2 * (q.y * q.z + q.w * q.x);
	m[8] = 1 - 2 * (q.x * q.x + q.y * q.y);
}

static float ForwardGap(const Pose& a, const Pose& b)
{
	float dot = a.r[1] * b.r[1] + a.r[4] * b.r[4] + a.r[7] * b.r[7];
	return std::acos(std::max(-1.0f, std::min(1.0f, dot))) * 57.2957795f;
}

static float PoseError(const Pose& a, const Pose& b)
{
	float error = 0;
	for (int i = 0; i < 3; i++) error = std::max(error, std::fabs(a.p[i] - b.p[i]));
	for (int i = 0; i < 9; i++) error = std::max(error, std::fabs(a.r[i] - b.r[i]) * 100);
	return error;
}

static Pose Carry(const Pose& source, const Pose& start, const Pose& live)
{
	float position[3], rotation[9];
	CameraTransitionMotion::SourceInTarget(source.p, source.r, start.p, start.r, position, rotation);
	Pose carried;
	CameraTransitionMotion::CarriedSource(position, rotation, live.p, live.r, carried.p, carried.r);
	return carried;
}

static Pose LookPose(float yaw, float pitch, const float* pivot)
{
	Pose pose;
	CameraTransitionMotion::LookFrame(yaw, pitch, pivot, pose.p, pose.r);
	return pose;
}

static void CheckCarriedSource(const char* path)
{
	const float pivot[3] = {-67233.6f, 74.9f, 8509.4f};
	Pose source = Look(0.726f, -0.357f, pivot);
	bool roundTrip = true;
	for (int i = 0; i < 24; i++) {
		Pose target = Orbit(i * 0.53f, -1.2f + i * 0.1f, pivot, 60.0f + 10 * i);
		roundTrip &= PoseError(Carry(source, target, target), source) < 0.01f;
	}
	Check(roundTrip, "a source carried by an unmoved target stays exactly where it was");
	Pose start = Orbit(2.543f, 0.26f, pivot, 260), turned = Orbit(2.543f + 1.2f, 0.26f, pivot, 260);
	Pose carried = Carry(Look(0.726f, -0.357f, pivot), start, turned);
	Check(PoseError(carried, Look(0.726f + 1.2f, -0.357f, pivot)) < 0.05f,
		"a look turn round the rider turns the source the same way about the same pivot");
	bool sameFrame = true;
	for (int i = 0; i < 24; i++)
		sameFrame &= PoseError(LookPose(i * 0.53f, -1.2f + i * 0.1f, pivot), Look(i * 0.53f, -1.2f + i * 0.1f, pivot)) < 0.001f;
	Check(sameFrame, "the look frame has the ride camera's axes, right, forward and up");

	std::ifstream input(path);
	Check(input.good(), "captured horse mount look trace opens");
	constexpr float kClimb = 1.667f;
	float time = 0, newWorst = 0, firstGap = -1, newLag = 0, oldShare = 0;
	bool monotonic = true, started = false;
	Pose capture, target, captureLook, look;
	unsigned frames = 0, early = 0;
	std::string line;
	while (std::getline(input, line)) {
		if (line.empty() || line[0] == '#') continue;
		unsigned frame;
		float dt, pitch, yaw;
		if (std::sscanf(line.c_str(), "%u,%f,%f,%f", &frame, &dt, &pitch, &yaw) != 4) {
			Check(false, "captured look row parses");
			return;
		}
		target = Orbit(yaw, pitch, pivot, 260);
		look = LookPose(yaw, pitch, pivot);
		if (!started) {
			capture = target;
			captureLook = look;
			started = true;
		}
		time = std::min(kClimb, time + dt);
		float u = time / kClimb, eased = u * u * (3 - 2 * u);
		//the same climb with the look left where it was, the difference is what the look moved
		Pose oldPose, newPose, oldStill, newStill;
		Blend(source, target, eased, oldPose);
		Blend(source, capture, eased, oldStill);
		Blend(Carry(source, captureLook, look), target, eased, newPose);
		Blend(source, capture, eased, newStill);
		float moved = ForwardGap(target, capture);
		float newGap = ForwardGap(newPose, target);
		if (firstGap < 0) firstGap = newGap;
		monotonic &= newGap <= firstGap * (1 - eased) + 0.5f;
		newWorst = std::max(newWorst, newGap);
		if (moved > 20 && u < 0.4f) {
			early++;
			newLag = std::max(newLag, PoseError(newPose, Carry(newStill, captureLook, look)));
			oldShare = std::max(oldShare, ForwardGap(oldPose, oldStill) / moved);
		}
		frames++;
	}
	Pose end;
	Blend(Carry(source, captureLook, look), target, 1, end);
	std::printf("horse climb replay %u frames, %u early frames with the look moved over 20 deg: old view shows at most %.0f%% of it, carried view off the moved still view by %.3f\n",
		frames, early, oldShare * 100, newLag);
	Check(frames == 125 && early > 10, "the whole logged climb was replayed");
	Check(oldShare < 0.25f, "the logged climb reproduces the view ignoring the player's look early in the blend");
	Check(newLag < 0.05f, "with the source carried, the view is the still-look view moved exactly as the look moved the ride camera");
	Check(monotonic && newWorst <= firstGap + 0.5f, "the framing gap to the ride camera only closes");
	Check(PoseError(end, target) < 0.01f, "the carried blend ends exactly on the live ride camera");
}

static void CheckSettlingRideCamera(const char* path)
{
	std::ifstream input(path);
	Check(input.good(), "captured settling ride camera trace opens");
	constexpr float kClimb = 1.667f;
	Pose source, start, startLook, previousOld, previousNew, target;
	bool haveSource = false, started = false;
	float time = 0, oldFirst = 0, newFirst = 0, oldPeak = 0, newPeak = 0;
	unsigned frames = 0;
	std::string line;
	while (std::getline(input, line)) {
		if (line.empty() || line[0] == '#') continue;
		float v[19];
		int n = std::sscanf(line.c_str(), "%f,%f,%f,%f,%f,%f,%f,%f,%f,%f,%f,%f,%f,%f,%f,%f,%f,%f,%f", &v[0], &v[1],
			&v[2], &v[3], &v[4], &v[5], &v[6], &v[7], &v[8], &v[9], &v[10], &v[11], &v[12], &v[13], &v[14], &v[15],
			&v[16], &v[17], &v[18]);
		if (!haveSource) {
			if (n != 12) break;
			for (int i = 0; i < 3; i++) source.p[i] = v[i];
			for (int i = 0; i < 9; i++) source.r[i] = v[3 + i];
			haveSource = true;
			continue;
		}
		if (n != 19) {
			Check(false, "captured settling row parses");
			return;
		}
		for (int i = 0; i < 3; i++) target.p[i] = v[7 + i];
		for (int i = 0; i < 9; i++) target.r[i] = v[10 + i];
		Pose look = LookPose(v[3], v[2], &v[4]);
		if (!started) {
			start = target;
			startLook = look;
			started = true;
		}
		time = std::min(kClimb, time + v[1]);
		float u = time / kClimb, eased = u * u * (3 - 2 * u);
		//carried by the whole ride camera, its own settling swings the far source round
		Pose oldPose, newPose;
		Blend(Carry(source, start, target), target, eased, oldPose);
		Blend(Carry(source, startLook, look), target, eased, newPose);
		if (frames) {
			float oldStep = Distance({oldPose.p[0], oldPose.p[1], oldPose.p[2]}, {previousOld.p[0], previousOld.p[1], previousOld.p[2]});
			float newStep = Distance({newPose.p[0], newPose.p[1], newPose.p[2]}, {previousNew.p[0], previousNew.p[1], previousNew.p[2]});
			if (frames == 1) {
				oldFirst = oldStep;
				newFirst = newStep;
			}
			if (u < 0.2f) {
				oldPeak = std::max(oldPeak, oldStep);
				newPeak = std::max(newPeak, newStep);
			}
		} else Check(PoseError(newPose, source) < 0.01f, "the settling climb starts exactly on the held view");
		previousOld = oldPose;
		previousNew = newPose;
		frames++;
	}
	std::printf("settling ride camera replay %u frames: first blend step %.1f -> %.1f units, peak over the first fifth %.1f -> %.1f\n",
		frames, oldFirst, newFirst, oldPeak, newPeak);
	Check(haveSource && frames > 100, "the whole logged settling climb was replayed");
	Check(oldFirst > 15, "the logged climb reproduces the kick when the source rides the settling camera");
	Check(newFirst < 1, "carried by the look alone, the view leaves the held pose from rest");
}

int main(int argc, char** argv)
{
	using namespace CameraTransitionMotion;
	Check(CollisionWeight(0) == 0 && CollisionWeight(0.12f) == 0
		&& CollisionWeight(1) == 0 && CollisionWeight(1.1f) == 0,
		"collision contribution is zero at both handoff endpoints");
	Check(CollisionWeight(0.4f) == 1 && CollisionWeight(0.999f) < 0.00004f,
		"collision contribution fades with zero terminal slope");
	bool entryUnchanged = true;
	for (int i = 0; i <= 1000; i++) {
		float progress = i / 1000.0f;
		float edge = progress < 0.32f ? (progress - 0.12f) / 0.20f : (1 - progress) / 0.20f;
		edge = std::max(0.0f, std::min(1.0f, edge));
		float old = edge * edge * (3 - 2 * edge);
		entryUnchanged &= std::fabs(CollisionWeight(progress, 0.20f) - old) < 0.00001f;
	}
	Check(entryUnchanged, "entry collision weighting retains its accepted timing");
	for (float dt : { 1.0f / 30, 1.0f / 60, 1.0f / 144, 0.1f }) CheckRate(dt);
	for (float dt : {1.0f / 30, 1.0f / 144}) CheckSingleFrame(dt);
	Correction correction;
	Check(Distance(correction.offset, { 0, 0, 0 }) == 0,
		"correction explicitly initializes all vector coordinates");
	correction.Update({ 411, 0, 0 }, 1.0f / 60);
	Check(Distance(correction.offset, { 0, 0, 0 }) <= 6.001f, "one-frame 411-unit hit cannot relocate the view");
	TestVector saved = correction.offset;
	float nan = std::numeric_limits<float>::quiet_NaN();
	for (float dt : { 0.0f, -0.1f, 1.0f, nan }) correction.Update({ 900, 0, 0 }, dt);
	correction.Update({ nan, 0, 0 }, 1.0f / 60);
	Check(Distance(saved, correction.offset) == 0, "invalid time or hit retains the previous correction");
	TestVector base{ 100, 200, 300 }, moving{ 110, 230, 305 };
	Check(Distance(Apply(base, correction, 1), base) == 0
		&& Distance(Apply(moving, correction, 1), moving) == 0,
		"live movement is not blended a second time at release");
	correction = {};
	Check(Distance(correction.offset, { 0, 0, 0 }) == 0, "next transition has no stale collision correction");
	bool active = true;
	float time = 0.389f;
	if (VehicleCamera::CancelTransitionOnStop(false, 0)) active = false;
	Check(active && time < 0.740f, "npc teardown cannot abort the captured half-finished player handoff");
	if (VehicleCamera::CancelTransitionOnStop(true, 2)) active = false;
	Check(active, "normal player dismount teardown preserves its camera blend");
	Replay(argc > 1 ? argv[1] : "tests/data/CarExitCameraTrace.csv");
	CheckCarriedSource(argc > 2 ? argv[2] : "tests/data/HorseMountLookTrace.csv");
	CheckSettlingRideCamera(argc > 3 ? argv[3] : "tests/data/HorseMountSettleTrace.csv");
	return failures ? 1 : 0;
}
