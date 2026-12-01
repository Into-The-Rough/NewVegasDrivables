#include "drivables/SeatAimPolicy.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <initializer_list>

//the vanilla chair seat part's first frame in the seat pivot's frame, written by tests/SeatAimHarness.py
#include "seat_pose.inl"

using namespace Drivables::SeatAimPolicy;
namespace Fire = Drivables::SeatFirePolicy;

static bool Near(float a, float b, float tolerance = 1e-3f) { return std::fabs(a - b) <= tolerance; }

static void Apply(const M3& m, const float v[3], float out[3])
{
	for (int r = 0; r < 3; r++) out[r] = m.m[r][0] * v[0] + m.m[r][1] * v[1] + m.m[r][2] * v[2];
}

static bool Orthonormal(const M3& m)
{
	M3 p = Mul(m, Transpose(m));
	for (int r = 0; r < 3; r++)
		for (int c = 0; c < 3; c++)
			if (!Near(p.m[r][c], r == c ? 1.0f : 0.0f, 1e-4f)) return false;
	return true;
}

static bool Same(const M3& a, const M3& b, float tolerance = 1e-4f)
{
	for (int r = 0; r < 3; r++)
		for (int c = 0; c < 3; c++)
			if (!Near(a.m[r][c], b.m[r][c], tolerance)) return false;
	return true;
}

static void Wanting()
{
	//away or going away: square on
	for (int view : {-1, 0, 1}) {
		Angles line{30, 10};
		Angles w = Wanted(false, &line, view);
		assert(w.yaw == 0 && w.pitch == 0);
	}
	//up with nothing to shoot: the rest turn to the seat's own side, none for a seat with no side
	assert(Near(Wanted(true, nullptr, 1).yaw, kRestTurn) && Near(Wanted(true, nullptr, -1).yaw, kRestTurn));
	assert(Wanted(true, nullptr, 0).yaw == 0 && Wanted(true, nullptr, 1).pitch == 0);
	//a target's line, held within what the body reaches
	Angles in{55, 12}, far{140, 80}, low{-60, -50};
	assert(Near(Wanted(true, &in, 1).yaw, 55) && Near(Wanted(true, &in, 1).pitch, 12));
	assert(Near(Wanted(true, &far, 1).yaw, Fire::kAimReach) && Near(Wanted(true, &far, 1).pitch, Fire::kMaxElevation));
	assert(Near(Wanted(true, &low, 1).yaw, -Fire::kInboardReach) && Near(Wanted(true, &low, 1).pitch, -Fire::kMaxDepression));
	assert(Near(Wanted(true, &far, 0).yaw, Fire::kCentreHalfArc) && Near(Wanted(true, &low, 0).yaw, -Fire::kCentreHalfArc));
	Angles bad{NAN, INFINITY};
	assert(Wanted(true, &bad, 1).yaw == 0 && Wanted(true, &bad, 1).pitch == 0);
	//the twist about the body's up is to its left for a left-viewing seat, to its right for a right-viewing one
	assert(LeftTurn(1, 30) == 30 && LeftTurn(-1, 30) == -30 && LeftTurn(0, 30) == 30);
}

static void Slewing()
{
	Angles held{}, wanted{90, -20};
	float t = 0;
	while ((held.yaw != wanted.yaw || held.pitch != wanted.pitch) && t < 5) {
		Angles next = Slew(held, wanted, 1.0f / 60);
		assert(std::fabs(next.yaw - held.yaw) <= kSlewRate / 60 + 1e-3f && std::fabs(next.pitch - held.pitch) <= kSlewRate / 60 + 1e-3f);
		held = next;
		t += 1.0f / 60;
	}
	assert(held.yaw == wanted.yaw && held.pitch == wanted.pitch && Near(t, 90.0f / kSlewRate, 2.0f / 60));
	//never past the wanted line, and still for a bad frame time
	assert(Slew({10, 0}, {12, 0}, 1).yaw == 12);
	Angles still = Slew({10, 5}, {40, 0}, NAN);
	assert(still.yaw == 10 && still.pitch == 5);
	//on the line within the fire tolerance, off it beyond
	assert(OnLine({40, 0}, {40, 0}) && OnLine({40 + kFireTolerance - 0.5f, 0}, {40, 0}));
	assert(!OnLine({40 + kFireTolerance + 0.5f, 0}, {40, 0}) && !OnLine({40, kFireTolerance + 1}, {40, 0}));
	assert(Near(Between({0, 0}, {90, 0}), 90) && Near(Between({0, 0}, {0, 30}), 30));
}

static void Axes()
{
	//a right-handed turn about the pivot's up carries the body's facing +y to its left, -x
	float facing[3] = {0, 1, 0}, out[3];
	Apply(AxisAngle(0, 0, 1, 90), facing, out);
	assert(Near(out[0], -1) && Near(out[1], 0));
	float yawSum = 0;
	for (const Bone& bone : kChain) yawSum += bone.yaw;
	assert(Near(yawSum, 1));
	assert(!std::strcmp(kChain[0].name, "Bip01 Spine") && !std::strcmp(kChain[kBones - 1].name, "Bip01 Neck"));
}

//the pristine and turned world rotation of every trunk bone under root
static void Worlds(const M3& root, const M3 (&locals)[kBones], M3 (&worlds)[kBones])
{
	M3 parent = root;
	for (uint32_t i = 0; i < kBones; i++) worlds[i] = parent = Mul(parent, locals[i]);
}

static void Turning(const M3& root, const M3 (&locals)[kBones])
{
	M3 before[kBones], out[kBones], after[kBones];
	Worlds(root, locals, before);
	//nothing to turn leaves the trunk as the animation posed it
	Turn(root, locals, 0, out);
	for (uint32_t i = 0; i < kBones; i++) assert(Same(out[i], locals[i]));
	for (float left : {-60.0f, -20.0f, 35.0f, 100.0f}) {
		Turn(root, locals, left, out);
		Worlds(root, out, after);
		float yaw = 0;
		for (uint32_t i = 0; i < kBones; i++) {
			assert(Orthonormal(out[i]));
			yaw += kChain[i].yaw * left;
			//each bone's world is its untouched world turned about the pivot's up by its share so far, never tipped
			assert(Same(after[i], Mul(AxisAngle(0, 0, 1, yaw), before[i]), 2e-4f));
		}
		//the whole turn reaches the neck: its facing swings by the twist and keeps its height
		M3 delta = Mul(after[kBones - 1], Transpose(before[kBones - 1]));
		float facing[3] = {0, 1, 0}, up[3] = {0, 0, 1}, turned[3], still[3];
		Apply(delta, facing, turned);
		Apply(delta, up, still);
		assert(Near(std::atan2(-turned[0], turned[1]) / Fire::kRadians, left, 0.05f) && Near(turned[2], 0, 1e-4f));
		assert(Near(still[2], 1, 1e-4f));
	}
}

static void Composing(const M3& root, const M3 (&animated)[kBones])
{
	float storage[kBones][9];
	float* bones[kBones];
	for (uint32_t i = 0; i < kBones; i++) bones[i] = storage[i];
	auto pose = [&]() {
		for (uint32_t i = 0; i < kBones; i++) std::memcpy(storage[i], animated[i].m, sizeof(storage[i]));
	};
	Written w;
	M3 once[kBones];
	Turn(root, animated, 40, once);
	//the animation poses the trunk every frame: the same turn every frame
	for (int frame = 0; frame < 5; frame++) {
		pose();
		Compose(w, bones, &root.m[0][0], 40);
		for (uint32_t i = 0; i < kBones; i++) assert(!std::memcmp(storage[i], once[i].m, sizeof(storage[i])));
	}
	//a frame the animation skips keeps the written turn, composing again never turns it twice
	for (int frame = 0; frame < 5; frame++) {
		Compose(w, bones, &root.m[0][0], 40);
		for (uint32_t i = 0; i < kBones; i++) assert(!std::memcmp(storage[i], once[i].m, sizeof(storage[i])));
	}
	//a bone the animation posed afresh is the new base, a skipped one keeps the old
	pose();
	std::memcpy(storage[2], once[2].m, sizeof(storage[2]));
	Compose(w, bones, &root.m[0][0], 20);
	M3 half[kBones];
	Turn(root, animated, 20, half);
	for (uint32_t i = 0; i < kBones; i++) {
		M3 got;
		std::memcpy(got.m, storage[i], sizeof(got.m));
		assert(Same(got, half[i], 1e-5f));
	}
	//coming back to rest gives a skipped bone the animation's rotation and leaves a freshly posed one alone
	std::memcpy(storage[1], animated[1].m, sizeof(storage[1]));
	assert(Restore(w, bones));
	for (uint32_t i = 0; i < kBones; i++) assert(!std::memcmp(storage[i], animated[i].m, sizeof(storage[i])));
	assert(!w.wrote && !Restore(w, bones));
}

static void Seated()
{
	//the vanilla chair pose: the shoulder line turns by the twist about the pivot's up, toward the body's left
	M3 root, locals[kBones], out[kBones], before[kBones], after[kBones];
	std::memcpy(root.m, kSeatRoot, sizeof(root.m));
	for (uint32_t i = 0; i < kBones; i++) std::memcpy(locals[i].m, kSeatLocals[i], sizeof(locals[i].m));
	Worlds(root, locals, before);
	float across[3] = {kRightClavicle[0] - kLeftClavicle[0], kRightClavicle[1] - kLeftClavicle[1],
		kRightClavicle[2] - kLeftClavicle[2]};
	auto heading = [&](const M3& neck) {
		float a[3];
		Apply(neck, across, a);
		//the chest's facing is up crossed with the left-to-right shoulder line
		return std::atan2(a[0], -a[1]) / Fire::kRadians;
	};
	float rest = heading(before[kBones - 1]);
	assert(std::fabs(rest - 90) < 15);
	for (float left : {-40.0f, 40.0f, 90.0f}) {
		Turn(root, locals, left, out);
		Worlds(root, out, after);
		assert(Near(heading(after[kBones - 1]) - rest, left, 0.05f));
	}
	Turning(root, locals);
	Composing(root, locals);
}

struct Xf {
	M3 r;
	float t[3] = {0, 0, 0};
};

static Xf Child(const Xf& parent, const float* local)
{
	Xf out;
	M3 rotation;
	std::memcpy(rotation.m, local, sizeof(rotation.m));
	out.r = Mul(parent.r, rotation);
	for (int r = 0; r < 3; r++)
		out.t[r] = parent.t[r] + parent.r.m[r][0] * local[9] + parent.r.m[r][1] * local[10] + parent.r.m[r][2] * local[11];
	return out;
}

//both hands and the gun under the neck, the clavicles as they stand in storage, the rest of each arm as the aim holds it
static void Arms(const M3& neck, const float (&clavicles)[kArms][12], Xf (&hands)[kArms], Xf& gun)
{
	Xf top;
	top.r = neck;
	for (uint32_t side = 0; side < kArms; side++) {
		Xf at = Child(top, clavicles[side]);
		for (int bone = 1; bone < 4; bone++) at = Child(at, kAimArms[side][bone]);
		hands[side] = at;
		if (side == 1) gun = Child(at, kAimWeapon);
	}
}

static float Gap(const Xf (&hands)[kArms])
{
	float d[3] = {hands[0].t[0] - hands[1].t[0], hands[0].t[1] - hands[1].t[1], hands[0].t[2] - hands[1].t[2]};
	return std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
}

static void Swinging()
{
	//the chair seat's trunk, turned by a twist, with the rifle's iron sight arms and gun on it
	M3 root, locals[kBones], turned[kBones];
	std::memcpy(root.m, kSeatRoot, sizeof(root.m));
	for (uint32_t i = 0; i < kBones; i++) std::memcpy(locals[i].m, kSeatLocals[i], sizeof(locals[i].m));
	for (float left : {0.0f, 40.0f, -25.0f, 90.0f})
		for (float pitch : {-55.0f, -20.0f, 15.0f, 45.0f}) {
			Turn(root, locals, left, turned);
			float trunk[kBones][9];
			float* bones[kBones];
			for (uint32_t i = 0; i < kBones; i++) {
				std::memcpy(trunk[i], turned[i].m, sizeof(trunk[i]));
				bones[i] = trunk[i];
			}
			float before[kBones][9];
			std::memcpy(before, trunk, sizeof(before));
			M3 neck = NeckWorld(&root.m[0][0], bones);
			float storage[kArms][12];
			float* rotations[kArms];
			float* offsets[kArms];
			for (uint32_t side = 0; side < kArms; side++) {
				std::memcpy(storage[side], kAimArms[side][0], sizeof(storage[side]));
				rotations[side] = storage[side];
				offsets[side] = storage[side] + 9;
			}
			Xf handsBefore[kArms], gunBefore, handsAfter[kArms], gunAfter;
			Arms(neck, storage, handsBefore, gunBefore);
			ArmWritten w;
			Swing(w, rotations, offsets, neck, left, pitch);
			Arms(neck, storage, handsAfter, gunAfter);
			//the trunk is untouched, the hands keep their grip, the gun turns by exactly the angle asked about the lateral axis
			assert(!std::memcmp(before, trunk, sizeof(before)));
			assert(Near(Gap(handsBefore), Gap(handsAfter), 1e-3f));
			float heading = left * Fire::kRadians;
			M3 swing = AxisAngle(std::cos(heading), std::sin(heading), 0, pitch);
			assert(Same(Mul(gunAfter.r, Transpose(gunBefore.r)), swing, 2e-4f));
			//its line, the gun's bore along its x, rises by the angle in the plane square to that axis
			float bore[3] = {gunBefore.r.m[0][0], gunBefore.r.m[1][0], gunBefore.r.m[2][0]};
			float lifted[3] = {gunAfter.r.m[0][0], gunAfter.r.m[1][0], gunAfter.r.m[2][0]};
			float ax = std::cos(heading), ay = std::sin(heading);
			float along = bore[0] * ax + bore[1] * ay;
			float p0[3] = {bore[0] - along * ax, bore[1] - along * ay, bore[2]};
			float p1[3] = {lifted[0] - along * ax, lifted[1] - along * ay, lifted[2]};
			float n0 = std::sqrt(p0[0] * p0[0] + p0[1] * p0[1] + p0[2] * p0[2]), n1 = std::sqrt(p1[0] * p1[0] + p1[1] * p1[1] + p1[2] * p1[2]);
			float cosine = (p0[0] * p1[0] + p0[1] * p1[1] + p0[2] * p1[2]) / (n0 * n1);
			assert(Near(std::acos(cosine < 1 ? cosine : 1) / Fire::kRadians, std::fabs(pitch), 0.05f));
			//a frame the animation skips keeps the swing, composing again never swings it twice
			float once[kArms][12];
			std::memcpy(once, storage, sizeof(once));
			Swing(w, rotations, offsets, neck, left, pitch);
			assert(!std::memcmp(once, storage, sizeof(once)));
			//a freshly posed arm is swung from its new pose, coming back to rest gives a skipped one its pose back
			std::memcpy(storage[0], kAimArms[0][0], sizeof(storage[0]));
			Swing(w, rotations, offsets, neck, left, pitch);
			assert(!std::memcmp(once, storage, sizeof(once)));
			assert(Unswing(w, rotations, offsets));
			for (uint32_t side = 0; side < kArms; side++) assert(!std::memcmp(storage[side], kAimArms[side][0], sizeof(storage[side])));
			assert(!Unswing(w, rotations, offsets));
		}
	assert(Near(ArmPitch(90), kArmRaise) && Near(ArmPitch(-90), -kArmLower) && ArmPitch(NAN) == 0 && kArmLower >= 60);
}

static void BarrelRules()
{
	//the weapon slot's aim stances, the iron sight forms among them, by base group whatever the weapon type
	for (uint16_t type : {0x0000, 0x0600, 0x0A00}) {
		for (uint16_t g = 17; g <= 22; g++) assert(AimGroup(type | g));
		assert(!AimGroup(type | 16) && !AimGroup(type | 23) && !AimGroup(type | 0x18));
		assert(IronSightGroup(type | 20) && IronSightGroup(type | 22) && !IronSightGroup(type | 17) && !IronSightGroup(type | 19));
	}
	//the fire axis is the barrel while it runs along the gun out of its root, the root line otherwise
	float out[3];
	float along[3] = {1, 0, 0}, root[3] = {0, 0, 0}, muzzle[3] = {50.6f, 5.2f, 0};
	assert(BarrelLine(along, muzzle, root, out) == Barrel::Axis && Near(out[0], 1));
	float sideways[3] = {0, 0, 1};
	assert(BarrelLine(sideways, muzzle, root, out) == Barrel::Line && Near(out[0], 50.6f / std::sqrt(50.6f * 50.6f + 5.2f * 5.2f)));
	float none[3] = {0, 0, 0};
	assert(BarrelLine(none, muzzle, root, out) == Barrel::Line);
	assert(BarrelLine(none, root, root, out) == Barrel::None);
	//a direction in the pivot's frame as aim angles: ahead is 0, the body's left is +90 for a left-viewing seat
	assert(Near(AnglesOf(1, 0, 1, 0).yaw, 0) && Near(AnglesOf(1, -1, 0, 0).yaw, 90) && Near(AnglesOf(-1, -1, 0, 0).yaw, -90));
	assert(Near(AnglesOf(0, 1, 0, 0).yaw, -90) && Near(AnglesOf(1, 0, 1, 1).pitch, 45));
}

static void Correcting()
{
	//the correction eases toward the barrel's shortfall against the aim it was read under and holds once the barrel
	//lies on the held aim
	Angles correction, held{40, 5};
	for (int frame = 0; frame < 600; frame++) {
		Angles applied{held.yaw + correction.yaw, held.pitch + correction.pitch};
		Angles barrel{applied.yaw - 25, applied.pitch + 12};
		correction = Correct(correction, applied, &barrel, 1.0f / 60);
	}
	assert(Near(correction.yaw, 25, 0.05f) && Near(correction.pitch, -12, 0.05f));
	//never past its limit, held unchanged while the aim stance is not read, still for a bad frame time
	Angles far{held.yaw - 90, held.pitch};
	Angles big = correction;
	for (int frame = 0; frame < 600; frame++) big = Correct(big, held, &far, 1.0f / 60);
	assert(Near(big.yaw, kCorrectionLimit, 1e-3f));
	Angles kept = correction;
	for (int frame = 0; frame < 600; frame++) kept = Correct(kept, held, nullptr, 1.0f / 60);
	assert(kept.yaw == correction.yaw && kept.pitch == correction.pitch);
	Angles still = Correct(correction, held, &far, NAN);
	assert(still.yaw == correction.yaw && still.pitch == correction.pitch);
	//one frame never takes more than its share of the way
	Angles once = Correct(Angles{}, held, &far, 1.0f / 60);
	assert(std::fabs(once.yaw) <= 90.0f / 60 / kCorrectionTime + 1e-3f);
}

int main()
{
	BarrelRules();
	Correcting();
	Swinging();
	Wanting();
	Slewing();
	Axes();
	Seated();
	std::puts("seat aim rules: wanted aim, slew, fire line, aim stances, barrel line, correction, arm swing on the rifle aim, turn maths, idempotent writes, the chair pose passed");
	return 0;
}
