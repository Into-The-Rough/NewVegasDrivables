#include <cassert>
#include <cmath>
#include <cstdio>

struct Clock
{
	double frequency = 1, last = 0, accumulated = 0;
	double Sample(double input)
	{
		//0xa30970: accumulate scaled deltas, then wrap the displayed time
		accumulated += frequency * (input - last);
		last = input;
		double result = std::fmod(accumulated, 2.0 / 3.0);
		return result < 0 ? result + 2.0 / 3.0 : result;
	}
};

static double Distance(double a, double b)
{
	double difference = std::fabs(a - b);
	return difference > 1.0 / 3.0 ? 2.0 / 3.0 - difference : difference;
}

int main()
{
	Clock leader, follower, incorrect;
	double maximum = 0, reproduced = 0, time = 0;
	for (unsigned frame = 1; frame <= 36000; ++frame) {
		double dt = frame % 97 == 0 ? 0 : 1.0 / 60.0;
		time += dt;
		leader.frequency = 0.5 + 0.7 * (1 + std::sin(time * 0.2));
		double phase = leader.Sample(time);
		//0xa32010: equal stride/half-stride marker intervals map the phase identically
		//0xa34ba0: divide mapped partner time by the follower's frequency
		double actual = follower.Sample(phase / follower.frequency);
		incorrect.frequency = leader.frequency;
		double wrong = incorrect.Sample(phase / incorrect.frequency);
		maximum = std::fmax(maximum, Distance(actual, phase));
		reproduced = std::fmax(reproduced, Distance(wrong, phase));
	}
	assert(maximum < 0.000001);
	assert(reproduced > 0.01);
	std::printf("600-second variable-rate partner mapping: unit follower error %.9f; changing follower rate reproduces %.6f drift\n",maximum,reproduced);
}
