#pragma once

#include "dynamics/RiderIK.h"

//how a rider holding bars carries chest, collar bones and arms, no engine types.
//matrices are row major, a bone's own axes are its columns
namespace BarPostureCore {
	using RiderIK::AddScaled;
	using RiderIK::Dot;
	using RiderIK::Length;
	using RiderIK::Normalize;
	using RiderIK::Sub;
	using RiderIK::Vec3;

	struct Mat3 {
		float m[3][3];
	};

	inline Vec3 Cross(const Vec3& a, const Vec3& b)
	{
		return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
	}

	inline Vec3 Column(const Mat3& a, int c)
	{
		return {a.m[0][c], a.m[1][c], a.m[2][c]};
	}

	inline Mat3 FromColumns(const Vec3& x, const Vec3& y, const Vec3& z)
	{
		return {{{x.x, y.x, z.x}, {x.y, y.y, z.y}, {x.z, y.z, z.z}}};
	}

	inline Mat3 Mul(const Mat3& a, const Mat3& b)
	{
		Mat3 out;
		for (int r = 0; r < 3; r++)
			for (int c = 0; c < 3; c++)
				out.m[r][c] = a.m[r][0] * b.m[0][c] + a.m[r][1] * b.m[1][c] + a.m[r][2] * b.m[2][c];
		return out;
	}

	inline Mat3 Transposed(const Mat3& a)
	{
		Mat3 out;
		for (int r = 0; r < 3; r++)
			for (int c = 0; c < 3; c++) out.m[r][c] = a.m[c][r];
		return out;
	}

	inline Mat3 AxisAngle(const Vec3& axis, float radians)
	{
		float s = std::sin(radians), c = std::cos(radians), k = 1.0f - c;
		float x = axis.x, y = axis.y, z = axis.z;
		return {{{c + x * x * k, x * y * k - z * s, x * z * k + y * s},
			{y * x * k + z * s, c + y * y * k, y * z * k - x * s},
			{z * x * k - y * s, z * y * k + x * s, c + z * z * k}}};
	}

	inline Mat3 AboutX(float radians)
	{
		float s = std::sin(radians), c = std::cos(radians);
		return {{{1, 0, 0}, {0, c, -s}, {0, s, c}}};
	}

	inline float Clamp(float v, float low, float high)
	{
		return v < low ? low : (v > high ? high : v);
	}

	//the cyclist pack folds every elbow this far round the upper arm's own axis from its y, mirrored on the right
	constexpr float kHingeAngle = 2.993240f;
	//sine of the fold under which an arm is straight and its hinge has no plane
	constexpr float kMinFold = 0.05f;

	//upper arm and forearm through shoulder, elbow and wrist with the elbow folding on that hinge
	inline bool ArmFrames(const Vec3& shoulder, const Vec3& elbow, const Vec3& wrist, bool left, Mat3& upper, Mat3& fore)
	{
		Vec3 xu = Sub(elbow, shoulder), xf = Sub(wrist, elbow);
		if (!Normalize(xu) || !Normalize(xf)) return false;
		Vec3 q = AddScaled(xf, xu, -Dot(xf, xu));
		float fold = std::atan2(Length(q), Dot(xf, xu));
		if (Length(q) < kMinFold || !Normalize(q)) return false;
		Vec3 r = Cross(xu, q);
		float beta = left ? kHingeAngle : -kHingeAngle, s = std::sin(beta), c = std::cos(beta);
		Vec3 yu = AddScaled({q.x * c, q.y * c, q.z * c}, r, -s);
		Vec3 zu = AddScaled({q.x * s, q.y * s, q.z * s}, r, c);
		upper = FromColumns(xu, yu, zu);
		//the forearm swings about the arm plane's normal, which leaves it no twist against the upper arm
		fore = Mul(AxisAngle(r, fold), upper);
		return true;
	}

	//radians a rotation turns about its own x axis, what is left of it swings that axis
	inline float TwistAboutX(const Mat3& a)
	{
		float w = std::sqrt(std::fmax(0.0f, 1.0f + a.m[0][0] + a.m[1][1] + a.m[2][2])) * 0.5f;
		if (w < 0.0001f) return 3.14159265f;
		return 2.0f * std::atan2((a.m[2][1] - a.m[1][2]) / (4.0f * w), w);
	}

	//vanilla skeleton: the upper arm's bind in its collar bone, and the cap bone's bind turn about the upper arm
	constexpr Mat3 kUpperBindL = {{{0.958298f, 0.187710f, 0.215478f}, {-0.078766f, 0.898308f, -0.432249f}, {-0.274702f, 0.397250f, 0.875632f}}};
	constexpr Mat3 kUpperBindR = {{{0.958298f, 0.187710f, -0.215478f}, {-0.078766f, 0.898308f, 0.432249f}, {0.274702f, -0.397250f, 0.875632f}}};
	constexpr float kCapBindTwist = 0.318221f;

	//the shoulder cap's rotation in its upper arm: the arm's swing from the bind without its twist
	inline Mat3 CapLocal(const Mat3& collarWorld, const Mat3& upperWorld, bool left)
	{
		Mat3 local = Mul(Transposed(collarWorld), upperWorld);
		float twist = TwistAboutX(Mul(Transposed(left ? kUpperBindL : kUpperBindR), local));
		return AboutX((left ? kCapBindTwist : -kCapBindTwist) - twist);
	}

	//a collar bone turns this share of the angle to its grip and no further than the limit, radians
	constexpr float kCollarShare = 0.3f, kCollarLimit = 0.314159f;
	constexpr float kLiftShare = 0.2f, kLiftDown = -0.069813f, kLiftUp = 0.174533f;
	//shares of the arm's length between which a reaching arm brings its collar bone in
	constexpr float kReachNear = 0.76f, kReachFar = 0.958f;

	struct Collar {
		float turn = 0;
		float lift = 0;
	};

	//world turn that carries a collar bone toward its grip, about the chest's up and then up or down
	inline Mat3 CollarTurn(const Vec3& chestUp, const Vec3& collar, const Vec3& toGrip, float reach, float armLength, Collar& out)
	{
		out = Collar();
		Mat3 none = AboutX(0);
		Vec3 g = toGrip, flat = AddScaled(collar, chestUp, -Dot(collar, chestUp)), gripFlat;
		if (!Normalize(g) || !Normalize(flat) || armLength <= 0) return none;
		gripFlat = AddScaled(g, chestUp, -Dot(g, chestUp));
		if (!Normalize(gripFlat)) return none;
		float need = Clamp((reach / armLength - kReachNear) / (kReachFar - kReachNear), 0, 1);
		float angle = std::atan2(Dot(chestUp, Cross(flat, gripFlat)), Dot(flat, gripFlat));
		float turn = Clamp(kCollarShare * angle, -kCollarLimit, kCollarLimit) * need;
		Mat3 about = AxisAngle(chestUp, turn);
		Vec3 turned = {about.m[0][0] * collar.x + about.m[0][1] * collar.y + about.m[0][2] * collar.z,
			about.m[1][0] * collar.x + about.m[1][1] * collar.y + about.m[1][2] * collar.z,
			about.m[2][0] * collar.x + about.m[2][1] * collar.y + about.m[2][2] * collar.z};
		float lift = Clamp(kLiftShare * (std::asin(Clamp(Dot(g, chestUp), -1, 1)) - std::asin(Clamp(Dot(turned, chestUp), -1, 1))), kLiftDown, kLiftUp) * need;
		out.turn = turn;
		Vec3 axis = Cross(turned, chestUp);
		if (!Normalize(axis)) return about;
		out.lift = lift;
		return Mul(AxisAngle(axis, lift), about);
	}

	//radians the chest may turn to face the bars, and the share and bound of the tilt it gives back
	constexpr float kChestYawLimit = 0.174533f, kChestRollShare = 0.5f, kChestRollLimit = 0.104720f;

	struct Chest {
		float yaw = 0;
		float roll = 0;
	};

	//turn about up and about forward that squares a shoulder line to the bars, side runs to the rider's left
	inline Chest Square(const Vec3& shoulderL, const Vec3& shoulderR, const Vec3& side, const Vec3& forward, const Vec3& up)
	{
		Chest out;
		Vec3 line = Sub(shoulderL, shoulderR);
		if (!Normalize(line)) return out;
		out.yaw = Clamp(std::atan2(Dot(line, forward), Dot(line, side)), -kChestYawLimit, kChestYawLimit);
		out.roll = Clamp(-kChestRollShare * std::asin(Clamp(Dot(line, up), -1, 1)), -kChestRollLimit, kChestRollLimit);
		return out;
	}
}
