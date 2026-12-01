#include "../dynamics/BalloonSwing.h"
#include <cassert>
#include <cmath>
#include <cstdio>

using namespace BalloonSwing;

static void Run(State& s, const BalloonDynamics::Params& p, Input in, float seconds, float ax = 0, float dt = 1.0f / 60)
{
	for (float t = 0; t < seconds; t += dt) {
		in.vx += ax * dt;
		in.dt = dt;
		Step(s, p, in);
	}
}

int main()
{
	setvbuf(stdout, nullptr, _IONBF, 0);
	BalloonDynamics::Params p;
	Input aloft;
	aloft.grounded = false;
	aloft.aloft = 1;

	//pushing east the envelope leads and the basket hangs back west
	State s;
	Run(s, p, aloft, 2.0f, 1.0f);
	std::printf("2 s of 1 m/s2 east: swing %.3f rad\n", s.sx);
	assert(s.sx < -0.02f && s.sx >= -p.swingMax);
	//coasting at the new speed it swings back through and dies away, about a seven second beat
	aloft.vx = 2.0f;
	float last = s.sx, first = -1, second = -1, t = 0;
	for (; t < 30 && second < 0; t += 1.0f / 60) {
		Run(s, p, aloft, 1.0f / 60);
		if ((last < 0) != (s.sx < 0)) {
			if (first < 0) first = t;
			else second = t;
		}
		last = s.sx;
	}
	std::printf("half beat %.2f s\n", second - first);
	assert(second - first > 2.5f && second - first < 5.0f);
	Run(s, p, aloft, 25);
	std::printf("after 25 s more: %.4f rad\n", s.sx);
	assert(std::fabs(s.sx) < 0.004f);

	//heading north, a basket hanging south leans the top forward
	State back;
	back.sy = -0.05f;
	Pose pose = ModelPose(back, 0, 1);
	assert(pose.pitch > 0.049f && std::fabs(pose.roll) < 1e-5f);
	//heading east, a basket hanging north hangs to the left, the top leans right
	back = State();
	back.sy = 0.05f;
	pose = ModelPose(back, 1.5707963f, 1);
	assert(pose.roll > 0.049f && std::fabs(pose.pitch) < 1e-4f);
	assert(ModelPose(back, 0, 0).pitch == 0);

	//strong wind gusts rock it aloft, still air leaves it hanging
	State gusty, still;
	Input windy = aloft;
	windy.vx = 0;
	windy.wind = 1;
	float peak = 0;
	for (int i = 0; i < 60 * 40; ++i) {
		Run(gusty, p, windy, 1.0f / 60);
		float r = std::sqrt(gusty.sx * gusty.sx + gusty.sy * gusty.sy);
		if (r > peak) peak = r;
	}
	aloft.vx = 0;
	Run(still, p, aloft, 40);
	std::printf("gusts peak %.3f rad, still air %.4f\n", peak, still.sx);
	assert(peak > 0.002f && peak <= p.swingMax + 1e-4f && still.sx == 0);

	//touching down at 3 m/s of drift and 2.5 m/s of sink
	State land;
	Input arriving = aloft;
	arriving.vx = 3;
	arriving.vz = -2.5f;
	Run(land, p, arriving, 0.5f);
	Input down = arriving;
	down.grounded = true;
	down.aloft = 0;
	float tip = 0, heave = 0;
	for (int i = 0; i < 60; ++i) {
		Run(land, p, down, 1.0f / 60);
		if (land.tx > tip) tip = land.tx;
		if (land.heave < heave) heave = land.heave;
		down.vx *= 0.9f;
		down.vz = 0;
	}
	std::printf("touchdown: tip %.3f rad heave %.1f units\n", tip, heave);
	assert(tip > 0.02f && tip <= kTipMax);
	assert(heave < -3.0f && heave > -14.0f);
	Run(land, p, down, 3);
	assert(std::fabs(land.tx) < 0.003f && std::fabs(land.heave) < 0.5f);
	//on the ground the swing is gone within a beat
	land.sx = 0.06f;
	Run(land, p, down, 1.5f);
	assert(std::fabs(land.sx) < 0.01f);

	//the burner lighting bobs the basket down on its cables, it settles hanging a little lower
	State bob;
	Input burning = aloft;
	Run(bob, p, burning, 2);
	burning.burner = 1;
	float dip = 0;
	for (int i = 0; i < 120; ++i) {
		Run(bob, p, burning, 1.0f / 60);
		if (bob.lift < dip) dip = bob.lift;
	}
	Run(bob, p, burning, 6);
	float held = bob.lift;
	std::printf("burner on: dip %.1f units, settles %.1f\n", dip, held);
	assert(dip < held - 1.0f && held < -4.0f && held > -8.0f);
	//the climb's own pull adds to it, cutting the burner lets it ride back up
	for (int i = 0; i < 60 * 4; ++i) {
		burning.climb += 0.5f / 60;
		Run(bob, p, burning, 1.0f / 60);
	}
	std::printf("climbing at 0.5 m/s2: %.1f units\n", bob.lift);
	assert(bob.lift < held - 3.0f);
	burning.burner = 0;
	float rise = -100;
	for (int i = 0; i < 120; ++i) {
		Run(bob, p, burning, 1.0f / 60);
		if (bob.lift > rise) rise = bob.lift;
	}
	Run(bob, p, burning, 6);
	std::printf("burner off: rises to %.1f, settles %.2f\n", rise, bob.lift);
	assert(rise > 0.5f && std::fabs(bob.lift) < 0.5f);
	assert(ModelPose(bob, 0, 1).heave == bob.heave + bob.lift);
	//on the ground the floor carries the basket and the blast pushes nothing
	State floor;
	Input parked = down;
	parked.burner = 1;
	Run(floor, p, parked, 3);
	assert(std::fabs(floor.lift) < 0.01f);
	std::printf("ok\n");
	return 0;
}
