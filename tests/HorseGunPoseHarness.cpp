#include "../drivables/HorseGunPosePolicy.h"

#include <cmath>
#include <cstdio>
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

static float Length(const HorseGunPosePolicy::Quaternion& q)
{
	return std::sqrt(q.w * q.w + q.x * q.x + q.y * q.y + q.z * q.z);
}

static HorseGunPosePolicy::Quaternion Yaw(float degrees)
{
	float half = degrees * HorseGunPosePolicy::kPi / 360.0f;
	return { std::cos(half), 0, 0, std::sin(half) };
}

int main()
{
	{
		using namespace HorseGunPosePolicy;
		const float dt = 1.0f / 60.0f, left = kMountedPoseYawLimit, right = -kMountedPoseYawLimit;
		float yaw = left, last = left;
		unsigned frames = 0;
		bool steady = true, throughFront = false;
		while (yaw != right && frames < 600) {
			yaw = FollowMountedAimYaw(yaw, right, dt);
			steady = steady && yaw < last && last - yaw <= kMountedPoseYawRate * dt + 0.0001f;
			throughFront = throughFront || (last > 0 && yaw <= 0);
			last = yaw;
			++frames;
		}
		Check(yaw == right && steady && throughFront && frames >= 12 && frames <= 24,
			"an aim that flips across the back swings the pose through the front in a quarter to a third of a second");
		Check(FollowMountedAimYaw(0.2f, 0.21f, dt) == 0.21f && FollowMountedAimYaw(-0.5f, -0.48f, dt) == -0.48f,
			"an aim within one step is reached at once");
		Check(FollowMountedAimYaw(0.4f, -0.9f, 0) == 0.4f && FollowMountedAimYaw(0.4f, -0.9f, -1) == 0.4f
				&& FollowMountedAimYaw(0.4f, -0.9f, std::numeric_limits<float>::quiet_NaN()) == 0.4f,
			"no time passed leaves the pose where it is");
		Check(FollowMountedAimYaw(std::numeric_limits<float>::quiet_NaN(), 0.3f, dt) == 0.3f
				&& FollowMountedAimYaw(0.3f, std::numeric_limits<float>::infinity(), 10) == 0.0f,
			"a lost pose takes the aim, a lost aim eases the pose to the front");
		Check(Near(FollowMountedAimYaw(1.0f, -1.0f, 5.0f), 1.0f - kMountedPoseYawRate * 0.1f),
			"a long frame moves the pose no further than a tenth of a second's worth");
	}

	using namespace HorseGunPosePolicy;
	Check(Near(kMountedPoseYawLimit * 180.0f / kPi, 75.0f)
		&& Near(kMountedFireYawLimit * 180.0f / kPi, 90.0f),
		"mounted pose stops at seventy-five and fire reaches broadside");
	Check(MountedAimWithinFireArc(0)
		&& MountedAimWithinFireArc(-kMountedFireYawLimit)
		&& MountedAimWithinFireArc(kMountedFireYawLimit),
		"mounted fire arc includes forward and both endpoints");
	Check(!MountedAimWithinFireArc(kMountedFireYawLimit + 0.001f)
		&& !MountedAimWithinFireArc(-kMountedFireYawLimit - 0.001f),
		"mounted fire arc rejects both rearward sides");
	Check(!MountedAimWithinFireArc(std::numeric_limits<float>::quiet_NaN()),
		"mounted fire arc rejects a non-finite bearing");
	Check(Near(ClampMountedAimYaw(kMountedPoseYawLimit * 0.5f),
		kMountedPoseYawLimit * 0.5f)
		&& Near(ClampMountedAimYaw(kPi), kMountedPoseYawLimit)
		&& Near(ClampMountedAimYaw(-kPi), -kMountedPoseYawLimit)
		&& Near(ClampMountedAimYaw(std::numeric_limits<float>::infinity()), 0),
		"mounted pose clamp preserves valid aim and bounds both sides");
	SectorBlend blend = SelectSector(-kPi);
	Check(blend.lower == 0 && Near(blend.amount, 0),
		"negative rear endpoint selects back-right");
	blend = SelectSector(-kPi * 0.5f);
	Check(blend.lower == 0 && Near(blend.amount, 1),
		"negative quarter turn selects right");
	blend = SelectSector(0);
	Check(blend.lower == 1 && Near(blend.amount, 1),
		"zero yaw selects forward");
	blend = SelectSector(kPi * 0.5f);
	Check(blend.lower == 2 && Near(blend.amount, 1),
		"positive quarter turn selects left");
	blend = SelectSector(kPi);
	Check(blend.lower == 3 && Near(blend.amount, 1),
		"positive rear endpoint selects back-left");
	blend = SelectSector(-kPi * 0.75f);
	Check(blend.lower == 0 && Near(blend.amount, 0.5f),
		"back-right midpoint blends adjacent clips");
	blend = SelectSector(kPi * 0.75f);
	Check(blend.lower == 3 && Near(blend.amount, 0.5f),
		"back-left midpoint blends adjacent clips");
	blend = SelectSector(std::numeric_limits<float>::quiet_NaN());
	Check(blend.lower == 1 && Near(blend.amount, 1),
		"non-finite yaw falls back to forward");
	bool bounded = true;
	for (unsigned i = 0; i <= 20000; ++i) {
		float yaw = -kPi + 2.0f * kPi * (float)i / 20000.0f;
		blend = SelectSector(yaw);
		bounded = bounded && blend.lower < 4 && blend.amount >= 0 && blend.amount <= 1;
	}
	Check(bounded, "dense yaw sweep never blends across the rear seam");

	Quaternion out;
	Check(BlendQuaternion(Yaw(20), Yaw(80), 0, out)
		&& Near(std::fabs(out.w * Yaw(20).w + out.z * Yaw(20).z), 1),
		"quaternion blend preserves the first endpoint");
	Check(BlendQuaternion(Yaw(20), Yaw(80), 1, out)
		&& Near(std::fabs(out.w * Yaw(80).w + out.z * Yaw(80).z), 1),
		"quaternion blend preserves the second endpoint");
	Quaternion q = Yaw(70);
	Quaternion negative = { -q.w, -q.x, -q.y, -q.z };
	Check(BlendQuaternion(q, negative, 0.5f, out) && Near(Length(out), 1)
		&& Near(std::fabs(out.w * q.w + out.z * q.z), 1),
		"opposite quaternion signs take the zero-length visual path");
	Quaternion oversized = { 1.0000002f, 0, 0, 0 };
	Check(BlendQuaternion(oversized, oversized, 0.5f, out)
		&& Near(Length(out), 1),
		"slightly over-unit source rotations remain finite and normalized");
	Quaternion almost = { 1.0f, 0.00001f, 0, 0 };
	Check(BlendQuaternion({ 1, 0, 0, 0 }, almost, 0.5f, out)
		&& Near(Length(out), 1),
		"near-identical rotations use the safe normalized path");
	Check(BlendQuaternion(Yaw(170), Yaw(-170), 0.5f, out)
		&& Near(std::fabs(out.z), 1, 0.002f) && Near(std::fabs(out.w), 0, 0.002f),
		"cross-seam rotations take the shortest arc through rear");
	Check(!BlendQuaternion({ 0, 0, 0, 0 }, Yaw(0), 0.5f, out),
		"invalid source rotation is rejected");
	return failures ? 1 : 0;
}
