#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "drivables/BalloonCanvas.h"
#include <cmath>

namespace Drivables::BalloonCanvas {
	constexpr unsigned kSegments = 6;
	constexpr float kBreathRate = 1.6f; //rad/s, the fabric taking up a change of heat
	constexpr float kBreathDamping = 0.35f;
	constexpr float kSag = 1.6f; //m/s of air that lifts the streamer half way to level
	constexpr float kAimTime = 0.25f;
	//the envelope leans off a held basket: rad per m/s of wind, gusts on top, a slow rocking spring
	constexpr float kLeanPerWind = 0.02f, kLeanGust = 0.032f, kLeanMax = 0.09f;
	constexpr float kLeanRate = 1.3f, kLeanDamping = 0.3f, kGustTime = 2.0f;
	//aloft the envelope's drag holds it steadier than the basket swinging under it, gusts rock it less
	constexpr float kSteady = 0.5f, kAloftGust = 0.5f;
	//the burner lighting kicks the fabric out and its roar shakes it
	constexpr float kThumpKick = 6.0f, kThumpRate = 8.0f, kThumpDamping = 0.3f;
	constexpr float kShudder = 0.0025f, kShudderTime = 0.12f;
	//a free envelope wanders round, held on the ground its load lines untwist it
	constexpr float kSpinTime = 25.0f, kSpinLag = 4.0f, kTwistRate = 0.35f, kTwistDamping = 0.5f;
	constexpr float kTurn = 6.2831853f;
	static const char* const kLinks[kSegments] = {"##Streamer", "##Streamer1", "##Streamer2", "##Streamer3", "##Streamer4", "##Streamer5"};

	struct Vec {
		float x = 0, y = 0, z = 0;
	};

	static NiAVObject* Find(NiAVObject* root, const char* name)
	{
		NiFixedString key = NiFixedString::Intern(name);
		return root ? root->GetObjectByName(&key) : nullptr;
	}

	static void Refresh(NiAVObject* node)
	{
		NiUpdateData update;
		node->UpdateDownwardPass(update, 0);
	}

	static Vec Cross(const Vec& a, const Vec& b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }

	static bool Unit(Vec& v)
	{
		float length = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
		if (!std::isfinite(length) || length < 1e-4f) return false;
		v = {v.x / length, v.y / length, v.z / length};
		return true;
	}

	//a world direction in the parent's frame, the transpose undoes its rotation
	static Vec Into(const NiMatrix33& r, const Vec& w)
	{
		return {r.cr[0][0] * w.x + r.cr[1][0] * w.y + r.cr[2][0] * w.z, r.cr[0][1] * w.x + r.cr[1][1] * w.y + r.cr[2][1] * w.z,
			r.cr[0][2] * w.x + r.cr[1][2] * w.y + r.cr[2][2] * w.z};
	}

	static float Gauss(unsigned& seed)
	{
		float sum = 0;
		for (int i = 0; i < 4; ++i) {
			seed = seed * 1664525u + 1013904223u;
			sum += (float)(seed >> 8) / 16777216.0f;
		}
		return (sum - 2.0f) * 1.7320508f;
	}

	//the envelope swells, turns on its axis and leans about its mouth, so the load ring and its cables stay where
	//they are. tilt is the world direction its crown leans toward, in radians
	static void Shape(NiNode* root, float swell, float tiltX, float tiltY, float spin)
	{
		NiAVObject* envelope = Find(root, "BalloonEnvelope");
		NiAVObject* mouth = Find(root, "BalloonMouth");
		if (!envelope || !mouth || !envelope->m_parent) return;
		const NiMatrix33& frame = envelope->m_parent->m_transformWorld.rotate;
		Vec up = Into(frame, {0, 0, 1});
		Vec axis = Cross(up, Into(frame, {tiltX, tiltY, 0}));
		float angle = std::sqrt(axis.x * axis.x + axis.y * axis.y + axis.z * axis.z);
		float r[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
		if (angle > 1e-6f) {
			Vec k = {axis.x / angle, axis.y / angle, axis.z / angle};
			float s = std::sin(angle), c = 1.0f - std::cos(angle);
			float K[9] = {0, -k.z, k.y, k.z, 0, -k.x, -k.y, k.x, 0};
			for (int i = 0; i < 3; ++i)
				for (int j = 0; j < 3; ++j) {
					float kk = K[i * 3] * K[j] + K[i * 3 + 1] * K[3 + j] + K[i * 3 + 2] * K[6 + j];
					r[i * 3 + j] += s * K[i * 3 + j] + c * kk;
				}
		}
		float cs = std::cos(spin), sn = std::sin(spin);
		for (int i = 0; i < 3; ++i) {
			float x = r[i * 3], y = r[i * 3 + 1];
			r[i * 3] = x * cs + y * sn;
			r[i * 3 + 1] = y * cs - x * sn;
		}
		float scale = 1.0f + swell;
		const NiVector3& at = mouth->m_transformLocal.translate;
		NiMatrix33& rotate = envelope->m_transformLocal.rotate;
		for (int i = 0; i < 3; ++i)
			for (int j = 0; j < 3; ++j) rotate.cr[i][j] = r[i * 3 + j];
		envelope->m_transformLocal.scale = scale;
		envelope->m_transformLocal.translate = {at.x - scale * (r[0] * at.x + r[1] * at.y + r[2] * at.z),
			at.y - scale * (r[3] * at.x + r[4] * at.y + r[5] * at.z), at.z - scale * (r[6] * at.x + r[7] * at.y + r[8] * at.z)};
		Refresh(envelope);
	}

	static void Pose(NiAVObject* streamer, const Vec& down, const Vec& width, const float* bend)
	{
		//the strip hangs down its local -z with its width along local x
		Vec z = {-down.x, -down.y, -down.z};
		Vec y = Cross(z, width);
		NiMatrix33& r = streamer->m_transformLocal.rotate;
		const Vec* axes[3] = {&width, &y, &z};
		for (int c = 0; c < 3; ++c) {
			r.cr[0][c] = axes[c]->x;
			r.cr[1][c] = axes[c]->y;
			r.cr[2][c] = axes[c]->z;
		}
		NiAVObject* link = streamer;
		for (unsigned i = 1; i < kSegments; ++i) {
			link = Find(link, kLinks[i]);
			if (!link) break;
			float c = std::cos(bend[i]), s = std::sin(bend[i]);
			NiMatrix33& m = link->m_transformLocal.rotate;
			m.cr[0][0] = 1, m.cr[0][1] = 0, m.cr[0][2] = 0;
			m.cr[1][0] = 0, m.cr[1][1] = c, m.cr[1][2] = -s;
			m.cr[2][0] = 0, m.cr[2][1] = s, m.cr[2][2] = c;
		}
		Refresh(streamer);
	}

	static void Fly(State& st, NiNode* root, const Inputs& in, float dt)
	{
		NiAVObject* streamer = Find(root, "##Streamer");
		if (!streamer || !streamer->m_parent) return;
		Vec air = {in.airX, in.airY, in.airZ};
		if (!std::isfinite(air.x) || !std::isfinite(air.y) || !std::isfinite(air.z)) air = {};
		Vec want = {air.x, air.y, air.z - kSag};
		if (!Unit(want)) want = {0, 0, -1};
		float k = st.aimed ? 1.0f - std::exp(-dt / kAimTime) : 1.0f;
		Vec aim = {st.aimX + (want.x - st.aimX) * k, st.aimY + (want.y - st.aimY) * k, st.aimZ + (want.z - st.aimZ) * k};
		if (!Unit(aim)) aim = want;
		st.aimX = aim.x, st.aimY = aim.y, st.aimZ = aim.z;
		st.aimed = true;
		const NiMatrix33& frame = streamer->m_parent->m_transformWorld.rotate;
		Vec down = Into(frame, aim);
		Vec up = Into(frame, {0, 0, 1});
		Vec last = {st.widthX, st.widthY, st.widthZ};
		//the width lies level across the flow, a strip hanging plumb keeps the last one it had
		Vec width = Cross(down, up);
		if (!Unit(width)) width = last;
		width = Cross(Cross(down, width), down);
		if (!Unit(width)) width = last;
		st.widthX = width.x, st.widthY = width.y, st.widthZ = width.z;
		float speed = std::sqrt(air.x * air.x + air.y * air.y + air.z * air.z);
		float amplitude = 0.12f + 0.09f * (speed < 4.0f ? speed : 4.0f);
		st.flutter = std::fmod(st.flutter + dt * (5.0f + 2.5f * speed), 6.2831853f * 64.0f);
		float bend[kSegments] = {};
		for (unsigned i = 1; i < kSegments; ++i)
			bend[i] = amplitude * (0.4f + 0.6f * i / (kSegments - 1)) * std::sin(st.flutter - i * 1.1f);
		Pose(streamer, down, width, bend);
	}

	static void Spring(float& x, float& v, float target, float dt)
	{
		v += (-(x - target) * kLeanRate * kLeanRate - 2.0f * kLeanDamping * kLeanRate * v) * dt;
		x += v * dt;
	}

	//a held basket lets the wind push the envelope over and gusts rock it, a free one drifts with its air
	//and lags the basket swinging under it
	static void Lean(State& st, const Inputs& in, float dt)
	{
		float wx = std::isfinite(in.windX) ? in.windX : 0, wy = std::isfinite(in.windY) ? in.windY : 0;
		float held = in.anchored < 0 ? 0 : in.anchored > 1 ? 1
														   : in.anchored;
		float wind = std::sqrt(wx * wx + wy * wy);
		float spread = kLeanGust * (0.5f + 0.5f * (wind < 6.0f ? wind / 6.0f : 1.0f)) * std::sqrt(2.0f / kGustTime);
		float decay = std::exp(-dt / kGustTime);
		st.gustX = st.gustX * decay + spread * std::sqrt(dt) * Gauss(st.noise);
		st.gustY = st.gustY * decay + spread * std::sqrt(dt) * Gauss(st.noise);
		float gusting = held + (1.0f - held) * kAloftGust;
		float sx = std::isfinite(in.swingX) ? in.swingX : 0, sy = std::isfinite(in.swingY) ? in.swingY : 0;
		Spring(st.tiltX, st.tiltRateX, held * wx * kLeanPerWind + gusting * st.gustX + (1.0f - held) * kSteady * sx, dt);
		Spring(st.tiltY, st.tiltRateY, held * wy * kLeanPerWind + gusting * st.gustY + (1.0f - held) * kSteady * sy, dt);
		float reach = std::sqrt(st.tiltX * st.tiltX + st.tiltY * st.tiltY);
		if (reach > kLeanMax) {
			st.tiltX *= kLeanMax / reach;
			st.tiltY *= kLeanMax / reach;
		}
	}

	static void Thump(State& st, const Inputs& in, float dt)
	{
		float burner = std::isfinite(in.burner) ? in.burner : 0;
		if (burner > st.lastBurner) st.thumpRate += kThumpKick * in.breathe * (burner - st.lastBurner);
		st.lastBurner = burner;
		st.thumpRate += (-st.thump * kThumpRate * kThumpRate - 2.0f * kThumpDamping * kThumpRate * st.thumpRate) * dt;
		st.thump += st.thumpRate * dt;
		float spread = kShudder * burner * std::sqrt(2.0f / kShudderTime);
		float decay = std::exp(-dt / kShudderTime);
		st.shakeX = st.shakeX * decay + spread * std::sqrt(dt) * Gauss(st.noise);
		st.shakeY = st.shakeY * decay + spread * std::sqrt(dt) * Gauss(st.noise);
	}

	static void Turn(State& st, const Inputs& in, float dt)
	{
		float held = in.anchored < 0 ? 0 : in.anchored > 1 ? 1
														   : in.anchored;
		float spin = std::isfinite(in.spin) && in.spin > 0 ? in.spin : 0;
		st.spinDrive = st.spinDrive * std::exp(-dt / kSpinTime) + spin * std::sqrt(2.0f / kSpinTime) * std::sqrt(dt) * Gauss(st.noise);
		float home = kTurn * std::round(st.spin / kTurn);
		float free = (st.spinDrive - st.spinRate) / kSpinLag;
		float twist = -(st.spin - home) * kTwistRate * kTwistRate - 2.0f * kTwistDamping * kTwistRate * st.spinRate;
		st.spinRate += ((1.0f - held) * free + held * twist) * dt;
		st.spin += st.spinRate * dt;
		if (std::fabs(st.spin) > kTurn) st.spin -= kTurn * std::trunc(st.spin / kTurn);
	}

	void Update(State& st, NiNode* root, const Inputs& in, float dt)
	{
		if (!root || !std::isfinite(dt) || dt <= 0) return;
		if (dt > 0.1f) dt = 0.1f;
		st.clock = std::fmod(st.clock + dt, 3600.0f);
		float span = in.maxHeat - in.floatHeat;
		float fill = span > 0 ? (in.heat - in.floatHeat) / span : 0;
		fill = fill < -1 ? -1 : fill > 1 ? 1
										 : fill;
		//the burner's roar pushes the fabric out, an open crown lets it ripple
		float target = in.breathe * (fill + 0.35f * in.burner + 0.35f * std::sin(st.clock * 0.9f) + 0.3f * in.vent * std::sin(st.clock * 3.1f));
		st.swellRate += (-(st.swell - target) * kBreathRate * kBreathRate - 2.0f * kBreathDamping * kBreathRate * st.swellRate) * dt;
		st.swell += st.swellRate * dt;
		float limit = in.breathe * 1.6f;
		st.swell = st.swell < -limit ? -limit : st.swell > limit ? limit
																 : st.swell;
		Lean(st, in, dt);
		Thump(st, in, dt);
		Turn(st, in, dt);
		Shape(root, st.swell + st.thump, st.tiltX + st.shakeX, st.tiltY + st.shakeY, st.spin);
		Fly(st, root, in, dt);
	}

	void Release(State& st, NiNode* root)
	{
		Shape(root, 0, 0, 0, 0);
		if (NiAVObject* streamer = Find(root, "##Streamer")) {
			float bend[kSegments] = {};
			Vec plumb = {0, 0, -1};
			Vec width = {1, 0, 0};
			if (streamer->m_parent) {
				const NiMatrix33& frame = streamer->m_parent->m_transformWorld.rotate;
				plumb = Into(frame, plumb);
				width = Into(frame, {1, 0, 0});
			}
			Pose(streamer, plumb, width, bend);
		}
		st = State();
	}
}
