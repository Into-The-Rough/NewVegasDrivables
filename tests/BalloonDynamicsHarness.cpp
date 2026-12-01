#include "../dynamics/BalloonDynamics.h"
#include <cassert>
#include <cstdio>

using namespace BalloonDynamics;

struct Flight {
	Params p;
	State s;
	float z = 0; //units over ground
	unsigned passengers = 0;
	float integrity = 1;
	bool assist = false, assisting = false;
	float touchdown = 0; //m/s of the last arrival on the ground
	float assisted = 0; //s of burner the assist gave

	void Run(float seconds, bool burner, bool vent, float dt = 1.0f / 60)
	{
		for (float t = 0; t < seconds; t += dt) {
			Input in;
			in.dt = dt;
			assisting = assist && !burner && !vent && z > 0.5f && AssistBurn(p, s, passengers, integrity, assisting);
			if (assisting) assisted += dt;
			in.burner = burner || assisting;
			in.vent = vent;
			in.passengers = passengers;
			in.integrity = integrity;
			in.gap = z;
			in.gapValid = true;
			in.grounded = z <= 0.5f;
			in.measuredX = s.vx;
			in.measuredY = s.vy;
			in.measuredZ = s.vz;
			in.windX = 4;
			Step(s, p, in);
			z += s.vz * dt * 70.0f;
			if (z < 0) {
				z = 0;
				if (s.vz < 0) touchdown = -s.vz;
				s.vz = 0;
			}
		}
	}
};

int main()
{
	setvbuf(stdout, nullptr, _IONBF, 0);
	Flight f;
	Begin(f.s, f.p, 0);
	float liftoff = -1;
	for (float t = 0; t < 60 && liftoff < 0; t += 0.5f) {
		f.Run(0.5f, true, false);
		if (f.z > 10) liftoff = t + 0.5f;
	}
	std::printf("pilot alone: lifts off after %.1f s of burner at heat %.1f\n", liftoff, f.s.heat);
	assert(liftoff > 2 && liftoff < 20);
	f.Run(20, true, false);
	std::printf("held burner 20 s more: climb %.2f m/s heat %.1f height %.0f m\n", f.s.vz, f.s.heat, f.z / 70);
	assert(f.s.vz > 1.5f && f.s.vz < 6.0f);
	//find the burner duty that holds the height: blip one second in every n
	float before = f.z;
	for (int i = 0; i < 30; ++i) {
		f.Run(1, true, false);
		f.Run(3.2f, false, false);
	}
	std::printf("one second in 4.2: drift %+.0f m over two minutes, vz %+.2f heat %.1f\n", (f.z - before) / 70, f.s.vz, f.s.heat);
	f.Run(25, false, false);
	std::printf("burner off 25 s: vz %+.2f heat %.1f\n", f.s.vz, f.s.heat);
	assert(f.s.vz < -0.5f && f.s.vz > -7.0f);
	f.Run(8, false, true);
	std::printf("vent 8 s: vz %+.2f heat %.1f\n", f.s.vz, f.s.heat);
	assert(f.s.vz < -2.0f);
	std::printf("drift %.2f m/s with 4 m/s wind at %.0f m\n", f.s.vx, f.z / 70);

	Flight two;
	two.passengers = 1;
	Begin(two.s, two.p, 1);
	liftoff = -1;
	for (float t = 0; t < 60 && liftoff < 0; t += 0.5f) {
		two.Run(0.5f, true, false);
		if (two.z > 10) liftoff = t + 0.5f;
	}
	std::printf("pilot and companion: lifts off after %.1f s\n", liftoff);
	assert(liftoff > 2 && liftoff < 25);

	Flight torn;
	Begin(torn.s, torn.p, 0);
	torn.s.heat = 90;
	torn.z = 20000;
	torn.integrity = 0;
	torn.Run(15, true, false);
	std::printf("shot to pieces: vz %+.2f m/s heat %.1f\n", torn.s.vz, torn.s.heat);
	assert(torn.s.vz < -9.0f);

	Flight holed;
	Begin(holed.s, holed.p, 0);
	holed.s.heat = 85;
	holed.z = 7000;
	holed.integrity = 0.4f;
	holed.Run(30, true, false);
	std::printf("holed to 40%%, burner held: vz %+.2f heat %.1f\n", holed.s.vz, holed.s.heat);

	//vent hard from 120 m and let go at 50 m: the heat is long gone, the pilot only softens it
	//let the envelope cool from 100 m: the usual arrival, which the pilot's hand brings in soft
	for (int pass = 0; pass < 4; ++pass) {
		bool vented = pass < 2;
		Flight fall;
		fall.assist = pass & 1;
		Begin(fall.s, fall.p, 0);
		fall.s.heat = BalloonDynamics::FloatHeat(fall.p, 0);
		fall.z = (vented ? 120 : 100) * 70;
		if (vented)
			while (fall.z > 50 * 70) fall.Run(0.1f, false, true);
		for (float t = 0; t < 300 && fall.z > 0; t += 0.1f) fall.Run(0.1f, false, false);
		std::printf("%s: touchdown %.2f m/s %s, assist burned %.1f s\n", vented ? "vented from 120 m" : "cooled from 100 m",
			fall.touchdown, fall.assist ? "assisted" : "unassisted", fall.assisted);
		if (vented && fall.assist) assert(fall.assisted > 3.0f);
		if (!vented && fall.assist) assert(fall.touchdown < 2.0f);
		if (!vented && !fall.assist) assert(fall.touchdown > 2.6f);
	}
	//a descent already arriving soft is left alone, a fast one near the ground is caught
	{
		Params p;
		State s;
		Begin(s, p, 0);
		s.heat = FloatHeat(p, 0);
		s.gap = 20 * 70;
		s.vz = -1.0f;
		assert(!AssistBurn(p, s, 0, 1, false));
		s.vent = 0.5f;
		s.vz = -4.0f;
		assert(!AssistBurn(p, s, 0, 1, false));
		s.vent = 0;
		s.heat = FloatHeat(p, 0) - 20;
		assert(AssistBurn(p, s, 0, 1, false));
		s.gap = p.assistHeight + 10;
		assert(!AssistBurn(p, s, 0, 1, false));
	}

	Params keys;
	assert(ApplyKey(keys, "fBalloonLift", "0.03") && keys.lift == 0.03f);
	assert(!ApplyKey(keys, "fBalloonNothing", "1"));
	assert(Valid(Params()));
	std::printf("ok\n");
	return 0;
}
