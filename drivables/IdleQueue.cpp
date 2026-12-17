#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "drivables/IdleQueue.h"
#include "drivables/IdleCleanup.h"
#include "drivables/Log.h"
#include "src/BuildMode.h"
#include <chrono>
#include <cmath>

namespace IdleQueue {
	static unsigned s_serial;

	bool Live(AnimData* data, Actor* owner)
	{
		return data && owner && data->actor == owner && !data->byte0CD && data->nSceneRoot && data->controllerMngr;
	}

	static bool Busy(AnimData* data)
	{
		//the native predicate can skip the queue and also flags normal ease-in
		return data->idleAnim && !data->idleAnim->agSequence && ThisCall<bool>(0x498F80, data);
	}

	bool Available(AnimData* data, Actor* owner)
	{
		return Live(data, owner) && !data->queuedIdleAnim && !Busy(data);
	}

	bool Playing(AnimData* data, const TESIdleForm* form)
	{
		if (!form || !data || !data->idleAnim || data->idleAnim->idleForm != form) return false;
		auto* sequence = data->idleAnim->agSequence;
		if (!sequence || (sequence->state != NiControllerSequence::kState_Animating && sequence->state != NiControllerSequence::kState_EaseIn && sequence->state != NiControllerSequence::kState_TransDest)) return false;
		for (auto* published : data->animSequence)
			if (published == sequence) return true;
		return false;
	}

	bool Playing(AnimData* data, unsigned formID)
	{
		return IdleCleanup::Matches(data ? data->idleAnim : nullptr, formID) && Playing(data, data->idleAnim->idleForm);
	}

	bool Record::Matches(const AnimIdle* live) const
	{
		return live && idle == live && form == live->idleForm;
	}

	bool Request::Current(AnimData* data) const
	{
		return data && tree == data && actor && actor == data->actor && !data->byte0CD
			&& root && root == data->nSceneRoot && manager && manager == data->controllerMngr;
	}

	bool Request::Bind(AnimData* data)
	{
		if (Current(data)) return false;
		bool replaced = tree != nullptr;
		*this = {};
		if (data && Live(data, data->actor)) {
			tree = data;
			root = data->nSceneRoot;
			manager = data->controllerMngr;
			actor = data->actor;
		}
		return replaced;
	}

	static bool Pending(const AnimIdle* idle)
	{
		return idle && !idle->unk08 && !idle->unk10 && !idle->agSequence;
	}

	bool Request::Observe(AnimData* data, float dt, bool firstPerson)
	{
		if (!Current(data)) return false;
		if (!std::isfinite(dt) || dt < 0) dt = 0;
		if (!active.Matches(data->idleAnim)) active = {};
		if (queued.Matches(data->idleAnim)) active = queued;
		AnimIdle* idle = data->queuedIdleAnim;
		if (!queued.Matches(idle)) queued = {};
		if (!idle && Busy(data)) {
			if (!busy.Matches(data->idleAnim)) {
				busy = {data->idleAnim, data->idleAnim->idleForm};
				busyTime = 0;
			}
			busyTime += dt;
		} else {
			busy = {};
			busyTime = 0;
		}
		if (!queued.idle || !Pending(idle)) {
			pendingTime = 0;
			return true;
		}
		pendingTime += dt;
		if (pendingTime < kPatience) return true;
		auto token = Drivables::RideContinuation::Capture(data->actor, data, firstPerson);
		if (!Drivables::RideContinuation::Current(token) || !Current(data) || !queued.Matches(data->queuedIdleAnim)
			|| idle != data->queuedIdleAnim || !Pending(idle)) return false;
		unsigned request = serial;
		queued = {};
		pendingTime = 0;
		std::chrono::steady_clock::time_point start{};
		if constexpr (Drivables::BuildMode::Developer) start = std::chrono::steady_clock::now();
		ThisCall<void>(0x498670, data, &data->queuedIdleAnim);
		if constexpr (Drivables::BuildMode::Developer) {
			std::chrono::duration<double, std::milli> elapsed = std::chrono::steady_clock::now() - start;
			Log("idle: request %u timed out, release %.3f ms", request, elapsed.count());
		}
		return false;
	}

	bool Request::Ready(AnimData* data, Actor* owner) const
	{
		return Live(data, owner) && !data->queuedIdleAnim && (!Busy(data) || (Current(data) && busyTime >= kPatience && busy.Matches(data->idleAnim)));
	}

	bool Request::Submit(AnimData* data, TESIdleForm* form, bool firstPerson)
	{
		if (!form || !data || !Ready(data, data->actor)) return false;
		Bind(data);
		auto token = Drivables::RideContinuation::Capture(data->actor, data, firstPerson);
		if (!Drivables::RideContinuation::Current(token) || !Current(data) || data->queuedIdleAnim) return false;
		if (queued.Matches(data->idleAnim)) active = queued;
		queued = {};
		pendingTime = 0;
		unsigned request = serial = ++s_serial;
		data->PlayIdle(form);
		if (!Drivables::RideContinuation::Current(token) || serial != request || !Current(data)) return false;
		AnimIdle* idle = data->queuedIdleAnim;
		if (idle && idle->idleForm == form) queued = {idle, form};
		else if (!idle && IdleQueue::Playing(data, form)) active = {data->idleAnim, form};
		return true;
	}

	void Request::Withdraw(AnimData* data)
	{
		if (!Current(data) || !queued.Matches(data->queuedIdleAnim) || !Pending(data->queuedIdleAnim)) return;
		queued = {};
		pendingTime = 0;
		ThisCall<void>(0x498670, data, &data->queuedIdleAnim);
	}

	void Request::Stop(AnimData* data, bool firstPerson)
	{
		auto saved = *this;
		*this = {};
		if (!saved.Current(data)) return;
		IdleCleanup::ReleaseRecords(data, [&](AnimIdle* idle) { return !serial && (saved.queued.Matches(idle) || saved.active.Matches(idle)); }, firstPerson);
	}
}
