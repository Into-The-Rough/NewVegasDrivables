#include "../drivables/RecoveryHeuristic.h"

#include <cstdio>
#include <limits>

using namespace Drivables::RecoveryHeuristic;

static int failures = 0;

static void Check(bool ok, const char* name)
{
	std::printf("%s %s\n", ok ? "PASS" : "FAIL", name);
	if (!ok) failures++;
}

int main()
{
	Check(FloorAgrees(100.0f, 117.9f, 18.0f), "small floor offset accepted");
	Check(!FloorAgrees(100.0f, 145.0f, 18.0f), "raised object rejected");
	float expected[5] = { 100, 101, 99, 100, 100 };
	float raised[5] = { 149, 150, 148, 149, 149 };
	float normal[5] = { 0.98f, 0.97f, 0.99f, 0.96f, 1.0f };
	bool hit[5] = { true, true, true, true, true };
	RaisedFloorDecision raisedDecision = ResolveRaisedFloor(expected, raised,
		normal, hit, 18.0f, 18.0f, 0.55f);
	Check(raisedDecision.Accepted()
		&& raisedDecision.minimumOffset == 49.0f
		&& raisedDecision.maximumOffset == 49.0f,
		"coherent raised collision plane overrides stale datum");

	float ordinary[5] = { 112, 113, 111, 112, 112 };
	Check(ResolveRaisedFloor(expected, ordinary, normal, hit,
		18.0f, 18.0f, 0.55f).result == kRaisedFloorNotRaised,
		"ordinary floor remains on datum path");
	float partial[5] = { 149, 150, 148, 100, 100 };
	Check(ResolveRaisedFloor(expected, partial, normal, hit,
		18.0f, 18.0f, 0.55f).result == kRaisedFloorNotRaised,
		"partial raised edge cannot override datum");
	float below[5] = { 51, 52, 50, 51, 51 };
	Check(ResolveRaisedFloor(expected, below, normal, hit,
		18.0f, 18.0f, 0.55f).result == kRaisedFloorNotRaised,
		"lower collision cannot override datum");
	float spread[5] = { 125, 126, 124, 160, 143 };
	Check(ResolveRaisedFloor(expected, spread, normal, hit,
		18.0f, 18.0f, 0.55f).result == kRaisedFloorSpread,
		"incoherent raised offsets cannot override datum");
	float sideNormal[5] = { 0.98f, 0.97f, 0.30f, 0.96f, 1.0f };
	Check(ResolveRaisedFloor(expected, raised, sideNormal, hit,
		18.0f, 18.0f, 0.55f).result == kRaisedFloorNormal,
		"side-facing collision cannot override datum");
	bool missed[5] = { true, true, false, true, true };
	Check(ResolveRaisedFloor(expected, raised, normal, missed,
		18.0f, 18.0f, 0.55f).result == kRaisedFloorInvalid,
		"missing collision cannot override datum");
	float invalid[5] = { 149, 150, std::numeric_limits<float>::quiet_NaN(), 149, 149 };
	Check(ResolveRaisedFloor(expected, invalid, normal, hit,
		18.0f, 18.0f, 0.55f).result == kRaisedFloorInvalid,
		"invalid collision cannot override datum");
	Check(RouteStepAllowed(100.0f, 122.0f, 35.0f, 0.75f), "continuous steep grade accepted");
	Check(!RouteStepAllowed(100.0f, 135.0f, 35.0f, 0.75f), "vertical discontinuity rejected");
	Check(RouteStepAllowed(100.0f, 160.0f, 35.0f, 2.0f), "recovery can leave a severe slope");
	Check(!RouteStepAllowed(100.0f, 180.0f, 35.0f, 2.0f), "gross cliff remains rejected");

	float accumulated = 100.0f;
	bool hill = true;
	for (int i = 0; i < 14; i++) {
		float next = accumulated + 20.0f;
		hill = hill && RouteStepAllowed(accumulated, next, 35.0f, 0.75f);
		accumulated = next;
	}
	Check(hill && accumulated == 380.0f, "large total hill climb has no absolute height cap");

	float forwardSweep = SweptHalfWidth(0, 1, 0, 1, 1, 0, 120, 70, 20);
	float sideSweep = SweptHalfWidth(1, 0, 0, 1, 1, 0, 120, 70, 20);
	Check(forwardSweep == 90.0f, "forward corridor spans vehicle width");
	Check(sideSweep == 140.0f, "sideways corridor spans vehicle length");

	std::printf("%s\n", failures ? "HARNESS FAIL" : "HARNESS PASS");
	return failures ? 1 : 0;
}
