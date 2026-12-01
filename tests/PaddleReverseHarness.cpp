#include "dynamics/PaddleReverse.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <initializer_list>

using namespace Drivables::PaddleReverse;

int main()
{
	assert(Push(1, 0, 1.2f, 1.5f) == 1.5f);
	assert(Push(0.5f, 0, 1.2f, 1.5f) == 0.75f);
	assert(Push(1, 0.5f, 1.2f, 1.5f) == 1.5f);
	assert(Push(1, 1.0f, 1.2f, 1.5f) < 1.5f && Push(1, 1.0f, 1.2f, 1.5f) > 0);
	assert(Push(1, 1.2f, 1.2f, 1.5f) == 0 && Push(1, 3, 1.2f, 1.5f) == 0);
	assert(Push(0, 0, 1.2f, 1.5f) == 0 && Push(1, 0, 1.2f, 0) == 0);
	float w = 0;
	for (int i = 0; i < 6; i++) w = Weight(w, true, 1.0f / 60);
	assert(w > 0.4f && w < 0.6f);
	for (int i = 0; i < 30; i++) w = Weight(w, true, 1.0f / 60);
	assert(w == 1);
	for (int i = 0; i < 30; i++) w = Weight(w, false, 1.0f / 60);
	assert(w == 0);
	Foot left, right;
	Begin(left, right);
	float rel, lift;
	//standing still with reverse held: both feet stay planted where they are
	for (int i = 0; i < 120; i++) {
		Step(left, 0, 1.0f / 60, rel, lift);
		Step(right, 0, 1.0f / 60, rel, lift);
	}
	assert(Planted(left) && Planted(right) && lift == 0);
	for (float speed : {20.0f, 84.0f, 140.0f}) {
		Begin(left, right);
		int bothUp = 0, lifts = 0, planted = 0;
		float maxLift = 0, minRel = 1e9f, maxRel = -1e9f;
		bool wasLeft = true;
		for (int i = 0; i < 60 * 8; i++) {
			float rl, ll, rr, lr;
			Step(left, speed, 1.0f / 60, rl, ll);
			Step(right, speed, 1.0f / 60, rr, lr);
			if (!Planted(left) && !Planted(right)) bothUp++;
			if (Planted(left) && Planted(right)) planted++;
			bool nowLeft = Planted(left);
			if (wasLeft && !nowLeft) lifts++;
			wasLeft = nowLeft;
			if (ll > maxLift) maxLift = ll;
			if (rl < minRel) minRel = rl;
			if (rl > maxRel) maxRel = rl;
			assert(std::fabs(rl) <= kStride * 0.5f + speed / 60 + 0.01f && std::fabs(rr) <= kStride * 0.5f + speed / 60 + 0.01f);
		}
		assert(bothUp == 0);
		assert(lifts >= 2);
		assert(maxLift > kHover * 0.9f);
		assert(minRel < -kStride * 0.45f && maxRel > kStride * 0.45f);
		printf("paddle at %.0f u/s: %d left lifts in 8 s, both planted %d frames\n", speed, lifts, planted);
	}
	printf("PASS paddle reverse policy\n");
	return 0;
}
