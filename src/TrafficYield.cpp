#ifndef TRAFFIC_YIELD_TEST
#include "nvse/GameAPI.h"
#include "drivables/Config.h"
#include "drivables/Log.h"
#endif
#include "drivables/PedestrianAvoidance.h"
#include "TrafficFrustration.h"
#include "TrafficYield.h"
#include <cmath>

namespace Drivables::TrafficYield {
	struct Entry {
		uint32_t vehicle = 0, sourceBinding = 0;
		uint32_t binding = 0;
		uintptr_t sourceRoot = 0;
		uintptr_t actorRoot = 0, process = 0, controller = 0, mover = 0;
		TrafficFrustration::State policy;
		PedestrianAvoidance::YieldTicket movement;
		float bestAdvance = 0, idle = 0, poll = 0;
	};

	static Entry s_entries[16];
	static uint32_t s_generation = 0;
	static uint8_t s_budget = 0;
	static bool s_busy = false;

	struct Scope {
		bool previous = s_busy;

		Scope() { s_busy = true; }

		~Scope() { s_busy = previous; }
	};

	static void Clear(Entry& entry)
	{
		auto ticket = entry.movement;
		entry = {};
		PedestrianAvoidance::CancelYield(ticket);
	}

	void Reset()
	{
		Scope scope;
		++s_generation;
		s_budget = 0;
		for (auto& entry : s_entries) Clear(entry);
	}

	void Tick(float dt)
	{
		if (s_busy || !std::isfinite(dt) || dt <= 0) return;
		Scope scope;
		s_budget = 1;
		for (auto& entry : s_entries)
			if (entry.vehicle) {
				entry.idle += dt;
				if (entry.idle > 1) Clear(entry);
			}
	}

	Decision Update(uint32_t vehicle, uint32_t blocker, bool queueFront, bool blocked,
		float speed, const Config& config, float dt, uint32_t binding)
	{
		Decision out;
		if (s_busy) return out;

		Scope scope;

		Entry* slot = nullptr;
		for (auto& entry : s_entries) {
			if (entry.vehicle == vehicle && vehicle) {
				slot = &entry;
				break;
			}
			if (!entry.vehicle && !slot) slot = &entry;
		}
		if (!slot) return out;
		if (!vehicle || !blocker || !queueFront || !blocked || !config.pedestrianAvoidance
			|| !std::isfinite(speed) || std::fabs(speed) > .1f) {
			if (slot->vehicle == vehicle) Clear(*slot);
			return out;
		}
		uint32_t generation = s_generation;
		if (slot->vehicle && slot->sourceBinding != binding) Clear(*slot);
		if (generation != s_generation) return out;
		if (!std::isfinite(dt) || dt <= 0 || dt > .5f) return out;
		if (slot->movement.actor && slot->movement.actor != blocker) Clear(*slot);
		if (generation != s_generation) return out;
		slot->vehicle = vehicle;
		slot->sourceBinding = binding;
		slot->idle = 0;
		slot->poll = std::fmax(0.0f, slot->poll - dt);
		auto observation = PedestrianAvoidance::ObserveYield(vehicle, blocker, slot->movement);
		if (generation != s_generation) return out;
		if (slot->sourceRoot && slot->sourceRoot != observation.vehicleRoot) {
			Clear(*slot);
			if (generation != s_generation) return out;
			slot->vehicle = vehicle;
			slot->sourceBinding = binding;
			observation = PedestrianAvoidance::ObserveYield(vehicle, blocker);
			if (generation != s_generation) return out;
		}
		slot->sourceRoot = observation.vehicleRoot;
		using Result = PedestrianAvoidance::YieldResult;
		if (slot->actorRoot != observation.actorRoot || slot->process != observation.process || slot->controller != observation.controller || slot->mover != observation.mover) {
			if (++slot->binding == 0) ++slot->binding;
			slot->actorRoot = observation.actorRoot;
			slot->process = observation.process;
			slot->controller = observation.controller;
			slot->mover = observation.mover;
		}
		bool valid = observation.result == Result::Ready || observation.result == Result::Moving || observation.result == Result::Finished;
		bool progress = observation.advance > slot->bestAdvance + 2;
		if (progress) slot->bestAdvance = observation.advance;
		TrafficFrustration::Input input;
		input.requester = {vehicle, observation.generation, binding};
		input.blocker = {blocker, observation.generation, slot->binding};
		input.queueFront = queueFront;
		input.blocked = blocked;
		input.eligible = valid;
		input.progress = progress;
		if (!valid && slot->movement.serial) {
			if (slot->policy.active.serial) TrafficFrustration::FinishAttempt(slot->policy, slot->policy.active, TrafficFrustration::Result::Interrupted);
			PedestrianAvoidance::CancelYield(slot->movement);
			if (generation != s_generation) return out;
			slot->movement = {};
		}
		auto decision = TrafficFrustration::Update(slot->policy, input, dt);
		if (decision.cancel.serial) {
			PedestrianAvoidance::CancelYield(slot->movement, false);
			if (generation != s_generation) return out;
		}
		out.frustrated = decision.frustrated;
		out.reassess = decision.alert;
		if (decision.alert) Log("traffic yield: %08X blocked by %08X after two moves, reassess route", vehicle, blocker);
		if (!decision.requestYield || slot->poll > 0 || !s_budget) return out;
		--s_budget;
		slot->poll = .5f;
		auto movement = PedestrianAvoidance::RequestYield(vehicle, blocker, decision.alternate);
		if (generation != s_generation) {
			PedestrianAvoidance::CancelYield(movement);
			return out;
		}
		if (!movement.serial) return out;
		auto ticket = TrafficFrustration::BeginAttempt(slot->policy, TrafficFrustration::Attempt::MoveAside);
		if (!ticket.serial) {
			PedestrianAvoidance::CancelYield(movement);
			return out;
		}
		slot->movement = movement;
		slot->bestAdvance = 0;
		Log("traffic yield: %08X asked %08X to move, attempt %u", vehicle, blocker, slot->policy.failures + 1);
		return out;
	}
}
