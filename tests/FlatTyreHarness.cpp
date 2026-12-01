#include "../dynamics/DynamicsCore.h"
#include "../dynamics/FlatTyre.h"
#include "../dynamics/TyreDeformation.h"
#include <cmath>
#include <cstdio>
#include <cstring>

static int failures = 0;

static void Check(bool pass, const char* name)
{
	std::printf("%s %s\n", pass ? "PASS" : "FAIL", name);
	if (!pass) failures++;
}

static bool Near(float a, float b, float tolerance = 0.01f) { return std::fabs(a - b) <= tolerance; }

struct Vehicle {
	const char* name;
	float radius, bead, clearance, bumpTravel;
	float grip, lowG, highG, blendStart, blendEnd;
};

//kart rear axle and handling from racing.karts, highwayman Vehicle13, motorcycle rig radius and bead
static const Vehicle kKart = {"kart", 13.8208f, 8.29f, 5.0f, 2.0f, 1.3f, 1.1f, 1.15f, 6, 22};
static const Vehicle kHighwayman = {"highwayman", 27.0f, 17.0f, 22.0f, 8.0f, 1.15f, 0.48f, 0.68f, 8, 25};
static const Vehicle kMotorcycle = {"motorcycle", 32.55f, 17.9f, 20.0f, 7.5f, 1.15f, 0.75f, 1.30f, 8, 24};
constexpr float kShare = 0.5f;
constexpr float kOldFlatPull = 0.25f;
constexpr float kFlatPullG = 0.13f;

static float OldStanceDrop(float radius, float flat)
{
	using namespace TyreDeformation;
	return std::isfinite(radius) && radius > 0 ? radius * (1 - kBeadShare) * shape.collapse * Unit(flat) : 0;
}

static float Envelope(const Vehicle& v, float speed)
{
	return DrivingDynamics::ResolveSteeringEnvelope(speed, v.lowG, v.highG, v.blendStart, v.blendEnd, 1).lateralG;
}

static void Stance(const Vehicle& v, float expectBefore, float expectAfter)
{
	using namespace TyreDeformation;
	float limit = FlatTyre::StanceLimit(kShare, v.clearance);
	float before = StanceDrop(v.radius, 1);
	float after = StanceDrop(v.radius, 1, limit);
	float rim = Drop(v.radius, v.bead, 1);
	std::printf("  %s stance drop %.2f -> %.2f (rim %.2f, cap %.2f), hull clearance left %.2f -> %.2f against %.1f bump travel\n",
		v.name, before, after, rim, limit, v.clearance - before, v.clearance - after, v.bumpTravel);
	char name[96];
	std::snprintf(name, sizeof(name), "%s stance drop before %.2f", v.name, expectBefore);
	Check(Near(before, expectBefore), name);
	std::snprintf(name, sizeof(name), "%s stance drop after %.2f", v.name, expectAfter);
	Check(Near(after, expectAfter), name);
}

int main()
{
	using namespace TyreDeformation;
	std::printf("stance\n");
	Stance(kKart, 4.19f, 2.50f);
	Stance(kHighwayman, 8.19f, 8.19f);
	Stance(kMotorcycle, 9.88f, 9.88f);
	Check(kKart.clearance - StanceDrop(kKart.radius, 1) < kKart.bumpTravel
			&& kKart.clearance - StanceDrop(kKart.radius, 1, FlatTyre::StanceLimit(kShare, kKart.clearance)) > kKart.bumpTravel,
		"kart hull grounded inside its bump travel before, clear of it after");
	Check(kKart.clearance - Drop(kKart.radius, kKart.bead, 1) < 0.5f, "kart rim drop leaves under half a unit, as researched");

	bool identical = true;
	for (float radius = 5; radius <= 60; radius += 0.37f)
		for (float flat = -0.5f; flat <= 1.5f; flat += 0.05f) {
			float before = OldStanceDrop(radius, flat), after = StanceDrop(radius, flat);
			identical &= std::memcmp(&before, &after, sizeof(float)) == 0;
		}
	Check(identical, "uncapped stance drop is bit identical to the old formula");
	Check(StanceDrop(kKart.radius, 1, 0) == OldStanceDrop(kKart.radius, 1)
			&& StanceDrop(kKart.radius, 1, -3) == OldStanceDrop(kKart.radius, 1)
			&& StanceDrop(kKart.radius, 1, NAN) == OldStanceDrop(kKart.radius, 1),
		"no, negative or invalid limit keeps the full drop");
	Check(FlatTyre::StanceLimit(kShare, 0) == 0 && FlatTyre::StanceLimit(0, 5) == 0
			&& FlatTyre::StanceLimit(kShare, -2) == 0 && FlatTyre::StanceLimit(NAN, 5) == 0,
		"unmeasured hull or zero share leaves the stance uncapped");
	float cap = FlatTyre::StanceLimit(kShare, kKart.clearance);
	Check(Near(StanceDrop(kKart.radius, 0.5f, cap), 1.25f, 0.001f) && StanceDrop(kKart.radius, 0, cap) == 0,
		"deflation scales linearly to the capped drop");

	std::printf("grip\n");
	float kartMu[4] = {kKart.grip, kKart.grip, kKart.grip, kKart.grip};
	float highwayMu[4] = {kHighwayman.grip, kHighwayman.grip, kHighwayman.grip, kHighwayman.grip};
	Check(FlatTyre::FlatAxleGrip(kartMu, 0, false, false) == 0, "no flat axle reports no grip cap");
	float kartAxle = FlatTyre::FlatAxleGrip(kartMu, 1u << 2, false, false);
	float highwayAxle = FlatTyre::FlatAxleGrip(highwayMu, 1u << 2, false, false);
	std::printf("  kart flat patch %.3f, flat axle mean %.3f, highwayman flat axle mean %.3f\n",
		kKart.grip * FlatTyre::kPoppedGrip, kartAxle, highwayAxle);
	Check(Near(kartAxle, 1.0075f, 0.001f), "kart rear flat axle averages 1.01");
	Check(Near(highwayAxle, 0.891f, 0.001f), "highwayman rear flat axle averages 0.89");
	Check(Near(FlatTyre::FlatAxleGrip(kartMu, (1u << 2) | (1u << 1), false, false), 1.0075f, 0.001f),
		"two flat axles report the worse one");
	Check(Near(FlatTyre::FlatAxleGrip(kartMu, 0x3, false, false), kKart.grip * FlatTyre::kPoppedGrip, 0.001f),
		"both tyres flat on an axle report the flat grip");
	float tandemMu[4] = {1, 1, 1, 1};
	float pair = std::sqrt(FlatTyre::kPoppedGrip);
	Check(Near(FlatTyre::PatchGrip(1u << 4, 2, true), pair, 0.0001f)
			&& Near(FlatTyre::PatchGrip((1u << 2) | (1u << 4), 2, true), FlatTyre::kPoppedGrip, 0.0001f)
			&& Near(FlatTyre::FlatAxleGrip(tandemMu, 1u << 5, true, false), (1 + pair) * 0.5f, 0.0001f)
			&& Near(FlatTyre::PatchGrip(1u << 4, 2, true, 0.81f), 0.9f, 0.0001f),
		"tandem bogie flats match the patch contact square root of the flat grip");
	float bikeMu[4] = {1.15f, 99, 1.15f, 99};
	Check(Near(FlatTyre::FlatAxleGrip(bikeMu, 1u << 2, false, true), 1.15f * FlatTyre::kPoppedGrip, 0.001f),
		"single track axles read only their one patch");
	float badMu[4] = {NAN, 0, -1, 1.2f};
	Check(FlatTyre::FlatAxleGrip(badMu, 0x3, false, false) == 0
			&& Near(FlatTyre::FlatAxleGrip(badMu, 0xC, false, false), 0.66f, 0.001f),
		"invalid surface samples are skipped");

	const float speeds[4] = {0, 10, 20, 35};
	for (float speed : speeds) {
		float kartBefore = Envelope(kKart, speed), kartAfter = FlatTyre::SteeringLimit(kartBefore, kartAxle);
		float highwayBefore = Envelope(kHighwayman, speed), highwayAfter = FlatTyre::SteeringLimit(highwayBefore, highwayAxle);
		std::printf("  %4.0f m/s steering limit kart %.3f -> %.3f g, highwayman %.3f -> %.3f g\n",
			speed, kartBefore, kartAfter, highwayBefore, highwayAfter);
		char name[96];
		std::snprintf(name, sizeof(name), "kart asks no more than its flat axle at %.0f m/s", speed);
		Check(Near(kartAfter, 1.0075f, 0.001f) && kartAfter <= kartAxle, name);
		std::snprintf(name, sizeof(name), "highwayman steering unchanged at %.0f m/s", speed);
		Check(highwayAfter == highwayBefore, name);
	}
	Check(FlatTyre::SteeringLimit(0.8f, 0) == 0.8f && FlatTyre::SteeringLimit(0.8f, NAN) == 0.8f
			&& FlatTyre::SteeringLimit(0.8f, 0.001f) == FlatTyre::kMinimumSteeringG,
		"steering limit holds a floor and ignores a missing cap");

	std::printf("lock out\n");
	float worstMu[4] = {0.85f, 0.85f, 0.85f, 0.85f};
	float worst = FlatTyre::SteeringLimit(Envelope(kKart, 35), FlatTyre::FlatAxleGrip(worstMu, 0xF, false, false));
	float wheelbase = (46.0478f + 46.044f) / 70.0f;
	float slowLock = DrivingDynamics::SpeedSensitiveSteeringLimit(1, wheelbase, worst, 30, 2);
	float fastLock = DrivingDynamics::SpeedSensitiveSteeringLimit(35, wheelbase, worst, 30, 2);
	std::printf("  kart on soft ground with four flats: limit %.3f g, lock %.1f deg at 1 m/s, %.1f deg at 35 m/s\n",
		worst, slowLock, fastLock);
	Check(worst > 0.4f && slowLock == 30 && fastLock >= 2, "four flats on soft ground still steer, full lock at walking pace");
	Check(kKart.grip * FlatTyre::kPoppedGrip > 0.5f && worstMu[0] * FlatTyre::kPoppedGrip > 0.4f,
		"a flat patch keeps grip, it never reaches zero");

	std::printf("pull\n");
	float frontFlat[6] = {1, 0, 0, 0, 0, 0};
	float rearFlat[6] = {0, 0, 0, 1, 0, 0};
	float bothSides[6] = {1, 1, 1, 1, 1, 1};
	float oneSide[6] = {1, 0, 1, 0, 1, 0};

	struct PullCase {
		const Vehicle* vehicle;
		float speed, oldG, newG;
		float axle;
	};

	const PullCase cases[] = {
		{&kKart, 25, 0.28f, 0.13f, kartAxle},
		{&kHighwayman, 30, 0.17f, 0.13f, highwayAxle},
		{&kHighwayman, 12, 0.127f, 0.13f, highwayAxle},
		{&kMotorcycle, 30, 0.33f, 0.13f, 0},
	};
	for (const PullCase& p : cases) {
		float limit = FlatTyre::SteeringLimit(Envelope(*p.vehicle, p.speed), p.axle);
		float before = std::fabs(kOldFlatPull * Envelope(*p.vehicle, p.speed));
		float after = std::fabs(FlatTyre::PullSteer(frontFlat, p.speed, kFlatPullG, limit) * limit);
		std::printf("  %s front flat pull at %.0f m/s %.3f -> %.3f g\n", p.vehicle->name, p.speed, before, after);
		char name[96];
		std::snprintf(name, sizeof(name), "%s pull %.2f -> %.2f g at %.0f m/s", p.vehicle->name, p.oldG, p.newG, p.speed);
		Check(Near(before, p.oldG, 0.01f) && Near(after, p.newG, 0.001f), name);
	}
	float kartLimit = FlatTyre::SteeringLimit(Envelope(kKart, 25), kartAxle);
	Check(FlatTyre::PullSteer(frontFlat, 25, kFlatPullG, kartLimit) < 0
			&& FlatTyre::PullSteer(rearFlat, 25, kFlatPullG, kartLimit) > 0,
		"pull goes toward the flat side, left negative and right positive");
	Check(Near(FlatTyre::PullSteer(rearFlat, 25, kFlatPullG, kartLimit),
			  -0.5f * FlatTyre::PullSteer(frontFlat, 25, kFlatPullG, kartLimit), 0.0001f),
		"a rear flat pulls at half the front share");
	Check(FlatTyre::PullSteer(bothSides, 25, kFlatPullG, kartLimit) == 0, "flats on both sides cancel");
	Check(std::fabs(FlatTyre::PullSteer(oneSide, 25, kFlatPullG, kartLimit)) < 0.5f,
		"every flat on one side still leaves most of the lock to steer against it");
	Check(FlatTyre::PullSteer(frontFlat, 0, kFlatPullG, kartLimit) == 0
			&& Near(FlatTyre::PullSteer(frontFlat, 6, kFlatPullG, kartLimit),
				0.5f * FlatTyre::PullSteer(frontFlat, 12, kFlatPullG, kartLimit), 0.0001f),
		"pull fades in with pace");
	Check(FlatTyre::PullSteer(frontFlat, 25, kFlatPullG, 0) == 0 && FlatTyre::PullSteer(frontFlat, 25, 0, 1) == 0
			&& FlatTyre::PullSteer(frontFlat, NAN, kFlatPullG, 1) == 0 && FlatTyre::PullShare(0.5f, 0.1f) == 1,
		"no limit, no pull or bad speed pulls nothing, the share never passes full lock");
	Check(FlatTyre::PullSteer(frontFlat, -10, kFlatPullG, kartLimit) > 0, "reversing flips the pull");

	std::printf("%s, %d failed\n", failures ? "FAILED" : "all passed", failures);
	return failures ? 1 : 0;
}
