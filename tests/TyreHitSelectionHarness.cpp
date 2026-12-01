#include "../dynamics/TyreHitSelection.h"

#include <cstdio>
#include <limits>

static int failures = 0;

static void Check(bool ok, const char* name)
{
	std::printf("%s %s\n", ok ? "PASS" : "FAIL", name);
	if (!ok) failures++;
}

int main()
{
	TyreHitSelection::Geometry hit;
	hit.frontDistance = 120.0f;
	hit.rearDistance = 90.0f;
	hit.halfTrack = 70.0f;
	hit.frontRadius = 27.0f;
	hit.rearRadius = 30.0f;

	hit.forward = 120.0f;
	hit.side = 70.0f;
	hit.height = 27.0f;
	Check(TyreHitSelection::Select(hit) == 0, "near left front tyre is hit");
	hit.side = -70.0f;
	Check(TyreHitSelection::Select(hit) == 1, "near right front tyre is hit");

	hit.side = 70.0f;
	hit.poppedMask = 1;
	Check(TyreHitSelection::Select(hit) == -1,
		"a spent near tyre cannot redirect the hit through the car");
	hit.poppedMask = 0;
	hit.side = 0;
	Check(TyreHitSelection::Select(hit) == -1,
		"a centreline body hit cannot choose an unseen side");

	hit.side = 70.0f;
	hit.forward = 120.0f + 27.0f + 4.1f;
	Check(TyreHitSelection::Select(hit) == -1, "hit beyond the tyre disc misses");
	hit.forward = 120.0f + 27.0f + 3.9f;
	Check(TyreHitSelection::Select(hit) == 0, "four unit tyre tolerance is accepted");
	hit.forward = 120.0f + 27.0f + 20.0f;
	Check(TyreHitSelection::Select(hit) == -1,
		"the old oversized wheel envelope is rejected");

	hit.forward = 120.0f;
	hit.height = 90.0f;
	Check(TyreHitSelection::Select(hit) == -1, "bodywork above the wheel misses");
	hit.height = 27.0f;
	hit.side = 25.0f;
	Check(TyreHitSelection::Select(hit) == -1, "top-face impact has no visible tyre");
	hit.side = 110.1f;
	Check(TyreHitSelection::Select(hit) == -1, "impact beyond the wheel depth misses");

	hit.side = 70.0f;
	hit.height = 30.0f;
	hit.rearDistance = 139.0f;
	hit.rearDistance2 = 248.0f;
	hit.forward = -139.0f;
	Check(TyreHitSelection::Select(hit) == 2,
		"first tandem axle is the left rear wheel");
	hit.forward = -248.0f;
	Check(TyreHitSelection::Select(hit) == 4,
		"second tandem axle owns its own left wheel state");
	hit.side = -70.0f;
	Check(TyreHitSelection::Select(hit) == 5,
		"second tandem axle owns its own right wheel state");
	hit.forward = -193.5f;
	Check(TyreHitSelection::Select(hit) == -1,
		"empty space between tandem axles is not a tyre");
	hit.forward = -139.0f;
	hit.poppedMask = 4;
	Check(TyreHitSelection::Select(hit) == 3,
		"a left rear flat does not suppress the right tandem tyres");
	hit.poppedMask = 8;
	Check(TyreHitSelection::Select(hit) == -1,
		"a spent first-axle tyre cannot catch its own hit again");
	hit.forward = -248.0f;
	Check(TyreHitSelection::Select(hit) == 5,
		"a first-axle flat leaves the second axle shootable");
	hit.poppedMask = 0x20;
	Check(TyreHitSelection::Select(hit) == -1,
		"a spent second-axle tyre cannot catch its own hit again");
	hit.poppedMask = 0;
	hit.rearDistance = 90.0f;
	hit.rearDistance2 = 0;

	TyreHitSelection::Ray ray;
	ray.originForward = 0;
	ray.originSide = 400;
	ray.originHeight = 80;
	ray.directionForward = 120;
	ray.directionSide = 70 - 400;
	ray.directionHeight = 27 - 80;
	hit.halfTrack = 70;
	hit.frontRadius = 27;
	hit.rearRadius = 30;
	Check(TyreHitSelection::SelectRay(hit, ray) == 0,
		"reticle ray selects the visible front tyre");
	ray.directionSide = -70 - 400;
	Check(TyreHitSelection::SelectRay(hit, ray) == -1,
		"a ray at the hidden front tyre is rejected from the side");
	hit.poppedMask = 1;
	Check(TyreHitSelection::SelectRay(hit, ray) == -1,
		"a spent visible tyre cannot redirect the ray to the hidden side");
	hit.poppedMask = 0;
	ray.directionForward = 0;
	ray.directionSide = -400;
	ray.directionHeight = 120;
	Check(TyreHitSelection::SelectRay(hit, ray) == -1,
		"reticle ray above the wheel discs misses");
	hit.rearDistance = 139;
	hit.rearDistance2 = 248;
	ray.directionForward = -248;
	ray.directionSide = 70 - 400;
	ray.directionHeight = 30 - 80;
	Check(TyreHitSelection::SelectRay(hit, ray) == 4,
		"reticle ray selects the second tandem axle");
	hit.poppedMask = 4;
	Check(TyreHitSelection::SelectRay(hit, ray) == 4,
		"a first-axle flat does not hide the second axle from the reticle");
	hit.poppedMask = 0x10;
	Check(TyreHitSelection::SelectRay(hit, ray) == -1,
		"a spent second-axle tyre is not reticle-selectable");
	hit.poppedMask = 0;
	hit.rearDistance = 90;
	hit.rearDistance2 = 0;

	hit.halfTrack = 0;
	hit.side = 0;
	hit.forward = 120.0f;
	Check(TyreHitSelection::Select(hit) == 0, "single-track front wheel is selectable");
	hit.forward = -90.0f;
	hit.height = 30.0f;
	Check(TyreHitSelection::Select(hit) == 2, "single-track rear wheel is selectable");

	hit.forward = std::numeric_limits<float>::quiet_NaN();
	Check(TyreHitSelection::Select(hit) == -1, "non-finite impact fails closed");
	return failures ? 1 : 0;
}
