#include "../drivables/DoorDamage.h"

#include <cstdio>

using namespace Drivables;

static int failures = 0;

static void Check(bool ok, const char* name)
{
	printf("%s %s\n", ok ? "PASS" : "FAIL", name);
	if (!ok) failures++;
}

static float Mid(float a, float b)
{
	return (a + b) * 0.5f;
}

int main()
{
	const GeneratedDoorProfiles::Profile* profile =
		GeneratedDoorProfiles::Find(0x000B03);
	Check(profile != nullptr, "highwayman profile exists");
	if (profile) {
		const GeneratedDoorProfiles::Region& left = profile->side[0];
		const GeneratedDoorProfiles::Region& right = profile->side[1];
		Check(DoorDamage::HitSide(profile,
			Mid(left.minimum[0], left.maximum[0]),
			Mid(left.minimum[1], left.maximum[1]),
			Mid(left.minimum[2], left.maximum[2])) == 0,
			"left authored region selects left door");
		Check(DoorDamage::HitSide(profile,
			Mid(right.minimum[0], right.maximum[0]),
			Mid(right.minimum[1], right.maximum[1]),
			Mid(right.minimum[2], right.maximum[2])) == 1,
			"right authored region selects right door");
		Check(DoorDamage::HitSide(profile,
			Mid(left.minimum[0], left.maximum[0]), 87.3754f,
			Mid(left.minimum[2], left.maximum[2])) == 0,
			"highwayman left hull surface selects its door");
		Check(DoorDamage::HitSide(profile,
			Mid(right.minimum[0], right.maximum[0]), -87.3754f,
			Mid(right.minimum[2], right.maximum[2])) == 1,
			"highwayman right hull surface selects its door");
		Check(DoorDamage::HitSide(profile, 1000, 1000, 1000) == -1,
			"outside authored regions selects no door");
	}

	const auto* patrol = GeneratedDoorProfiles::Find(0x000B10);
	const auto* interceptor = GeneratedDoorProfiles::Find(0xC8A);
	const auto* desoto = GeneratedDoorProfiles::Find(0xC8C);
	Check(interceptor && DoorDamage::HitSide(interceptor, 0, 87.721f, 60) == 0
		&& DoorDamage::HitSide(interceptor, 0, -87.721f, 60) == 1,
		"Interceptor collision-shell shots select either front door");
	Check(desoto && DoorDamage::HitSide(desoto, 0, 83.1666f, 60) == 0
		&& DoorDamage::HitSide(desoto, 0, -83.1666f, 60) == 1,
		"DeSoto collision-shell shots select either front door");
	Check(DoorDamage::HitSide(interceptor, 150, 87.721f, 60) == -1
		&& DoorDamage::HitSide(desoto, -180, 83.1666f, 60) == -1,
		"fender and rear quarter hits cannot detach a front door");
	const auto* death = GeneratedDoorProfiles::Find(0x000B17);
	Check(DoorDamage::HitSide(death, 14, 99.9240f, 92) == 0
		&& DoorDamage::HitSide(death, 14, -99.9241f, 92) == 1,
		"death car collision-shell shots reach both doors (logged regression)");
	Check(patrol && patrol->presentMask == DoorDamage::kLeft,
		"patrol profile has only the surviving driver door");
	if (patrol) {
		Check(DoorDamage::HitSide(patrol, 10, 70, 70) == 0,
			"patrol driver door admits hits");
		Check(DoorDamage::HitSide(patrol, 10, -70, 70) == -1
			&& DoorDamage::HitSide(patrol, 0, 0, 0) == -1,
			"absent passenger side and zero placeholder cannot take hits");
	}
	Check(DoorDamage::HitSide(desoto, -75, 83.1666f, 60) == 2
		&& DoorDamage::HitSide(desoto, -75, -83.1666f, 60) == 3,
		"DeSoto rear-door shots select independent rear panels");
	Check(desoto->presentMask == 15 && desoto->rearProps[0] == 0xC98 && desoto->rearProps[1] == 0xC99,
		"DeSoto has four panels with independent debris");
	DoorDamage::State rear;
	Check(DoorDamage::ApplyHit(rear, 2, 45, 45) && rear.missingMask == 4
		&& rear.damage[0] == 0 && rear.damage[1] == 0 && rear.damage[3] == 0,
		"rear-left damage leaves the other three doors intact");
	DoorDamage::State state;
	Check(!DoorDamage::ApplyHit(state, 0, 20.0f, 45.0f)
		&& state.damage[0] == 20.0f && state.missingMask == 0,
		"partial damage keeps the door attached");
	Check(DoorDamage::ApplyHit(state, 0, 25.0f, 45.0f)
		&& state.damage[0] == 45.0f
		&& state.missingMask == DoorDamage::kLeft,
		"threshold hit detaches the door once");
	Check(!DoorDamage::ApplyHit(state, 0, 10.0f, 45.0f)
		&& state.damage[0] == 45.0f,
		"missing door ignores further damage");
	Check(DoorDamage::PresentMask(DoorDamage::kBoth, state.missingMask)
		== DoorDamage::kRight, "missing mask filters mount animation");
	Check(DoorDamage::HasDamage(state), "detached state is serializable");

	DoorDamage::DebrisLifecycle debris;
	DoorDamage::AdvanceDebris(debris, 1.0f);
	Check(!debris.physicsInitialized && debris.physicsAge == 0,
		"debris waits without consuming its collision delay before havok exists");
	DoorDamage::MarkPhysicsInitialized(debris);
	DoorDamage::AdvanceDebris(debris, 0.14f);
	Check(!DoorDamage::ShouldArmCollision(debris, 0.15f),
		"new debris keeps collision suppressed through its exit window");
	DoorDamage::AdvanceDebris(debris, 0.01f);
	Check(DoorDamage::ShouldArmCollision(debris, 0.15f),
		"debris arms collision after havok initialization and the exit window");
	debris.collisionArmed = true;
	DoorDamage::AdvanceDebris(debris, 29.0f);
	Check(DoorDamage::Expired(debris, 30.0f),
		"debris lifetime still begins at its visual spawn");

	printf("%s\n", failures ? "HARNESS FAIL" : "HARNESS PASS");
	return failures ? 1 : 0;
}
