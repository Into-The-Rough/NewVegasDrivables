#include "../dynamics/DeckDynamics.h"
#include "../dynamics/DeckSlope.h"
#include <cstdio>

static int s_failures = 0;

static void Check(bool ok, const char* what)
{
	std::printf("%s %s\n", ok ? "PASS" : "FAIL", what);
	if (!ok) s_failures++;
}

using namespace DeckSlope;

//a full pivot at one frame rate: the angle turned and the frames it took
static float Pivot(float steer, float fps, int* frames = nullptr)
{
	Turn t;
	TurnInput in;
	in.speed = 0.2f;
	in.noseZ = 0.5f;
	in.steer = steer;
	in.grounded = true;
	in.dt = 1.0f / fps;
	float turned = 0;
	int count = 0;
	for (int i = 0; i < 400; i++) {
		TurnOutput out = Advance(t, in);
		turned += out.yawRate * in.dt;
		count++;
		if (out.finished) break;
	}
	if (frames) *frames = count;
	return turned;
}

int main()
{
	Check(Acceleration(0) == 0, "level ground pulls nothing");
	Check(std::fabs(Acceleration(0.5f) + kGravity * 0.5f) < 1e-4f && Acceleration(-0.5f) > 0, "uphill slows the nose's way, downhill speeds it");
	Check(Acceleration(5.0f) == -kGravity && Acceleration(NAN) == 0, "a bad nose pulls no more than straight up");
	{
		//the deck model on a 30 degree ramp with no drag to speak of: up, stop, and back down the way it came
		DeckDynamics::Params p;
		p.rollingHard = 0;
		p.aeroDrag = 0;
		DeckDynamics::State s;
		s.velocity = 6.0f;
		float dt = 1.0f / 75.0f, climbed = 0, top = 0, seconds = 0;
		while (s.velocity > 0 && seconds < 5.0f) {
			DeckDynamics::Advance(s, p, false, false, false, false, true, s.velocity, false, Acceleration(0.5f), dt);
			climbed += s.velocity * dt * 0.5f;
			seconds += dt;
		}
		top = climbed;
		Check(std::fabs(seconds - 6.0f / (kGravity * 0.5f)) < 0.05f, "6 m/s up a 30 degree ramp stalls when gravity has taken it all");
		Check(std::fabs(top - 36.0f / (2 * kGravity)) < 0.05f, "having climbed its speed's height, 0.92 m");
		for (int i = 0; i < 75; i++) DeckDynamics::Advance(s, p, false, false, false, false, true, s.velocity, false, Acceleration(0.5f), dt);
		Check(s.velocity < -5.0f, "then it rolls back down backwards, gaining speed");
	}
	{
		int frames = 0;
		Check(std::fabs(Pivot(1.0f, 75.0f, &frames) + kPi) < 0.001f, "a right steer at the stall pivots half a turn clockwise");
		Check(std::fabs(frames / 75.0f - kTurnSeconds) < 0.03f, "in its own time");
		Check(std::fabs(Pivot(-1.0f, 75.0f) - kPi) < 0.001f, "a left steer pivots the other way");
		Check(std::fabs(Pivot(1.0f, 30.0f) + kPi) < 0.001f && std::fabs(Pivot(1.0f, 144.0f) + kPi) < 0.001f, "half a turn at 30 and 144 frames a second");
		Turn t;
		TurnInput in;
		in.speed = 0.2f;
		in.noseZ = 0.5f;
		in.steer = 1.0f;
		in.grounded = true;
		in.dt = 1.0f / 75.0f;
		float most = 0;
		for (int i = 0; i < 60; i++) {
			TurnOutput out = Advance(t, in);
			if (std::fabs(out.yawRate) > most) most = std::fabs(out.yawRate);
			if (out.finished) break;
		}
		Check(most < 12.0f, "never faster than twelve radians a second");
	}
	{
		auto starts = [](float speed, float noseZ, float steer, bool grounded, bool blocked) {
			Turn t;
			TurnInput in;
			in.speed = speed;
			in.noseZ = noseZ;
			in.steer = steer;
			in.grounded = grounded;
			in.blocked = blocked;
			in.dt = 1.0f / 75.0f;
			return Advance(t, in).started;
		};
		Check(starts(0.2f, 0.5f, 1.0f, true, false), "a stalled board on a slope pivots");
		Check(starts(-1.0f, 0.5f, 1.0f, true, false), "so does one that has begun to roll back");
		Check(!starts(0.2f, 0.5f, 0.0f, true, false), "neutral steering lets the board roll back");
		Check(!starts(3.0f, 0.5f, 1.0f, true, false), "a board still climbing steers, it does not pivot");
		Check(!starts(-3.0f, 0.5f, 1.0f, true, false), "nor one rolling back at speed");
		Check(!starts(0.2f, 0.05f, 1.0f, true, false), "nor a stalled board on the flat");
		Check(!starts(0.2f, 0.25f, 1.0f, true, false) && starts(0.2f, 0.4f, 1.0f, true, false),
			"nor one at the foot of a ramp's curve, from twenty degrees it does");
		Check(!starts(0.2f, -0.5f, 1.0f, true, false), "nor one whose nose already points down the slope");
		Check(!starts(0.2f, 0.5f, 1.0f, false, false) && !starts(0.2f, 0.5f, 1.0f, true, true), "nor one in the air or on a rail");
		Turn t;
		TurnInput in;
		in.speed = 0.2f;
		in.noseZ = 0.5f;
		in.steer = 1.0f;
		in.grounded = true;
		in.dt = 1.0f / 75.0f;
		Advance(t, in);
		in.grounded = false;
		TurnOutput out = Advance(t, in);
		Check(out.interrupted && !t.active && out.yawRate == 0, "leaving the ground ends a pivot");
		in.grounded = true;
		Advance(t, in);
		in.dt = 0;
		out = Advance(t, in);
		Check(out.interrupted && !t.active, "a bad frame ends one too");
	}
	{
		auto way = [](float steer, float spin, bool cycle = false) {
			Turn t;
			TurnInput in;
			in.speed = 0.2f;
			in.noseZ = 0.5f;
			in.steer = steer;
			in.spin = spin;
			in.automatic = cycle;
			in.grounded = true;
			in.dt = 1.0f / 75.0f;
			return Advance(t, in).yawRate;
		};
		Check(way(1.0f, 2.0f) < 0 && way(-1.0f, -2.0f) > 0, "a steer key picks the way round, whatever the board was doing");
		Check(way(0, 0.4f) == 0 && way(0.1f, -0.4f) == 0, "board spin and stick drift cannot initiate a kickturn");
		Check(way(0, 0.4f, true) > 0 && way(0, -0.4f, true) < 0 && way(0, 0, true) < 0, "pedal cycles keep their automatic turn");
	}
	{
		Check(Pump(6.0f, 2.0f, false) == 0, "a rider standing through a curve gains nothing");
		Check(Pump(6.0f, 2.0f, true) > 0 && Pump(-6.0f, -2.0f, true) < 0, "a crouch through a rising curve drives the board the way it rolls");
		Check(Pump(6.0f, -2.0f, true) == 0 && Pump(-6.0f, 2.0f, true) == 0, "a crest falling away under the board gives nothing");
		Check(Pump(6.0f, kPumpMinPitch * 0.9f, true) == 0 && Pump(kPumpMinSpeed * 0.9f, 2.0f, true) == 0, "nor does a bump or a crawl");
		Check(Pump(kPumpTopSpeed, 2.0f, true) == 0 && Pump(kPumpTopSpeed + 3.0f, 2.0f, true) == 0, "nor a board already at a pump's top speed");
		Check(Pump(0.0f / 0.0f, 2.0f, true) == 0 && Pump(6.0f, 0.0f / 0.0f, true) == 0, "bad readings give nothing");
		//a quarter of a circle of 3.3 m ridden crouched from 6 m/s, slope and drag left out
		float speed = 6.0f, turned = 0, dt = 1.0f / 75.0f;
		while (turned < kPi * 0.5f) {
			float rate = speed / 3.3f;
			speed += Pump(speed, rate, true) * dt;
			turned += rate * dt;
		}
		std::printf("measured pump: a quarter curve from 6.00 m/s leaves %.2f\n", speed);
		Check(speed > 6.5f && speed < 7.4f, "a quarter pipe's curve is worth most of a metre a second from six");
	}
	{
		//a quarter pipe's top with the rear tyre on the face and the front past the lip, as logged
		float nose[3] = {-0.063f, 0.076f, 0.995f}, face[3] = {-0.94f, -0.04f, 0.35f};
		Check(SurfaceClimb(nose, face) > 0.9f, "a cycle stalled on a near vertical face has stalled on a steep slope");
		//a 33 degree bank ridden straight up, both tyres on it
		float up33[3] = {-0.545f, 0, 0.839f}, nose33[3] = {0.839f, 0, 0.545f};
		Check(std::fabs(SurfaceClimb(nose33, up33) - 0.545f) < 0.002f, "on a bank the climb is the bank's");
		//after a crash, the rear tyre on a ramp and the front 45 units in the air, as logged: nose 22 degrees up
		float crashed[3] = {-0.811f, -0.444f, 0.382f}, ramp[3] = {-0.41f, 0.51f, 0.76f};
		Check(crashed[2] >= kTurnSlope && SurfaceClimb(crashed, ramp) < kTurnSlope, "a nose held up off a shallow surface is not a stall on a slope");
		//the bank a logged bmx ride stopped on, and the shallowest face it turned round on
		auto stalled = [](float degrees, float slope) {
			Turn t;
			TurnInput in;
			in.speed = 0.6f;
			in.noseZ = std::sin(degrees * 0.01745329f);
			in.slope = slope;
			in.automatic = slope == kCycleTurnSlope;
			in.steer = in.automatic ? 0.0f : 1.0f;
			in.grounded = true;
			in.dt = 1.0f / 75.0f;
			return Advance(t, in).started;
		};
		Check(stalled(21, kTurnSlope) && !stalled(21, kCycleTurnSlope), "stopped on a 21 degree bank a board turns round, a bicycle stays as it stands");
		Check(stalled(43, kCycleTurnSlope) && stalled(80, kCycleTurnSlope), "a bicycle stalled on a ramp's face turns round");
		float flat[3] = {0, 0, 1}, wheelie[3] = {0.94f, 0, 0.342f}, level[3] = {1, 0, 0}, tail[3] = {0.2f, 0, 0.98f};
		Check(SurfaceClimb(wheelie, flat) == 0 && SurfaceClimb(level, flat) == 0, "nor is a front wheel lifted on the flat");
		Check(SurfaceClimb(tail, flat) == 0, "a ride standing on its tail lies along no slope");
		float bad[3] = {0.0f / 0.0f, 0, 0};
		Check(SurfaceClimb(bad, flat) == 0, "a bad reading gives no slope");
	}
	std::printf("%d failures\n", s_failures);
	return s_failures ? 1 : 0;
}
