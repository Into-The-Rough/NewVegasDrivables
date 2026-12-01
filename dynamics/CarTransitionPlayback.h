#pragma once

#include <cmath>

namespace CarTransitionPlayback
{
	constexpr float kFastRate = 1.5f;
	constexpr unsigned kHurryKey = 0x12;	//dik_e

	struct State
	{
		bool fast = false;
		bool keyWasDown = true;
		float paced = 0; //a rate the caller set, the rider's own hurry otherwise

		void Begin(bool combat, bool keyDown)
		{
			fast = combat;
			keyWasDown = keyDown;
			paced = 0;
		}

		void Pace(float rate) { paced = std::isfinite(rate) && rate > 0 ? rate : 0; }

		bool Update(bool combat, bool keyDown)
		{
			bool before = fast;
			fast = fast || combat || (keyDown && !keyWasDown);
			keyWasDown = keyDown;
			return fast != before;
		}

		float Rate() const { return paced > 0 ? paced : fast ? kFastRate
															 : 1.0f; }
	};

	inline bool ReachedEnd(float sample, float begin, float end)
	{
		return std::isfinite(sample) && std::isfinite(begin) && std::isfinite(end)
			&& end > begin && sample >= end;
	}

	inline bool SeatTransferReached(float sample, bool mount)
	{
		//authored get-in pelvis drops at 1.65s; get-out begins lifting from the seat at .90s
		return std::isfinite(sample) && sample >= (mount ? 1.65f : 0.90f);
	}
}
