#include "../dynamics/SteadyFrameCore.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>

static int s_failures = 0;

static void Check(bool ok, const char* what)
{
	std::printf("%s %s\n", ok ? "PASS" : "FAIL", what);
	if (!ok) s_failures++;
}

using namespace SteadyFrameCore;

constexpr float kDegrees = 0.01745329f;

//heading clockwise from +y, pitch about the board's left, roll about its nose
static Frame Board(float x, float y, float z, float heading, float pitch, float roll)
{
	Frame f;
	f.position = {x, y, z};
	float base[3][3] = {{std::sin(heading), -std::cos(heading), 0}, {std::cos(heading), std::sin(heading), 0}, {0, 0, 1}};
	float p[3][3], r[3][3], tilt[3][3];
	AxisAngle({0, 1, 0}, pitch, p);
	AxisAngle({1, 0, 0}, roll, r);
	Multiply(p, r, tilt);
	Multiply(base, tilt, f.rotation);
	return f;
}

static Input Feed(const Frame& f, float vx, float vy, bool air, float dt)
{
	Input in;
	in.raw = f;
	in.heading = NoseHeading(f.rotation, 0);
	in.travelX = vx;
	in.travelY = vy;
	in.airborne = air;
	in.dt = dt;
	return in;
}

static float Noise(unsigned& seed)
{
	seed = seed * 1664525u + 1013904223u;
	return ((seed >> 8) & 0xFFFF) / 32767.5f - 1.0f;
}

//heading of the nose once the frame is stood upright
static float FlatHeading(const Frame& f)
{
	float level[3][3], flat[3][3];
	Align(Column(f.rotation, 2), {0, 0, 1}, Column(f.rotation, 0), level);
	Multiply(level, f.rotation, flat);
	return NoseHeading(flat, 0);
}

//a frame from its nose and its up, the up squared to the nose
static Frame Hull(Vec nose, Vec up, float z)
{
	nose = Normalised(nose, {0, 1, 0});
	up = Normalised(Add(up, nose, -Dot(up, nose)), {0, 0, 1});
	Vec left = Cross(up, nose);
	Frame f;
	f.position = {0, 0, z};
	const Vec axes[3] = {nose, left, up};
	for (int c = 0; c < 3; c++) {
		f.rotation[0][c] = axes[c].x;
		f.rotation[1][c] = axes[c].y;
		f.rotation[2][c] = axes[c].z;
	}
	return f;
}

//up a quarter pipe facing +x, a turn round at its top and the ride back out, the wall and the speeds a logged bmx ride's.
//side turns the nose about the wall's normal, the heading runs the other way. true when the camera held on the wall and
//came round behind the ride the way its nose went
static bool WallTurn(float side, const char* what)
{
	State s;
	Output out;
	const float dt = 1.0f / 75.0f;
	unsigned seed = 7;
	for (int i = 0; i < 90; i++) Step(s, Feed(Board(0, 0, 0, -1.5707963f, 0, 0), -600.0f, 0, false, dt), out);
	float behind = out.heading, z = 0;
	const Vec wall = Normalised({0.96f, 0, 0.29f}, {1, 0, 0}), climb = Normalised({-0.29f, 0, 0.96f}, {0, 0, 1});
	float strayed = 0;
	//nose up the wall, what crosses the ground is a fifth of the motion and swings about
	for (int i = 0; i < 45; i++) {
		float across = 120.0f * Noise(seed);
		z += 580.0f * dt;
		Step(s, Feed(Hull(Add(climb, {0, 1, 0}, 0.2f), wall, z), -30.0f, across, false, dt), out);
		strayed = std::fmax(strayed, std::fabs(Wrap(out.heading - behind)));
	}
	//stalled, the nose comes round on the wall
	for (int i = 1; i <= 34; i++) {
		float turn[3][3];
		AxisAngle(wall, side * 3.14159265f * i / 34, turn);
		Vec nose = {turn[0][0] * climb.x + turn[0][1] * climb.y + turn[0][2] * climb.z,
			turn[1][0] * climb.x + turn[1][1] * climb.y + turn[1][2] * climb.z,
			turn[2][0] * climb.x + turn[2][1] * climb.y + turn[2][2] * climb.z};
		Step(s, Feed(Hull(nose, wall, z), 0, 0, false, dt), out);
		strayed = std::fmax(strayed, std::fabs(Wrap(out.heading - behind)));
	}
	//down the wall nose first, its line across the ground well off the nose's
	for (int i = 0; i < 30; i++) {
		z -= 576.0f * dt;
		Step(s, Feed(Hull({0.05f, -0.194f, -0.98f}, wall, z), 121.0f, 117.0f, false, dt), out);
		strayed = std::fmax(strayed, std::fabs(Wrap(out.heading - behind)));
	}
	bool oneWay = true;
	float swung = 0;
	for (int i = 0; i < 150; i++) {
		float last = out.heading, wobble = 0.06f * Noise(seed);
		Step(s, Feed(Board(0, 0, z, 1.5707963f, 0, 0), 600.0f * std::cos(wobble), 600.0f * std::sin(wobble), false, dt), out);
		float step = Wrap(out.heading - last);
		if (std::fabs(Wrap(1.5707963f - last)) > 0.2f && step * side > 1e-6f) oneWay = false;
		swung += step;
	}
	bool behindAgain = std::fabs(Wrap(out.heading - 1.5707963f)) < 4.0f * kDegrees && std::fabs(swung + side * 3.14159265f) < 4.0f * kDegrees;
	std::printf("%s: strayed %.2f deg on the wall, one way %d, swung %.1f deg to %.1f\n", what, strayed / kDegrees, oneWay, swung / kDegrees,
		out.heading / kDegrees);
	return strayed < 2.0f * kDegrees && oneWay && behindAgain;
}

static float Up(const Frame& f, const Frame& g) { return Angle(Column(f.rotation, 2), Column(g.rotation, 2)); }

struct Smooth {
	float z, heading, pitch, roll, vx, vy;
};

static Smooth SmoothAt(float t)
{
	float turn = 0.6f * std::sin(0.4f * t);
	return {10.0f * std::sin(6.2831853f * 0.7f * t) + 4.0f * std::sin(6.2831853f * 3.1f * t), turn,
		6.0f * kDegrees * std::sin(6.2831853f * 0.5f * t), 5.0f * kDegrees * std::sin(6.2831853f * 1.3f * t),
		300.0f * std::sin(turn), 300.0f * std::cos(turn)};
}

static Output RunSmooth(int rate, float seconds)
{
	State s;
	Output out;
	int frames = (int)(seconds * rate + 0.5f);
	for (int i = 0; i <= frames; i++) {
		float t = (float)i / rate;
		Smooth m = SmoothAt(t);
		Step(s, Feed(Board(m.vx * t, m.vy * t, m.z, m.heading, m.pitch, m.roll), m.vx, m.vy, false, 1.0f / rate), out);
	}
	return out;
}

int main()
{
	{
		State s;
		Output out;
		unsigned seed = 7;
		const float dt = 1.0f / 60.0f;
		float rawTilt = 0, riderTilt = 0, rawRise = 0, cameraRise = 0, rawJerk = 0, cameraJerk = 0;
		float worstHeight = 0, worstTilt = 0;
		bool tight = true;
		Frame lastRaw, lastRider;
		float lastRawZ = 0, lastCameraZ = 0, rawStep = 0, cameraStep = 0;
		for (int i = 0; i < 240; i++) {
			float y = 300.0f * dt * i;
			Frame raw = Board(0, y, 3.0f * Noise(seed), 0, 4.0f * kDegrees * Noise(seed), 4.0f * kDegrees * Noise(seed));
			Step(s, Feed(raw, 0, 300.0f, false, dt), out);
			if (i > 60) {
				rawTilt += Up(raw, lastRaw);
				riderTilt += Up(out.rider, lastRider);
				float rs = raw.position.z - lastRawZ, cs = out.camera.z - lastCameraZ;
				rawRise += std::fabs(rs);
				cameraRise += std::fabs(cs);
				rawJerk += std::fabs(rs - rawStep);
				cameraJerk += std::fabs(cs - cameraStep);
				rawStep = rs;
				cameraStep = cs;
			}
			float height = std::fabs(out.rider.position.z - raw.position.z);
			if (height > worstHeight) worstHeight = height;
			float tilt = Up(out.rider, raw);
			if (tilt > worstTilt) worstTilt = tilt;
			tight = tight && out.rider.position.x == raw.position.x && out.rider.position.y == raw.position.y;
			lastRaw = raw;
			lastRider = out.rider;
			lastRawZ = raw.position.z;
			lastCameraZ = out.camera.z;
		}
		std::printf("rough ride: deck tilt %.1f deg rider %.1f, deck rise %.1f camera %.1f, deck jerk %.1f camera %.1f\n",
			rawTilt / kDegrees, riderTilt / kDegrees, rawRise, cameraRise, rawJerk, cameraJerk);
		Check(riderTilt * 8 < rawTilt, "a rattling deck turns the rider's frame at under an eighth of its own rate");
		Check(cameraRise * 8 < rawRise, "and moves the camera anchor up and down under an eighth as far");
		Check(cameraJerk * 20 < rawJerk, "with under a twentieth of the jerk");
		Check(worstHeight <= kRiderHeightReach + 1e-3f, "the rider never sits further off the deck than the leg reach");
		Check(worstTilt <= kRiderTiltReach + 1e-3f, "nor leans further off its tilt");
		Check(tight, "and stays exactly over the deck across the ground");
	}
	{
		State s;
		Output out;
		const float dt = 1.0f / 60.0f;
		float slope = 8.0f * kDegrees;
		float z = 0, y = 0;
		for (int i = 0; i < 60; i++) {
			y += 300.0f * dt;
			Step(s, Feed(Board(0, y, z, 0, 0, 0), 0, 300.0f, false, dt), out);
		}
		Frame raw;
		for (int i = 0; i < 60; i++) {
			y += 300.0f * dt;
			z += 300.0f * std::tan(slope) * dt;
			raw = Board(0, y, z, 0, -slope, 0);
			Step(s, Feed(raw, 0, 300.0f, false, dt), out);
		}
		Check(Up(out.rider, raw) < 0.5f * kDegrees, "a steady slope is taken in full within a second");
		Check(std::fabs(out.rider.position.z - z) < 0.5f, "and so is the climb it makes, without lag");
		Check(std::fabs(out.camera.z - z) < 1.0f, "the camera anchor climbs with it");
		for (int i = 0; i < 60; i++) {
			y += 300.0f * dt;
			raw = Board(0, y, z, 0, 0, 12.0f * kDegrees);
			Step(s, Feed(raw, 0, 300.0f, false, dt), out);
		}
		Check(Up(out.rider, raw) < 0.5f * kDegrees, "a held carve lean past the reach is taken in full within a second");
		Check(std::fabs(Wrap(FlatHeading(out.rider) - FlatHeading(raw))) < 0.05f * kDegrees, "the rider keeps the deck's own yaw");
	}
	{
		State s;
		Output out;
		const float dt = 1.0f / 60.0f;
		float rate = 60.0f * kDegrees, line = 0, highest = 0;
		Step(s, Feed(Board(0, 0, 0, 0, 0, 0), 0, 400.0f, false, dt), out);
		for (int i = 0; i < 270; i++) {
			if (i < 90) line += rate * dt;
			//the nose swings about the line, the camera reads the line
			Step(s, Feed(Board(0, 0, 0, line + 0.3f * std::sin(i * 0.4f), 0, 0), 400.0f * std::sin(line), 400.0f * std::cos(line), false, dt),
				out);
			if (out.heading > highest) highest = out.heading;
		}
		Check(std::fabs(out.heading - line) < 1.0f * kDegrees, "the camera heading settles on the travel line after a turn");
		Check(highest <= line + 1e-4f, "without overshooting it");
		Check(std::fabs(out.heading - 1.5707963f) < 1.0f * kDegrees, "and the line is the travel's, not the swinging nose's");
		float held = out.heading;
		for (int i = 0; i < 120; i++) Step(s, Feed(Board(0, 0, 0, 0, 0, 0), 20.0f, 0, false, dt), out);
		Check(out.heading == held, "nearly stopped, the heading holds");
		for (int i = 0; i < 120; i++) Step(s, Feed(Board(0, 0, 0, held, 0, 0), -400.0f, 0, false, dt), out);
		Check(std::fabs(out.heading - held) < 1e-3f, "rolling backwards, the camera keeps facing the way it faced");
		//turned round at the top of a ramp and riding back nose first, the view comes round behind the ride
		float before = out.heading, fastest = 0;
		for (int i = 0; i < 180; i++) {
			float last = out.heading;
			Step(s, Feed(Board(0, 0, 0, held + 3.14159265f, 0, 0), -400.0f, 0, false, dt), out);
			float swing = std::fabs(Wrap(out.heading - last)) / dt;
			if (swing > fastest) fastest = swing;
		}
		Check(std::fabs(Wrap(out.heading - before - 3.14159265f)) < 1.0f * kDegrees, "turned round and leading with its nose, the camera comes round behind it");
		Check(fastest <= kHeadingSwing + 1e-3f, "swinging no faster than its limit");
	}
	{
		State s;
		Output out;
		const float dt = 1.0f / 60.0f;
		for (int i = 0; i < 30; i++) Step(s, Feed(Board(0, 0, 5.0f * (i & 1), 0, 0, 0), 0, 300.0f, false, dt), out);
		Frame far = Board(4000, -2000, 600, 1.0f, 5.0f * kDegrees, 0);
		Step(s, Feed(far, 0, 0, false, dt), out);
		Check(out.snapped && out.rider.position.z == 600 && out.camera.z == 600 && Up(out.rider, far) < 1e-4f,
			"a teleport snaps the frame onto the deck");
		Check(std::fabs(out.heading - 1.0f) < 1e-4f, "and the camera heading onto its nose");
		Step(s, Feed(Board(4000, -2000, 620, 1.0f, 0, 0), 0, 0, false, 0.5f), out);
		Check(out.snapped && out.rider.position.z == 620, "a long hitch starts the frame afresh");
	}
	{
		State s;
		Output out;
		const float dt = 1.0f / 60.0f;
		float z = 0, vz = 450.0f, worst = 0, late = 0, landed = 0;
		for (int i = 0; i < 30; i++) Step(s, Feed(Board(0, 0, 0, 0, 0, 0), 0, 300.0f, false, dt), out);
		//the ground flag lags the pop by a few frames, and the landing by one
		int frame = 0;
		bool air = false;
		while (z >= 0 || frame < 3) {
			vz -= 1372.0f * dt;
			z += vz * dt;
			if (z < 0) z = 0;
			Step(s, Feed(Board(0, 0, z, 0, 0, 0), 0, 300.0f, air, dt), out);
			float off = std::fabs(out.rider.position.z - z);
			if (off > worst) worst = off;
			if (frame >= 12 && air && off > late) late = off;
			air = ++frame >= 3 && z > 0;
			if (z == 0 && frame > 3) break;
		}
		for (int i = 0; i < 60; i++) {
			Step(s, Feed(Board(0, 0, 0, 0, 0, 0), 0, 300.0f, false, dt), out);
			float off = std::fabs(out.rider.position.z);
			if (off > worst) worst = off;
			landed = off;
		}
		Check(worst <= kRiderHeightReach + 1e-3f, "through a pop, a flight and a landing the rider stays within reach of the deck");
		Check(late < 0.5f, "in the air it is back on the deck within a few frames");
		Check(landed < 0.5f, "and a second after landing it is back on it");
	}
	{
		//turned round by one side and away on a line 135 degrees off the old one by the other: the short way is taken
		State s;
		Output out;
		const float dt = 1.0f / 75.0f;
		for (int i = 0; i < 60; i++) Step(s, Feed(Board(0, 0, 0, 0, 0, 0), 0, 400.0f, false, dt), out);
		float from = out.heading, swung = 0;
		for (int i = 1; i <= 34; i++) Step(s, Feed(Board(0, 0, 0, -3.14159265f * i / 34, 0, 0), 0, 0, false, dt), out);
		const float line = 2.3561945f;
		for (int i = 0; i < 150; i++) {
			float last = out.heading;
			Step(s, Feed(Board(0, 0, 0, line, 0, 0), 400.0f * std::sin(line), 400.0f * std::cos(line), false, dt), out);
			swung += Wrap(out.heading - last);
		}
		std::printf("off line turn: swung %.1f deg to %.1f\n", swung / kDegrees, out.heading / kDegrees);
		Check(std::fabs(swung - Wrap(line - from)) < 2.0f * kDegrees, "a line well short of a half turn is met the short way, whichever way the nose came round");
	}
	Check(WallTurn(1, "wall turn by the left"), "up a wall and turned round by the left, the camera holds and comes round the same way");
	Check(WallTurn(-1, "wall turn by the right"), "and by the right");
	{
		State s;
		Output out;
		const float dt = 1.0f / 60.0f;
		for (int i = 0; i < 60; i++) Step(s, Feed(Board(0, 0, 0, 0, 0, 0), 0, 400.0f, false, dt), out);
		for (int i = 0; i < 30; i++) Step(s, Feed(Board(0, 0, 0, 0, 0, 0), 0, -400.0f, false, dt), out);
		float held = out.heading;
		bool kept = true;
		//slid side on, the nose a few degrees either side of square to the travel
		for (int i = 0; i < 120; i++) {
			Step(s, Feed(Board(0, 0, 0, 1.5707963f + ((i & 1) ? 0.1f : -0.1f), 0, 0), 0, -400.0f, false, dt), out);
			kept = kept && std::fabs(Wrap(out.heading - held)) < 1e-3f;
		}
		Check(kept, "side on to its travel, the ride keeps the end it led with and the camera its place");
	}
	{
		Output a = RunSmooth(30, 3.0f), b = RunSmooth(75, 3.0f), c = RunSmooth(144, 3.0f);
		auto same = [](const Output& x, const Output& y) {
			return std::fabs(x.rider.position.z - y.rider.position.z) < 0.3f && std::fabs(x.camera.z - y.camera.z) < 0.5f
				&& Up(x.rider, y.rider) < 0.3f * kDegrees && std::fabs(Wrap(x.heading - y.heading)) < 0.3f * kDegrees;
		};
		std::printf("frame rates: rider z %.3f %.3f %.3f camera z %.3f %.3f %.3f heading %.4f %.4f %.4f\n", a.rider.position.z,
			b.rider.position.z, c.rider.position.z, a.camera.z, b.camera.z, c.camera.z, a.heading, b.heading, c.heading);
		Check(same(a, c) && same(b, c), "the same ride at 30, 75 and 144 Hz gives the same frame");
	}
	{
		State s;
		Output out;
		for (int i = 0; i < 20; i++) Step(s, Feed(Board(0, 5.0f * i, 2.0f * (i & 1), 0.2f, 0.05f, 0), 0, 300.0f, false, 1.0f / 60.0f), out);
		State before = s;
		Output kept = out;
		Frame good = Board(0, 100, 1, 0.2f, 0, 0);
		Frame bad = good;
		bad.position.z = NAN;
		Frame flat = good;
		std::memset(flat.rotation, 0, sizeof(flat.rotation));
		Frame broken = good;
		broken.rotation[1][1] = INFINITY;
		bool refused = !Step(s, Feed(good, 0, 300.0f, false, 0), out) && !Step(s, Feed(good, 0, 300.0f, false, -0.01f), out)
			&& !Step(s, Feed(good, 0, 300.0f, false, NAN), out) && !Step(s, Feed(bad, 0, 300.0f, false, 1.0f / 60.0f), out)
			&& !Step(s, Feed(flat, 0, 300.0f, false, 1.0f / 60.0f), out)
			&& !Step(s, Feed(broken, 0, 300.0f, false, 1.0f / 60.0f), out)
			&& !Step(s, Feed(good, NAN, 300.0f, false, 1.0f / 60.0f), out);
		Check(refused, "bad frame times, positions, rotations and travel are refused");
		Check(!std::memcmp(&before, &s, sizeof(State)) && !std::memcmp(&kept, &out, sizeof(Output)), "and change nothing");
	}
	if (s_failures) {
		std::printf("%d failures\n", s_failures);
		return 1;
	}
	if (CameraPitch(12) != 12 || CameraPitch(-25) != -25 || std::fabs(CameraPitch(37.5f) - 12.5f) > 1e-4f
		|| CameraPitch(80) != 0 || CameraPitch(-80) != 0 || CameraPitch(NAN) != 0) {
		std::puts("FAIL the camera follows a road's pitch and watches a ramp level");
		return 1;
	}
	if (RampLean(1) != 0 || RampLean(kRoadUp) != 0 || std::fabs(RampLean(0.8f) - 0.5f) > 1e-4f || RampLean(kRampUp) != 1
		|| RampLean(0) != 1 || RampLean(-1) != 1 || RampLean(NAN) != 0) {
		std::puts("FAIL a ride stands off its upright only on a face steeper than a road");
		return 1;
	}
	std::puts("steady frame passed");
	return 0;
}
