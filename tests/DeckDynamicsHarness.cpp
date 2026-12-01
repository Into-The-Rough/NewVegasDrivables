#include "../dynamics/DeckDynamics.h"

#include <cmath>
#include <cstdio>

using namespace DeckDynamics;

static int failures = 0;

static void Check(bool ok, const char* name)
{
	printf("%s %s\n", ok ? "PASS" : "FAIL", name);
	if (!ok) failures++;
}

//integrate a ride and return the speed reached after the given time
static float Ride(const Params& p, float seconds, bool kick, bool sprint, bool brake,
	bool soft, float gradeAccel, float startSpeed = 0)
{
	State s;
	s.velocity = startSpeed;
	float dt = 1.0f / 75.0f;
	int frames = (int)(seconds / dt);
	for (int i = 0; i < frames; i++) {
		Advance(s, p, kick, false, sprint, brake, true, s.velocity, soft, gradeAccel, dt);
		if (!std::isfinite(s.velocity)) return -999.0f;
	}
	return s.velocity;
}

int main()
{
	Params p;
	float flat = Ride(p, 30.0f, true, false, false, false, 0);
	printf("measured flat %.2f sprint %.2f gravel %.2f uphill %.2f downhill %.2f coast %.2f\n",
		flat, Ride(p, 30.0f, true, true, false, false, 0),
		Ride(p, 30.0f, true, false, false, true, 0),
		Ride(p, 30.0f, true, false, false, false, -1.03f),
		Ride(p, 40.0f, false, false, false, false, 1.37f),
		Ride(p, 6.0f, false, false, false, false, 0, 8.0f));
	Check(flat > 7.5f && flat < 9.5f, "flat kicking cruises between 7.5 and 9.5");
	float sprint = Ride(p, 30.0f, true, true, false, false, 0);
	Check(sprint > flat + 0.5f && sprint < 11.0f, "sprint kicks run faster, under the foot ceiling");
	float gravel = Ride(p, 30.0f, true, false, false, true, 0);
	Check(gravel > 4.0f && gravel < flat - 1.5f, "gravel cruise is markedly slower but usable");
	float uphill = Ride(p, 30.0f, true, false, false, false, -1.03f);	//6 degrees
	Check(uphill > 2.5f && uphill < 7.0f, "a six degree climb sustains kick pace");
	float uphillGravel = Ride(p, 30.0f, true, false, false, true, -1.03f);
	Check(uphillGravel > 1.0f, "a gravel climb is slow but never a treadmill");
	float downhill = Ride(p, 40.0f, false, false, false, false, 1.37f);	//8 degrees
	Check(downhill > 9.0f && downhill < 16.0f, "an eight degree descent runs away to a drag terminal");
	float coast = Ride(p, 6.0f, false, false, false, false, 0, 8.0f);
	Check(coast > 3.0f && coast < 7.0f, "a coast from 8 bleeds speed but rolls on");
	float braked = Ride(p, 3.0f, false, false, true, false, 0, 8.0f);
	Check(braked < 1.0f && braked >= 0, "foot brake stops from 8 within 3 seconds");
	float still = Ride(p, 5.0f, false, false, true, false, 0);
	Check(still == 0, "a braked stationary board never creeps");

	//kick cycle behaviour
	{
		State s;
		Output first = Advance(s, p, true, false, false, false, true, 0, false, 0, 0.0133f);
		Check(first.kickStarted && s.kickActive, "the first kick starts on the press");
		float driven = 0, total = 0;
		float dt = 1.0f / 75.0f;
		for (int i = 0; i < 300; i++) {
			Advance(s, p, true, false, false, false, true, 4.0f, false, 0, dt);
			total += dt;
			if (s.kickActive) driven += dt;
		}
		float duty = driven / total;
		Check(duty > 0.25f && duty < 0.45f, "the drive window duty matches the cadence");
		for (int i = 0; i < 80; i++)
			Advance(s, p, false, false, false, false, true, 4.0f, false, 0, dt);
		Check(s.kickPhase < 0, "releasing the kick lets the cycle finish and idle");
	}

	//airborne, a kick with no ground under the foot does nothing
	{
		State s;
		s.velocity = 5.0f;
		Output air = Advance(s, p, true, false, false, false, false, 5.0f, false, 0, 0.0133f);
		Check(air.accel == 0 && !s.kickActive, "no ground means no push and no drag");

		State bumped;
		bumped.velocity = 6.0f;
		Advance(bumped, p, false, false, false, false, true, 1.0f, false, 0, 0.0133f);
		Check(bumped.velocity < 1.2f, "a big measured divergence re-seeds the model");

		State nibble;
		nibble.velocity = 0.25f;
		Advance(nibble, p, true, false, false, false, true, 0.0f, false, 0, 0.0133f);
		Check(nibble.velocity > 0.2f, "contact friction nibbling a crawl is ignored");
	}

	//guards
	{
		State s;
		Output bad = Advance(s, p, true, false, false, false, true, 0.0f / 0.0f, false, 0, 0.0133f);
		Check(bad.accel == 0, "non-finite speed is rejected");
		Output frozen = Advance(s, p, true, false, false, false, true, 3.0f, false, 0, 0);
		Check(frozen.accel == 0, "zero dt is rejected");
	}

	//the back key: a foot brake while the board rolls, a backward push pressed from a standstill
	{
		Params p;
		float dt = 1.0f / 75.0f;
		State s;
		for (int i = 0; i < 75 * 6; i++) Advance(s, p, false, true, false, false, true, s.velocity, false, 0, dt);
		Check(s.reversing && s.velocity < -1.5f && s.velocity > -p.reverseSpeed - 0.01f, "back pressed at a standstill pushes back toward the reverse speed");
		float most = 0;
		State slow;
		for (int i = 0; i < 75 * 20; i++) {
			Advance(slow, p, false, true, false, false, true, slow.velocity, false, 0, dt);
			if (-slow.velocity > most) most = -slow.velocity;
		}
		Check(most <= p.reverseSpeed + 0.01f, "held for twenty seconds it never passes the reverse speed");
		State rolling;
		rolling.velocity = 5.0f;
		for (int i = 0; i < 75 * 8; i++) Advance(rolling, p, false, true, false, false, true, rolling.velocity, false, 0, dt);
		Check(!rolling.reversing && std::fabs(rolling.velocity) < 0.05f, "back held from a roll brakes to a stop and stays there");
		Advance(rolling, p, false, false, false, false, true, rolling.velocity, false, 0, dt);
		for (int i = 0; i < 75 * 3; i++) Advance(rolling, p, false, true, false, false, true, rolling.velocity, false, 0, dt);
		Check(rolling.reversing && rolling.velocity < -1.0f, "released and pressed again from the stop it pushes back");
		for (int i = 0; i < 75 * 4; i++) Advance(rolling, p, true, false, false, false, true, rolling.velocity, false, 0, dt);
		Check(!rolling.reversing && rolling.velocity > 1.0f, "forward from a backward roll kicks forward again");
		State both;
		for (int i = 0; i < 75 * 3; i++) Advance(both, p, true, true, false, false, true, both.velocity, false, 0, dt);
		Check(both.velocity > 1.0f, "forward and back held together push forward");
		State braked, free;
		braked.velocity = free.velocity = 5.0f;
		for (int i = 0; i < 75; i++) {
			Advance(braked, p, false, true, false, false, true, braked.velocity, false, 0, dt);
			Advance(free, p, false, false, false, false, true, free.velocity, false, 0, dt);
		}
		Check(braked.velocity < free.velocity - 0.5f, "back at speed slows the board more than coasting");
	}

	//a turning board trades speed between its nose and its sideways slide
	{
		float rear = 0.208f;
		Check(std::fabs(TurnExchange(2.5f, 2.5f * rear, rear)) < 0.0001f, "a rolling turn with no slide at the back wheels changes no speed");
		Check(TurnExchange(2.9f, -4.0f, rear) < -10.0f, "a slide to the outside of a turn takes speed off the nose");
		Check(TurnExchange(-2.9f, 4.0f, rear) < -10.0f, "the same slide in the other turn takes the same speed off");
		Check(TurnExchange(-1.5f, -3.0f, rear) > 3.0f, "turning back into the slide hands the speed back");
		Check(TurnExchange(0.0f / 0.0f, 1, rear) == 0 && TurnExchange(1, 0.0f / 0.0f, rear) == 0, "bad readings change nothing");
		//a board spinning over ground it has no grip on keeps its real speed, no more
		State s;
		s.velocity = 5.0f;
		Params none;
		none.rollingHard = none.aeroDrag = 0;
		float worldX = 5.0f, worldY = 0, heading = 0, yawRate = 2.9f, dt = 1.0f / 75.0f, most = 0, error = 0;
		for (int i = 0; i < 75; i++) {
			heading += yawRate * dt;
			float left = -std::sin(heading) * worldX + std::cos(heading) * worldY;
			float forward = std::cos(heading) * worldX + std::sin(heading) * worldY;
			Advance(s, none, false, false, false, false, true, s.velocity, false, TurnExchange(yawRate, left, 0), dt);
			float speed = std::sqrt(s.velocity * s.velocity + left * left);
			if (speed > most) most = speed;
			if (std::fabs(s.velocity - forward) > error) error = std::fabs(s.velocity - forward);
		}
		printf("measured spin: most speed %.3f from 5, nose speed off by %.3f at worst\n", most, error);
		Check(most < 5.15f, "a spinning board never gains speed from its own turning");
		Check(error < 0.25f, "the nose speed follows the travel as the board turns under it");
	}

	if (failures) {
		printf("HARNESS FAIL (%d)\n", failures);
		return 1;
	}
	printf("HARNESS PASS\n");
	return 0;
}
