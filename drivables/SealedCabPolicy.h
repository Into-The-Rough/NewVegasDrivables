#pragma once
#include "BonnetDamage.h"
#include <atomic>
#include <cmath>
#include <cstdint>

namespace Drivables::SealedCab {
	//main-thread writes, ai and havok threads read
	class Registry {
		static_assert(std::atomic<std::uint64_t>::is_always_lock_free);
		std::atomic<std::uint64_t> slots[32]{};

		static unsigned Driver(std::uint64_t entry) { return static_cast<unsigned>(entry); }

		static unsigned Vehicle(std::uint64_t entry) { return static_cast<unsigned>(entry >> 32); }

	public:
		static constexpr unsigned kSlots = 32;

		//a sole occupant displaces whoever held its vehicle, a shared one only its own older entry
		bool Seal(unsigned driver, unsigned vehicle, bool sole = true)
		{
			if (!driver || !vehicle || driver == vehicle) return false;
			const auto value = (std::uint64_t(vehicle) << 32) | driver;
			std::atomic<std::uint64_t>* free = nullptr;
			for (auto& slot : slots) {
				auto entry = slot.load();
				if (entry == value) return true;
				if (entry && (Driver(entry) == driver || (sole && Vehicle(entry) == vehicle))) {
					slot.store(0);
					entry = 0;
				}
				if (!entry && !free) free = &slot;
			}
			if (!free) return false;
			free->store(value);
			return true;
		}

		void Unseal(unsigned driver)
		{
			if (!driver) return;
			for (auto& slot : slots)
				if (Driver(slot.load()) == driver) slot.store(0);
		}

		unsigned VehicleFor(unsigned driver) const
		{
			if (!driver) return 0;
			for (const auto& slot : slots) {
				auto entry = slot.load();
				if (Driver(entry) == driver) return Vehicle(entry);
			}
			return 0;
		}

		void At(unsigned index, unsigned& driver, unsigned& vehicle) const
		{
			auto entry = index < kSlots ? slots[index].load() : 0;
			driver = Driver(entry);
			vehicle = Vehicle(entry);
		}

		unsigned DriverFor(unsigned vehicle) const
		{
			if (!vehicle) return 0;
			for (const auto& slot : slots) {
				auto entry = slot.load();
				if (Vehicle(entry) == vehicle) return Driver(entry);
			}
			return 0;
		}

		unsigned Slot(unsigned driver) const
		{
			for (unsigned i = 0; driver && i < kSlots; ++i)
				if (Driver(slots[i].load()) == driver) return i;
			return kSlots;
		}

		void Reset()
		{
			for (auto& slot : slots) slot.store(0);
		}
	};

	enum class HitRoute {
		Native,
		Hull,
		Drop
	};

	//every hit reaching a sealed driver lands on the hull, explosions already damage it on their own,
	//a shot admitted through an opening hits the driver natively
	inline HitRoute RouteHit(bool sealed, bool mainThread, bool explosion, bool admitted = false)
	{
		if (!sealed || !mainThread || admitted) return HitRoute::Native;
		return explosion ? HitRoute::Drop : HitRoute::Hull;
	}

	inline bool ShieldsHitMagic(bool sealed, bool mainThread, bool admitted)
	{
		return RouteHit(sealed, mainThread, false, admitted) != HitRoute::Native;
	}

	constexpr std::uint64_t kAdmissionLifeMs = 2000;

	//the ray meets the occupant's own bones before any visible part of the car
	inline bool CabOpen(float solidDistance, float boneDistance)
	{
		return boneDistance > 0 && boneDistance < 1e30f && !(solidDistance < boneDistance);
	}

	//an admitted shot passes the open cab's own contacts until it reaches the driver
	inline bool PassesContact(float contactDistance, float driverDistance)
	{
		return contactDistance < driverDistance;
	}

	//a round comes in by an opening when a lost pane lies on its ray within shell reach of the hull's first contact
	inline bool EntersOpening(float firstContact, float paneDistance)
	{
		return paneDistance < 1e30f && std::fabs(paneDistance - firstContact) <= BonnetDamage::kShellReach;
	}

	//nobody on the ray: it flies on while the car shows nothing ahead, else stops at the hull contact nearest that surface
	inline bool OpeningPasses(float contactDistance, float solidDistance, float laterContact)
	{
		if (!(solidDistance < 1e30f)) return true;
		return laterContact < 1e30f
			&& std::fabs(laterContact - solidDistance) < std::fabs(contactDistance - solidDistance);
	}

	//one shot through an opening toward one occupant, spent by its hit or expiry
	struct Admission {
		std::uintptr_t projectile = 0;
		unsigned projectileID = 0, vehicle = 0, driver = 0;
		float origin[3] = {}, direction[3] = {};
		float driverDistance = 0;
		std::uint64_t expires = 0;
		//through an opening toward the driver, otherwise a hull hit already counted
		bool glass = false;

		float Distance(const float* point) const
		{
			return (point[0] - origin[0]) * direction[0] + (point[1] - origin[1]) * direction[1]
				+ (point[2] - origin[2]) * direction[2];
		}
	};

	class Admissions {
		Admission entries[32];

	public:
		static constexpr unsigned kCapacity = 32;

		Admission* Find(std::uintptr_t projectile, unsigned projectileID, std::uint64_t now)
		{
			for (auto& entry : entries)
				if (entry.projectile == projectile && entry.projectileID == projectileID && now < entry.expires)
					return &entry;
			return nullptr;
		}

		bool Add(const Admission& admission, std::uint64_t now)
		{
			for (auto& entry : entries)
				if (!entry.projectile || now >= entry.expires) {
					entry = admission;
					return true;
				}
			return false;
		}

		void Spend(Admission* entry)
		{
			if (entry) *entry = Admission();
		}

		void Reset()
		{
			for (auto& entry : entries) entry = Admission();
		}
	};

	//melee reaches combathit so the engine computes the hit, projectiles stay ghosted
	inline bool OpensCombatGate(bool sealed, bool projectile)
	{
		return sealed && !projectile;
	}
}
