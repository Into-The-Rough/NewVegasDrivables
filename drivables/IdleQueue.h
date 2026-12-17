#pragma once

class Actor;
struct AnimData;
class AnimIdle;
class TESIdleForm;

namespace IdleQueue {
	constexpr float kPatience = 2.5f;

	struct Record {
		const AnimIdle* idle = nullptr;
		const TESIdleForm* form = nullptr;

		bool Matches(const AnimIdle* live) const;
	};

	struct Request {
		const AnimData* tree = nullptr;
		const void* root = nullptr;
		const void* manager = nullptr;
		const Actor* actor = nullptr;
		Record queued, active, busy;
		float pendingTime = 0;
		float busyTime = 0;
		unsigned serial = 0;

		bool Current(AnimData* data) const;
		bool Bind(AnimData* data);
		bool Observe(AnimData* data, float dt, bool firstPerson = false);
		bool Ready(AnimData* data, Actor* owner) const;
		bool Submit(AnimData* data, TESIdleForm* form, bool firstPerson = false);
		void Withdraw(AnimData* data);
		void Stop(AnimData* data, bool firstPerson = false);
	};

	bool Live(AnimData* data, Actor* owner);
	bool Available(AnimData* data, Actor* owner);
	bool Playing(AnimData* data, const TESIdleForm* form);
	bool Playing(AnimData* data, unsigned formID);
}
