#include "../drivables/LivingMount.h"
#include <cstdio>
#include <initializer_list>

int main()
{
	const LivingMount::Params params = { 708.75f, 91.875f, 183.75f, 60,
		216.7685f, 140, 708.75f, 620, 336, 260, 84.375f, 0.8f, 0.5f, 0.55f, 507.2f, 420 };
	std::puts("speed,fps,time,steer,yaw_rate,steer_side,group");
	for (float speed : { 91.875f, 216.7685f, 336.0f, 507.2f, 708.75f }) {
		for (int fps : { 30, 60, 120, 144 }) {
			LivingMount::State state = {};
			state.speed = speed;
			state.running = speed >= params.runThreshold;
			state.cantering = speed >= params.canterThreshold;
			state.galloping = speed >= params.gallopThreshold;
			state.sprinting = speed >= params.sprintThreshold;
			LivingMount::Input input = {};
			input.coast = true;
			for (int frame = 0; frame < 6 * fps; ++frame) {
				float time = float(frame) / fps;
				input.steer = time < 0.2f ? 0 : time < 1.2f ? 1 : time < 2.2f ? 0
					: time < 3.2f ? 0.25f : time < 4.2f ? -1 : time < 5.2f ? 1 : 0;
				auto output = LivingMount::Step(state, params, input, 91.875f, 1.0f / fps);
				std::printf("%.6f,%d,%.6f,%.6f,%.6f,%d,%u\n", speed, fps,
					float(frame + 1) / fps, input.steer, state.yawRate, state.steerSide, output.animationGroup);
			}
		}
	}
}
