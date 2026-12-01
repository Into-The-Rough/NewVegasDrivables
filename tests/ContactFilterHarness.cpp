#include "../dynamics/ContactFilter.h"

#include <cstdio>

using namespace ContactFilter;

static int failures = 0;

static void Check(bool ok, const char* name)
{
	printf("%s %s\n", ok ? "PASS" : "FAIL", name);
	if (!ok) failures++;
}

static Side Hull() { Side s; s.layer = 35; s.motionType = 1; s.ours = true; return s; }
static Side Biped(unsigned motion) { Side s; s.layer = kLayerBiped; s.motionType = motion; s.ours = false; return s; }
static Side Prop() { Side s; s.layer = 10; s.motionType = 1; s.ours = false; return s; }

int main()
{
	Check(!Reject(Hull(), Biped(kMotionKeyframed), kOff), "mode off allows everything");

	Check(Reject(Hull(), Biped(kMotionKeyframed), kKeyframedBiped), "keyframed biped rejected");
	Check(Reject(Biped(kMotionKeyframed), Hull(), kKeyframedBiped), "argument order does not matter");
	Check(Reject(Hull(), Biped(kMotionFixed), kKeyframedBiped), "fixed biped rejected");

	Check(!Reject(Hull(), Biped(1), kKeyframedBiped), "dynamic layer-8 part retained in keyframed mode");
	Check(Reject(Hull(), Biped(1), kAllBiped), "dynamic layer-8 part rejected in all-biped mode");

	Check(!Reject(Hull(), Prop(), kKeyframedBiped), "clutter allowed");
	Check(!Reject(Hull(), Prop(), kAllBiped), "clutter allowed in all-biped mode");

	{
		//pc bhkrigidbody::setmotiontype uses deadbip for motions 1, 2, 3 and 6,
		//including a living actor knocked down by pushactoraway.
		const unsigned motions[] = {1, 2, 3, 6};
		for (unsigned motion : motions) {
			Side ragdoll; ragdoll.layer = kLayerDeadBiped; ragdoll.motionType = motion;
			Check(!Reject(Hull(), ragdoll, kKeyframedBiped), "native ragdoll contact retained");
			Check(!Reject(ragdoll, Hull(), kKeyframedBiped), "ragdoll body ordering is symmetric");
			Check(!Reject(Hull(), ragdoll, kAllBiped), "all-biped mode retains layer-29 ragdolls");
			Check(!Reject(Hull(), ragdoll, kOff), "off retains native ragdoll collision");
			Check(!Reject(Prop(), ragdoll, kKeyframedBiped), "ragdoll collision with world clutter retained");
		}
	}
	{
		Side terrain; terrain.layer = 13; terrain.motionType = 5; terrain.ours = false;
		Check(!Reject(Hull(), terrain, kKeyframedBiped), "keyframed terrain allowed");
	}

	Check(!Reject(Biped(kMotionKeyframed), Prop(), kAllBiped), "neither side is the hull");
	{
		Side a = Hull(), b = Hull();
		Check(!Reject(a, b, kAllBiped), "both sides claim the hull");
	}

	{
		Side deck; deck.layer = 1; deck.motionType = kMotionFixed;
		for (unsigned mode = kOff; mode <= kAllBiped; ++mode) {
			Check(!Reject(Hull(), deck, mode), "fixed deck contacts belong to havok in every biped mode");
			Check(!Reject(deck, Hull(), mode), "fixed deck ownership is independent of body order");
		}
	}

	printf("%s\n", failures ? "HARNESS FAIL" : "HARNESS PASS");
	return failures ? 1 : 0;
}
