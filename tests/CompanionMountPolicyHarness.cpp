#include "../drivables/CompanionMountPolicy.h"

#include <cassert>
#include <cmath>
#include <cstdio>
#include <limits>
#include <initializer_list>

int main()
{
	using namespace CompanionMountPolicy;
	assert(HumanSkeleton("characters\\_male\\skeleton.nif"));
	assert(HumanSkeleton("Meshes/Characters/_Male/Skeleton.NIF"));
	assert(!HumanSkeleton("characters\\supermutant\\skeleton.nif"));
	assert(!HumanSkeleton("creatures\\dog\\skeleton.nif"));
	assert(!HumanSkeleton(nullptr));

	Point left = Formation(1000, 2000, 0, 0);
	Point right = Formation(1000, 2000, 0, 1);
	assert(left.x < 1000 && right.x > 1000);
	assert(left.y == right.y && left.y < 2000);
	Point rear = Formation(1000, 2000, 0, 2);
	assert(rear.y < left.y);

	float matched = CruiseMS(350, 220, 700);
	float catchup = CruiseMS(350, 1000, 700);
	assert(catchup > matched);
	assert(CruiseMS(900, 1000, 700) <= 10.0001f);
	assert(std::isfinite(CruiseMS(0, 0, 700)));
	assert(CatchupTopGU(700, 600) == 980);
	assert(CatchupTopGU(200, 700) == 700);
	Trail trail;
	assert(RecordTrail(trail, 0, 0));
	assert(!RecordTrail(trail, 0, 50));
	assert(RecordTrail(trail, 0, 100));
	assert(RecordTrail(trail, 100, 100));
	bool used = false;
	Point corner = TrailFormation(trail, 200, 100, 1.5707963f, 0, 180, used);
	assert(used && std::fabs(corner.x - 20) < 0.01f && std::fabs(corner.y - 100) < 0.01f);
	Point sideTrail = TrailFormation(trail, 200, 100, 1.5707963f, -40, 180, used);
	assert(used && std::fabs(sideTrail.x - 20) < 0.01f && std::fabs(sideTrail.y - 140) < 0.01f);
	assert(RecordTrail(trail, 2000, 100) && trail.count == 1);
	Point fallback = TrailFormation(trail, 2000, 100, 0, 50, 140, used);
	assert(!used && std::fabs(fallback.x - 2050) < 0.01f
		&& std::fabs(fallback.y + 40) < 0.01f);
	for (float gap : { 388.0f, 995.0f }) {
		CatchupState streamed;
		unsigned attempts = 0;
		for (int frame = 0; frame < 120; ++frame) {
			CatchupReason reason = StepCatchup(streamed, true, false, false, gap, 0, 0, 0.1f);
			if (frame < 9) assert(reason == kNoCatchup);
			if (reason != kNoCatchup) {
				assert(reason == kSceneUnavailable);
				attempts++;
			}
		}
		assert(attempts >= 2 && attempts <= 3);
	}
	CatchupState transient;
	for (int frame = 0; frame < 5; ++frame)
		assert(StepCatchup(transient, true, false, false, 995, 0, 0, 0.1f) == kNoCatchup);
	for (int frame = 0; frame < 100; ++frame)
		assert(StepCatchup(transient, true, true, false, 995, 7.5f, 0, 0.1f) == kNoCatchup);
	assert(transient.unavailable == 0);
	CatchupState mountAction;
	for (int frame = 0; frame < 200; ++frame)
		assert(StepCatchup(mountAction, true, true, true, 3000, 0, 8, 0.1f) == kNoCatchup);
	assert(mountAction.stalled == 0 && mountAction.distant == 0);
	CatchupState lost;
	CatchupReason reason = kNoCatchup;
	for (int frame = 0; frame < 31 && reason == kNoCatchup; ++frame)
		reason = StepCatchup(lost, true, true, false, 3000, 10, 0, 0.1f);
	assert(reason == kFellBehind);
	CatchupState stuck;
	for (int frame = 0; frame < 121 && reason != kStalled; ++frame)
		reason = StepCatchup(stuck, true, true, false, 995, 0, 0, 0.1f);
	assert(reason == kStalled);
	CatchupState reversing;
	assert(StepCatchup(reversing, true, true, false, 995, 3, 3, 0.1f) == kStalled);
	CatchupState stopped;
	for (int frame = 0; frame < 200; ++frame) {
		assert(StepCatchup(stopped, false, false, false, 3000, 0, 8, 0.1f) == kNoCatchup);
		assert(StepCatchup(stopped, true, true, false, 100, 0, 8, 0.1f) == kNoCatchup);
	}
	float nan = std::numeric_limits<float>::quiet_NaN();
	assert(StepCatchup(stopped, true, false, false, 995, 0, 0, nan) == kNoCatchup);
	assert(StepCatchup(stopped, true, false, false, 995, 0, 0, 5.0f) == kNoCatchup);
	assert(StepCatchup(stopped, true, false, false, nan, 0, 0, 0.1f) == kNoCatchup);
	puts("PASS companion formation, streaming recovery, retry limits and mount holds");
}
