#pragma once

#include <cstdint>

namespace Drivables::CombatSurrogatePolicy
{
	struct Identity
	{
		uint32_t id = 0;
		uintptr_t pointer = 0;
		uint32_t base = 0;
		uint32_t world = 0;
	};

	enum class Resolution : uint8_t
	{
		Exact, Empty, WorldChanged, LookupNull, PointerChanged, NotActor, BaseChanged
	};

	inline Resolution Compare(const Identity& expected, const Identity& current, bool actor)
	{
		if (!expected.id || !expected.pointer) return Resolution::Empty;
		if (expected.world != current.world) return Resolution::WorldChanged;
		if (!current.pointer) return Resolution::LookupNull;
		if (expected.id != current.id || expected.pointer != current.pointer)
			return Resolution::PointerChanged;
		if (!actor) return Resolution::NotActor;
		if (!expected.base || expected.base != current.base) return Resolution::BaseChanged;
		return Resolution::Exact;
	}

	enum class Phase : uint8_t
	{
		Empty, Spawning, PendingRegistration, PendingController, Active, Quarantine, Retiring
	};

	struct Readiness
	{
		bool identity = false;
		bool live = false;
		bool root = false;
		bool culled = false;
		bool controller = false;
		bool world = false;
		bool collisionUpdated = false;
		bool restrained = false;
		bool positioned = false;
		bool radius = false;
	};

	inline bool Ready(const Readiness& r)
	{
		return r.identity && r.live && r.root && r.culled && r.controller && r.world
			&& r.collisionUpdated && r.restrained && r.positioned && r.radius;
	}

	inline bool MaySpawn(bool owned, bool failed, bool resetting, float backoff)
	{
		return !owned && !failed && !resetting && backoff <= 0;
	}

	constexpr uint32_t kCapacity = 64;
	constexpr uint32_t kNoOwner = UINT32_MAX;
	constexpr float kPendingTimeout = 5.0f;
	constexpr float kRetireDelay = 8.0f;
	constexpr float kRetryDelay = 2.0f;
	constexpr float kStagingHeight = 400.0f;
	constexpr uint32_t kMaxFailures = 3;
	constexpr float kSeatGrace = 5.0f;

	//a retiring target whose actor cannot be observed is gone once its deletion was
	//submitted, or once it has been unobservable for the retire delay, which is a
	//target left behind in a cell the ride travelled out of
	inline bool MayRetireMissing(Phase phase, bool deletionSubmitted, float phaseAge)
	{
		if (phase == Phase::Retiring && deletionSubmitted) return true;
		return (phase == Phase::Retiring || phase == Phase::Quarantine) && phaseAge >= kRetireDelay;
	}

	struct Candidate
	{
		Identity actor;
		Identity hull;
		Identity driver;
		uint32_t serial = 0;
		uint32_t owner = kNoOwner;
		Phase phase = Phase::Empty;
		Resolution rejection = Resolution::Exact;
		float age = 0;
		float phaseAge = 0;
		float baseHP = 0;
		float healTimer = 0;
		uintptr_t root = 0;
		uintptr_t controller = 0;
		uintptr_t phantom = 0;
		uintptr_t worldObject = 0;
		uintptr_t physicsWorld = 0;
		uint32_t cell = 0;
		bool collisionUpdated = false;
		bool published = false;
		bool retirementQueued = false;
		bool retirementInProgress = false;
		bool deletionSubmitted = false;
	};

	struct Ledger
	{
		Candidate entries[kCapacity];
		uint32_t nextSerial = 0;
		bool exhausted = false;

		Candidate* Reserve(uint32_t owner, bool creation = true)
		{
			if (creation && exhausted) return nullptr;
			for (auto& entry : entries) {
				if (entry.phase != Phase::Empty) continue;
				entry = Candidate();
				if (!++nextSerial) ++nextSerial;
				entry.serial = nextSerial;
				entry.owner = owner;
				entry.phase = Phase::Spawning;
				return &entry;
			}
			exhausted = true;
			return nullptr;
		}

		Candidate* Find(uint32_t serial)
		{
			if (serial) for (auto& entry : entries)
				if (entry.phase != Phase::Empty && entry.serial == serial) return &entry;
			return nullptr;
		}

		bool Claims(const Identity& actor) const
		{
			for (const auto& entry : entries)
				if (entry.phase != Phase::Empty
					&& Compare(entry.actor, actor, true) == Resolution::Exact) return true;
			return false;
		}

		bool OwnsHull(const Identity& hull) const
		{
			for (const auto& entry : entries)
				if (entry.phase != Phase::Empty && entry.hull.id == hull.id
					&& entry.hull.world == hull.world) return true;
			return false;
		}
	};
}
