#include "dynamics/MotorcycleWhipPolicy.h"
#include <cassert>
#include <cmath>
#include <cstdio>

using namespace Drivables::MotorcycleWhipPolicy;

int main()
{
	State s;
	//a held bar in the air swings the tail out to the limit and holds it
	for (int i = 0; i < 60; i++) Air(s, true, 1, 1.0f / 60);
	assert(std::fabs(std::fabs(s.angle) - kMaxAngle) < 1e-4f && s.peak >= kMaxAngle - 1e-4f);
	assert(std::fabs(Roll(s)) > 0.3f);
	//centred bars bring it back before touchdown, a straightened whip is the trick
	for (int i = 0; i < 60; i++) Air(s, true, 0, 1.0f / 60);
	assert(std::fabs(s.angle) < 1e-4f);
	assert(Land(s, 0) && s.slapper == 0);
	//a tail still out at touchdown shakes the bars and then dies out
	for (int i = 0; i < 20; i++) Air(s, true, -1, 1.0f / 60);
	assert(std::fabs(s.angle) > kCrooked);
	assert(!Land(s, 0) && s.slapper > 0);
	float peakSteer = 0;
	for (int i = 0; i < 20; i++) {
		Air(s, false, 0, 1.0f / 60);
		if (std::fabs(Steer(s)) > peakSteer) peakSteer = std::fabs(Steer(s));
	}
	assert(peakSteer > 0.05f && std::fabs(s.angle) < 0.05f);
	for (int i = 0; i < 120; i++) Air(s, false, 0, 1.0f / 60);
	assert(s.slapper == 0 && Steer(s) == 0 && Yaw(s) == 0);
	//a sideways landing with no whip shakes the bars too
	State t;
	assert(!Land(t, 0.4f) && t.slapper > 0);
	State u;
	assert(!Land(u, 0.1f) && u.slapper == 0);
	//on the ground the bars do nothing
	State g;
	for (int i = 0; i < 60; i++) Air(g, false, 1, 1.0f / 60);
	assert(g.angle == 0 && !g.airborne);
	printf("PASS motorcycle whip policy, slapper steer peak %.2f\n", peakSteer);
	return 0;
}
