#include "../dynamics/DeckDynamics.h"
#include "../dynamics/DynamicsCore.h"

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
		nibble.groundedLastStep = true;
		float recovered = RollingSpeed(nibble, .1f, .1f, 0, .0133f);
		Advance(nibble, p, true, false, false, false, true, recovered, false, 0, 0.0133f);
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

	for (int fps : {30, 75, 144}) {
		float dt = 1.0f / fps;
		for (bool contact : {false, true}) {
			DrivingDynamics::Parameters board;
			board.mass = 95;
			board.frontDistance = board.rearDistance = 14.585f / 70;
			board.cornerStiffnessF = 12000;
			board.cornerStiffnessR = 13000;
			board.friction = 1.15f;
			DrivingDynamics::State body;
			DrivingDynamics::Reset(body, board);
			body.forward = 3.2f;
			body.left = -9;
			body.yawRate = 3.41f;
			DrivingDynamics::FrameInput input;
			input.integrate = true;
			input.steering = contact ? .22f : 0;
			input.dt = dt;
			for (int w = 0; w < DrivingDynamics::kPatchCount; ++w) {
				input.hit[w] = input.supported[w] = contact;
				input.support[w] = contact ? 1 : 0;
			}
			State deck;
			deck.velocity = 8.95f;
			deck.groundedLastStep = true;
			Params free;
			free.rollingHard = free.aeroDrag = 0;
			float heading = 0, error = 0, contactForce = 0;
			for (int i = 0; i < 2 * fps; ++i) {
				float seed = body.forward;
				body.heading = 0;
				if (!DrivingDynamics::StepFrame(body, board, input)) {
					++failures;
					break;
				}
				float solved = body.forward;
				float roll = RollingSpeed(deck, seed, solved, body.left, dt);
				Advance(deck, free, false, false, false, false, true, roll, false, 0, dt);
				body.forward = deck.velocity;
				error = std::fmax(error, std::fabs(body.forward - solved));
				contactForce = std::fmax(contactForce, std::fabs(body.sumLeft));
				heading += body.headingDelta;
				if (!contact) {
					float x = std::cos(heading) * body.forward - std::sin(heading) * body.left;
					float y = std::sin(heading) * body.forward + std::cos(heading) * body.left;
					error = std::fmax(error, std::hypot(x - 3.2f, y + 9.0f));
				}
			}
			printf("%d FPS, tyre contact %d: max speed error %.6f m/s, heading %.3f, max side force %.1f N\n",
				fps, contact, error, heading, contactForce);
			Check(error < .001f && std::fabs(heading) > .2f && (!contact || contactForce > 100),
				contact ? "a sliding board recovering into a tight carve keeps the solved tyre impulses"
						: "a rotating board preserves its world velocity through a full turn");
		}
	}
	{
		State s;
		s.velocity = .25f;
		s.groundedLastStep = true;
		Check(RollingSpeed(s, 0, 0, 0, .0133f) == 0, "a stopped coasting board stays stopped");
		s.velocity = 5;
		float stopped = RollingSpeed(s, 0, 0, 0, .0133f);
		Advance(s, p, true, false, false, false, true, stopped, false, 0, .0133f);
		Check(s.velocity > 0 && s.velocity <= p.kickForce / p.mass * .0133f,
			"a fresh push against a stopped board delivers only that kick");
		s.velocity = 5;
		Check(RollingSpeed(s, 4.95f, 4.8f, 0, .0133f) > 4.84f, "a straight coast keeps a small friction loss between frame samples");
		s.groundedLastStep = false;
		Check(RollingSpeed(s, 4.95f, 4.8f, 0, .0133f) == 4.8f, "touchdown starts from the solved speed");
		State landed;
		landed.sketchyLanding = true;
		Params free;
		free.rollingHard = free.aeroDrag = 0;
		Advance(landed, free, false, false, false, false, true, 9, false, 0, .0133f);
		float landing = landed.velocity;
		Advance(landed, free, false, false, false, false, true, landing, false, 0, .0133f);
		Check(landing == 9 * kSketchySpeedScale && landed.velocity == landing, "a sketchy landing reduces the current roll exactly once");
	}

	{
		State board;
		State clean;
		float dt = 1.0f / 75;
		float peak = 0, error = 0;
		for (int i = 0; i < 75 * 10; i++) {
			bool kicking = i < 75 * 5;
			float seed = std::fmax(0, board.velocity - .03f);
			float roll = RollingSpeed(board, seed, seed, 0, dt);
			Advance(board, p, kicking, false, false, false, true, roll, false, 0, dt);
			Advance(clean, p, kicking, false, false, false, true, clean.velocity, false, 0, dt);
			error = std::fmax(error, std::fabs(clean.velocity - board.velocity));
			peak = std::fmax(peak, board.velocity);
		}
		Check(peak > 4 && board.velocity > 2 && board.velocity < peak && error < .001f,
			"repeated straight kicks and the following coast survive small contact losses between frames");
	}

	{
		State s;
		s.velocity = 5;
		s.groundedLastStep = true;
		Check(std::fabs(RollingSpeed(s, 5.05f, 5.05f, 0, .0133f) - 5) < 1e-5f, "a small gain between frame samples is taken back out like a small loss");
		Check(RollingSpeed(s, 5.05f, 5.05f, 3, .0133f) == 5.05f, "a sideways slide keeps what the body gained");
		Check(RollingSpeed(s, 6.5f, 6.5f, 0, .0133f) == 6.5f, "a push from the world is truth");
		Check(RollingSpeed(s, 5.05f, .02f, 0, .0133f) >= 0, "taking a gain back out never turns the board round");
	}

	//the body feels the slope between frames and the model is told the grade: down a ramp and back up it the pull counts once each way
	for (int fps : {30, 60, 144}) {
		float dt = 1.0f / fps;
		const float sine = .5f, cosine = .8660254f, pull = 19.62f;
		Params free;
		free.rollingHard = free.aeroDrag = 0;
		State board;
		board.groundedLastStep = true;
		board.velocity = 4;
		float bottom = 0;
		for (int leg = 0; leg < 2; ++leg) {
			float noseZ = leg ? sine : -sine;
			for (int i = 0; i < fps / 2; ++i) {
				float seed = board.velocity - pull * noseZ * cosine * dt;
				float roll = RollingSpeed(board, seed, seed, 0, dt);
				Advance(board, free, false, false, false, false, true, roll, false, -pull * noseZ, dt);
			}
			if (!leg) bottom = board.velocity;
		}
		printf("%d FPS ramp: 4.00 m/s in, %.2f at the bottom, %.2f back at the top\n", fps, bottom, board.velocity);
		Check(std::fabs(bottom - (4 + pull * sine * .5f)) < .05f, "down a ramp the slope's pull counts once");
		Check(std::fabs(board.velocity - 4) < .05f, "a board rolled down a ramp and back up it ends at the speed it began with");
	}

	if (failures) {
		printf("HARNESS FAIL (%d)\n", failures);
		return 1;
	}
	printf("HARNESS PASS\n");
	return 0;
}
