#pragma once

#include <cmath>

namespace RiderFitness
{
	constexpr float kPoundsToKg = 0.45359237f;

	struct Settings
	{
		bool load = true;
		bool limbs = true;
		float loadReference = 1000;
		float minRideDrive = 0.25f;
		float carSpeedLoss = 0.15f;
		float carSpeedLossMax = 0.25f;
	};

	struct Profile
	{
		float loadFree = 0;
		float maxLoad = 0;
		float cartFree = 0;
		float cartStall = 0;
		float speedLoss = 0;
		float handlingLoss = 0;
		float driveLegs = 0;
		float driveArms = 0;
		float steerArms = 0;
		float mountLegs = 0;
		float massKg = 0;
		bool wheeled = false;
	};

	//limb conditions as fractions of their base, 1 whole, 0 crippled
	struct Body
	{
		float load = 0;
		//gross weight of a drawn cart, it slows the mount and stalls it, never refuses the ride
		float drawn = 0;
		float leftLeg = 1, rightLeg = 1, leftArm = 1, rightArm = 1;
	};

	struct Mount
	{
		bool present = false;
		float legs[4] = { 1, 1, 1, 1 };
	};

	enum Refusal : unsigned char { kNone, kLoad, kLegs, kArms, kMountLegs };

	struct Factors
	{
		float topSpeed = 1;
		float accel = 1;
		float steer = 1;
		float wobble = 0;
		float staminaDrain = 1;
		float drive = 1;
		float loadTop = 1;
		float cartTop = 1;
		bool cartStalled = false;
		bool riderHurt = false;
		bool legHurt = false;
		bool armHurt = false;
		Refusal refusal = kNone;
	};

	inline float Unit(float value)
	{
		return !std::isfinite(value) ? 1.0f : value < 0 ? 0.0f : value > 1 ? 1.0f : value;
	}

	inline float Mix(float fitness, float weight)
	{
		return 1 - Unit(weight) * (1 - Unit(fitness));
	}

	inline float LoadShare(float load, const Profile& p, const Settings& s)
	{
		float top = p.maxLoad > 0 ? p.maxLoad : s.loadReference;
		if (!std::isfinite(load) || !(top > p.loadFree)) return 0;
		return Unit((load - p.loadFree) / (top - p.loadFree));
	}

	inline bool Authored(const Profile& p)
	{
		return p.maxLoad > 0 || p.speedLoss > 0 || p.handlingLoss > 0;
	}

	inline Factors Evaluate(const Settings& s, const Profile& p, const Body& body, const Mount* mount)
	{
		Factors f;
		float loadTop = 1, loadHandling = 1;
		if (s.load && std::isfinite(body.load) && body.load > 0) {
			if (Authored(p)) {
				float t = LoadShare(body.load, p, s);
				loadTop = 1 - Unit(p.speedLoss) * t;
				loadHandling = 1 - Unit(p.handlingLoss) * t;
				f.staminaDrain = 1 + t;
				if (p.maxLoad > 0 && body.load >= p.maxLoad) f.refusal = kLoad;
			}
			else if (p.wheeled && p.massKg > 0) {
				float loss = s.carSpeedLoss * body.load * kPoundsToKg / p.massKg;
				float cap = Unit(s.carSpeedLossMax);
				loadTop = 1 - (loss < 0 ? 0 : loss > cap ? cap : loss);
			}
		}
		if (s.limbs) {
			float legs = Unit((Unit(body.leftLeg) + Unit(body.rightLeg)) * 0.5f);
			float arms = Unit((Unit(body.leftArm) + Unit(body.rightArm)) * 0.5f);
			float legDrive = Mix(legs, p.driveLegs), armDrive = Mix(arms, p.driveArms);
			float mountDrive = 1;
			if (mount && mount->present) {
				float sum = 0;
				for (float leg : mount->legs) sum += Unit(leg);
				mountDrive = Mix(sum * 0.25f, p.mountLegs);
			}
			f.drive = legDrive * armDrive * mountDrive;
			bool legCrippled = Unit(body.leftLeg) <= 0 || Unit(body.rightLeg) <= 0;
			bool armCrippled = Unit(body.leftArm) <= 0 || Unit(body.rightArm) <= 0;
			f.legHurt = legCrippled && p.driveLegs > 0;
			f.armHurt = armCrippled && (p.driveArms > 0 || p.steerArms > 0);
			f.riderHurt = f.legHurt || f.armHurt;
			f.steer = Mix(arms, p.steerArms);
			f.wobble = Unit(p.steerArms) * (1 - arms);
			if (f.refusal == kNone && f.drive < s.minRideDrive) {
				f.refusal = kLegs;
				float lowest = legDrive;
				if (armDrive < lowest) { lowest = armDrive; f.refusal = kArms; }
				if (mountDrive < lowest) f.refusal = kMountLegs;
			}
		}
		float cart = 1;
		float drawn = std::isfinite(body.drawn) && body.drawn > 0 ? body.drawn : 0;
		if (s.load && drawn > p.cartFree && p.cartStall > p.cartFree) {
			float t = Unit((drawn - p.cartFree) / (p.cartStall - p.cartFree));
			cart = 1 - t;
			f.staminaDrain += t;
			f.cartStalled = t >= 1;
		}
		f.cartTop = cart;
		f.loadTop = loadTop;
		//half the power leaves about seven tenths of a drag-limited top speed
		f.topSpeed = loadTop * cart * std::sqrt(f.drive);
		f.accel = loadHandling * cart * f.drive;
		f.steer *= loadHandling;
		return f;
	}

	inline float Wobble(float& phase, float amplitude, float speed, float dt)
	{
		if (!(amplitude > 0) || !std::isfinite(dt) || dt <= 0 || !std::isfinite(phase)) return 0;
		phase += dt;
		if (phase > 1000.0f) phase -= 1000.0f;
		float moving = Unit(std::fabs(speed) / 2.0f);
		return amplitude * 0.35f * moving
			* (std::sin(phase * 2.3f) + 0.6f * std::sin(phase * 5.7f + 1.1f)) / 1.6f;
	}

	//front legs carry the attack conditions, hind legs the mobility ones
	inline const char* MountLegName(int leg)
	{
		static const char* names[4] = { "left foreleg", "right foreleg", "left hind leg", "right hind leg" };
		return leg >= 0 && leg < 4 ? names[leg] : "";
	}
}
