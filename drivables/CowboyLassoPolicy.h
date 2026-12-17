#pragma once

#include <cmath>
#include <cstdint>

namespace CowboyLassoPolicy {
	struct Vec3 {
		float x = 0;
		float y = 0;
		float z = 0;
	};

	enum class Phase : std::uint8_t {
		Idle = 0,
		Charging = 1,
		Flying = 2,
		CaughtRagdoll = 3,
		CaughtHorse = 4,
		CaughtHeavy = 5,
		Retracting = 6,
	};

	enum class TargetKind : std::uint8_t {
		None = 0,
		Humanoid = 1,
		MountedRider = 2,
		WildHorse = 3,
		OwnedHorse = 4,
		Creature = 5,
		HeavyBeast = 6,
	};

	enum class HorseGait : std::uint8_t {
		Stand = 0,
		Walk = 1,
		Trot = 2,
		Gallop = 3,
	};

	enum class PlayerActionKind : std::uint8_t {
		None = 0,
		Hogtie = 1,
		PickUp = 2,
		SetDown = 3,
		Stow = 4,
	};

	enum class ResistReason : std::uint8_t {
		None = 0,
		HeavyOrMassive = 1,
		Robot = 2,
		PowerArmor = 3,
		HeavyArmorBraced = 4,
		AlertTooStrong = 5,
		OverpoweredStr = 6,
	};

	constexpr float kHogtieAnimDuration = 0.96f;
	constexpr float kPickUpAnimDuration = 0.84f;
	constexpr float kSetDownAnimDuration = 0.72f;
	constexpr float kStowAnimDuration = 0.50f;

	constexpr float kChargeFullSeconds = 0.85f;
	constexpr float kQuickThrowCharge = 0.35f;
	constexpr float kThrowWindSeconds = 0.10f;
	constexpr float kThrowSwingSeconds = 0.05f;
	constexpr float kThrowThroughSeconds = 0.20f;
	constexpr float kThrowSettleSeconds = 0.16f;
	constexpr float kMinThrowSpeed = 620.0f;
	constexpr float kMaxThrowSpeed = 1220.0f;
	constexpr float kThrowGravity = 560.0f;
	constexpr float kThrowMaxSeconds = 1.55f;
	constexpr float kMaxThrowRange = 1080.0f;
	constexpr float kCatchRadius = 50.0f;

	constexpr float kRetractSettleSeconds = 0.14f;
	constexpr float kRetractSpeed = 960.0f;
	constexpr float kRetractDoneDist = 42.0f;
	constexpr float kRetractMaxSeconds = 0.85f;

	constexpr float kMaxRopeLength = 780.0f;
	constexpr float kMinRopeLength = 70.0f;
	constexpr float kReelSpeed = 410.0f;
	constexpr float kMountedReelSpeed = 450.0f;
	constexpr float kPullTapChunk = 88.0f;
	constexpr float kMountedPullTapChunk = 100.0f;
	constexpr float kPullTapDuration = 0.28f;
	constexpr float kBreakStretch = 380.0f;
	constexpr float kBreakHoldSeconds = 0.35f;

	//RDR2-style: slow dragging stays non-lethal; fast gallop dragging deals impact damage
	constexpr float kDragDamageStartSpeed = 260.0f;
	constexpr float kDragDamageFullSpeed = 520.0f;
	constexpr float kDragDamagePerSecondMax = 18.0f;

	constexpr float kHogtieReach = 148.0f;
	constexpr float kCarrySpeedCap = 140.0f;
	constexpr float kBreakFreeWarnSeconds = 8.0f;
	constexpr float kWildCalmRateBase = 0.24f;
	constexpr float kWildCalmRateReeling = 0.42f;
	constexpr float kHeavySnapSeconds = 0.45f;
	constexpr float kMinHeavyScale = 1.35f;
	constexpr unsigned kRopeBoneCount = 8;

	struct RopeSim {
		Vec3 pos[kRopeBoneCount];
		Vec3 prev[kRopeBoneCount];
		bool initialized = false;
	};

	inline float Clamp(float v, float lo, float hi)
	{
		return v < lo ? lo : (v > hi ? hi : v);
	}

	inline float Dist3(const Vec3& a, const Vec3& b)
	{
		float dx = b.x - a.x, dy = b.y - a.y, dz = b.z - a.z;
		return std::sqrt(dx * dx + dy * dy + dz * dz);
	}

	inline float Dist2D(const Vec3& a, const Vec3& b)
	{
		float dx = b.x - a.x, dy = b.y - a.y;
		return std::sqrt(dx * dx + dy * dy);
	}

	inline float ComputeBreakFreeSeconds(float baseSeconds, float strength)
	{
		if (!std::isfinite(baseSeconds) || baseSeconds <= 0.0f) return 0.0f;
		float str = std::isfinite(strength) ? Clamp(strength, 1.0f, 10.0f) : 5.0f;
		//Str 5 -> 1.0x, Str 10 -> 0.75x faster, Str 1 -> 1.20x slower
		float mult = 1.25f - 0.05f * str;
		float res = baseSeconds * mult;
		return res < 12.0f ? 12.0f : res;
	}

	//Actor::lifeState values a captive can hold while it lives
	constexpr std::uint8_t kLifeAlive = 0;
	constexpr std::uint8_t kLifeRestrained = 5;

	inline std::uint8_t CapturedLifeState(std::uint32_t current)
	{
		return current == kLifeRestrained ? kLifeRestrained : kLifeAlive;
	}

	//a released captive goes back to what it was taken as, a dying or unconscious one is left alone
	inline bool ReleaseLifeState(std::uint32_t current, std::uint8_t prior, std::uint8_t& out)
	{
		out = CapturedLifeState(prior);
		return (current == kLifeAlive || current == kLifeRestrained) && current != out;
	}

	inline bool ReleaseProvokes(std::uint8_t prior) { return CapturedLifeState(prior) != kLifeRestrained; }

	struct HogtieSlotFacts {
		bool used = false;
		bool corpse = false;
		bool carried = false;
		std::uint32_t tiedAtTick = 0;
	};

	//a free slot, else the longest-held corpse, else the longest-held captive not on the shoulder
	inline unsigned PickHogtieSlot(const HogtieSlotFacts* slots, unsigned count, std::uint32_t now)
	{
		unsigned best = count;
		std::uint32_t bestAge = 0;
		int bestRank = -1;
		for (unsigned i = 0; i < count; ++i) {
			if (!slots[i].used) return i;
			int rank = slots[i].corpse ? 2 : (slots[i].carried ? 0 : 1);
			std::uint32_t age = now - slots[i].tiedAtTick;
			if (rank > bestRank || (rank == bestRank && age > bestAge)) {
				best = i;
				bestRank = rank;
				bestAge = age;
			}
		}
		return best;
	}

	inline float StepCharge(float& chargeTime, float& spinAngle, float dt)
	{
		if (std::isfinite(dt) && dt > 0) {
			if (dt > 0.1f) dt = 0.1f;
			chargeTime = Clamp(chargeTime + dt, 0.0f, kChargeFullSeconds);
			float frac = chargeTime / kChargeFullSeconds;
			float rate = 9.5f + 6.5f * frac;
			spinAngle += rate * dt;
			if (spinAngle > 6.2831853f) spinAngle -= 6.2831853f;
		}
		return Clamp(chargeTime / kChargeFullSeconds, 0.0f, 1.0f);
	}

	//a committed throw coils back, then swings forward: true once the swing reaches the release
	inline bool StepThrowWind(float& wind, float& spinAngle, float chargeFraction, float dt)
	{
		if (!std::isfinite(dt) || dt <= 0 || !std::isfinite(wind) || wind < 0) return false;
		if (dt > 0.1f) dt = 0.1f;
		wind += dt;
		spinAngle += (9.5f + 6.5f * Clamp(chargeFraction, 0.0f, 1.0f)) * dt;
		if (spinAngle > 6.2831853f) spinAngle -= 6.2831853f;
		return wind >= kThrowWindSeconds + kThrowSwingSeconds;
	}

	//where the throwing hand is along its path, as weights of the four key points
	struct ThrowPath {
		float from = 0;
		float back = 0;
		float release = 0;
		float through = 0;
		float rest = 0;
	};

	//wind is the time since the throw was committed, flown the time since the release (negative before it)
	inline ThrowPath ThrowPathAt(float wind, float flown)
	{
		ThrowPath p;
		if (flown < 0) {
			if (wind < kThrowWindSeconds) {
				float x = 1.0f - Clamp(wind / kThrowWindSeconds, 0.0f, 1.0f);
				p.back = 1.0f - x * x;
				p.from = 1.0f - p.back;
			} else {
				float x = Clamp((wind - kThrowWindSeconds) / kThrowSwingSeconds, 0.0f, 1.0f);
				p.release = x * x;
				p.back = 1.0f - p.release;
			}
		} else if (flown < kThrowThroughSeconds) {
			float x = 1.0f - flown / kThrowThroughSeconds;
			p.through = 1.0f - x * x;
			p.release = 1.0f - p.through;
		} else {
			float x = Clamp((flown - kThrowThroughSeconds) / kThrowSettleSeconds, 0.0f, 1.0f);
			p.rest = x * x * (3.0f - 2.0f * x);
			p.through = 1.0f - p.rest;
		}
		return p;
	}

	//critically damped follower: position and velocity stay continuous through any jump of the goal
	struct Follow {
		float pos = 0;
		float vel = 0;
		bool live = false;
	};

	inline float StepFollow(Follow& f, float goal, float rate, float dt)
	{
		if (!std::isfinite(goal)) return f.pos;
		if (!f.live || !std::isfinite(f.pos) || !std::isfinite(f.vel)) {
			f.pos = goal;
			f.vel = 0;
			f.live = true;
			return goal;
		}
		if (!std::isfinite(dt) || dt <= 0) return f.pos;
		float x = f.pos - goal;
		float c = f.vel + rate * x;
		float e = std::exp(-rate * dt);
		f.pos = goal + (x + c * dt) * e;
		f.vel = (f.vel - rate * c * dt) * e;
		return f.pos;
	}

	struct FollowVec {
		Follow x, y, z;
	};

	inline Vec3 StepFollow(FollowVec& f, const Vec3& goal, float rate, float dt)
	{
		return {StepFollow(f.x, goal.x, rate, dt), StepFollow(f.y, goal.y, rate, dt), StepFollow(f.z, goal.z, rate, dt)};
	}

	inline void Seed(FollowVec& f, const Vec3& at)
	{
		f.x = {at.x, 0, true};
		f.y = {at.y, 0, true};
		f.z = {at.z, 0, true};
	}

	inline float ComputeThrowSpeed(float chargeFraction)
	{
		float f = Clamp(chargeFraction, 0.0f, 1.0f);
		return kMinThrowSpeed + (kMaxThrowSpeed - kMinThrowSpeed) * f;
	}

	inline bool StepFlight(Vec3& pos, Vec3& vel, float& spinAngle, float& elapsed, float dt)
	{
		if (!std::isfinite(dt) || dt <= 0) return elapsed < kThrowMaxSeconds;
		if (dt > 0.05f) dt = 0.05f;
		vel.z -= kThrowGravity * dt;
		//subtle aerodynamic drag on open spinning rope loop
		float drag = 1.0f - 0.18f * dt;
		vel.x *= drag;
		vel.y *= drag;
		pos.x += vel.x * dt;
		pos.y += vel.y * dt;
		pos.z += vel.z * dt;
		spinAngle += 14.0f * dt;
		if (spinAngle > 6.2831853f) spinAngle -= 6.2831853f;
		elapsed += dt;
		return elapsed < kThrowMaxSeconds;
	}

	inline bool StepRetract(Vec3& loopPos, const Vec3& handPos, float floorZ,
		float& elapsed, float dt)
	{
		if (!std::isfinite(dt) || dt <= 0) return elapsed < kRetractMaxSeconds;
		if (dt > 0.05f) dt = 0.05f;
		elapsed += dt;
		if (elapsed < kRetractSettleSeconds) {
			//brief settle on ground before whipping back
			if (loopPos.z > floorZ + 3.0f) loopPos.z = std::fmax(floorZ + 3.0f, loopPos.z - 220.0f * dt);
			return true;
		}
		float dx = handPos.x - loopPos.x;
		float dy = handPos.y - loopPos.y;
		float dz = handPos.z - loopPos.z;
		float d = std::sqrt(dx * dx + dy * dy + dz * dz);
		if (d <= kRetractDoneDist || elapsed >= kRetractMaxSeconds) return false;
		float step = kRetractSpeed * dt;
		float frac = step >= d ? 1.0f : (step / d);
		loopPos.x += dx * frac;
		loopPos.y += dy * frac;
		loopPos.z += dz * frac;
		if (loopPos.z < floorZ + 2.5f) loopPos.z = floorZ + 2.5f;
		return (d - step) > kRetractDoneDist;
	}

	inline float StepRopeLength(float currentLen, float actualDist, bool reeling, bool mounted, float dt)
	{
		if (!std::isfinite(dt) || dt <= 0) return Clamp(currentLen, kMinRopeLength, kMaxRopeLength);
		if (dt > 0.1f) dt = 0.1f;
		float len = Clamp(currentLen, kMinRopeLength, kMaxRopeLength);
		if (reeling) {
			float speed = mounted ? kMountedReelSpeed : kReelSpeed;
			if (len > actualDist + 24.0f) len = actualDist + 24.0f;
			len -= speed * dt;
		} else if (actualDist > len && len < kMaxRopeLength) {
			len += (actualDist - len) * Clamp(dt * 1.4f, 0.0f, 0.25f);
		}
		return Clamp(len, kMinRopeLength, kMaxRopeLength);
	}

	inline bool ShouldSnap(float actualDist, float ropeLen, float& overStretchSeconds, float dt)
	{
		if (!std::isfinite(actualDist) || !std::isfinite(ropeLen)) return true;
		if (actualDist > kMaxRopeLength + kBreakStretch * 1.35f) return true;
		if (actualDist > ropeLen + kBreakStretch) {
			if (std::isfinite(dt) && dt > 0) overStretchSeconds += dt;
			return overStretchSeconds >= kBreakHoldSeconds;
		}
		overStretchSeconds = 0;
		return false;
	}

	inline float DragDamageRate(float targetSpeed)
	{
		if (!std::isfinite(targetSpeed) || targetSpeed <= kDragDamageStartSpeed) return 0;
		float t = Clamp((targetSpeed - kDragDamageStartSpeed)
				/ (kDragDamageFullSpeed - kDragDamageStartSpeed),
			0.0f, 1.5f);
		return kDragDamagePerSecondMax * t * t;
	}

	inline bool StepWildHorseCalm(float& calm, bool taut, bool reeling, float dt)
	{
		if (!std::isfinite(dt) || dt <= 0) return calm >= 1.0f;
		if (dt > 0.1f) dt = 0.1f;
		if (taut || reeling) {
			float rate = reeling ? kWildCalmRateReeling : kWildCalmRateBase;
			calm = Clamp(calm + rate * dt, 0.0f, 1.0f);
		}
		return calm >= 1.0f;
	}

	struct HorsePullStep {
		float vx = 0;
		float vy = 0;
		float heading = 0;
		HorseGait gait = HorseGait::Stand;
		bool taut = false;
	};

	inline float WrapAngle(float a)
	{
		while (a > 3.14159265f) a -= 6.2831853f;
		while (a < -3.14159265f) a += 6.2831853f;
		return a;
	}

	inline HorsePullStep ComputeHorsePullMove(const Vec3& anchor, const Vec3& horsePos,
		float horseHeading, float ropeLen, bool reeling, bool wild, float calm, float dt)
	{
		HorsePullStep out;
		out.heading = std::isfinite(horseHeading) ? horseHeading : 0;
		if (!std::isfinite(dt) || dt <= 0) return out;
		if (dt > 0.1f) dt = 0.1f;

		float dx = anchor.x - horsePos.x;
		float dy = anchor.y - horsePos.y;
		float dist = std::sqrt(dx * dx + dy * dy);
		if (dist < 1.0f) return out;
		float nx = dx / dist;
		float ny = dy / dist;

		float desiredDist = reeling ? Clamp(ropeLen - 25.0f, 108.0f, kMaxRopeLength) : Clamp(ropeLen, 128.0f, kMaxRopeLength);
		float excess = dist - desiredDist;
		out.taut = excess > 4.0f || (reeling && dist > 118.0f);

		float speed = 0;
		if (excess > 4.0f) {
			float resist = wild ? (0.62f + 0.38f * Clamp(calm, 0.0f, 1.0f)) : 1.0f;
			speed = Clamp(excess * 3.2f * resist, 70.0f, 440.0f);
		} else if (reeling && dist > 120.0f) {
			speed = 115.0f;
		} else if (wild && calm < 0.75f && dist > 135.0f) {
			float tangent = 55.0f * (1.0f - calm);
			out.vx = -ny * tangent;
			out.vy = nx * tangent;
			speed = tangent;
		}

		if (excess > 4.0f || (reeling && dist > 120.0f)) {
			out.vx = nx * speed;
			out.vy = ny * speed;
		}

		float targetYaw = std::atan2(nx, ny);
		float diff = WrapAngle(targetYaw - out.heading);
		float maxTurn = 3.8f * dt;
		out.heading = WrapAngle(out.heading + Clamp(diff, -maxTurn, maxTurn));

		if (speed > 290.0f) out.gait = HorseGait::Gallop;
		else if (speed > 175.0f) out.gait = HorseGait::Trot;
		else if (speed > 28.0f) out.gait = HorseGait::Walk;
		else out.gait = HorseGait::Stand;
		return out;
	}

	inline TargetKind ClassifyTarget(bool isHorse, bool isWildHorse, bool isMountedRider,
		bool isHumanoid, bool knockdownImmune, float scale)
	{
		if (isWildHorse) return TargetKind::WildHorse;
		if (isHorse) return TargetKind::OwnedHorse;
		if (isMountedRider) return TargetKind::MountedRider;
		if (knockdownImmune || scale >= kMinHeavyScale) return TargetKind::HeavyBeast;
		if (isHumanoid) return TargetKind::Humanoid;
		return TargetKind::Creature;
	}

	//RDR2-inspired + FNV stat/armor/alertness rules:
	//- Robots, Super Mutants, Abominations (Deathclaws/Centaurs/Nightstalkers), and massive beasts snap free
	//- Power Armor is too heavy to yank down (aim-disarm/hat-knock still works!)
	//- Alert, healthy (>50% HP) enemies facing the player can brace in Heavy Armor (unless player STR >= 7 or mounted)
	//  or resist if stronger than the player (+2 STR bonus from horseback); flanking, sneaking, or weakening them bypasses brace
	struct LassoResistInput {
		bool isHorse = false;
		bool isDead = false;
		bool isAlreadyHogtied = false;
		bool isMountedRider = false;
		bool isHumanoid = true;
		bool knockdownImmune = false;
		bool wearingPowerArmor = false;
		bool wearingHeavyArmor = false;
		bool alertedFacingPlayer = false;
		bool playerMounted = false;
		std::uint8_t creatureType = 0; //0=Animal, 1=MutatedAnimal, 2=Insect, 3=Abomination, 4=SuperMutant, 5=FeralGhoul, 6=Robot
		float scale = 1.0f;
		float playerStrength = 5.0f;
		float targetStrength = 5.0f;
		float targetHealthFrac = 1.0f;
		float survival = 0.0f;
	};

	inline ResistReason EvaluateLassoResist(const LassoResistInput& in)
	{
		if (in.isHorse || in.isAlreadyHogtied) return ResistReason::None;
		if (!in.isHumanoid && in.creatureType == 6) return ResistReason::Robot;
		if (in.knockdownImmune) return ResistReason::HeavyOrMassive;
		float scale = std::isfinite(in.scale) && in.scale > 0.1f ? in.scale : 1.0f;
		if (scale >= kMinHeavyScale) return ResistReason::HeavyOrMassive;
		if (!in.isHumanoid) {
			if (in.creatureType == 3 || in.creatureType == 4) return ResistReason::HeavyOrMassive;
			if (scale >= 1.20f) return ResistReason::HeavyOrMassive;
		}
		if (in.isDead) return ResistReason::None;

		float pcStr = std::isfinite(in.playerStrength) ? Clamp(in.playerStrength, 1.0f, 10.0f) : 5.0f;
		float tgtStr = std::isfinite(in.targetStrength) ? Clamp(in.targetStrength, 1.0f, 10.0f) : 5.0f;
		float skill = in.survival >= 75 ? 2.0f : in.survival >= 40 ? 1.0f
																   : 0.0f;
		float effStr = pcStr + skill + (in.playerMounted ? 2.0f : 0.0f);
		float hpFrac = std::isfinite(in.targetHealthFrac) ? Clamp(in.targetHealthFrac, 0.0f, 1.0f) : 1.0f;

		if (!in.isHumanoid) {
			if (tgtStr >= 8.0f && effStr < tgtStr) return ResistReason::HeavyOrMassive;
			return ResistReason::None;
		}

		if (in.wearingPowerArmor) return ResistReason::PowerArmor;
		//mounted riders are off-balance in the saddle and cannot brace their feet
		if (in.isMountedRider) return ResistReason::None;

		//even unaware, a very weak thrower cannot yank down a dramatically stronger brute at full health
		if (hpFrac > 0.45f && tgtStr >= effStr + 4.0f) return ResistReason::OverpoweredStr;

		//alert, healthy fighters facing you can brace against a frontal throw
		if (in.alertedFacingPlayer && hpFrac > 0.50f) {
			if (in.wearingHeavyArmor && effStr < 7.0f) return ResistReason::HeavyArmorBraced;
			if (tgtStr > effStr + 1.0f) return ResistReason::AlertTooStrong;
		}
		return ResistReason::None;
	}

	inline const char* ResistMessage(ResistReason reason)
	{
		switch (reason) {
			case ResistReason::Robot: return "The rope slid off the metal chassis!";
			case ResistReason::PowerArmor: return "Too heavy in Power Armor - the lasso snapped free!";
			case ResistReason::HeavyArmorBraced: return "They braced in heavy armor and threw the rope off!";
			case ResistReason::AlertTooStrong: return "Too strong and alert - flank, weaken, or rope from horseback!";
			case ResistReason::OverpoweredStr: return "Not strong enough to haul them down!";
			case ResistReason::HeavyOrMassive: return "Too massive to rope - the lasso snapped free!";
			default: return "Too heavy - the lasso snapped free!";
		}
	}

	inline void InitRopeSim(RopeSim& sim, const Vec3& start, const Vec3& end)
	{
		for (unsigned i = 0; i < kRopeBoneCount; ++i) {
			float t = (float)i / (float)(kRopeBoneCount - 1);
			Vec3 p = {
				start.x + (end.x - start.x) * t,
				start.y + (end.y - start.y) * t,
				start.z + (end.z - start.z) * t};
			sim.pos[i] = p;
			sim.prev[i] = p;
		}
		sim.initialized = true;
	}

	inline void StepRopeSim(RopeSim& sim, const Vec3& start, const Vec3& end,
		float ropeLen, float floorZ, float gravity, float damping, float dt)
	{
		if (!sim.initialized || Dist3(sim.pos[0], start) > 360.0f
			|| Dist3(sim.pos[kRopeBoneCount - 1], end) > 480.0f) {
			InitRopeSim(sim, start, end);
			return;
		}
		if (!std::isfinite(dt) || dt <= 0) return;
		if (dt > 0.06f) dt = 0.06f;

		int substeps = dt > 0.02f ? 2 : 1;
		float h = dt / (float)substeps;
		float dist = Dist3(start, end);
		float effectiveLen = ropeLen > dist ? ropeLen : dist;
		float segLen = std::fmax(effectiveLen / (float)(kRopeBoneCount - 1), 2.5f);
		float damp = Clamp(damping, 0.85f, 0.995f);

		for (int s = 0; s < substeps; ++s) {
			for (unsigned i = 1; i + 1 < kRopeBoneCount; ++i) {
				float vx = (sim.pos[i].x - sim.prev[i].x) * damp;
				float vy = (sim.pos[i].y - sim.prev[i].y) * damp;
				float vz = (sim.pos[i].z - sim.prev[i].z) * damp;
				//clamp runaway per-substep velocity
				float maxStep = 65.0f;
				vx = Clamp(vx, -maxStep, maxStep);
				vy = Clamp(vy, -maxStep, maxStep);
				vz = Clamp(vz, -maxStep, maxStep);
				sim.prev[i] = sim.pos[i];
				sim.pos[i].x += vx;
				sim.pos[i].y += vy;
				sim.pos[i].z += vz - gravity * h * h;
			}
			sim.pos[0] = start;
			sim.prev[0] = start;
			sim.pos[kRopeBoneCount - 1] = end;
			sim.prev[kRopeBoneCount - 1] = end;

			//Gauss-Seidel distance relaxation (tension-only + ground floor contact)
			for (int iter = 0; iter < 6; ++iter) {
				sim.pos[0] = start;
				sim.pos[kRopeBoneCount - 1] = end;
				for (unsigned i = 0; i + 1 < kRopeBoneCount; ++i) {
					Vec3& a = sim.pos[i];
					Vec3& b = sim.pos[i + 1];
					float dx = b.x - a.x, dy = b.y - a.y, dz = b.z - a.z;
					float d = std::sqrt(dx * dx + dy * dy + dz * dz);
					if (d <= segLen || d < 0.001f) continue;
					float corr = (d - segLen) / d;
					bool fixA = (i == 0);
					bool fixB = (i + 1 == kRopeBoneCount - 1);
					if (fixA && !fixB) {
						b.x -= dx * corr;
						b.y -= dy * corr;
						b.z -= dz * corr;
					} else if (!fixA && fixB) {
						a.x += dx * corr;
						a.y += dy * corr;
						a.z += dz * corr;
					} else if (!fixA && !fixB) {
						float half = 0.5f * corr;
						a.x += dx * half;
						a.y += dy * half;
						a.z += dz * half;
						b.x -= dx * half;
						b.y -= dy * half;
						b.z -= dz * half;
					}
				}
				if (std::isfinite(floorZ)) {
					for (unsigned i = 1; i + 1 < kRopeBoneCount; ++i) {
						if (sim.pos[i].z < floorZ) {
							sim.pos[i].z = floorZ;
							//ground friction damps horizontal slide when slack rope drags across dirt
							sim.prev[i].x = sim.pos[i].x - (sim.pos[i].x - sim.prev[i].x) * 0.78f;
							sim.prev[i].y = sim.pos[i].y - (sim.pos[i].y - sim.prev[i].y) * 0.78f;
						}
					}
				}
			}
		}
	}

	inline Vec3 ComputeTwirlHandTarget(const Vec3& shoulder, const Vec3& fwd,
		const Vec3& right, float spinAngle, float chargeFrac)
	{
		//tight, natural overhead cowboy wrist circle forward-right of shoulder
		float r = 5.5f + 2.8f * Clamp(chargeFrac, 0.0f, 1.0f);
		float ca = std::cos(spinAngle);
		float sa = std::sin(spinAngle);
		Vec3 out;
		out.x = shoulder.x + right.x * (12.5f + r * ca) + fwd.x * (11.5f + r * sa);
		out.y = shoulder.y + right.y * (12.5f + r * ca) + fwd.y * (11.5f + r * sa);
		out.z = shoulder.z + 21.0f + 1.8f * sa;
		return out;
	}

	inline Vec3 ComputeBracedHandTarget(const Vec3& shoulder, const Vec3& fwd,
		const Vec3& right, const Vec3& pullTarget, bool mounted)
	{
		//clamp pull direction into right arm's natural forward/right cone so arm never bends behind the back
		float dx = pullTarget.x - shoulder.x;
		float dy = pullTarget.y - shoulder.y;
		float dz = pullTarget.z - shoulder.z;
		float d = std::sqrt(dx * dx + dy * dy + dz * dz);
		float lr = 0.45f, lf = 0.85f, lz = -0.25f;
		if (d > 1.0f) {
			float ux = dx / d, uy = dy / d, uz = dz / d;
			lr = ux * right.x + uy * right.y;
			lf = ux * fwd.x + uy * fwd.y;
			lz = uz;
		}
		lr = Clamp(lr, -0.15f, 0.92f);
		lf = Clamp(lf, 0.28f, 1.0f);
		lz = Clamp(lz, -0.52f, 0.35f);
		float ln = std::sqrt(lr * lr + lf * lf + lz * lz);
		if (ln > 0.001f) {
			lr /= ln;
			lf /= ln;
			lz /= ln;
		}
		float reach = mounted ? 21.0f : 24.0f;
		Vec3 out;
		out.x = shoulder.x + (right.x * lr + fwd.x * lf) * reach;
		out.y = shoulder.y + (right.y * lr + fwd.y * lf) * reach;
		out.z = shoulder.z + lz * reach - (mounted ? 9.0f : 7.0f);
		return out;
	}

	struct CatchHandoff {
		bool keepCatch = false;
		bool restoredMounted = false;

		void Step(bool caught, bool riding, bool dismounting, bool drawn)
		{
			if (!caught || dismounting || drawn) restoredMounted = false;
			if (!caught) keepCatch = false;
			else if (riding || dismounting) keepCatch = true;
			else if (drawn) keepCatch = false;
		}
	};

	inline bool IsDumpsterText(const char* text)
	{
		if (!text || !text[0]) return false;
		for (const char* p = text; *p; ++p)
			if (*p == '/' || *p == '\\') text = p + 1;
		static constexpr char kNeedle[] = "dumpster";
		for (const char* p = text; *p; ++p) {
			unsigned i = 0;
			while (kNeedle[i] && p[i]) {
				char c = p[i];
				if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
				if (c != kNeedle[i]) break;
				++i;
			}
			if (!kNeedle[i]) {
				const char* tail = p + i;
				while (*tail == '_' || *tail == '-' || *tail == ' ' || (*tail >= '0' && *tail <= '9')) ++tail;
				return !((tail[0] == 'l' || tail[0] == 'L') && (tail[1] == 'i' || tail[1] == 'I')
					&& (tail[2] == 'd' || tail[2] == 'D'));
			}
		}
		return false;
	}

	inline float RayPointDistSq(const Vec3& origin, const Vec3& dir, const Vec3& pt, float& outAlong)
	{
		float ox = pt.x - origin.x;
		float oy = pt.y - origin.y;
		float oz = pt.z - origin.z;
		outAlong = ox * dir.x + oy * dir.y + oz * dir.z;
		if (outAlong <= 0.0f) return 1e12f;
		float px = origin.x + dir.x * outAlong - pt.x;
		float py = origin.y + dir.y * outAlong - pt.y;
		float pz = origin.z + dir.z * outAlong - pt.z;
		return px * px + py * py + pz * pz;
	}

	inline bool AimSelectsDisarm(const Vec3& rayOrigin, const Vec3& rayDir,
		const Vec3& weaponPos, const Vec3& chestPos, float maxRange)
	{
		float alongW = 0.0f, alongC = 0.0f;
		float dw2 = RayPointDistSq(rayOrigin, rayDir, weaponPos, alongW);
		if (alongW < 16.0f || alongW > maxRange) return false;
		float dw = std::sqrt(dw2);
		if (dw > 20.0f) return false;
		float dc2 = RayPointDistSq(rayOrigin, rayDir, chestPos, alongC);
		float dc = std::sqrt(dc2);
		return dw <= 12.0f || dw + 2.5f < dc;
	}

	inline bool AimSelectsHat(const Vec3& rayOrigin, const Vec3& rayDir,
		const Vec3& hatPos, const Vec3& chestPos, float maxRange)
	{
		float alongH = 0.0f, alongC = 0.0f;
		float dh2 = RayPointDistSq(rayOrigin, rayDir, hatPos, alongH);
		if (alongH < 16.0f || alongH > maxRange) return false;
		float dh = std::sqrt(dh2);
		if (dh > 16.0f) return false;
		float dc2 = RayPointDistSq(rayOrigin, rayDir, chestPos, alongC);
		float dc = std::sqrt(dc2);
		return dh <= 10.0f || dh + 3.0f < dc;
	}

	inline Vec3 ComputeDisarmYankVel(const Vec3& weaponPos, const Vec3& playerHand)
	{
		float dx = playerHand.x - weaponPos.x;
		float dy = playerHand.y - weaponPos.y;
		float dz = playerHand.z - weaponPos.z;
		float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
		float ux = 0.0f, uy = 1.0f, uz = 0.0f;
		if (dist > 1.0f) {
			ux = dx / dist;
			uy = dy / dist;
			uz = dz / dist;
		}
		//havok meters/s (1 m = 70 game units): pull gun briskly back toward player with an upward hop
		float speedMps = Clamp(dist / 70.0f * 1.15f, 4.2f, 7.2f);
		return {ux * speedMps, uy * speedMps, Clamp(uz * speedMps * 0.45f + 2.4f, 1.8f, 4.2f)};
	}

	//a body lifted between the ground and the shoulder swings out in front of the carrying shoulder and turns to
	//lie along it only on the way in, straight between the two it passes through the carrier's chest
	constexpr float kHoistViaSide = -14.0f;
	constexpr float kHoistViaForward = 38.0f;
	constexpr float kHoistViaUp = 8.0f;
	constexpr float kHoistTurnFrom = 0.4f;

	inline Vec3 HoistPoint(const Vec3& from, const Vec3& via, const Vec3& to, float ease)
	{
		float e = Clamp(ease, 0.0f, 1.0f);
		float a = (1.0f - e) * (1.0f - e);
		float b = 2.0f * e * (1.0f - e);
		float c = e * e;
		return {from.x * a + via.x * b + to.x * c, from.y * a + via.y * b + to.y * c, from.z * a + via.z * b + to.z * c};
	}

	//how far the body has turned from lying across the carrier to lying along the shoulder, by its way up
	inline float HoistTurn(float towardShoulder)
	{
		float t = Clamp((towardShoulder - kHoistTurnFrom) / (1.0f - kHoistTurnFrom), 0.0f, 1.0f);
		return t * t * (3.0f - 2.0f * t);
	}

	//the carrier's own trunk is a line from the hips to the neck with this much body round it
	constexpr float kTrunkKeepOut = 10.0f;

	//a hand goal inside the trunk moves straight out of it, one on the line itself leaves along outward
	inline Vec3 ClearOfTrunk(const Vec3& goal, const Vec3& hips, const Vec3& neck, const Vec3& outward)
	{
		Vec3 axis = {neck.x - hips.x, neck.y - hips.y, neck.z - hips.z};
		float length = axis.x * axis.x + axis.y * axis.y + axis.z * axis.z;
		float along = length > 0.01f
			? Clamp(((goal.x - hips.x) * axis.x + (goal.y - hips.y) * axis.y + (goal.z - hips.z) * axis.z) / length, 0.0f, 1.0f)
			: 0.0f;
		Vec3 nearest = {hips.x + axis.x * along, hips.y + axis.y * along, hips.z + axis.z * along};
		Vec3 out = {goal.x - nearest.x, goal.y - nearest.y, goal.z - nearest.z};
		float gap = std::sqrt(out.x * out.x + out.y * out.y + out.z * out.z);
		if (!std::isfinite(gap) || gap >= kTrunkKeepOut) return goal;
		if (gap < 0.01f) {
			out = outward;
			gap = std::sqrt(out.x * out.x + out.y * out.y + out.z * out.z);
			if (gap < 0.01f) return goal;
		}
		float scale = kTrunkKeepOut / gap;
		return {nearest.x + out.x * scale, nearest.y + out.y * scale, nearest.z + out.z * scale};
	}
}
