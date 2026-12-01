#pragma once

#include "drivables/SeatFirePolicy.h"
#include <cmath>
#include <cstdint>
#include <cstring>

//a seated shooter's aim: the line it wants, the line its body holds, the trunk twist that holds its yaw and the swing
//of its arms and gun about its shoulders that holds its pitch. angles are degrees from the seat's facing, yaw positive toward its own side (its left
//with no side in view), pitch positive up. matrices act on column vectors in the seat pivot's frame, +z up and the body
//facing +y
namespace Drivables::SeatAimPolicy {
	//degrees a body with its gun up and nothing to shoot turns toward its own side
	constexpr float kRestTurn = 40.0f;
	//degrees a second the held aim swings toward the wanted one
	constexpr float kSlewRate = 200.0f;
	//degrees the barrel may stand off the wanted line and still fire
	constexpr float kFireTolerance = 8.0f;
	//degrees a shooter's barrel error moves before it is logged again
	constexpr float kLogStep = 3.0f;
	//degrees the trunk's turn and the arms' swing may go past the held aim to lay the barrel on it, and s the estimate
	//of the barrel's offset takes to settle
	constexpr float kCorrectionLimit = 40.0f, kCorrectionTime = 0.5f;
	//degrees the arms and gun may swing up and down about the shoulders
	constexpr float kArmRaise = 50.0f, kArmLower = 60.0f;
	//degrees the projectile node's fire axis may stray from the line out of the gun's root to it before the line is used
	constexpr float kBarrelTrust = 20.0f;
	//the weapon slot's aim groups: Aim, AimUp, AimDown and their iron sight forms AimIS, AimISUp, AimISDown
	constexpr uint8_t kGroupAim = 17, kGroupAimISDown = 22, kGroupAimIS = 20;
	//s a target line lasts without a fresh one from its seat
	constexpr float kLineHold = 0.25f;

	struct Bone {
		const char* name;
		float yaw;
	};

	//the trunk from the root up, each a child of the one before, and its share of the twist. it never leans: the arms
	//raise the gun. the pelvis carries the legs the seat part holds and none of the spine, so it never turns
	constexpr uint32_t kBones = 4;
	constexpr Bone kChain[kBones] = {{"Bip01 Spine", 0.3f}, {"Bip01 Spine1", 0.3f}, {"Bip01 Spine2", 0.3f}, {"Bip01 Neck", 0.1f}};

	struct Angles {
		float yaw = 0, pitch = 0;
	};

	inline float Clamp(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi
																				  : v; }

	inline Angles Limit(int view, const Angles& a)
	{
		using namespace SeatFirePolicy;
		float yaw = std::isfinite(a.yaw) ? a.yaw : 0, pitch = std::isfinite(a.pitch) ? a.pitch : 0;
		return {view ? Clamp(yaw, -kInboardReach, kAimReach) : Clamp(yaw, -kCentreHalfArc, kCentreHalfArc),
			Clamp(pitch, -kMaxDepression, kMaxElevation)};
	}

	//nothing with the gun away or going away, the rest turn with no target, the target's line within reach
	inline Angles Wanted(bool gunUp, const Angles* line, int view)
	{
		if (!gunUp) return {};
		if (!line) return {view ? kRestTurn : 0.0f, 0.0f};
		return Limit(view, *line);
	}

	inline float Toward(float from, float to, float step)
	{
		if (to > from) return from + step < to ? from + step : to;
		return from - step > to ? from - step : to;
	}

	inline Angles Slew(const Angles& held, const Angles& wanted, float dt)
	{
		float step = std::isfinite(dt) && dt > 0 ? kSlewRate * dt : 0.0f;
		return {Toward(held.yaw, wanted.yaw, step), Toward(held.pitch, wanted.pitch, step)};
	}

	inline float Between(const Angles& a, const Angles& b)
	{
		float r = SeatFirePolicy::kRadians;
		float ax = std::cos(a.pitch * r) * std::cos(a.yaw * r), ay = std::cos(a.pitch * r) * std::sin(a.yaw * r),
			  az = std::sin(a.pitch * r);
		float bx = std::cos(b.pitch * r) * std::cos(b.yaw * r), by = std::cos(b.pitch * r) * std::sin(b.yaw * r),
			  bz = std::sin(b.pitch * r);
		float dot = Clamp(ax * bx + ay * by + az * bz, -1.0f, 1.0f);
		return std::acos(dot) / r;
	}

	inline bool OnLine(const Angles& held, const Angles& wanted) { return Between(held, wanted) <= kFireTolerance; }

	//an aim stance, the iron sight one or not: no attack, draw or reload plays in the weapon slot
	inline bool AimGroup(uint16_t group) { return (group & 0xFF) >= kGroupAim && (group & 0xFF) <= kGroupAimISDown; }
	inline bool IronSightGroup(uint16_t group) { return (group & 0xFF) >= kGroupAimIS && (group & 0xFF) <= kGroupAimISDown; }

	//the estimate of how far the aim must go past the held line to lay the barrel on it: applied is the aim the barrel
	//was read under, the estimate eases toward the barrel's shortfall against it while the aim stance plays, is held
	//while it cannot be read and never goes past the limit
	inline Angles Correct(const Angles& correction, const Angles& applied, const Angles* barrel, float dt)
	{
		float rate = barrel && std::isfinite(dt) && dt > 0 ? Clamp(dt / kCorrectionTime, 0.0f, 1.0f) : 0.0f;
		Angles goal = barrel ? Angles{applied.yaw - barrel->yaw, applied.pitch - barrel->pitch} : correction;
		if (!std::isfinite(goal.yaw) || !std::isfinite(goal.pitch)) goal = correction;
		return {Clamp(correction.yaw + (goal.yaw - correction.yaw) * rate, -kCorrectionLimit, kCorrectionLimit),
			Clamp(correction.pitch + (goal.pitch - correction.pitch) * rate, -kCorrectionLimit, kCorrectionLimit)};
	}

	//a direction in the seat pivot's frame as aim angles, yaw from the body's facing toward the seat's own side
	inline Angles AnglesOf(int view, float x, float y, float z)
	{
		float r = SeatFirePolicy::kRadians;
		float left = std::atan2(-x, y) / r;
		return {left * (view ? view : 1), std::atan2(z, std::sqrt(x * x + y * y)) / r};
	}

	enum class Barrel : uint8_t {
		None,
		Axis, //the projectile node's fire axis
		Line //the line out of the gun's root to the projectile node
	};

	//the barrel's line: the projectile node's fire axis while it runs along the gun out of its root, else that line
	inline Barrel BarrelLine(const float axis[3], const float muzzle[3], const float root[3], float out[3])
	{
		float line[3] = {muzzle[0] - root[0], muzzle[1] - root[1], muzzle[2] - root[2]};
		float la = std::sqrt(axis[0] * axis[0] + axis[1] * axis[1] + axis[2] * axis[2]);
		float ll = std::sqrt(line[0] * line[0] + line[1] * line[1] + line[2] * line[2]);
		bool axisValid = std::isfinite(la) && la > 0.5f, lineValid = std::isfinite(ll) && ll > 1.0f;
		float along = axisValid && lineValid ? (axis[0] * line[0] + axis[1] * line[1] + axis[2] * line[2]) / (la * ll) : 1.0f;
		if (axisValid && along >= std::cos(kBarrelTrust * SeatFirePolicy::kRadians)) {
			for (int i = 0; i < 3; i++) out[i] = axis[i] / la;
			return Barrel::Axis;
		}
		if (!lineValid) return Barrel::None;
		for (int i = 0; i < 3; i++) out[i] = line[i] / ll;
		return Barrel::Line;
	}

	inline const char* Name(Barrel barrel) { return barrel == Barrel::Axis ? "fire axis" : barrel == Barrel::Line ? "root line"
																												  : "none"; }

	//what a seat's aim reads to seat fire
	struct Reading {
		Angles wanted, held, correction, barrel;
		Barrel source = Barrel::None; //what the barrel was read from, None when it was not
		bool sights = false;
		float trunkYaw = 0, armPitch = 0;
		bool onLine = false; //the barrel, or the held aim with no barrel read, lies within the fire tolerance
	};

	//the body's twist about its up, positive to its left
	inline float LeftTurn(int view, float yaw) { return yaw * (view ? view : 1); }

	struct M3 {
		float m[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
	};

	inline M3 Mul(const M3& a, const M3& b)
	{
		M3 out;
		for (int r = 0; r < 3; r++)
			for (int c = 0; c < 3; c++) out.m[r][c] = a.m[r][0] * b.m[0][c] + a.m[r][1] * b.m[1][c] + a.m[r][2] * b.m[2][c];
		return out;
	}

	inline M3 Transpose(const M3& a)
	{
		M3 out;
		for (int r = 0; r < 3; r++)
			for (int c = 0; c < 3; c++) out.m[r][c] = a.m[c][r];
		return out;
	}

	//right-handed turn about a unit axis
	inline M3 AxisAngle(float x, float y, float z, float degrees)
	{
		float a = degrees * SeatFirePolicy::kRadians, c = std::cos(a), s = std::sin(a), t = 1 - c;
		M3 out;
		out.m[0][0] = t * x * x + c, out.m[0][1] = t * x * y - s * z, out.m[0][2] = t * x * z + s * y;
		out.m[1][0] = t * x * y + s * z, out.m[1][1] = t * y * y + c, out.m[1][2] = t * y * z - s * x;
		out.m[2][0] = t * x * z - s * y, out.m[2][1] = t * y * z + s * x, out.m[2][2] = t * z * z + c;
		return out;
	}

	//each trunk bone's local rotation turned by its share about the pivot's up, with its parent held. root is the
	//trunk's parent rotation in the pivot's frame, locals the bones' untouched rotations
	inline void Turn(const M3& root, const M3 (&locals)[kBones], float leftDegrees, M3 (&out)[kBones])
	{
		M3 parent = root, previous;
		float yaw = 0;
		for (uint32_t i = 0; i < kBones; i++) {
			yaw += kChain[i].yaw * leftDegrees;
			M3 turn = AxisAngle(0, 0, 1, yaw);
			M3 delta = Mul(Transpose(previous), turn);
			out[i] = Mul(Mul(Mul(Transpose(parent), delta), parent), locals[i]);
			parent = Mul(parent, locals[i]);
			previous = turn;
		}
	}

	//the two clavicles, both hung off the trunk's last bone, that carry the arms, the hands and the gun
	constexpr uint32_t kArms = 2;
	constexpr const char* kClavicles[kArms] = {"Bip01 L Clavicle", "Bip01 R Clavicle"};

	inline float ArmPitch(float pitchDegrees) { return std::isfinite(pitchDegrees) ? Clamp(pitchDegrees, -kArmLower, kArmRaise) : 0.0f; }

	//the trunk's last bone in the pivot's frame from its parent's rotation and the trunk's locals as they now stand
	inline M3 NeckWorld(const float* root, float* const (&bones)[kBones])
	{
		M3 out, local;
		std::memcpy(out.m, root, sizeof(out.m));
		for (uint32_t i = 0; i < kBones; i++) {
			std::memcpy(local.m, bones[i], sizeof(local.m));
			out = Mul(out, local);
		}
		return out;
	}

	//per clavicle the rotation and offset the animation left and the ones written over them
	struct ArmWritten {
		float base[kArms][12] = {};
		float written[kArms][12] = {};
		bool wrote = false;
	};

	//swings both clavicles as one rigid body about the line through their origins' midpoint along the body's lateral
	//axis, the trunk's facing after its twist crossed with up, so the hands keep their grip on the gun. rotations and
	//offsets are the clavicles' locals under the neck, written in place idempotently like the trunk
	inline void Swing(ArmWritten& w, float* const (&rotations)[kArms], float* const (&offsets)[kArms], const M3& neck,
		float leftDegrees, float pitchDegrees)
	{
		for (uint32_t i = 0; i < kArms; i++) {
			bool ours = w.wrote && !std::memcmp(rotations[i], w.written[i], 9 * sizeof(float))
				&& !std::memcmp(offsets[i], w.written[i] + 9, 3 * sizeof(float));
			if (ours) continue;
			std::memcpy(w.base[i], rotations[i], 9 * sizeof(float));
			std::memcpy(w.base[i] + 9, offsets[i], 3 * sizeof(float));
		}
		float heading = leftDegrees * SeatFirePolicy::kRadians;
		M3 swing = AxisAngle(std::cos(heading), std::sin(heading), 0, pitchDegrees);
		M3 local = Mul(Mul(Transpose(neck), swing), neck);
		float mid[3];
		for (int c = 0; c < 3; c++) mid[c] = 0.5f * (w.base[0][9 + c] + w.base[1][9 + c]);
		for (uint32_t i = 0; i < kArms; i++) {
			M3 base, out;
			std::memcpy(base.m, w.base[i], sizeof(base.m));
			out = Mul(local, base);
			float from[3] = {w.base[i][9] - mid[0], w.base[i][10] - mid[1], w.base[i][11] - mid[2]};
			std::memcpy(rotations[i], out.m, sizeof(out.m));
			for (int r = 0; r < 3; r++)
				offsets[i][r] = mid[r] + local.m[r][0] * from[0] + local.m[r][1] * from[1] + local.m[r][2] * from[2];
			std::memcpy(w.written[i], rotations[i], 9 * sizeof(float));
			std::memcpy(w.written[i] + 9, offsets[i], 3 * sizeof(float));
		}
		w.wrote = true;
	}

	//a clavicle still holding the written swing gets the animation's rotation and offset back, true when any did
	inline bool Unswing(ArmWritten& w, float* const (&rotations)[kArms], float* const (&offsets)[kArms])
	{
		if (!w.wrote) return false;
		w.wrote = false;
		bool restored = false;
		for (uint32_t i = 0; i < kArms; i++) {
			if (std::memcmp(rotations[i], w.written[i], 9 * sizeof(float)) || std::memcmp(offsets[i], w.written[i] + 9, 3 * sizeof(float)))
				continue;
			std::memcpy(rotations[i], w.base[i], 9 * sizeof(float));
			std::memcpy(offsets[i], w.base[i] + 9, 3 * sizeof(float));
			restored = true;
		}
		return restored;
	}

	//per trunk bone the rotation the animation left and the one written over it
	struct Written {
		float base[kBones][9] = {};
		float written[kBones][9] = {};
		bool wrote = false;
	};

	//turns the trunk's local rotations in place: a bone still holding what was written last was skipped by the
	//animation, so the turn composes onto the rotation the animation left, never onto itself
	inline void Compose(Written& w, float* const (&bones)[kBones], const float* root, float leftDegrees)
	{
		M3 parent, locals[kBones], out[kBones];
		std::memcpy(parent.m, root, sizeof(parent.m));
		for (uint32_t i = 0; i < kBones; i++) {
			if (!w.wrote || std::memcmp(bones[i], w.written[i], sizeof(w.written[i])))
				std::memcpy(w.base[i], bones[i], sizeof(w.base[i]));
			std::memcpy(locals[i].m, w.base[i], sizeof(locals[i].m));
		}
		Turn(parent, locals, leftDegrees, out);
		for (uint32_t i = 0; i < kBones; i++) {
			std::memcpy(bones[i], out[i].m, sizeof(out[i].m));
			std::memcpy(w.written[i], out[i].m, sizeof(out[i].m));
		}
		w.wrote = true;
	}

	//a bone still holding the written turn gets the animation's rotation back, true when any did
	inline bool Restore(Written& w, float* const (&bones)[kBones])
	{
		if (!w.wrote) return false;
		w.wrote = false;
		bool restored = false;
		for (uint32_t i = 0; i < kBones; i++) {
			if (std::memcmp(bones[i], w.written[i], sizeof(w.written[i]))) continue;
			std::memcpy(bones[i], w.base[i], sizeof(w.base[i]));
			restored = true;
		}
		return restored;
	}
}
