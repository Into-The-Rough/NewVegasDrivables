#pragma once

#include "nvse/GameProcess.h"

namespace IdleHandover {
	inline bool Busy(AnimData* data)
	{
		//native isidleplaying predicate, the sdk implementation is not linked here
		return data && !ThisCall<bool>(0x4985F0, data);
	}

	template<class Ours>
	inline bool ForeignBusy(AnimData* data, Ours ours)
	{
		return data && ((data->queuedIdleAnim && !ours(data->queuedIdleAnim->idleForm)) || (data->idleAnim && !ours(data->idleAnim->idleForm) && Busy(data)));
	}
}
