#include "drivables/FloatingPassengerPolicy.h"
#include <cstdio>

using Drivables::FloatingPassengerPolicy::SkeletonListed;

static_assert(SkeletonListed("Creatures\\Eyebot\\Skeleton.nif", "Creatures\\Eyebot\\Skeleton.nif"));
static_assert(SkeletonListed("Creatures\\Eyebot\\Skeleton.nif", "creatures/eyebot/SKELETON.NIF"));
static_assert(SkeletonListed("Creatures\\Dog\\Skeleton.nif, Creatures\\Eyebot\\Skeleton.nif", "Creatures\\Eyebot\\Skeleton.nif"));
static_assert(SkeletonListed(" Creatures\\Eyebot\\Skeleton.nif ;Creatures\\Robobrain\\Skeleton.nif", "Creatures\\Robobrain\\Skeleton.nif"));
static_assert(!SkeletonListed("Creatures\\Eyebot\\Skeleton.nif", "Creatures\\Eyebot\\Skeleton.nif2"));
static_assert(!SkeletonListed("Creatures\\Eyebot\\Skeleton.nif", "Creatures\\Eyebot\\Skeleton.ni"));
static_assert(!SkeletonListed("Creatures\\Eyebot\\Skeleton.nif", "Creatures\\Dog\\Skeleton.nif"));
static_assert(!SkeletonListed("", "Creatures\\Eyebot\\Skeleton.nif"));
static_assert(!SkeletonListed(",, ;", "Creatures\\Eyebot\\Skeleton.nif"));
static_assert(!SkeletonListed("Creatures\\Eyebot\\Skeleton.nif", ""));
static_assert(!SkeletonListed(nullptr, "Creatures\\Eyebot\\Skeleton.nif"));
static_assert(!SkeletonListed("Creatures\\Eyebot\\Skeleton.nif", nullptr));

int main()
{
	std::puts("floating passenger skeleton list: case, slashes, separators, padding and partial paths passed");
	return 0;
}
