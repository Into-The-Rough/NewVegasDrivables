#pragma once
#include "HorseAffinityPolicy.h"

namespace HorseAffinityFeedbackPolicy
{
	using HorseAffinityPolicy::Clock;
	using HorseAffinityPolicy::Stage;
	constexpr Clock kSecond = HorseAffinityPolicy::kSecond;
	enum Mode : unsigned { Off, Milestones, Full };
	struct Notice {
		unsigned horse = 0, before = 0, after = 0;
		Stage stage = HorseAffinityPolicy::Unfamiliar;
		bool milestone = false, travel = false;
		Clock queued = 0;
	};
	struct Travel {
		unsigned horse = 0, before = 0;
		Clock next = 0, touched = 0;
	};
	struct State {
		Notice pending[4], current;
		Travel travel[8];
		unsigned count = 0;
		std::uint64_t serial = 0;
		float age = 0;
		bool sounded = false, visible = false;

		void Reset() {
			auto next = serial + 1;
			*this = {};
			serial = next;
		}
		void Remove(unsigned index) {
			for (unsigned i = index + 1; i < count; ++i) pending[i - 1] = pending[i];
			pending[--count] = {};
		}
		void Forget(unsigned horse) {
			for (unsigned i = 0; i < count;) {
				if (pending[i].horse == horse) Remove(i); else ++i;
			}
			for (auto& entry : travel) if (entry.horse == horse) entry = {};
			if (current.horse == horse) { current = {}; visible = false; ++serial; }
		}
		Travel& Track(unsigned horse, unsigned before, Clock now) {
			Travel* oldest = &travel[0];
			for (auto& entry : travel) {
				if (entry.horse == horse) { entry.touched = now; return entry; }
				if (!entry.horse || (oldest->horse && entry.touched < oldest->touched)) oldest = &entry;
			}
			*oldest = { horse, before, 0, now };
			return *oldest;
		}
		bool Record(unsigned horse, const HorseAffinityPolicy::Change& change,
			bool riding, Clock now, Mode mode, bool milestones) {
			if (!horse || mode == Off || mode > Full || change.after <= change.before
				|| change.after > HorseExperiencePolicy::kMaximumBond || change.stage > HorseAffinityPolicy::Close) return false;
			bool milestone = change.milestone && milestones;
			if (mode == Milestones && !milestone) return false;
			auto& track = Track(horse, change.before, now);
			Notice notice { horse, riding ? track.before : change.before, change.after,
				change.stage, milestone, riding, now };
			if (!riding) track.before = change.after;
			for (unsigned i = 0; i < count; ++i) {
				auto& old = pending[i];
				if (old.horse != horse) continue;
				old.after = change.after; old.stage = change.stage;
				old.milestone |= milestone; old.travel &= riding;
				track.before = change.after;
				return true;
			}
			if (riding && !milestone && (now < track.next || change.after / 100 <= track.before / 100)) return false;
			if (count == 4) {
				unsigned victim = 4;
				for (unsigned i = 0; i < count; ++i) if (!pending[i].milestone) { victim = i; break; }
				if (victim == 4 && !milestone) return false;
				Remove(victim == 4 ? 0 : victim);
			}
			pending[count++] = notice;
			track.before = change.after;
			return true;
		}
		float Duration() const { return current.milestone ? 4.6f : 3.2f; }
		//returns a copied cue only after a successful render, and consumes it before audio callbacks.
		Notice Tick(float dt, Clock now, bool allowed, std::uint64_t rendered) {
			Notice cue;
			visible = false;
			if (!std::isfinite(dt) || dt <= 0 || dt > 1) return cue;
			for (unsigned i = 0; i < count;) {
				Clock lifetime = (pending[i].milestone ? 180 : 30) * kSecond;
				if (now < pending[i].queued || now - pending[i].queued > lifetime) Remove(i); else ++i;
			}
			if (current.horse && (now < current.queued
				|| now - current.queued > (current.milestone ? 180 : 30) * kSecond)) current = {};
			if (!allowed) return cue;
			if (current.horse && rendered == serial) {
				age += dt;
				if (!sounded) {
					sounded = true; cue = current;
					Track(current.horse, current.after, now).next = now + 90 * kSecond;
				}
				if (age >= Duration()) current = {};
			}
			if (!current.horse && count) {
				unsigned index = 0;
				for (unsigned i = 0; i < count; ++i) if (pending[i].milestone) { index = i; break; }
				current = pending[index]; Remove(index);
				++serial; age = .02f; sounded = false;
			}
			visible = current.horse != 0;
			return cue;
		}
		float Alpha() const {
			return (std::max)(0.f, (std::min)({ 1.f, age / .22f, (Duration() - age) / .5f }));
		}
	};
	inline float Progress(unsigned bond, Stage stage) {
		const unsigned limits[] = { 0, 1000, 5000, 8000, 10000 };
		if (stage > HorseAffinityPolicy::Close) return 0;
		float progress = (float(bond) - limits[stage]) / float(limits[stage + 1] - limits[stage]);
		return (std::max)(0.f, (std::min)(1.f, progress));
	}
}
