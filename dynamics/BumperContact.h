#pragma once

#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace BumperContact
{
	constexpr unsigned kBindings = 256;
	constexpr unsigned kPending = 64;
	constexpr unsigned kEpisodes = 128;
	constexpr unsigned kEpisodeQuietMs = 750;
	constexpr unsigned kMaxAgeMs = 500;
	constexpr unsigned kTickHalfRange = 1u << 31;
	constexpr unsigned kImpactReportIntervalMs = 250;
	constexpr float kImpactReportMinSpeed = 8;

	struct Binding {
		std::uintptr_t body = 0, world = 0, root = 0, shape = 0;
		unsigned refID = 0, baseID = 0, profile = 0, epoch = 0;
		float scale = 1;
		float height[2] = {};
		float length[2] = {};
	};
	struct Overlap {
		float minimum[3] = {}, maximum[3] = {}, height[2] = {};
		bool valid = false;
	};
	struct Contact {
		Binding vehicle[2];
		std::uintptr_t body[2] = {};
		unsigned layer[2] = {}, group[2] = {}, motion[2] = {};
		float linear[2][3] = {}, angular[2][3] = {}, position[2][3] = {};
		float inverseMass[2] = {}, inverseInertia[2][3] = {};
		float normal[3] = {}, separation = 0;
		float local[2][3] = {}, outward[2][3] = {}, world[3] = {};
		Overlap overlap[2];
		float closing = 0;
		unsigned tick = 0, type = 0;
	};
	struct Owners {
		Binding vehicle[2];
		std::uintptr_t body[2] = {};
		unsigned refID[2] = {}, baseID[2] = {}, formType[2] = {}, flags[2] = {};
		unsigned layer[2] = {}, group[2] = {};
		float position[2][3] = {};
		float separatingVelocity = 0;
		unsigned tick = 0;
	};

	class ImpactReports {
		struct Entry { unsigned id = 0, tick = 0; } entries[kBindings];
	public:
		bool Admit(const Contact& contact, float speed) {
			if (!std::isfinite(speed) || speed < kImpactReportMinSpeed) return false;
			bool report = false;
			for (const auto& vehicle : contact.vehicle) {
				if (!vehicle.refID) continue;
				Entry* empty = nullptr;
				bool found = false;
				for (auto& entry : entries) {
					if (entry.id == vehicle.refID) {
						unsigned age = contact.tick - entry.tick;
						if (age >= kImpactReportIntervalMs && age < kTickHalfRange) {
							entry.tick = contact.tick;
							report = true;
						}
						found = true;
						break;
					}
					if (!entry.id && !empty) empty = &entry;
				}
				if (!found && empty) { *empty = {vehicle.refID, contact.tick}; report = true; }
			}
			return report;
		}
		void Forget(unsigned id) { for (auto& entry : entries) if (entry.id == id) entry = {}; }
		void Reset() { for (auto& entry : entries) entry = {}; }
	};

	class Mailbox {
		std::atomic_flag locked = ATOMIC_FLAG_INIT;
		Binding bindings[kBindings];
		Contact pending[kPending];
		unsigned count = 0, epoch = 0;
		Owners ownerPending[kPending];
		unsigned ownerCount = 0;
		std::atomic<unsigned> dropped{0};
		struct Lock {
			std::atomic_flag& flag;
			bool held;
			Lock(std::atomic_flag& f, bool wait) : flag(f), held(!flag.test_and_set(std::memory_order_acquire)) {
				while (wait && !held) held = !flag.test_and_set(std::memory_order_acquire);
			}
			~Lock() { if (held) flag.clear(std::memory_order_release); }
		};
		bool Current(const Binding& b) const {
			if (!b.refID) return true;
			for (const auto& current : bindings)
				if (current.refID == b.refID) return current.epoch == b.epoch;
			return false;
		}
	public:
		bool Bind(Binding b) {
			Lock lock(locked, true);
			Binding* empty = nullptr;
			for (auto& current : bindings) {
				if (current.refID == b.refID) {
					if (current.body == b.body && current.world == b.world && current.root == b.root && current.shape == b.shape
						&& current.baseID == b.baseID && current.profile == b.profile && current.scale == b.scale) return true;
					current = {}; empty = &current;
				}
				else if (b.body && current.body == b.body) current = {};
				if (!current.refID && !empty) empty = &current;
			}
			if (!b.body) return true;
			if (!empty) return false;
			b.epoch = ++epoch; if (!b.epoch) b.epoch = ++epoch;
			*empty = b;
			return true;
		}
		bool Snapshot(std::uintptr_t a, std::uintptr_t b, Binding (&out)[2]) {
			Lock lock(locked, false);
			if (!lock.held) { ++dropped; return false; }
			out[0] = {}; out[1] = {};
			for (const auto& current : bindings) {
				if (current.body == a) out[0] = current;
				if (current.body == b) out[1] = current;
			}
			return out[0].refID || out[1].refID;
		}
		bool Push(const Contact& c) {
			Lock lock(locked, false);
			if (!lock.held) { ++dropped; return false; }
			if (!Current(c.vehicle[0]) || !Current(c.vehicle[1])) return false;
			if (count == kPending) { ++dropped; return false; }
			pending[count++] = c;
			return true;
		}
		bool PushOwners(const Owners& owners) {
			Lock lock(locked, false);
			if (!lock.held) { ++dropped; return false; }
			if (!Current(owners.vehicle[0]) || !Current(owners.vehicle[1])) return false;
			for (unsigned i = 0; i < ownerCount; ++i) {
				const auto& old = ownerPending[i];
				if (old.body[0] == owners.body[0] && old.body[1] == owners.body[1]
					&& old.group[0] == owners.group[0] && old.group[1] == owners.group[1]
					&& old.refID[0] == owners.refID[0] && old.refID[1] == owners.refID[1]
					&& old.vehicle[0].epoch == owners.vehicle[0].epoch
					&& old.vehicle[1].epoch == owners.vehicle[1].epoch) return true;
			}
			if (ownerCount == kPending) { ++dropped; return false; }
			ownerPending[ownerCount++] = owners;
			return true;
		}
		unsigned DrainOwners(Owners (&out)[kPending]) {
			Lock lock(locked, true);
			unsigned size = ownerCount; ownerCount = 0;
			std::memcpy(out, ownerPending, size * sizeof(Owners));
			return size;
		}
		unsigned Drain(Contact (&out)[kPending]) {
			Lock lock(locked, true);
			unsigned size = count; count = 0;
			std::memcpy(out, pending, size * sizeof(Contact));
			return size;
		}
		bool Valid(const Contact& c) {
			Lock lock(locked, true);
			return Current(c.vehicle[0]) && Current(c.vehicle[1]);
		}
		bool Valid(const Owners& owners) {
			Lock lock(locked, true);
			return Current(owners.vehicle[0]) && Current(owners.vehicle[1]);
		}
		void Forget(unsigned id) { Binding b; b.refID = id; Bind(b); }
		void Reset() {
			Lock lock(locked, true);
			for (auto& b : bindings) b = {};
			count = ownerCount = 0;
		}
		unsigned TakeDropped() { return dropped.exchange(0); }
	};

	class Episodes {
		struct Entry {
			std::uintptr_t body[2] = {};
			unsigned epoch[2] = {}, last = 0;
			float peak[2][2] = {};
		};
		Entry entries[kEpisodes];
	public:
		float Delta(const Contact& c, unsigned vehicle, unsigned part, float damage) {
			if (vehicle > 1 || part > 1 || !std::isfinite(damage) || damage <= 0) return 0;
			unsigned first = c.body[0] < c.body[1] ? 0 : 1;
			std::uintptr_t bodies[2] = {c.body[first], c.body[1-first]};
			unsigned epochs[2] = {c.vehicle[first].epoch, c.vehicle[1-first].epoch};
			Entry* slot = nullptr;
			for (auto& e : entries) {
				if (e.body[0] == bodies[0] && e.body[1] == bodies[1]
					&& e.epoch[0] == epochs[0] && e.epoch[1] == epochs[1]) { slot = &e; break; }
				unsigned age = c.tick - e.last;
				if ((!e.body[0] || (age > kEpisodeQuietMs && age < kTickHalfRange)) && !slot) slot = &e;
			}
			if (!slot) return 0;
			if (slot->body[0] != bodies[0] || slot->body[1] != bodies[1]
				|| slot->epoch[0] != epochs[0] || slot->epoch[1] != epochs[1]
				|| (c.tick - slot->last > kEpisodeQuietMs && c.tick - slot->last < kTickHalfRange)) {
				*slot = {}; std::memcpy(slot->body, bodies, sizeof(bodies));
				std::memcpy(slot->epoch, epochs, sizeof(epochs));
			}
			if (!slot->last || c.tick - slot->last < kTickHalfRange) slot->last = c.tick;
			float& peak = slot->peak[vehicle == first ? 0 : 1][part];
			float delta = damage > peak ? damage - peak : 0;
			if (damage > peak) peak = damage;
			return delta;
		}
		void Reset() { for (auto& e : entries) e = {}; }
	};
}
