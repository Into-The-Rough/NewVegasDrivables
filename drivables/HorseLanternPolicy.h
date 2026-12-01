#pragma once
#include <cmath>

//who hangs a lantern from the saddle after dark and which of them cast real light
namespace Drivables::HorseLanternPolicy {
	//lanterns that light the ground at once, nearest the player first, the rest only glow
	constexpr unsigned kLights = 4;
	//lanterns hung at once
	constexpr unsigned kCapacity = 24;
	//units from the player past which a horse hangs none
	constexpr float kReach = 6000.0f;
	//s between one look over the known horses and the next
	constexpr float kScanSeconds = 1.0f;

	struct Horse {
		bool dark = false; //night or indoors, as the headlights judge it
		bool present = false; //drawn, alive and within reach
		bool npcRider = false;
		bool owned = false; //the player's own
		bool tack = false; //saddled
	};

	struct Settings {
		bool riders = true; //npc riders carry one
		bool own = true; //the player's saddled horses carry one
	};

	inline bool Carries(const Horse& horse, const Settings& settings)
	{
		if (!horse.dark || !horse.present) return false;
		if (horse.npcRider) return settings.riders;
		return horse.owned && horse.tack && settings.own;
	}

	//the nearest lanterns by squared distance, a negative distance is no lantern. returns how many of out are set
	inline unsigned Nearest(const float* distance2, unsigned count, unsigned* out, unsigned capacity)
	{
		unsigned used = 0;
		for (unsigned i = 0; i < count; ++i) {
			if (!(distance2[i] >= 0)) continue;
			unsigned at = used;
			while (at > 0 && distance2[out[at - 1]] > distance2[i]) --at;
			if (at >= capacity) continue;
			if (used < capacity) ++used;
			for (unsigned j = used - 1; j > at; --j) out[j] = out[j - 1];
			out[at] = i;
		}
		return used;
	}
	//the lantern hangs by its handle from a point on the chest and swings as a damped pendulum under the horse's motion
	struct Vec {
		float x = 0, y = 0, z = 0;
	};
	inline Vec operator+(const Vec& a, const Vec& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
	inline Vec operator-(const Vec& a, const Vec& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
	inline Vec operator*(const Vec& a, float s) { return {a.x * s, a.y * s, a.z * s}; }
	inline float Dot(const Vec& a, const Vec& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
	inline Vec Cross(const Vec& a, const Vec& b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
	inline bool Finite(const Vec& a) { return std::isfinite(a.x) && std::isfinite(a.y) && std::isfinite(a.z); }
	inline Vec Unit(const Vec& a, const Vec& fallback)
	{
		float length = std::sqrt(Dot(a, a));
		return std::isfinite(length) && length > 1e-5f ? a * (1.0f / length) : fallback;
	}

	//units a second squared, a second of the game's own fall
	constexpr float kGravity = 686.0f;
	//share of the swing's speed lost each second
	constexpr float kDamping = 1.6f;
	//tangents of the furthest the lantern swings from the carrier's own down: ahead, back into the chest, to a side
	constexpr float kAhead = 1.43f, kBack = 0.14f, kAside = 0.70f;
	//units the handle moves in a frame past which the lantern is hung afresh, and the longest frame it steps
	constexpr float kJump = 300.0f, kLongestStep = 0.05f;

	struct Swing {
		Vec pivot, bob, velocity;
		bool live = false;
	};

	//down, left and ahead are the carrier's unit axes in the world. returns the unit direction from handle to lantern
	inline Vec Step(Swing& swing, const Vec& pivot, const Vec& down, const Vec& left, const Vec& ahead, float length, float dt)
	{
		const Vec plumb = {0, 0, -1};
		bool sound = Finite(pivot) && Finite(down) && Finite(left) && Finite(ahead) && std::isfinite(length) && length > 0;
		if (!sound) {
			swing = Swing();
			return plumb;
		}
		Vec moved = pivot - swing.pivot;
		if (!swing.live || !Finite(swing.bob) || !Finite(swing.velocity) || Dot(moved, moved) > kJump * kJump) {
			swing.bob = pivot + plumb * length;
			swing.velocity = Vec();
			swing.live = true;
		}
		swing.pivot = pivot;
		if (!std::isfinite(dt) || dt <= 0) return Unit(swing.bob - pivot, plumb);
		if (dt > kLongestStep) dt = kLongestStep;
		Vec before = swing.bob;
		swing.velocity = (swing.velocity + plumb * (kGravity * dt)) * std::exp(-kDamping * dt);
		Vec reach = Unit(swing.bob + swing.velocity * dt - pivot, plumb);
		//in the carrier's frame the lantern stays below the handle and inside its cone
		float under = Dot(reach, down), fore = Dot(reach, ahead), side = Dot(reach, left);
		if (under < 0.05f) under = 0.05f;
		if (fore > under * kAhead) fore = under * kAhead;
		if (fore < -under * kBack) fore = -under * kBack;
		if (side > under * kAside) side = under * kAside;
		if (side < -under * kAside) side = -under * kAside;
		reach = Unit(down * under + ahead * fore + left * side, plumb);
		swing.bob = pivot + reach * length;
		swing.velocity = (swing.bob - before) * (1.0f / dt);
		return reach;
	}

	//the flame's light against a steady one, never under the floor nor over the ceiling
	constexpr float kFlameFloor = 0.55f, kFlameCeiling = 1.08f;
	//radians a second of swing that gutter the flame fully, and how fast the guttering sets in and clears, a second
	constexpr float kGutterSwing = 4.0f, kGutterRise = 9.0f, kGutterFall = 1.4f;

	struct Flame {
		float clock = 0, gutter = 0;
	};

	//the flame breathes, shivers, sinks now and then and gutters while the lantern is thrown about. phase tells one
	//lantern's flame from another's, swing is the lantern's turn rate about its handle
	inline float Flicker(Flame& flame, float phase, float swing, float dt)
	{
		if (!std::isfinite(phase)) phase = 0;
		if (!std::isfinite(flame.clock) || !std::isfinite(flame.gutter)) flame = Flame();
		if (std::isfinite(dt) && dt > 0) {
			if (dt > kLongestStep) dt = kLongestStep;
			flame.clock = std::fmod(flame.clock + dt, 3600.0f);
			float want = std::isfinite(swing) && swing > 0 ? (swing < kGutterSwing ? swing / kGutterSwing : 1.0f) : 0;
			flame.gutter += (want - flame.gutter) * (1.0f - std::exp(-(want > flame.gutter ? kGutterRise : kGutterFall) * dt));
		}
		const float turn = 6.2831853f;
		float t = flame.clock;
		float breath = 0.05f * std::sin(turn * 0.31f * t + phase);
		float shiver = 0.035f * std::sin(turn * 2.3f * t + 1.7f * phase) + 0.025f * std::sin(turn * 6.1f * t + 2.9f * phase);
		float lull = std::sin(turn * 0.13f * t + 3.3f * phase) * std::sin(turn * 0.19f * t + phase);
		float sink = lull > 0.75f ? (lull - 0.75f) * 0.9f : 0;
		float gutter = flame.gutter * (0.2f + 0.1f * std::sin(turn * 9.3f * t + phase));
		float light = 1.0f + breath + shiver - sink - gutter;
		return light < kFlameFloor ? kFlameFloor : light > kFlameCeiling ? kFlameCeiling
																		 : light;
	}

	struct Pose {
		float rotate[3][3];
		Vec translate;
	};

	//the lantern's transform under its parent: its handle, height units up its own axis, sits on the pivot and its
	//axis lies along reach, its front kept toward ahead. parent is the parent's world rotation, column vectors
	inline Pose Hang(const float parent[3][3], const Vec& parentAt, float parentScale, const Vec& pivot, const Vec& reach,
		const Vec& ahead, const Vec& left, float height)
	{
		Vec up = reach * -1.0f;
		Vec front = Unit(ahead - up * Dot(ahead, up), left);
		Vec side = Cross(up, front);
		const Vec axes[3] = {front, side, up};
		Pose pose;
		for (unsigned i = 0; i < 3; ++i)
			for (unsigned j = 0; j < 3; ++j)
				pose.rotate[i][j] = parent[0][i] * axes[j].x + parent[1][i] * axes[j].y + parent[2][i] * axes[j].z;
		Vec foot = pivot + reach * height - parentAt;
		float shrink = parentScale > 1e-4f ? 1.0f / parentScale : 1.0f;
		pose.translate = {(parent[0][0] * foot.x + parent[1][0] * foot.y + parent[2][0] * foot.z) * shrink,
			(parent[0][1] * foot.x + parent[1][1] * foot.y + parent[2][1] * foot.z) * shrink,
			(parent[0][2] * foot.x + parent[1][2] * foot.y + parent[2][2] * foot.z) * shrink};
		return pose;
	}
}
