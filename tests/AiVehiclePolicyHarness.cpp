#include "../drivables/AiVehiclePolicy.h"

#include <cstdio>

using namespace Drivables::AiVehiclePolicy;

static int failures = 0;

static void Check(bool ok, const char* name)
{
	std::printf("%s %s\n", ok ? "PASS" : "FAIL", name);
	if (!ok) failures++;
}

static bool Near(float a, float b, float tolerance = 0.0001f)
{
	return std::fabs(a - b) <= tolerance;
}

int main()
{
	Check(Classify(false, false) == kInvalid,
		"ordinary references cannot enter the ai vehicle path");
	Check(Classify(true, false) == kLegacyActor,
		"legacy vehicle actors retain their compatibility path");
	Check(Classify(false, true) == kOneBodyHull,
		"a container hull is a first-class ai vehicle");
	Check(Classify(true, true) == kOneBodyHull,
		"one-body identity wins during legacy migration overlap");

	Check(Alive(kLegacyActor, false, 0), "a live legacy actor is eligible");
	Check(!Alive(kLegacyActor, true, 1600), "a dead legacy actor is rejected");
	Check(Alive(kOneBodyHull, false, 1600), "a healthy one-body hull is eligible");
	Check(!Alive(kOneBodyHull, false, 0), "a wrecked one-body hull is rejected");
	Check(!Alive(kInvalid, false, 1600), "an arbitrary container is rejected");

	Check(CanDrive(true, true, false, false, false),
		"an enclosed havok vehicle can be npc-driven");
	Check(!CanDrive(false, true, false, true, false), "an unprofiled reference cannot drive");
	Check(!CanDrive(true, false, false, true, false), "a non-havok profile cannot drive itself");
	Check(!CanDrive(true, true, true, false, false),
		"an exposed ride without a saddle pose keeps its invisible-driver refusal");
	Check(CanDrive(true, true, true, true, false),
		"an exposed ride with a body idle seats a visible npc rider");
	Check(CanDrive(true, false, true, false, true),
		"a living mount seats its npc rider through the saddle clips");
	Check(!CanDrive(false, false, true, false, true),
		"an unprofiled mount still cannot be ridden");

	Check(!PendingReady(kOneBodyHull, true, true, false),
		"a spawned hull waits for its parked body contract");
	Check(!PendingReady(kOneBodyHull, true, false, true),
		"a spawned hull waits for streamed 3d");
	Check(PendingReady(kOneBodyHull, true, true, true),
		"a configured streamed hull may start its ai session");
	Check(PendingReady(kLegacyActor, true, true, false),
		"legacy actors do not require one-body configuration");

	Check(LiveCellRequired(true, false, false, false),
		"non-companion ai hull rides require an attached cell");
	Check(LiveCellRequired(true, true, false, true),
		"non-companion ai living mounts require an attached cell");
	Check(!LiveCellRequired(true, true, true, true),
		"companion living mounts hold for catchup across cell detachment");
	Check(!LiveCellRequired(false, false, false, false),
		"player drives keep their travel follow path across cell detachment");

	Check(!LiveSessionValid(false, true, true, true, false, false, false),
		"missing vehicle ends the session");
	Check(!LiveSessionValid(true, true, false, true, false, false, false),
		"detached cell ends an exterior ai hull ride");
	Check(!LiveSessionValid(true, true, false, true, true, false, true),
		"detached cell ends a non-companion ai mount ride");
	Check(LiveSessionValid(true, true, false, true, true, true, true),
		"detached cell keeps a companion living mount alive for catchup");
	Check(LiveSessionValid(true, false, false, true, true, true, true),
		"missing parent cell keeps a companion living mount alive for catchup");
	Check(!LiveSessionValid(true, false, false, true, false, false, false),
		"missing parent cell ends a non-companion ai ride");
	Check(LiveSessionValid(true, true, false, false, false, false, false),
		"detached cell lets a player drive reach travel follow");
	Check(!LiveSessionValid(true, false, false, false, false, false, false),
		"missing parent cell still ends a player drive");
	Check(LiveSessionValid(true, true, true, true, false, false, false),
		"attached cell keeps an active ai ride running");

	const float heading = 1.1f;
	Check(Near(ReferenceYaw(heading, kLegacyActor), heading),
		"legacy actor yaw follows the driving heading");
	Check(Near(ReferenceYaw(heading, kOneBodyHull), heading - 1.5707963268f),
		"one-body x-forward yaw is offset from the driving heading");

	std::printf("ai vehicle policy %s\n", failures ? "failed" : "passed");
	return failures ? 1 : 0;
}
