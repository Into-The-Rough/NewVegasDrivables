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

	//retires our queued and playing idles in any blend state, a foreign queued idle survives
	template<class Ours>
	inline void Release(AnimData* data, Ours ours, bool firstPerson = false)
	{
		if (!data) return;
		auto continuation = Drivables::RideContinuation::Capture(data->actor, data, firstPerson);
		if (data->queuedIdleAnim && ours(data->queuedIdleAnim->idleForm)) {
			//0x498670 frees one animidle record, argument is the record's slot
			ThisCall<int>(0x498670, data, &data->queuedIdleAnim);
			if (!Drivables::RideContinuation::Current(continuation)) return;
		}
		if (!data->idleAnim || !ours(data->idleAnim->idleForm)) return;
		//0x498910 refuses an idle whose sequence is easing or transitioning in, blending the slot out first lets it through
		for (UInt32 slot = 0; slot < sizeof(data->animSequence) / sizeof(data->animSequence[0]); ++slot) {
			NiControllerSequence* sequence = data->animSequence[slot];
			if (sequence && data->idleAnim && data->idleAnim->agSequence == sequence) {
				data->BlendSequence(slot);
				if (!Drivables::RideContinuation::Current(continuation)) return;
			}
		}
		if (!data->idleAnim || !ours(data->idleAnim->idleForm)) return;
		//clearQueue false leaves a foreign queued idle to play next
		ThisCall<void>(0x498910, data, false, false);
	}

	inline void StopOwned(AnimData* data, UInt32 formID)
	{
		Release(data, [formID](TESIdleForm* form) { return formID && form && form->refID == formID; });
	}

	inline void StopForm(AnimData* data, TESIdleForm* target, bool firstPerson = false)
	{
		Release(data, [target](TESIdleForm* form) { return target && form == target; }, firstPerson);
	}
}
