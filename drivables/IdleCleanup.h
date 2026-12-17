#pragma once

#include "nvse/GameProcess.h"
#include "RideContinuation.h"

namespace IdleCleanup
{
	inline bool Matches(AnimIdle* idle, UInt32 formID)
	{
		return formID && idle && idle->idleForm && idle->idleForm->refID == formID;
	}

	inline bool Owns(AnimData* data, UInt32 formID)
	{
		return data && (Matches(data->idleAnim, formID) || Matches(data->queuedIdleAnim, formID));
	}

	template <class Ours>
	inline bool Owns(AnimData* data, Ours ours)
	{
		return data && ((data->idleAnim && ours(data->idleAnim->idleForm))
			|| (data->queuedIdleAnim && ours(data->queuedIdleAnim->idleForm)));
	}

	template<class Ours>
	inline void ReleaseRecords(AnimData* data, Ours ours, bool firstPerson)
	{
		if (!data || !data->actor || data->byte0CD || !data->nSceneRoot || !data->controllerMngr) return;
		auto* actor = data->actor;
		auto* root = data->nSceneRoot;
		auto* manager = data->controllerMngr;
		auto continuation = Drivables::RideContinuation::Capture(actor, data, firstPerson);
		auto current = [&]() {
			return Drivables::RideContinuation::Current(continuation) && data->actor == actor && !data->byte0CD
				&& data->nSceneRoot == root && data->controllerMngr == manager;
		};
		if (!current()) return;
		AnimIdle* active = data->idleAnim;
		auto* sequence = active ? active->agSequence : nullptr;
		if (data->queuedIdleAnim && ours(data->queuedIdleAnim)) {
			ThisCall<void>(0x498670, data, &data->queuedIdleAnim);
			if (!current()) return;
		}
		if (!active || data->idleAnim != active || active->agSequence != sequence || !ours(active)) return;
		//a promoted load must be cancelled before stop can park it
		if (!sequence && !active->unk08 && !active->unk10) {
			ThisCall<void>(0x498670, data, &data->idleAnim);
			return;
		}
		//native stop refuses a published ease-in
		if (sequence) {
			for (UInt32 slot = 0; slot < sizeof(data->animSequence) / sizeof(data->animSequence[0]); ++slot) {
				if (data->animSequence[slot] != sequence) continue;
				data->BlendSequence(slot);
				if (!current() || data->idleAnim != active || active->agSequence != sequence || !ours(active)) return;
			}
		}
		//keep a foreign queue available for promotion
		ThisCall<void>(0x498910, data, false, false);
	}

	template<class Ours>
	inline void Release(AnimData* data, Ours ours, bool firstPerson = false)
	{
		ReleaseRecords(data, [ours](AnimIdle* idle) { return ours(idle->idleForm); }, firstPerson);
	}

	inline void StopOwned(AnimData* data, UInt32 formID, bool firstPerson = false)
	{
		Release(data, [formID](TESIdleForm* form) { return formID && form && form->refID == formID; }, firstPerson);
	}

	inline void StopForm(AnimData* data, TESIdleForm* target, bool firstPerson = false)
	{
		Release(data, [target](TESIdleForm* form) { return target && form == target; }, firstPerson);
	}
}
