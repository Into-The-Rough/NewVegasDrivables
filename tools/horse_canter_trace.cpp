#include "../drivables/LivingMount.h"
#include <cstdio>

int main()
{
	const LivingMount::Params params = { 708.75f, 91.875f, 183.75f, 60,
		216.7685f, 140, 708.75f, 620, 336, 260, 84.375f, 0.8f, 0.5f, 0.55f, 507.2f, 420 };
	LivingMount::State state = {};
	state.speed = 336;
	state.running = state.cantering = true;
	LivingMount::Input input = {};
	input.coast = true;
	float x = 0, y = 0;
	std::puts("time,steer,yaw_rate,heading,x,y,side,frequency");
	std::puts("0,0,0,0,0,0,0,1");
	for (int frame = 0; frame < 810; ++frame) {
		float t = float(frame) / 60;
		input.steer = t < 1.2f ? 0 : t < 2.8f ? .25f : t < 4.2f ? 1
			: t < 6 ? -1 : t < 7.6f ? 0 : t < 7.75f ? -.7f
			: t < 9.2f ? 0 : t < 10.2f ? -.25f : t < 11.5f ? 1 : 0;
		auto output = LivingMount::Step(state, params, input, 91.875f, 1.0f / 60);
		x += output.worldX / 60;
		y += output.worldY / 60;
		std::printf("%.9f,%.6f,%.6f,%.9f,%.6f,%.6f,%d,%.6f\n",
			float(frame + 1) / 60, input.steer, state.yawRate, state.heading,
			x, y, state.steerSide, output.animationFrequency);
	}
}
